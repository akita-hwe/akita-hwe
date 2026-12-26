<!-- SPDX-License-Identifier: MIT -->

# Pixel 8a (akita) cameras — bring-up notes

Status: 2026-12-27. RAW capture, live preview and photos work on all three
sensors; stock-quality output still needs the vendor HAL/ISP. libcamera is
built/installed in the current root but has not been run on the phone yet.
Private camera firmware/calibration live only under
`/usr/lib/firmware/akita/camera/` on the phone root and are never committed
to the kit. HAL/IQ tuning reverse-engineering notes are in
[CAMERA-HAL.md](CAMERA-HAL.md).

## Hardware found on the phone

Three camera modules, all answering on I2C after the camera supplies are
brought up (stock akita power tree):

| Camera | Stock node | Sensor | I2C (Linux bus) | Reset | MCLK | Rails |
| --- | --- | --- | --- | --- | --- | --- |
| Rear main 64 MP | `sensor-oksoko` | Sony IMX787, model `0x0787` | `hsi2c_1`, addr `0x1a` | `gpp2-2` | CIS_CLK3 on `gpp9-0` (driver uses 24.576 MHz; IMX787 PLL math matches it) | LDO12S, SLG LDO5/4/1/3, S2MPG15 GPIO2 enable |
| Front 13 MP | `sensor-leshen` | Sony IMX712, model `0x0712` | `hsi2c_2`, addr `0x1a` | `gpp4-2` | CIS_CLK1 on `gpp5-0` | LDO12S, SLG LDO7 (1.2 V), SLG LDO2 (2.8 V) |
| Rear ultrawide 13 MP | `sensor-leshen-uw` | Sony IMX712, model `0x0712` | `hsi2c_3`, addr `0x1a` | `gpp6-3` | CIS_CLK0 on `gpp3-0` | LDO12S, SLG LDO6 (1.2 V), SLG LDO2 (2.8 V) |

All three use 16-bit register addresses and 8-bit values. The flash is the
already-working TI LM3644 on `hsi2c_14` at `0x63`.

The camera power path, now described in the DT:

- S2MPG15 LDO12S (`camio-1v8`, 1.8 V camera I/O) and its ten GPIOs;
  GPIO0 is the SLG51002 chip select, GPIO1 enables the RT6160A, GPIO2 is
  OKSOKO's low-voltage buck enable.
- RT6160A buck-boost on `hsi2c_9` at `0x77` (3.2 V input to the SLG51002
  LDO1–5), enabled by S2MPG15 GPIO1.
- Dialog SLG51002 camera PMIC on `hsi2c_14` at `0x75` (LDO1–8 and four
  switches; stock akita voltages).
- PERIC0 USI1–3 (`hsi2c_1`–`hsi2c_3`) and their pinmux; CMU_TOP CIS_CLK0–3
  and ISPFE_NOC clocks.

Kernel camera support added on branch `akita-sensors` (commits on top of
the fork's `main` at `804df66faba0`; local, not yet pushed at the time of
writing):

- `2f0203f36` gpio: S2MPG15 PMIC GPIOs
- `6d89d2571` clk: zuma camera clocks and PERIC0 USI1–3
- `1d8cc0dfb` arm64: dts: akita camera power and I2C buses
- `421ba57c8` arm64: dts: zuma/akita camera receiver path (DC-PHY, CSIS
  and the link mapping)
- `2823ac480` arm64: dts: RT6160 enable via S2MPG15 GPIO1
- `c5aa693cf` soc: samsung: gs101-pmu: allow camera PHY isolation `0x3ebc`
- `232041f9d` arm64: dts: zuma-akita: add OKSOKO autofocus (LC898129 lens
  node on `hsi2c_1` at `0x24`, `lens-focus` wiring in `imx386` and
  orientation/rotation on all three sensors; built as
  `7.3.0-rc6-akita-g232041f9d7d7`, not yet flashed/tested)

## Data files (private to the owner's phone)

Generated offline from the phone's own camera HAL (the HAL APEX is in the
owner's `stuff/vendor.img`; the extraction tool is outside this kit). The
files are installed only in the phone root under
`/usr/lib/firmware/akita/camera/` and are never committed:

- `zuma-dcphy.bin` — zuma DC-PHY receive settings (D-PHY rates 835/843/958/
  1105 Mbps, C-PHY rate range 906–1873 Msps), extracted from the same HAL
  with the zuma context layout.
- `imx712-front.bin`, `imx712-uw.bin` — IMX712 init and mode lists. Two HAL
  driver variants exist: `vt0` (4208×3120 and 2104×1560/1184) and `vt1`
  (4208×3072, 4208×2368, 2104×1536, 2104×1184). The phone root currently
  has `vt1` for both modules, and both stream 4208×3072 RAW10 with it.
- `imx787-main.bin` — IMX787 binned 2312×1736 mode and init list.
  `imx787-main-all.bin` — all six modes, now used by the DT (`firmware-name`).
  With the regenerated `zuma-dcphy.bin` (C-PHY range up to 1873 Msps) and
  DT link frequencies 453.12/691.2 MHz, the IMX787 streams both binned
  2312×1736 and full-size modes. Mode 0 was re-windowed from the 16:9
  4624×2608 crop to the full 4:3 4624×3472 (16 MP) sensor area using the
  same 30 fps PLL/line timing/link rate; the app prefers 4624×3472 and
  falls back to 2312×1736 if it is rejected. The original 16:9 firmware is
  kept as `imx787-main-all-16x9.bin` for rollback.

## MIPI receiver and what works

The mainline CSIS/DC-PHY path now binds on akita:

- zuma DC-PHY receiver (`google,zuma-mipi-dcphy-rx`) at `0x1c100000`, nine
  slaves, PMU isolation `0x3ebc`, reset bits in `sysreg_csis_reset` at
  `0x1c020500`.
- `gs201-csis` links using the zuma ISP-FE core path; media device, sensor
  subdevices and `/dev/video*` nodes appear. The capture pool is 128 MiB
  below 4 GiB (`camera_pool`, reusable shared-DMA pool).
- IMX712 sensors bind with the `imx386` driver:
  `imx386 1-001a: model 0x0712`, `imx386 2-001a: model 0x0712`.

The zuma HAL's CSIS/DC-PHY link table gives the receiver layout. Links 0,
1, 2, 4, 6 and 9 are four-lane D-PHY links; links 4, 6 and 9 also use a
paired clock-only slave. The driver's `zuma_dcphy_layout` describes those
links (with reset bits for both slaves of a pair):

| CSIS link | D-PHY shape | DC-PHY blocks (clock, data lanes, partner clock) |
| --- | --- | --- |
| 0 | 4 lanes | `0x1200`, lanes `0x1300`–`0x1600` |
| 1 | 4 lanes | `0x1700`, lanes `0x1800`–`0x1b00` |
| 2 | 4 lanes | `0x2200`, lanes `0x2300`–`0x2600` |
| 4 | 4 lanes | `0x2700`, lanes `0x2800`–`0x2b00`, partner clock `0x2c00` |
| 6 | 4 lanes | `0x3100`, lanes `0x3200`–`0x3500`, partner clock `0x3600` |
| 9 | 4 lanes | `0x3700`, lanes `0x3800`–`0x3b00`, partner clock `0x3c00` |

Links 5, 7 and 10 are the two-lane splits, and links 3, 8 and 11 are
single-trio C-PHY links; those are not described in the driver yet.

### Captured frames

Both IMX712 cameras **stream and capture** full 4208×3072 RAW10 BGGR
(`SBGGR10_1X10`, V4L2 `pBAA`) frames through the zuma CSIS core/WDMA:

- **Rear ultrawide** (`leshen-uw`, `2-001a`, CSIS link 0), `/dev/media0`,
  `/dev/video0`, `/dev/v4l-subdev3` (sensor).
- **Front** (`leshen`, `1-001a`, CSIS link 6), `/dev/media1`, `/dev/video1`,
  `/dev/v4l-subdev1` (sensor).

Each capture is 16,318,464 bytes (5312 bytes/line × 3072 lines). Test
pattern 2 (colour bars) and real (`test_pattern=0`) frames were captured
from both sensors. A typical CSIS stat line after one frame is
`frame_start 3`, `frame_end 2`, `link_irqs 3`, `wdma_done 3`; the residual
one WDMA error (`0x0404`) and link-error count (last `0x00000008`) are the
same on both links and still need cleaning.

Working example on the phone (front, link 6):

```sh
media-ctl -d /dev/media1 -V '"imx386 1-001a":0 [fmt:SBGGR10_1X10/4208x3072]'
media-ctl -d /dev/media1 -V '"gs201-csis link 6":0 [fmt:SBGGR10_1X10/4208x3072]'
media-ctl -d /dev/media1 -V '"gs201-csis link 6":1 [fmt:SBGGR10_1X10/4208x3072]'
v4l2-ctl -d /dev/v4l-subdev1 --set-ctrl test_pattern=2
v4l2-ctl -d /dev/video1 --set-fmt-video=width=4208,height=3072,pixelformat=pBAA
v4l2-ctl -d /dev/video1 --stream-mmap --stream-count=1 --stream-to=/tmp/front.raw
```

For the ultrawide use `/dev/media0`, `"imx386 2-001a"`, `"gs201-csis link
0"`, `/dev/v4l-subdev3` and `/dev/video0`.

`v4l-utils` (`media-ctl`, `v4l2-ctl`) is installed in the test root for
these checks; the kit does not install it by default yet.

### Sensor-to-CSIS link mapping

- **Rear ultrawide (`2-001a`) → CSIS link 0** — confirmed by capture.
- **Front (`1-001a`) → CSIS link 6** — confirmed by capture; links 0, 1, 2
  and 4 were ruled out.
- **Rear main (`0-001a`, IMX787)**: **working**. I2C power and ID read
  work (`0x0787`); the HAL camera config gives its CSIS link as **link 1**,
  using a 3-trio C-PHY link (906.24 Msps per trio in the binned 2312×1736
  mode, 1382.4 Msps in the full-size 4624×2608 30 fps mode; 4624×3472 4:3
  uses the same 1382.4 Msps timing). Driver/DT
  support (`sony,imx787`, `csis1` C-PHY endpoint) is flashed and tested:
  it streams 2312×1736, 4624×2608 and (re-windowed firmware) full 4:3
  4624×3472 RAW10 RGGB (`pRAA`). The driver uses a
  64-bit pixel-rate control maximum for the 2.195 Gpx/s mode.

## Main camera autofocus

The main module's autofocus/OIS/EEPROM controller is an onsemi
**LC898129DP** at `0x24` on `hsi2c_1` (stock's `act-nessie`/`ois-nessie`/
`eeprom-nessie` aliases), identified from the vendor HAL source path
`.../drivers/actuators/lc898129dp/actuator_driver.cc`. The kernel's
`lc898129` driver exposes `V4L2_CID_FOCUS_ABSOLUTE` (0 = far, 4095 = near),
and the DT now describes the controller and links it to the IMX787 with
`lens-focus`. The sensor driver takes the lens device's runtime PM while
streaming so the shared module supplies and reset are on; the controller
is not touched otherwise.

The camera app finds the lens subdev by scanning `/dev/v4l-subdev*` for
the focus control. On entering MAIN, on the on-screen **AF** button, and
before every main photo, it runs a contrast-detect scan of the full stroke
(coarse, fine, finest) on central-frame luma gradients and parks at the
sharpest position. This kernel/DT and app build is local; the phone was
on Android at the time, so AF still needs hardware verification and
calibration (the nearby/far end directions may need checking against the
module).

## Displaying a captured frame

The phone has no `/dev/fb0`; the display is a DRM/KMS device
(`/dev/dri/card2`, `gs-decon`, AK3B panel), connector 39 (`DSI-1`), CRTC 37
and primary plane 35 (`XR24`), preferred mode 1080×2400 at 120 Hz.

A captured frame is now displayed on the panel: the raw Bayer frame is
debayered and tonemapped on the PC into a 1080×2400 XRGB8888 image, and a
small static DRM/KMS viewer (`drm-show`) creates a dumb buffer, maps it,
calls `ADDFB2` and sets it with `SETCRTC`. The captured colour-bar frame
was shown this way; `modetest -M gs-decon -p` reports CRTC 37 / plane 35
scanning framebuffer 40 at 1080×2400 and dmesg logs `gs-decon: 120 Hz`.

Real (`test_pattern=0`) frames were also captured from both sensors, but
with the phone where it is the front camera sees only a featureless dark
gradient and the rear ultrawide sees black (the lens is covered or facing
a featureless dark surface). Once a camera sees a scene, the same path
captures and displays that frame. The temporary viewer and pattern image
live only on the phone root under `/root`; they are not in the kit.

A live preview loop is working for the rear ultrawide: a temporary static
viewer (`/root/cam-live`) captures V4L2 MMAP `pBAA` frames in the sensor's
2×2 binned 2104×1536 mode from `/dev/video0`, rotates and debayers them
with auto white balance (slightly warm target) and auto analogue/digital
gain. A 9-thread CPU pipeline applies a gamma-shaped Reinhard tone curve
(`230*(t/(t+60))^0.83`, target 60 after black to preserve bright screen
detail), 9-tap edge-preserving spatial denoise, saturation, unsharp
high-pass sharpening and an 8×8-block motion-gated temporal blend
(static blocks use a 3:1 history/current mix; changed blocks update
immediately so moving objects do not leave trails) into 1080×2400
XRGB8888, page-flipped on CRTC 37 at about 28–30
fps. It is running on the phone now; stop it with
`pkill -f /root/cam-live`. The front camera uses the same viewer with
`/dev/video1` and `/dev/v4l-subdev1` after configuring media1. The viewer
source is not yet part of the kit.

## Stock IQ offline result

The host-only stock-IQ pipeline (`<host-scratch>/cam-hal/offline_iq.py`,
private) applies the extracted BLC, LSC, stock CCM, stock gamma, a
GATMV2-like tone/local-contrast stage, sharpening and the stock 17³ CLUT.
On the saved full-res still it produces
`../akita-camera-stock.png`, much closer to the
Android reference than the custom live viewer. See
[CAMERA-HAL.md](CAMERA-HAL.md) for the schema recovery, gHAWB CCM tables
and the 1× camera link/mode details.

## Basic on-device camera app

A temporary on-device app is installed in the current root at
`/home/alarm/akita-cam` (launcher `/home/alarm/run-akita-cam.sh`). It
auto-detects the cameras from `/dev/media*` via `media-ctl -p` (UW on
CSIS link 0, front on link 6, main on link 1 when its kernel is flashed),
previews them through DRM/KMS, and applies the stock IQ pipeline (BLC,
LSC, WB, CCM, gamma, GATMV2-like tone/local contrast, sharpening, CLUT)
to both preview and photos. Controls:

- on-screen **CAM** button or **volume-down**: switch camera
- on-screen **AF** button: run main-camera autofocus
- on-screen **PHOTO** button or **volume-up**: autofocus the main camera
  (when its LC898129 lens is present) and save a 1440x1920 PNG to
  `/tmp/akita-photo-YYYYMMDD-HHMMSS.png`
- on-screen **RAW** button (also `--raw` on the command line): toggle raw
  capture mode; PHOTO/volume-up then writes the untouched V4L2 RAW10 frame
  to `/tmp/akita-raw-YYYYMMDD-HHMMSS.raw` plus a `.raw.txt` sidecar (camera,
  dimensions, stride, packed format, bayer, exposure/gains/vblank/focus).
  RAW mode bypasses AF, long exposure, burst averaging and IQ processing.

The app source and generated private IQ header are kept in
`../stuff/cam-private/` (not committed). It is
installed in the current root at `/home/alarm/akita-cam` (md5
`ff827584fa8828ad73662aa81123a287`). The main camera is mounted 180° from
the others (the app flips its preview and photos), averages 2×2 quads and
applies a luma bilateral filter in preview. Current main camera path:

- Sensor mode: full 4:3 **4624×3472** (16 MP) 30 fps from the re-windowed
  IMX787 firmware, with 2312×1736 fallback; raw metadata confirms
  4624×3472 stride 5824 (20,220,928 bytes), RGGB packed RAW10.
- Preview: full 8×8 raw footprint average per preview pixel (4×4 quads,
  exact tiling, no gaps), 3:4 crop matching photos, ~8–10 fps CPU preview;
  preview shares the tone/colour grade.
- Photos: 4-frame aligned 30 fps burst (preview skipped during capture so
  frames arrive at sensor rate), MHC 5×5 gradient-corrected demosaic ->
  WB/CCM/gamma/tone -> 2×2 supersampled bilinear crop/resize to
  **2604×3472** -> smooth monotonic tone curve + channel balance -> light
  full-resolution luma/chroma bilateral + guided denoise and coring unsharp
  -> shadow desaturation / selective saturation -> final display grade
  (warm balance, mild saturation lift, hue-selective orange/red darkening,
  midtone/highlight S-curve) calibrated against aligned LineageOS Aperture
  reference frames. Single-frame mode was tested and made photos noisier
  without a clear sharpness win, so the 4-frame burst is enabled again.
- AF: LC898129 contrast AF with the scan in this doc; reduced settling
  wait (1 frame) and once a scan has completed (`af_valid`) PHOTO no longer
  reruns the full scan. Raw-frame focus sweep measured the sharpness peak
  at ~1050–1125 DAC steps; completed preview AF landed at 1118.
- Capture/save: photo processing runs in a background pthread after copying
  the raw frame; shutter returns to preview immediately. Photo hot loops
  (resize, grade, denoise, box filter, final grade) are parallelized; host
  save time dropped from ~2.5 s to ~0.83 s. That is still CPU software ISP
  versus Android hardware ISP (<150 ms).
- AE: raw target mean remains 90 with highlight/clip protection: if >1.5%
  (or >0.4%) of sampled raw pixels are at/above code 1010, target gain is
  multiplied by 0.60 (0.80) to pull highlights back.

RAW mode still saves one untouched single raw frame. What the app cannot
do is match Aperture/stock: the owner's LineageOS photos were taken with
`org.lineageos.aperture`, which uses the vendor camera HAL + hardware ISP
(single-frame 3A/CCM/AWB, hardware denoise/sharpen/tone mapping) and not
Google Camera HDR+/Night Sight. Our clean-room CPU pipeline cannot match
that single-frame hardware ISP output; closing the gap requires the vendor
camera HAL/ISP path (SysMMU/ISP power/clocks + Android EGL/userspace), a
separate large bring-up (see CAMERA-HAL.md and the reference project's
CAMERA-QUALITY-PLAN analysis).

## libcamera

libcamera 0.8.0 is built for aarch64 and installed in the current root:

- `/usr/lib/libcamera.so.0.8*`, `/usr/lib/libcamera-base.so.0.8*`
- `/usr/lib/libcamera/ipa/ipa_softisp.so{,.sign}`
- `/usr/libexec/libcamera/softisp_ipa_proxy`
- `/usr/share/libcamera/ipa/softisp/uncalibrated.yaml`
- `/usr/bin/cam`, headers and `libcamera.pc`

It uses the `simple` pipeline handler and the CPU Software ISP (debayer,
BLC, AGC, AWB; no GPU/EGL path). The local source changes are in the
`akita-hwe/libcamera` fork (branch `akita`, based on libcamera master
`5a718192`; not vendored here):

- `simple` accepts the `gs201-csis` media driver and enables the Software
  ISP for it.
- Camera-sensor helper for the `imx386` driver (also aliases `imx712` and
  `imx787`): 10-bit black level 64, analogue gain `512 / (512 - code)`,
  exposure margin 64; sensor properties add the IMX386 test-pattern map
  and control delays.
- The kernel driver already exposes what the Simple ISP needs: media-bus
  filtered `VIDIOC_ENUM_FMT`, no format alignment on the CSIS sink pad,
  and cached buffers for CPU reads.

Once the new kernel/DT/modules are active on the phone:

```sh
cam --version
cam -l
cam -c 1 --info                 # or --list-controls, --list-properties
cam -c 1 --capture=10 --file=/tmp/libcam-#.ppm
```

(`-c 1` is the libcamera index printed by `cam -l`; `--display=DSI-1` can
show the viewfinder on the DRM/KMS display when run from the console.)
Three cameras should appear, one per media device (UW, front, main), with
auto-exposure/gain and auto white balance from the Software ISP. The
Software ISP tuning is the generic uncalibrated file; the private stock
Google IQ tables are still only used by `akita-cam` and stay on the
owner's phone.

The Simple pipeline does not yet expose libcamera AF controls: the kernel
lens control (`V4L2_CID_FOCUS_ABSOLUTE` on the LC898129 subdev) works,
and `akita-cam` runs its own contrast AF, but libcamera apps see no
`AfMode`/`AfTrigger` until an AF implementation is added and tested on
the phone. `libcamera` and `cam` were built and smoke-tested in the root
chroot (`cam --version`, `cam -l`); the camera pipeline itself has not
yet been run on the phone because it was booted into Android while this
was built.

## Still to do

1. Done: full-size 4:3 4624×3472 16 MP 30 fps mode streams on link 1
   (firmware re-windowed from 16:9 4624×2608); LC898129 AF kernel/DT was
   flashed (`...gb4319d4ee196`) and AF verified on the phone.
2. Test libcamera on the phone: `cam -l`, control/property listing, a
   processed capture through Software ISP, and fix media-graph/tuning
   issues. It is still only smoke-tested in chroot.
3. Add libcamera AF controls (AfMode/AfTrigger/AfState) to the Simple
   pipeline or a Soft ISP AF algorithm.
4. Camera quality ceiling: the current clean-room CPU app is far below
   Aperture because Aperture uses the vendor HAL + hardware ISP. The only
   route to Aperture-level single-frame quality is vendor HAL/ISP bring-up
   on mainline (SysMMU/ISP power+clocks + Android EGL/compat), a 6–12 month
   class project — not app tweaking. Reference: the reference project's
   docs/CAMERA-QUALITY-PLAN.md.
5. Clean up the WDMA/link error bits seen on captures (`0x0404`, link
   last `0x00000008`).
6. Keep firmware/tuning owner-private (no vendor blobs in git); make
   extraction/install a neutral owner-run step; remove temporary test
   artefacts and decide which camera services ship.
7. Remaining smaller app work if staying on the CPU path: faster binned
   preview / GPU path, raw-frame fast AF, longer-exposure or proper
   subpixel/rotation-aware stacking, and per-lighting adaptive tone/AWB —
   but none of these closes the hardware-ISP gap.
