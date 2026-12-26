<!-- SPDX-License-Identifier: MIT -->

# Pixel 8a (akita) fingerprint unlock — research / bring-up notes

Status: 2026-12-24. **Not working on Linux yet.** This file records the
stock facts and vendor files found on the PC, the existing reusable
reference support, and the bring-up plan. All vendor files, TA firmware,
calibration and partition contents are owner/factory data: keep them
private, never commit them to the kit.

## Hardware and stock stack

- Sensor: Goodix optical under-display fingerprint (UDFPS). The stock
  Android input list calls it `goodix_fingerprint` (owner's `NOTES.md`).
- Stock DTBO (`dtbo.img` from `image-akita-cp2a.260805.005.zip`, entry 0,
  `fragment@31 -> &odm`) has:

  ```dts
  goodixfp {
      status = "okay";
      compatible = "goodix,fingerprint";
      pinctrl-0 = <&{/fragment@29/__overlay__/fp-irq}>,
                  <&{/fragment@30/__overlay__/fp-rst}>;
      interrupt-parent = <&gpa7>;
      interrupts = <0x03 0x00>;
      fp-gpio-irq = <&gpa7 0x03 0x00>;
      fp-gpio-reset = <&gpp1 0x00 0x01>;
      spi-max-frequency = <0xf4240>;   /* 1 MHz; bus owned by Trusty */
      pinctrl-names = "default";
  };
  fps_touch_handler {
      status = "okay";
      compatible = "google,fps-touch-handler";
  };
  ```

  No `vdd-supply` property on the node. The DTBO contains the string
  `YL15S_UDFPS_AVDD` (S2MPG15 LDO15S is the UDFPS AVDD rail on this family;
  verify exact rail/always-on state in the stock PMIC DT before using).
- Panel: `google-ak3b.80801e` (our `panel-google-ak3b.c`). Optical UDFPS
  needs the panel's local high-brightness mode (LHBM) circle to illuminate
  the finger. This panel driver has **no LHBM controls yet**.
- Vendor `build.prop` has the UDFPS/LHBM properties:
  - `persist.vendor.udfps.lhbm_controlled_in_hal_supported=true`
  - `persist.vendor.udfps.auto_exposure_compensation_supported=true`
  - `persist.vendor.udfps.als_feed_forward_supported=true`
  - `vendor.primarydisplay.lhbm.frames_to_reach_peak_brightness=0`
  - `ro.vendor.fingerprint.ta.name=g7a.app` (note **akita-specific TA
    name `g7a.app`**, not `g7.app`)
  - `ro.hardware.gatekeeper=trusty`

## Vendor files already present on the PC (private)

`stuff/vendor.img` (827 MiB, build `CP2A.260805.005`) and matching full
`stuff/image-akita-cp2a.260805.005.zip` are already available. Found in
`vendor.img` with `debugfs` (no mount needed):

- `/bin/hw/android.hardware.biometrics.fingerprint-service.goodix` — Goodix
  fingerprint HAL service (120,152 bytes)
- `/bin/hw/android.hardware.gatekeeper-service.trusty`
- `/bin/hw/android.hardware.security.keymint-service.rust.trusty`
- `/bin/trusty_apploader`, `/bin/storageproxyd`
- `/lib64/libgf_hal.so` (550,736 bytes)
- `/lib64/libvendor.goodix.hardware.biometrics.fingerprint@2.1.so`
- `/lib64/android.hardware.biometrics.fingerprint-V3-ndk.so`,
  `android.hardware.biometrics.fingerprint-V3-ndk.so`,
  `android.hardware.biometrics.common-V3-ndk.so`,
  `com.google.hardware.biometrics.fingerprint.fingerprint-ext-V1-ndk.so`
- `/lib64/libbinder_trusty.so`, `libtrusty.so`, keymint/gatekeeper NDK libs
- `/firmware/g7a.app` — Trusted Application (14,127,493 bytes)
- `/firmware/goodix_firmware_ak3a.bin`, `_ak3b.bin` — these are the Goodix
  **touchscreen** firmware (GT9895), not the fingerprint TA
- `/etc/init/fingerprint-goodix.rc`: starts
  `/vendor/bin/hw/android.hardware.biometrics.fingerprint-service.goodix`
  after `trusty_apploader /vendor/firmware/${ro.vendor.fingerprint.ta.name}`
  once `ro.vendor.trusty.storage.fs_ready=1`; chowns `/dev/goodix_fp` and
  `/dev/fth_fd` to system; creates `/data/vendor/fingerprint`
- VINTF manifests under `/etc/vintf/manifest/` (gatekeeper/keymint trusty,
  etc.)
- Factory zip also contains `system.img`, `system_ext.img`, `product.img`,
  `dtbo.img`, `vendor.img`, `boot.img`, `vendor_boot.img`,
  `vendor_dlkm.img`, `kernel_16k`, `ramdisk_16k.img`, etc. `dtbo.img` was
  extracted to `/tmp/akita-fp/dtbo.img` for the node above; no need to dump
  these from the phone if the zip is kept.

Kernel source already has the G7 driver:
`drivers/misc/goodix-fp.c`, `CONFIG_GOODIX_FP=m` (also
`CONFIG_GOODIX_GW9558` is for Samsung/QSEE, not this phone). It exposes
`/dev/goodix_fp` (GF_IOC_* ioctls, reset/IRQ enable), netlink protocol 25
for IRQ events, and a `goodix_fingerprint` input device. Its OF match is
currently **`goodix,g7-udfps`**; stock akita DTBO uses
**`goodix,fingerprint`** — add that compatible or adapt the DT node.
Akita's DT already includes `&trusty` (in `zuma-akita-audio.dtsi`) and
Trusty kernel config/modules exist; Trusty IPC has not yet been verified
on akita.

## Reusable userspace stack (reference)

The reference project has a working Goodix G7 UDFPS stack for Pixel 7 Pro/7/9a
(and a package-only plan for Pixel 8 Pro `husky`, same zuma SoC):

- The reference fingerprint package: Google's fingerprint HAL run
  in a chroot behind a bridge, Trusty `storageproxyd`, Trusty apploader,
  fprintd + custom libfprint driver, HAL bridge/shim. Enrollment works from
  the shell and the lock screen unlocks with finger/PIN/password.
- Reference `device/panther/FINGERPRINT-PLAN.md` and
  `device/tegu/FINGERPRINT-PLAN.md`: working G7 plans; `cheetah` plan is
  the original research; `device/husky/FINGERPRINT-PLAN.md` is the zuma
  (Tensor G3) port blueprint (package support only, blocked on panel LHBM
  in `panel_google_hk3` — akita is analogous and blocked on
  `panel_google_ak3b`).
- Needed akita-specific pieces:
  1. `akita-fp-chroot` case: `ro.hardware=akita`,
     `ro.boot.hardware.platform=zuma`, panel `google-ak3b.80801e`,
     GT9895 touchscreen, HAL `g7a.app` TA name (akita uses `g7a.app`).
  2. `props-akita.conf` (LED/LHBM/ALS/touch overrides; turn off
     `udfps.lhbm_controlled_in_hal_supported` in props so the bridge lights
     LHBM through the panel driver's `local_hbm_mode`).
  3. Add akita to the reference project's `tools/extract-fingerprint-vendor`
     helper (file list includes
     the Goodix HAL/service, `libgf_hal.so`, fingerprint V3 libs, keymint
     rust trusty, gatekeeper trusty, trusty_apploader, storageproxyd,
     `/etc/init/fingerprint-goodix.rc`, `/firmware/g7a.app`, VINTF files).
  4. Panel `panel-google-ak3b.c`: add local HBM controls (`local_hbm_mode`,
     `local_hbm_max_timeout`, `allow_lhbm`, guards) like the 7 Pro/9a
     drivers; the stock vendor sets `lhbm.frames_to_reach_peak_brightness=0`.
  5. Kernel DT: `goodixfp` node (gpa7-3 IRQ, gpp1-0 reset, pinctrl
     fp-irq/fp-rst, compatible `goodix,fingerprint` or driver alias, no
     supply node property; confirm LDO15S rail), enable opt-in via overlay
     or DT; also `fps_touch_handler` only if needed.
  6. Trusty test on akita: `/dev/trusty-ipc-dev0`, trusty-log/ipc, API
     version, cpu7 hotplug behavior (see tegu/panther P2).

## Security / irreversible-storage warning

- `storageproxyd`'s first run writes Trusty secure storage in RPMB. That is
  irreversible. It is **not fingerprint-only**: Trusty's secure storage in
  the RPMB is shared with KeyMint and Gatekeeper, so the first Linux run can
  invalidate stock Android slot A's stored Trusty/KeyMint state, not just
  its fingerprint state. It does not overwrite encrypted userdata blocks,
  and the real `persist`/`trusty_persist`/`trusty_userdata` partitions are
  left untouched, but stock Android may find its Trusty stores inconsistent
  and require a factory reset (losing access to its userdata contents). RPMB
  cannot be restored from NV backups. Do it only after the owner's explicit
  OK in that session.
- **Decision 2026-12-24 (owner): do not write the RPMB / do not run
  `storageproxyd`.** Work stops at the verified pre-storage stage; stock
  Android slot A's shared Trusty/KeyMint state is left untouched.
- `persist` and `mfg_data` must only be read, never written by the Linux
  fingerprint stack. The akita-fp runner (adapted from the reference implementation)
  copies `persist:/ss` and `mfg_data` to `/var/lib/akita-fp/` read-only and
  serves those copies;
  it refuses to start if hashes change.
- Before any storage write, back up (read-only dumps) `mfg_data`,
  `persist` (at least `persist:/ss`), `trusty_persist` and
  `trusty_userdata` via the NV-backup tooling. Akita's `NOTES.md` lists
  `mfg_data`, `trusty_persist`, `trusty_userdata` as the relevant
  partitions. The phone runs with the UFS guard (`ro=1` on all partitions)
  until explicitly changed for the selected writable partition.
- Keep the HAL/TA/vendor files and any `persist`/`mfg_data` copies private;
  never commit or paste them.
- Keep any fingerprint service unit disabled until the owner opts into
  the storage step (no service unit is installed/enabled at present).

## Bring-up order / gates

1. **Done 2026-12-24:** read-only NV backup of `persist`, `trusty_persist`,
   `trusty_userdata`, `mfg_data` kept privately outside the kit;
   UFS guard verified `ro=1` on every stock partition. Note `persist` and
   `trusty_persist` changed after the Dec 23 Android/LineageOS boot;
   `trusty_userdata` was unchanged.
2. **Done 2026-12-24:** kernel DT node/pinctrl, `goodix-fp.c` compatible
   alias, LDO15S rail; flashed/tested on slot B. `/dev/goodix_fp` probes
   (`irq 106, supply switched, netlink 25`); opening/closing it powers
   LDO15S on/off and resets the sensor.
3. **Done 2026-12-24:** Trusty works on akita. `trusty_core`, `trusty_log`,
   `trusty_ipc`, `trusty_virtio` come up via `akita-aoc-start`; after
   clearing a stale `/var/lib/akita/aoc-bringup-started` with
   `akita-aoc-start --retry`, `/dev/trusty-ipc-dev0` and
   `/dev/trusty-log0` exist and `apploader`, `keymint` and `gatekeeper`
   ports open with `akita-tipc-probe`.
4. **Done 2026-12-24:** AK3B LHBM ported into `panel-google-ak3b.c`
   (Google's GPL ak3b driver as reference): `local_hbm_mode`,
   `local_hbm_max_timeout` (3000 ms), opt-in `allow_lhbm` module param,
   reads the panel's LHBM brightness/gamma, sets the circle location and
   normal LHBM bands, WRCTRLD bit 0x10, 3 s auto-off, off on blank/disable/
   refresh-rate switch. Tested at screen brightness 1023: circle visible
   over the sensor, auto-off after 3 s; touch unaffected. Source fixed to
   use `system_percpu_wq` (running kernel logged the harmless deprecated
   `system_wq` warning; fixed module installed in the installed root for next
   boot).
5. **Done 2026-12-24:** extracted vendor fingerprint root from the owner's
   factory image (private): 143 files, 34 MiB, source
   `google/akita/akita:17/CP2A.260805.005/...`. Built the bionic
   bridge/shim against it with Lineage's clang + bionic headers. Adapted
   the private reference runner/props for akita:
   - HAL family expects `panel0-backlight/state`
     (`On: 1080x2400@120`), `op_hz=120`, circle first (`LHBM_FIRST=1`),
     `TA=g7a.app`, Rust KeyMint, panel name
     `google-ak3b.80801e`, touchscreen `Goodix Berlin Capacitive
     TouchScreen`.
   - Akita `persist` is **f2fs** (not ext4), and `/ss/0` is a symlink to
     the raw `trusty_persist` partition; `/ss/nsp` is a regular 3.5 MB
     file. Stock zuma `storageproxyd` maps no stores, but the akita binary
     supports `-f`/`-m`, so the akita runner uses mapped-store mode
     (`MAP_STORES=1`, like tegu) with Linux-owned state copies rather than
     debugfs on persist.
   - Installed in the installed root `/usr/lib/akita-fp/` (vendor root,
     scripts, props, shim, bridge) and prepared inert state in
     `/var/lib/akita-fp/`: fresh 128 MiB `td.img`, `tdp.img` copy of
     `trusty_persist`, `mfg_data.img` (all zeros), `persist-ss/nsp` copy.
     No fingerprint service unit is installed/enabled.
   - `akita-fp-chroot check`: device=akita, RPMB `/dev/sg1`,
     preconditions met. No `storageproxyd` run; RPMB untouched.
6. **Blocked by owner decision (2026-12-24):** first `storageproxyd` /
   RPMB initialisation was not run because it affects shared Trusty/
   KeyMint state and may prevent stock Android slot A from decrypting its
   data. Without it the TA/HAL cannot load or initialise; enrollment,
   match, lock-screen unlock and sleep tests are not done.
7. **Open for later:** `mfg_data` is all zeros on this phone (same as the
   Pixel 9a), so even after a storage decision the HAL/TA may need the
   owner's factory signed fingerprint calibration (e.g. via ABL
   `fastboot oem udfps` flow, owner consent) before enrollment. Also
   `fprintd`/custom `libfprint` are not installed in the installed root yet.

## Current state (2026-12-24)

- Slot B runs kernel `7.3.0-rc6-akita-gb4319d4ee196-dirty` from
  `out/kernel-audio/images` (flashed 2026-12-24; previous images saved in
  `<host-scratch>/akita-images-prev`). The fingerprint changes are now pushed
  to `origin/main` (HEAD `574f9966e`): `797236da8` (`panel-google-ak3b.c`
  LHBM), `9f8c851c4` (`goodix-fp.c` `goodix,fingerprint` alias) and
  `061a99c42` (`zuma-akita.dts` fingerprint node/pins/LDO15S). The running
  kernel is the earlier dirty build; the next build from clean HEAD
  `574f9966e` drops `-dirty`.
- Kernel, DT, LDO15S power switching, Trusty IPC, LHBM circle and
  pre-storage chroot checks are **verified working on the phone**.
- Vendor root, adapted runner/props and state copies are staged privately
  in the installed root (`/usr/lib/akita-fp`, `/var/lib/akita-fp`);
  source copies are under `stuff/fp-private/` (never committed).
- **Not done / blocked:** `storageproxyd`/RPMB write, TA load, HAL
  initialisation, factory calibration handling, enrollment, match,
  fprintd/libfprint/PAM integration and lock-screen unlock. The owner
  declined the RPMB write on 2026-12-24 because it can affect stock
  Android's shared KeyMint/Trusty state and userdata decryption, not just
  fingerprint.
- Compared with camera quality work, the remaining path is bounded if the
  owner later accepts the shared-RPMB risk: use the staged akita runner,
  resolve missing factory calibration, then test HAL/bridge enrollment and
  install fprintd + custom libfprint. Do not start `storageproxyd`
  without fresh explicit consent.
