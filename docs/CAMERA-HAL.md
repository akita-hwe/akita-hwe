<!-- SPDX-License-Identifier: MIT -->

# Akita camera HAL / IQ reverse-engineering notes

Status: 2026-12-23. Host-only investigation; the phone was **not needed**
for this work. Everything referenced here is on the PC. Keep all extracted
tuning/calibration files private (they come from the owner's phone/factory
image) and never commit them to the kit. A durable private copy is in
`../stuff/cam-private/` (outside the kit repo).

## TL;DR

- We already have Google's **LyricCameraHAL** for akita extracted locally; no
  download is needed for this build.
- The real akita IQ tuning configs are inside the HAL APEX at
  **`/etc/lib64/camera/`** (not `/etc/camera`): 47 files covering front
  `leshen`, rear ultrawide `leshen-uw` and rear main `oksoko`, including
  binned/full viewfinder and snapshot configs plus golden sensor calibration.
- The `.protodesc_cold` section of `liblyric_hwl.so` is a sequence of
  serialized `FileDescriptorProto` messages. All 134 descriptors were carved
  out and loaded into a Python descriptor pool; `parse_tuning.py` now walks
  every `TuningTreeSet` stage and its dynamic keyframe tree with the real
  schema.
- The stock tuning trees contain BLC, LSC, Gamma, CLUT, ByrDns/YuvNr,
  GATMV2 tone mapping, HDRNet/LTM, sharpening, green-imbalance, DPCC and
  more. CCM and WB dynamic params are empty in the tuning files because the
  3A supplies them at runtime.
- The actual **CCM matrices** are embedded in `libg3a.so` as serialized
  gHAWB tuning tables (`ghawb_tuning_*_color_control`), together with the
  AWB/basic/advance/feature tables. They were extracted into
  `ghawb_tables/` (private).
- An offline stock-IQ pipeline (`offline_iq.py`, private) now applies BLC,
  LSC, WB, stock CCM, stock gamma, a GATMV2-like tone/local-contrast stage,
  sharpening and the stock CLUT to the saved RAW frames. The result
  (`../akita-camera-stock.png`) is much closer to the
  Android reference than the custom live viewer.
- The 1× main camera (IMX787 / `oksoko`) is now working on the phone: the
  HAL camera config struct gives its CSIS link as **link 1** (offset
  `+0xb4`: `LESHENUW=0`, `LESHEN=6`, `OKSOKO=1`), using a **3-trio C-PHY**
  link at 906.24 Msps per trio (link frequency 453.12 MHz) in the binned
  2312×1736 mode. It probes as `imx386 0-001a` (model `0x0787`), streams
  and captures 2312×1736 RAW10 RGGB (`pRAA`) frames. The driver needed a
  64-bit `V4L2_CID_PIXEL_RATE` maximum because 2.195 Gpx/s exceeds
  `INT_MAX`.

## Host artifacts (all on PC; `<host-scratch>` = host, not phone)

| What | Path |
| --- | --- |
| Factory firmware zip (owner's build) | `../stuff/image-akita-cp2a.260805.005.zip` |
| Vendor partition image | `../stuff/vendor.img` |
| Durable private copy of extracted data/tools | `../stuff/cam-private/` |
| Camera HAL APEX | `<host-scratch>/cam-hal/camera-hal.apex` |
| APEX payload ext2 image | `<host-scratch>/cam-hal/payload/apex_payload.img` |
| HAL shared object (stripped aarch64) | `<host-scratch>/cam-hal/liblyric_hwl.so` |
| All APEX `/lib64` files dumped | `<host-scratch>/cam-hal/apex-lib64/lib64/` |
| Extracted akita tuning configs (43 files) | `<host-scratch>/cam-hal/tuning/` |
| Parsed tuning dump (all akita configs) | `<host-scratch>/cam-hal/tuning_all.json` |
| Extracted gHAWB tuning tables | `<host-scratch>/cam-hal/ghawb_tables/` |
| Recovered schema / descriptor sets | `<host-scratch>/cam-hal/tuning.protoset`, `all.protoset`, `schema.txt` |
| Tuning parser | `<host-scratch>/cam-hal/parse_tuning.py` |
| Offline stock-IQ pipeline | `<host-scratch>/cam-hal/offline_iq.py` |
| Extracted proto descriptor section | `<host-scratch>/protodesc.bin` |
| Existing camera data files (private) | `<host-scratch>/cam-out/` |
| Current custom live viewer source | `<host-scratch>/cam-live.c` (binary `<host-scratch>/cam-live`) |
| Android reference JPEG (0.5×) | `../android.jpeg` (1440×1920) |
| Latest live preview PNG | `../akita-camera-preview.png` |
| Long-exposure still test PNG | `../akita-camera-still.png` |
| Stock-tuned offline still PNG | `../akita-camera-stock.png` |
| Saved binned raw frame | `<host-scratch>/binned.raw` (2104×1536, stride 2688, RAW10 BGGR) |
| Saved lower-gain binned raw | `<host-scratch>/lowgain.raw` (same format, digital gain 1800) |
| Saved full-res long still raw | `<host-scratch>/still.raw` (4208×3072, stride 5312, ~0.5 s exposure) |
| Latest postprocessed display capture | `<host-scratch>/live-binned.raw` (1080×2400 BGRX, not sensor RAW) |

## Tools on host

- `protoc` at `/sbin/protoc`; system Python has `google.protobuf 7.37.0`,
  `numpy`, `scipy`, `PIL`, `cv2`, `skimage`.
- `<host-scratch>/cam-venv` has `unicorn` and `pyelftools` (used for HAL
  emulation); source `cam-venv/bin/activate`.
- The reference project's `tools/extract-camera-data` contains the
  existing gs201/zumapro HAL emulation helpers.
- Existing local extraction scripts: `<host-scratch>/gen_zuma_dcphy.py`,
  `gen_akita_imx712.py`, `inspect_787.py`, `inspect_phy_akita.py`,
  `inspect_rtti*.py`, `phy_*.py`, etc.

## How the HAL/tuning data was obtained

The HAL APEX was extracted from the owner's factory `vendor.img`. Its payload
is an ext2 image readable with `debugfs` without mounting:

```sh
debugfs -R 'ls -l /etc/lib64/camera' \
  <host-scratch>/cam-hal/payload/apex_payload.img
debugfs -R 'dump /etc/lib64/camera/FILE <host-scratch>/cam-hal/tuning/FILE' \
  <host-scratch>/cam-hal/payload/apex_payload.img
```

`/etc/camera` in the APEX only has `csis_phy_link_phy_settings.binarypb` and
`ghawb_para_lut*.binarypb`. The real IQ tuning trees are in
`/etc/lib64/camera`. All 43 `akita_*` / `ripcurrent_*` configs were extracted
to `<host-scratch>/cam-hal/tuning/` (private).

## Schema recovery from `.protodesc_cold`

`liblyric_hwl.so` has `.protodesc_cold` at file offset `0x36ae0`, size
`0x4c388` (312,200 bytes). It is not a `FileDescriptorSet`; it is a sequence
of serialized `FileDescriptorProto` messages (each starts with `0a <len>
<filename>.proto`) interleaved with alignment/padding and descriptor tables.
The same pattern exists in `libg3a.so`, `libgoog_catpipe.so`,
`libgoog_banding_detection.so`, `liblyric_base.so` and others.

`parse_tuning.py` / the extraction script carve each descriptor by walking
the top-level protobuf wire format until the next invalid tag, then load the
descriptors into a `descriptor_pool` (adding well-known `google/protobuf/*`
descriptors first). The resulting schema is saved in `tuning.protoset` /
`all.protoset` and human-readable in `schema.txt`.

Key messages recovered:

- `apcamera.zuma.TuningTreeSet` — one `TuningTree` per stage: `blc`,
  `byr_dns`, `ccm`, `clut`, `dmsc`, `dpc`, `gamma`, `green_imbalance`,
  `gtnr`, `gtnr_sharpener`, `hdrnet`, `hlr`, `ltm`, `ltm_delta_y`, `lsc`,
  `lsc_stats`, `rgb_yuv_conversion`, `rgbp_gtm`, `sobek`, `wb`, `yuv_nr`,
  `yuv_sharp_enhancer`, `hf_decomp`, `refine_local_motion_estimation`,
  `linearization`, `gatmv2`, `hf_recomp`, `gtnr_segmentation`, `ilk60`,
  `sw_post_sharpen`, `decomp_signal_noise_reduction`,
  `compute_global_motion`, `ml_aligner`.
- `apcamera.TuningTree` — `static_param` (Any), `dynamic_top_level` (Level),
  `common_dynamic_param` (Any), `enable`.
- `apcamera.Level` — `type` enum (LED, CCT, BV, GAIN, EXP_RATIO, …) and
  repeated `Node`; `Node` has `lower`/`upper` bounds, `dynamic_param` (Any),
  `dynamic_param_index`, and `child_level`.
- `apcamera.whitechapel.*` — BLC, CCM, Gamma, LSC, WB, LTM, Gtnr,
  GtnrSharpener, Sharp, etc.
- `apcamera.*` — ByrDns, Dmsc, Dpc, GreenImbalance, YuvNr, YuvSharpEnhancer,
  Gatmv2, Hdrnet, LscTables, etc.

`parse_tuning.py` unpacks every `Any` with the recovered type URL and walks
the dynamic tree, producing `tuning_all.json` (private).

## Stock tuning findings (private values not reproduced here)

- **BLC**: per-channel offsets around 64.0 (matches sensor black level).
- **LSC**: 33×25 grids per Bayer channel, selected by exposure/LED/BV/CCT
  keyframes; includes normal and high-gain branches plus dysco/ALSC static
  params.
- **Gamma**: 65-point `gamma_x` and per-channel `gamma_r/g/b` curves.
- **Linearization**: 129-point LUTs (identity in this config).
- **GATMV2**: enabled; static grid 64×48×8, dynamic params include
  `boost_shadows`, `contrast_local`, `contrast_lf`, `target_brightness`.
  This is the main global/local tone-mapping stage.
- **CLUT**: the separate base config (`akita_rear_leshenuw_wide.binarypb`)
  contains a 17×17×17 `lut_u`/`lut_v` color lookup table with a YUV→RGB
  matrix, selected by BV/CCT.
- **YuvNr / ByrDns / YuvSharpEnhancer / Hdrnet / LTM**: full parameter sets
  present; `gtnr_sharpener`, `sw_post_sharpen`, `hf_decomp`, `hf_recomp`,
  `sobek`, `ilk60`, `ml_aligner`, `decomp_signal_noise_reduction`,
  `compute_global_motion` are disabled in the UW viewfinder/snapshot configs.
- **CCM / WB**: the `ccm` and `wb` dynamic params are empty in the tuning
  files. The 3A fills them at runtime. The actual CCM selection tables are
  embedded in `libg3a.so` (see below).

## gHAWB tables embedded in `libg3a.so`

`libg3a.so` contains serialized gHAWB tuning tables in `.data`/`.rodata`,
each preceded by a `ParameterVersion` and named by a `filename` field. The
extraction script locates each `ghawb_tuning_*` string, finds the enclosing
message start (`0a 08` version for Advance/Feature/ColorControl, `08` for
Basic), and parses it with the recovered `ghawb.tuning.*` schema. Extracted
tables are in `<host-scratch>/cam-hal/ghawb_tables/` (private):

- `*_advance` — `AdvanceTuningTable` (outdoor/special color/dominant color)
- `*_basic` — `BasicTuningTable` (flash/skip-frame settings)
- `*_color_control` — `ColorControlTuningTable` with `CCMTuningTable`
  (`ccm_selection_set_natural/artificial/flash`, BV ranges and CCT ranges,
  each with a 3×3 `ColorCorrectMatrix` and offset)
- `*_feature` — `FeatureTuningTable` (face/spectral/ML/tone-type AWB)

`ghawb_para_lut_rear_wide.binarypb` in `/etc/camera` is a
`ghawb.tuning.CalibratedLutCctRadius` (device/sensor name, `GhawbTableInfo`,
CCT/radius LUT data), not a CCM table.

## Offline stock-IQ pipeline

`<host-scratch>/cam-hal/offline_iq.py` (private) implements a first host-side
pipeline using the extracted stock data:

1. Unpack RAW10P (`SBGGR10P`, 64-byte padded stride) to 10-bit BGGR.
2. Subtract BLC (~64), normalize.
3. Apply the stock LSC grid (bilinear-interpolated per Bayer channel).
4. White balance (manual or gray-world) before demosaic.
5. Demosaic (OpenCV bilinear or edge-aware `BayerBG2BGR_EA`).
6. Apply a stock CCM from `ghawb_tuning_rear_wide_*_color_control`
   (presets `snap_mid`, `snap_hi`, `snap_bright`, `video_mid`).
7. Apply the stock 65-point gamma curve.
8. Apply a GATMV2-like tone/local-contrast stage using the stock
   `target_brightness`/`boost_shadows`/`contrast_local`/`contrast_lf`
   parameters (PCHIP global curve + Gaussian local contrast).
9. Apply luma unsharp sharpening (coring to avoid noise).
10. Apply the stock 17³ CLUT (`lut_u`/`lut_v` + YUV→RGB matrix).
11. Rotate 90° CCW, crop to 3:4 portrait and resize.

The full-res still test (`still.raw`, snapshot config, `snap_mid` CCM,
`--wb 1.48,1.0,2.0 --exposure 1.12 --gatm --gatm-local 0.5 --sharpen 0.5
--demosaic ea`) produced `../akita-camera-stock.png`,
which is visually close to the Android reference in warmth, contrast and
saturation. Remaining gaps are the exact vendor GATMV2/HDRNet/LTM algorithms,
multi-frame HDR/denoise, and the exact AWB/CCM selection for the scene.

## 1× main camera (IMX787 / `oksoko`)

- HAL camera config structs in `liblyric_hwl.so` (0x240-byte elements, sensor
  name pointer at offset 0) carry the CSIS link number at **offset `+0xb4`**
  (upper 32 bits of the qword at `+0xb0`): `LESHENUW=0`, `LESHEN=6`,
  `OKSOKO=1`. This confirms the rear main camera is on **CSIS link 1**.
- The HAL IMX787 driver has six modes:
  - 4624×2608 30 fps (C-PHY 1382.4 Msps/trio, link 691.2 MHz)
  - 4624×2608 60 fps (1873.92 Msps, link 936.96 MHz)
  - 2312×1736 60 fps (906.24 Msps, link 453.12 MHz) — binned 4:3
  - 2312×1304 60 fps (906.24 Msps, link 453.12 MHz)
  - 2312×1304 120 fps (903.168 Msps, link 451.584 MHz)
  - 2312×1304 240 fps (1849.344 Msps, link 924.672 MHz)
- PLL formula for IMX787 (EXCK = 24.576 MHz): pixel rate =
  EXCK × `0x0306/0x0307` / `0x0305`; C-PHY symbol rate =
  EXCK × `0x030e/0x030f` / `0x030d` / `0x030b`; link frequency = symbol
  rate / 2. The HAL mode records' pixel-rate and link-throughput fields
  match this.
- Private data files generated:
  - `<host-scratch>/cam-out/imx787-main.bin` — binned 2312×1736 only
    (already on the phone root as `/usr/lib/firmware/akita/camera/imx787-main.bin`)
  - `<host-scratch>/cam-out/imx787-main-binned.bin` — same binned-only file
  - `<host-scratch>/cam-out/imx787-main-all.bin` — all six modes
- Kernel changes (now pushed to `origin/main`; fork main at `574f9966e`):
  - `drivers/media/i2c/imx386.c`: added `sony,imx787` compatible and
    `IMX787_CHIP_ID 0x0787`, optional `vaux` supply, and endpoint parsing
    with `V4L2_MBUS_UNKNOWN` so C-PHY endpoints work.
  - `arch/arm64/boot/dts/exynos/google/zuma-akita-camera.dtsi`: replaced the
    power-test node with a `sony,imx787` node (supplies mapped to the stock
    rails, MCLK CIS_CLK3 at 24.576 MHz, reset gpp2-2, firmware
    `akita/camera/imx787-main.bin`), and wired `csis1`/`csis1_in` with
    `bus-type = <MEDIA_BUS_TYPE_CSI2_CPHY>`, `data-lanes = <1 2 3>`,
    `clock-lanes = <0>`, link frequency 453120000.
  - Built and flashed with `tools/build-kernel --out out/kernel-audio`
    (release `7.3.0-rc6-akita-g0296d552344f`, commits `7d2bbe3a1` and
    `0296d5523`); DTB contains the `sony,imx787` node and C-PHY endpoint.
    Tested on the phone: link 1 locks, test-pattern capture works, and the
    app previews/captures the main camera.
- Full-size streaming enabled: `zuma-dcphy.bin` was regenerated with the
  C-PHY range extended to 1873 Msps (the C-PHY register writes do not vary
  across the range), `imx787-main-all.bin` installed and DT link
  frequencies set to 453.12/691.2 MHz (kernel `...gb4319d4ee196`). Both the
  binned 2312×1736 and full 4624×2608 30 fps modes probe and stream. The
  4624×2608 mode was then re-windowed in firmware to full 4:3 4624×3472
  (16 MP) with the same line/frame timing and link rate; it probes and
  streams at 4624×3472 stride 5824 (20,220,928-byte frames).
- The on-device app now previews UW, main and front at about 30 fps
  (quarter-resolution preview pipeline, precomputed LSC maps, parallel
  integral image, tetrahedral interleaved CLUT, integer bilinear upscale,
  UI drawn only when changed). Main camera photos save correctly.
- Stock denoise stages in the main snapshot tuning:
  `byr_dns` (Bayer denoise with BV/GAIN tables), `gtnr` +
  `gtnr_segmentation` (temporal NR, per-gain `noise_factors`,
  `min_curr_weights`, motion thresholds, 5 pyramid levels, temporal filter
  alpha), `yuv_nr` (luma/chroma spatial NR, wavelet NLM, std LUTs, coring,
  noise add-back) and `yuv_sharp_enhancer`. The implementation lives in
  the HAL APEX's `libgoog_catpipe.so` (`gpu_denoise_processor`,
  `profiled_laplace_wiener_filter`, `laplacian_pyramid`, `bilateral_grid`,
  `denoise.cl`, DSP/TPU processors). Those kernels and tuning tables are
  vendor code/data and must stay private; the app uses its own temporal
  burst-alignment and luma/chroma denoise implementation instead.
- Autofocus hardware: the vendor HAL contains
  `vendor/google/services/LyricCameraHAL/src/lyric/drivers/actuators/lc898129dp/actuator_driver.cc`
  and the stock DT puts actuator/OIS/EEPROM (`NESSIE`) at `hsi2c_1` `0x24`
  with 16-bit addresses and 32-bit values: an onsemi LC898129DP. The
  kernel already has `lc898129` (focus only); it is now described in the
  akita DT and linked to the IMX787 with `lens-focus`, with runtime PM
  taken by the sensor while streaming. The app adds contrast-detect AF.
  Local kernel/DT/rootfs build (`7.3.0-rc6-akita-g232041f9d7d7`); not
  yet hardware-tested because the phone was booted into Android.

## Kernel/phone status relevant to later integration (updated 2026-12-24)

- Kernel `7.3.0-rc6-akita-gb4319d4ee196` is flashed on slot B and boots
  from the current (PC-side) root. Kernel camera base works: zuma DC-PHY +
  `gs201-csis` core/WDMA + `imx386` IMX712/IMX787 driver. Rear UW is CSIS
  link 0, front is CSIS link 6 (confirmed by captures). Main IMX787 is on
  CSIS link 1 (C-PHY 3 trios).
- IMX787 modes: binned 2312×1736 60 fps (453.12 MHz link, 906.24 Msps),
  16:9 4624×2608 30 fps (691.2 MHz, 1382.4 Msps), and the re-windowed full
  4:3 **4624×3472 (16 MP) 30 fps** using the same PLL/line/frame timing and
  link rate. The vendor HAL's six IMX787 modes max out at 4624×2608; there is
  no unbinned 64 MP mode exposed. Full 4:3 was produced by patching mode 0
  registers (`Y_ADD_STA=0`, `Y_ADD_END=6943`, output `Y=3472`, duplicate
  `0x040e/f=3472`) in `imx787-main-all.bin`; old 16:9 file kept private as
  `imx787-main-all-16x9.bin`. `zuma-dcphy.bin` was regenerated with C-PHY
  range 906–1873 Msps (C-PHY register writes don't vary across range).
- LC898129 AF: kernel `lc898129` driver + DT lens node + IMX787
  `lens-focus` PM wiring flashed/tested. Contrast AF on the phone finds the
  sharpness peak; raw full-res green-gradient sweep peaked at ~1050–1125
  DAC steps, completed preview AF landed ~1118. Focus is not the remaining
  bottleneck.
- App pipeline research conclusions (private source/artifacts in
  `stuff/cam-private/`):
  - old steep/plateau grade LUT amplified chroma noise into table blotches;
    replaced with smooth PCHIP curves and mild channel balance.
  - heavy 5×5 pre-blur + 2-pass luma/half-res chroma denoise turned sensor
    noise into low-frequency colour mottle and lost fine detail; current
    build uses MHC demosaic, light full-res luma/chroma denoise, coring
    sharpen and calibrated final colour grade.
  - 4-frame aligned 30 fps burst reduces noise ~2×; translation-only 2 RAW
    pixel alignment is imperfect, but single frame was noisier without a
    clear sharpness win to the owner; burst re-enabled.
  - save speed: hot loops parallelized + background pthread saver; host
    save ~0.83 s (was ~2.5 s), phone layout still slower than Android's
    hardware ISP.
  - raw capture: 4624×3472, stride 5824, 20,220,928 bytes, RAW10 RGGB;
    raw captures and reference pairs kept under `stuff/` (private, never
    shipped).
- Reference comparison: owner's LineageOS photos were taken with
  `org.lineageos.aperture` (not Google Camera). Aperture does not use
  Google HDR+/Night Sight; it uses the vendor camera HAL + hardware ISP
  single-frame pipeline (3A/CCM/AWB, hardware denoise/sharpen/tone mapping,
  calibrated per module). That single-frame hardware ISP output is still
  far better than our CPU clean-room pipeline. Google Camera HDR+ lives in
  the Google Camera app, not the HAL.
- The only path to Aperture/stock-level stills on Linux is bringing up the
  vendor camera HAL/hardware ISP path (SysMMU v8 + ISP power domains/clocks
  + DMA-BUF/Android EGL compat/userspace), estimated 6–12 months by the
  reference cheetah plan; HDR+/Night Sight would still need the Google
  Camera app. Everything short of that stays below Aperture.
- libcamera 0.8.0 is built/installed in the current root with `simple` pipeline +
  CPU Software ISP; only smoke-tested in chroot, not yet run on phone.
- Residual errors: one WDMA `0x0404` and link last `0x8` per stream.
- Do **not** put ISP/tone/denoise in the kernel; kernel exposes V4L2 RAW10 +
  media controller. Hardware ISP backend is not mainlined.
- `/etc/lib64/camera` tuning data, extracted gHAWB tables, factory firmware
  and vendor camera blobs are owner/factory data — keep private, no commit.

## Concrete next steps

1. Done: full 4:3 4624×3472 30 fps streams on link 1; LC898129 AF flashed
   and verified; libcamera still to hardware-test (`cam -l`, capture, AF
   controls).
2. Port/calibrate userspace processing if staying on the CPU path:
   adaptive AWB/tone per lighting, faster preview (binned/GPU/NEON), raw
   AF, longer-exposure or subpixel/rotation-aware stack. Expect “usable
   snapshot”, not Aperture parity.
3. If Aperture/stock quality is required: vendor camera HAL + hardware ISP
   bring-up (large kernel/Android-userspace project), with Google Camera
   HDR+/Night Sight still unavailable unless the Google app runs.
4. Clean up residual WDMA/link error bits (`0x0404`, `0x8`).
5. The kit supports an opt-in install on `userdata` with `tools/install-phone
   --target userdata` (or `AKITA_TARGET=userdata`), defaulting to slot A with
   `--slot b` still available. The installer defaults to the PC-side NFS root
   (slot B), which is the current bring-up root; the final phone must work
   standalone without the PC root.
