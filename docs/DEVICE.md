<!-- SPDX-License-Identifier: MIT -->

# The Pixel 8a and this kit

`device.conf` is the single place the phone's numbers live. The tools read
it; none of them infer a partition name, a boot layout or an AVB size.

| Key | Value | What it means |
| --- | --- | --- |
| `CODENAME` | `akita` | The bootloader's product name; `tools/flash-slot-b` refuses any other phone |
| `NAME` | `Pixel 8a` | The USB gadget's default product string |
| `SOC` | `zuma` | Tensor G3 |
| `COMPATIBLE` | `google,zuma-akita` | The board's first compatible string; board-specific init steps check it |
| `DTB` | `exynos/google/zuma-akita.dtb` | The kernel's board file |
| `SOC_COMPATIBLE` | `b0-ipop:… b1-ipop:…` | What this bootloader matches the base DTB on; the kit ships the DTB once |
| `AVB_FOOTERS` | `boot:0x4000000 init_boot:0x800000` | Hash-footer partitions and their exact sizes |
| `AVB_ROLLBACK_INDEX`, `AVB_SECURITY_PATCH` | stock's values | What the footer records |
| `DTBO_SOURCE` | `akita-m1-overlay.dts` | The board's DTBO overlay, in `overlays/` |
| `DTBO_BOARD_ID`, `DTBO_BOARD_REV` | `0x40406`, `0x10000` | The dtbo entry the bootloader selects |
| `VENDOR_CMDLINE` | console and splash flags | Passed in `vendor_boot`; the kernel's args come from the board file |
| `VENDOR_PAGESIZE` | `0x800` | `vendor_boot` header page size |
| `OS_VERSION`, `OS_PATCH_LEVEL` | `17.0.0`, `2026-10` | What the boot images report |
| `BOOT_IMAGES` | `boot init_boot vendor_boot vendor_kernel_boot dtbo` | Slot B's layout |
| `UFS_RW` | both slots' five boot images and `userdata` | The storage guard's allowlist; the init keeps only the running slot's boot images plus `userdata` writable |
| `NV_PARTS` | `efs efs_backup modem_userdata persist modem_a modem_b` | What a backup must cover |
| `NV_BACKUP_EXTRA` | `devinfo trusty_persist trusty_userdata` | The rest of the phone's persistent data |
| `GAUGE_MODEL` | `atl-a1-1k` | Default fuel-gauge pack model for `tools/build-images --owner-image` (`--gauge-model` overrides it) |
| `INITRAMFS_USB_RECOVERY` | `no` | Enables or disables the initramfs crash fallback to the other slot when USB never enumerates |
| `SIMPLEFB_TRIG_CON` | `0x19470030 0x3061` | The panel trigger the initramfs writes only on this board |
| `PANEL_SIZE` | `1080x2400` | A full framebuffer frame |
| `ROOT_LABEL` | `akita-root` | The ext4 label the rootfs builder uses, the initramfs grows, and the flash tool checks |

Optional keys the tools read when present:

| Key | Effect |
| --- | --- |
| `DTB_OVERLAYS` | Space-separated overlays in `overlays/` compiled into the boot DTB |
| `UFS_RW_LUNS` | Extra UFS LUN names (besides `sda`) whose allowlisted partitions may be writable |
| `USB_PRODUCT`, `USB_MANUFACTURER` | USB gadget strings; each defaults to `NAME` |
| `USB_SWITCH` | TCPC I2C controller and address the initramfs uses to repair the USB2 data switch |
| `INITRAMFS_ROOT_LABEL` | Opt-in strict label check before handing over to `userdata` |
| `INITRAMFS_ROOT_MODE` | `persistent-development` or `ram-rescue`; absent means normal userdata handover |
| `INITRAMFS_FB_WAIT` | Wait for `/dev/fb0` before applying the splash image |

## What works

See [STATE.md](STATE.md) for the current per-feature test status.

- Boots the selected slot (A or B) from a mainline-style kernel and hands over
  to the root filesystem on `userdata`, whichever Linux it holds.
  `tools/install-phone` defaults to the PC-side NFS root target (slot B only,
  Android on A intact); installing on `userdata` is opt-in
  (`--target userdata` / `AKITA_TARGET=userdata`) and defaults to slot A
  (replacing stock Android), with `--slot b` still available.
- Storage guard: only the running slot's boot images and userdata are writable.
- USB CDC-NCM networking and a serial console from the initramfs and the
  installed system, at `172.16.42.1`. The port is dual-role: USB2 host/OTG
  works through the external VBUS boost and DWC3 role switch (see
  [HARDWARE.md](HARDWARE.md); testing host mode needs the RAM initramfs or a
  local root because an NFS root uses the same USB-C port).
- Simple-framebuffer console, so the boot log is visible before any display
  driver loads.
- The USB data switch is put back after a replug (`akita-usb-rescue`), so
  the link comes back without a reboot.
- Modem radio reset: `akita-modem-radio-reset` (ModemManager `ExecStartPre`)
  power-cycles the physical SIT radio before ModemManager opens the ports, so a
  stale Android CS attach does not block CS/CSFB calls and classic SMS.
- Bluetooth: the controller gets its real address from the bootloader
  (`akita-bt-addr`). The kit's root images install BlueZ and the
  PipeWire/WirePlumber audio stack, load `uhid`/`hidp`/`rfcomm` and enable
  `bluetooth.service`; audio runs in the normal per-user PipeWire/WirePlumber
  session (desktops start it themselves; on a headless login enable it once
  with `systemctl --user enable --now pipewire.socket pipewire-pulse.socket
  wireplumber.service`). `akita-firstboot` enables lingering for the owner so
  that session starts at boot, and the global WirePlumber drop-in
  `56-akita-headless.conf` keeps the BlueZ monitor active without a logind
  seat. Pair and connect from an owner login (not root, because PipeWire user
  units skip root):
  ```sh
  bluetoothctl
  [bluetooth]# scan on
  [bluetooth]# pair XX:XX:XX:XX:XX:XX
  [bluetooth]# trust XX:XX:XX:XX:XX:XX
  [bluetooth]# connect XX:XX:XX:XX:XX:XX
  ```
  then check `wpctl status`/`pactl list cards` and play audio. Bluetooth
  pairing/audio has not yet been verified on the phone.
- Suspend is forced to `s2idle`; `deep` is advertised by the firmware but
  has no SoC sleep sequence on zuma.
- Haptics via `feedbackd` when the CS40L26 driver and its firmware are
  present.
- Built-in sound: the AoC DSP (`akita-aoc.service` starts it through Trusty
  and the GSA at every boot), the sound card (`/proc/asound/cards`: `0
  [googleakitaaocs]`) and both CS35L41 speaker amplifiers. The top speaker
  (earpiece, TDM slot 0 / left) and the bottom loudspeaker (TDM slot 1 /
  right) play through the amplifiers' protection firmware at the media
  stage (digital 737, analog 8 top / 10 bottom). An ALSA UCM profile for the
  card (`google,akita-aoc-snd-card`) ships in `userspace/alsa/ucm2` and a
  WirePlumber rule in `userspace/wireplumber`. The microphones are routed
  as on the Pixel 8 and capture/playback has been verified; call/noise
  suppression paths are untested.

  Sound needs proprietary files from the phone's own `vendor.img` (never
  shipped here). On a fresh image, pass it to the build with `--owner-image
  <factory zip or vendor.img>` (or run
  `tools/provision-owner-data --root DIR <source>` / `tools/install-device-support
  --root DIR --owner-image ...` on an existing root) to install the AoC,
  CS35L41, CS40L26 and Wi-Fi/BT firmware plus the private sensor registry
  automatically. Without `aoc.bin` the AoC service does nothing;
  without the CS35L41 files the amplifiers still work in ASP bypass mode,
  but the protection firmware cannot load.

- Modem (see [MODEM.md](MODEM.md)): `akita-modem-oem.service` runs the
  open-source `exynos-modem` daemon (with the local cpif `poll()` patch) to
  answer the CP's OEM/GEMS channels (`oem_ipc1` UECAP/property/file,
  `oem_ipc0` radioext, `oem_ipc3` GIPC) before the CP boots, using the
  owner's UECAP configs in `/usr/share/samsung-sit/uecapconfig`.
  `akita-modem.service` + `akita-modem-online.service` load the zuma
  PCIe/CPIF drivers, write the bootloader `cdt_hwid` into the modem profile
  and boot the S5300 to ONLINE in the neutral vendor chroot
  (`/usr/lib/akita-vendor`, private vendor files); ModemManager then starts
  after the CP is ONLINE. The new data eSIM on `umts_ipc1` auto-connects
  through NetworkManager (`rmnet16`) and passes native IPv6 plus IPv4 through
  464XLAT (`akita-modem-clat`, runtime NAT64 prefix/interface discovery; no
  carrier/interface/prefix hardcoded). The physical SIM's PIN is unlockable
  through ModemManager's native SIT `SIM_VERIFY_PIN1` (`mmcli -i 0 --pin=...`);
  calls/SMS/5G are untested. Requires the owner's private vendor
  chroot and UECAP configs, `/usr/local/sbin/exynos-modem`,
  `/etc/akita/modem-nv.sha256` refreshed from read-only NV after Android
  eSIM activation, and `clatd` + `tayga` + Perl `Net::IP`. The persistent
  boot ordering (OEM/GEMS before the CP) was verified on a clean reboot
  2026-12-25.

- Cameras (bring-up in progress, see [CAMERA.md](CAMERA.md) and
  [CAMERA-HAL.md](CAMERA-HAL.md)): the akita camera power chain (S2MPG15
  LDO12S/GPIOs, RT6160A, SLG51002), camera clocks/I2C buses, zuma DC-PHY
  receiver and CSIS links are described there. The front IMX712 is on CSIS
  link 6 and the rear ultrawide IMX712 on link 0; both capture full
  4208×3072 RAW10 frames through the CSIS core/WDMA, and a captured frame
  has been shown on the panel through DRM/KMS (no `/dev/fb0`). The main
  IMX787 streams full-size RAW, a real-scene photo is still pending, and
  residual CSIS/WDMA error bits remain. The owner's sensor/PHY data files
  live only in the phone root under `/usr/lib/firmware/akita/camera/` and
  are never committed.

- GNSS (see [GNSS.md](GNSS.md)): the open-source `gnss-codeload` + `kepler-gnssd`
  stack loads the owner's firmware and captured board prologue, serves NMEA
  through GeoClue, and produced real fixes. Receiver AGPS/SUPL assistance is
  not wired up yet.

- Sensors and NFC: the AoC sensor hub is exposed through
  `akita-sensor-proxy.service` (standard `net.hadess.SensorProxy` D-Bus API);
  calibration is read live, read-only, from `persist`. NFC works on the ST54L
  with `neard`/`nfctool` and the raw `akita-nfc` helper (UID + Type 2 NDEF
  read). Private firmware, registry and calibration stay owner-provisioned;
  see [SENSORS.md](SENSORS.md) and [NFC.md](NFC.md).

## What this kit does not do

- Modem calls, SMS or 5G/NR yet (eSIM LTE data — native IPv6 and IPv4 via
  CLAT — works, as does the physical SIM's native PIN unlock; see
  [MODEM.md](MODEM.md)).
- Charger control beyond the validated wired stack: the kit brings up the
  MAX77759 charger with USB-C PD sink negotiation (5 V / 3 A and 9 V /
  2.2 A fixed PDOs), a 4.48 V / 2 A battery limit, the gauge temperature
  guard and CPU/GPU thermal charging limits. The battery gauge model comes
  privately from the owner's factory `dtbo.img` via
  `tools/build-images --owner-image` (no Google tuning is shipped).
  Not implemented yet: wireless charging, PPS/higher-current fast-charging
  paths, USB3 SuperSpeed and DisplayPort alt mode, and renegotiating PD back
  to 5 V after Full. The installed root autoloads the charger, TCPC and
  MAX77759 GPIO cell at boot; the initramfs exposes manual loading with
  `akita-charger` and `akita-pd`.
- Cameras beyond the partial bring-up in [CAMERA.md](CAMERA.md), and
  fingerprint.
- A desktop session. Install one in the root filesystem; the kit does not
  choose it.
- GPU frequency beyond the kernel's own limits (the modprobe drop-in raises
  the ACPM cap to 723 MHz).

Those are pieces of a full phone, not hardware enablement, and each needs
its own bring-up and safety rules. See [SAFETY.md](SAFETY.md).

## Kernel options

`config/common.config` carries the drivers and subsystems the phone needs
(USB gadget, UFS, display, framebuffer console, pstore, panthor and so on).
`config/akita.config` adds the Pixel 8a's lockup detectors, the AK3B panel
and the Trusty/GSA/AoC/CS35L41 audio options. The build script merges both
over arm64 `defconfig`; add board-specific options there, not in a generated
`.config`.
