<!-- SPDX-License-Identifier: MIT -->

# Pixel 8a (akita) hardware state

Last updated: 2026-12-27. Current phone kernel (slot B):
`7.3.0-rc6-akita-g3fd0ac028f3d-dirty` (USB2 host/OTG wiring and the native
ModemManager SIM PIN plugin; see the USB row below and
[docs/HARDWARE.md](HARDWARE.md)). The phone is currently booted from the
PC-side NFS root for bring-up so `userdata` stays untouched.
`tools/install-phone` targets the PC-side NFS root by default (slot B only);
installing on `userdata` is opt-in with `--target userdata` /
`AKITA_TARGET=userdata`, and defaults to **slot A** (replacing stock Android;
`--slot b` installs on slot B instead).

Charging and Type-C/PD were validated in the Alpine initramfs; the charger,
TCPC and MAX77759 GPIO cell autoload in the installed root. The kernel/DT
USB host-mode changes are in the local kernel tree and are not yet committed
to the fork. The ModemManager and exynos-modem SIM PIN work is pushed to the
`akita-hwe` forks (ModemManager, exynos-modem, libcamera, neard); their
changes are not vendored in this repository. Fingerprint bring-up reached
the verified pre-storage stage; `storageproxyd` was **not** run and
the RPMB is untouched by owner decision. The eSIM and physical SIM both
register; calls/SMS and 5G/NR remain untested.

## At a glance

- **Boot/root:** the selected slot boots the mainline-based kernel and hands
  over to Linux; the installer defaults to the PC/NFS root on slot B (slot A
  Android intact), with an opt-in userdata install on slot A by default.
- **Modem:** eSIM LTE data with IPv6 + CLAT works and the physical SIM
  unlocks through ModemManager's native SIT PIN path. Calls/SMS and 5G/NR
  are untested.
- **USB-C:** USB2 gadget (CDC-NCM + ACM) and USB2 host/OTG work; PD sink
  charging negotiates 5 V and 9 V. USB3 SuperSpeed and DisplayPort alt mode
  are parked/untested.
- **Display, GPU, audio, sensors, NFC, GNSS:** working (see the rows and
  dedicated docs).
- **Cameras:** RAW capture, preview and photos work on all three sensors;
  stock-quality output still needs the vendor HAL/ISP.
- **Charging:** wired MAX77759 charging with PD sink, 4.48 V / 2 A limits and
  temperature/thermal guards; wireless charging is unsupported.
- **Fingerprint:** kernel, panel and Trusty path verified, but blocked before
  the RPMB/`storageproxyd` write by owner decision.

`docs/DEVICE.md` describes the kit; `docs/HARDWARE.md` is the source-derived
hardware feature inventory; `docs/MODEM.md` has modem detail,
`docs/CAMERA.md` / `docs/CAMERA-HAL.md` have camera detail,
`docs/FINGERPRINT.md` has fingerprint research, `docs/NFC.md` has NFC
bring-up notes and `docs/SENSORS.md` has the AoC/sensor notes. This file is the
per-feature test record for the phone.

## Full hardware inventory

| Hardware (Pixel 8a) | State | Evidence / notes |
| --- | --- | --- |
| SoC Google Tensor G3 (zuma) | **working** | boots Linux, CPU DVFS and 4 thermal zones readable (`big`/`mid`/`little`/`gpu`); battery thermal zone too |
| 8 GB LPDDR5X | **working** | system runs |
| 128/256 GB UFS 3.1 | **working (guard)** | all `sda*`/`sdb*` partitions exposed `ro=1` under the current NFS root; `userdata` untouched. The initramfs allowlist names both slots' boot images, but only the running slot's entries plus `userdata` stay writable. Installing on `userdata` is opt-in (`tools/install-phone --target userdata`, slot A by default) |
| Modem Exynos 5300i (LTE/5G) | **working: auto-boot CP + OEM/GEMS + eSIM LTE data, native IPv6 + IPv4 via CLAT (2026-12-25)** | `akita-modem-oem.service` starts the open-source `exynos-modem` daemon (local cpif `poll()` patch) to answer the CP's OEM/GEMS channels (`oem_ipc1` UECAP/property/file, `oem_ipc0` radioext, `oem_ipc3` GIPC) and serve the owner's UECAP files from `/usr/share/samsung-sit/uecapconfig`; without it `cpif` logged `oem_ipc1 is not opened` and the CP dropped the data call every 1–6 min. `akita-modem.service` + `akita-modem-online.service` load `pcie_gs201_cp`/`shm_ipc`/`cpif`, write `cdt_hwid`, boot the S5300 to ONLINE via the neutral private vendor chroot (`/usr/lib/akita-vendor`), then ModemManager + NetworkManager auto-connect the eSIM on `umts_ipc1`/`rmnet16` (E2E verified: IPv6 ping + HTTPS, IPv4 HTTP 204 via `akita-modem-clat`, CLAT NAT64 prefix discovered at runtime, no carrier/interface/prefix hardcoded in scripts; NM profile is local operator config). A 10.7-min/30-probe monitor with OEM/GEMS served showed no detach and IPv6 ping + IPv4 HTTP 204 every probe (without GEMS the CP dropped data every 55–376 s); a full clean reboot on 2026-12-25 validated the persistent boot ordering (`akita-modem-oem.service` before `akita-modem.service`, eSIM and CLAT came up automatically). A second clean reboot on 2026-12-26 validated the boot-race fix: `akita-modem-online.service` waits up to 240 s while holding `/dev/umts_boot0` open (no bootdump log storm), `ModemManager.service` requires/orders after it, the udev net trigger is limited to `rmnet*` (leaves `usb0`/NFS root alone), CP reached ONLINE at ~62 s, both S5300 modems registered, and the eSIM auto-connected with CLAT up and IPv6 ping working. Physical SIM stack 0 unlocks through ModemManager's native SIT `SIM_VERIFY_PIN1` path (`mmcli -i 0 --pin=...`; owner-verified 2026-12-26, registers LTE roaming, packet attached); calls/SMS not tested (owner constraint); 5G/NR untested; see `docs/MODEM.md` |
| Nano SIM | **working** | physical SIM loaded; SIM PIN enabled, unlocked per CP boot through ModemManager's native SIT `SIM_VERIFY_PIN1` (`mmcli -i 0 --pin=...`, owner-verified 2026-12-26); registers LTE roaming on `modem0` |
| eSIM | **working (new data eSIM)** | owner activated a new data eSIM in Android 2026-12-25; after refreshing read-only NV hashes, `modem1`/`umts_ipc1` registers LTE roaming (carrier config from the local operator profile), OEM/GEMS UECAP files are served by `akita-modem-oem.service`, and IPv6 + IPv4 pass via 464XLAT (`akita-modem-clat`). Old expired profile replaced. Physical SIM unlocks through the native ModemManager PIN path. |
| Battery (4486 mAh design) | **monitor + gauge model working** | `max170xx_battery`: status/capacity/voltage/current/temp readable. The owner's factory `dtbo.img` gauge model (`atl-a1-1k`) is merged privately into `dtb.img` by `tools/build-images --owner-image`; real temperature 25.6–30.4 C and capacity rising while charging were verified on hardware (2026-12-25). The gauge driver holds displayed capacity at 99% while the charger is Charging and reports 100% only when the charger reports Full. |
| Wired charging (USB-C / PD) | **working (validated in initramfs 2026-12-25)** | `max77759_charger` via `max77759` MFD + owner gauge model. DTB battery node: **4.48 V float / 2 A** (battery design maximum); charger `CHG_CNFG_09.NO_AUTOIBUS=1` keeps BC1.2 from overriding the programmed input cap. Mainline TCPM/TCPCI (`tcpci_maxim` on `hsi2c_11@25`, `maxim,max77759-tcpci` falling back to `max33359`) controls PD; sink PDOs **5 V / 3 A** and **9 V / 2.2 A** (PPS not added yet). Tested: 5 V PC (meter 4.9 V / 0.4 A / 2.3 W); 5 V PD (5 V / 1.5 A / 7.5 W, input limit 3 A); 9 V PD (9 V / 1 A, later 9 V / 0.7 A / 6.3 W at high SOC, input limit 2.2 A); battery charged 79% → 100%, current up to ~1.9 A CC, temp 26–30 C. Guards: battery temp bands 0/10/20/42/46/48/55 C; CPU/GPU thermal zones (big/mid/little/gpu via `gs101_acpm_tmu`) throttle 100/75/50/25% at 55/62/68/75 C with 3 C hysteresis and stop at >=75 C. Termination: `CHG_CNFG_03` TO_ITH=300 mA, TO_TIME=30 s, so Full arrives promptly after CV; displayed capacity stays 99% while Charging and 100% at Full. At Full the PD port stays at 9 V and draws ~0.2 A (~2 W) for system load; renegotiating to 5 V on Full is not implemented. Installed Linux root now autoloads `max77759_charger` + `tcpci_maxim` + `gpio_max77759` (the GPIO cell drives the external OTG VBUS boost; only `nvmem_max77759` stays blacklisted). Initramfs helpers `akita-charger` + `akita-pd` remain for manual control (see `docs/INSTALL.md`). |
| 7.5 W Qi wireless charging | **untested / not supported** | no wireless-charging driver/config in kit |
| Rear camera 64 MP wide (OIS) | **RAW/preview/photos work; quality below stock** | Sony IMX787 (`0-001a`, `0x0787`); CSIS link 1, 3-trio C-PHY; binned 2312×1736 (906.24 Msps) and full 4:3 4624×3472 30 fps (1382.4 Msps, re-windowed from 16:9 4624×2608) stream RAW10 RGGB (`pRAA`); kernel `...gb4319d4ee196` flashed; app prefers 4624×3472/fallback 2312×1736, previews ~8–10 fps, saves 2604×3472 with 4-frame burst + background save; LC898129 AF converges ~1118 (raw peak ~1050–1125); raw capture 20,220,928 B stride 5824. Ceiling: LineageOS reference used Aperture (vendor HAL + hardware ISP, no Google HDR+); clean-room CPU pipeline can't match that single-frame ISP output. See `docs/CAMERA.md` / `CAMERA-HAL.md`. |
| Rear camera 13 MP ultrawide | **RAW capture + live preview working; stock IQ offline** | Sony IMX712 (`2-001a`, model `0x0712`); CSIS link 0 with `gs201-csis` core/WDMA; captured full 4208×3072 RAW10 BGGR test-pattern and real frames (16,318,464 bytes, 5312 B/line); temporary KMS viewer streams binned 2104×1536 live at ~28–30 fps; host offline stock-IQ pipeline (BLC/LSC/stock CCM/gamma/GATMV2-like tone/CLUT/sharpening) produces `akita-camera-stock.png`, much closer to the Android reference; residual WDMA `0x0404`/link `0x08` errors to clean |
| Front camera 13 MP | **RAW capture + app preview working** | Sony IMX712 (`1-001a`, model `0x0712`); CSIS link 6 (links 0, 1, 2 and 4 ruled out); captured full 4208×3072 RAW10 BGGR test-pattern and real frames (16,318,464 bytes); app previews it at ~30 fps; same residual WDMA/link error bits as the ultrawide |
| Camera userspace (libcamera) | **built/installed; not yet tested on phone** | libcamera with the `akita-hwe/libcamera` fork (branch `akita`): `simple` pipeline + CPU Software ISP, `gs201-csis` support, `imx386` sensor helper; installed in the current root with `/usr/bin/cam`; smoke-tested in chroot only; `akita-cam` app uses raw V4L2 + private IQ, not libcamera |
| Rear flash (dual-LED, LM3644) | **working (torch)** | `lm3644 0-0063: LM3644TT (ID 0x04)`, `/sys/class/leds/white:torch` (brightness 0–17); torch lights up via sysfs; which of the two LED channels is not distinguished |
| Display 6.1" 1080x2400 OLED, 60–120 Hz | **working** | `gs-decon` bound, panel `google-ak3b.80801e`, `kmscube` smooth at 120 fps; brightness control verified; captured camera frame shown through DRM/KMS (`drm-show`, CRTC 37/plane 35, 120 Hz); live ultrawide preview page-flips at ~30 fps; HDR untested |
| Stereo speakers (2× CS35L41) | **working** | AoC `Services : 94`, card `googleakitaaocs`; UCM HiFi/Speaker + 440 Hz `speaker-test` on EP6 (`plughw:0,5`) heard |
| Microphones (2) | **working** | UCM HiFi/Mic + 5 s `arecord` on EP1 (`plughw:0,8`, S16_LE, 48 kHz, 2ch), clear playback through EP6 |
| Noise suppression | **untested** | not wired up separately |
| Wi-Fi 6E / HE80 / MIMO (BCM4383) | **working (basic)** | `brcmfmac` loads on fresh boot after unblacklisting `phy_zuma_pcie`; `wlp1s0` auto-connects via NetworkManager; 6 GHz/HE80/MIMO throughput untested |
| Bluetooth 5.3 (BCM4383) | **controller working; pairing/audio not yet verified** | firmware `BCM4383A3`, `hci0` up; `bluez` + `bluez-utils` installed; `bluetooth.service` active; `akita-bt-addr@hci0` sets bootloader address. The kit now enables kernel LE/RFCOMM/HIDP support (`config/common.config`), loads `uhid`/`hidp`/`rfcomm`, and installs BlueZ + PipeWire/WirePlumber audio in new roots; audio uses the distribution's per-user PipeWire/WirePlumber session with a global headless WirePlumber drop-in (`56-akita-headless.conf`) and firstboot lingering (no custom service units); A2DP phone-to-PC was verified 2026-12-27, kernel rebuild for RFCOMM/HFP is still pending |
| NFC | **working (UID + NDEF read; standard neard D-Bus service running)** | ST54L NCI controller at `hsi2c_0` 0x08 via `nxp-nci` `st,st54l`, PMU `pmu-clkout0`; DT node `nfc@8` (IRQ gpa7-6, enable gph1-6, pidle gph1-3); module autoloads (udev verified). `neard` 0.20 + `nfctool` installed, `neard.service` enabled, D-Bus policy installed; `DefaultPowered`/`ConstantPoll` config; `neard` exposes adapter/tag/NDEF record over `org.neard` (verified URI read from Flipper Type 2 tag). `akita-nfc` raw tool also installed (Type 2 NDEF). No desktop/Plasma; Plasma Mobile `nfc-integration` (neardevil/applet) not installed (requires Qt6 NFC with neard backend + KF6 + Plasma). eSE untouched; no firmware download. See `docs/NFC.md`. |
| Google Cast | **untested / userspace feature** | no cast service configured; not a kernel/HWE item |
| GNSS (GPS/GLONASS/Galileo/QZSS) | **working: open-source codeload + `kepler-gnssd` with captured prologue; real fix verified 2026-12-26, NMEA via GeoClue** | akita DT has the `samsung,exynos-gnss` handshake node (`gpa5-3`/`gpp4-3`), `&usi3_hsi0`/`&spi21` with `samsung,gnss-spi` (feedback delay 2) and the S2MPG15 LDO9S/LDO10S/LDO11S GNSS rails always-on; `gnss_spi`/`gnssif` bind and create `/dev/gnss_ipc`. Private open-source `gnss-codeload` (with `--vendor-cpif`, full BLC reset) loads the owner's `kepler.bin`; `kepler-gnssd` sends the captured six-record board prologue, completes CHPP discovery/timesync/BETP open, serves NMEA on `/run/gnss-share.sock` and produced 32 fixes with ~1 m horizontal accuracy at the final point (modem stayed ONLINE). Boot units `akita-gnss-codeload.service` + `akita-gnss.service` and a GeoClue `network-nmea` drop-in expose it to normal apps; GeoClue's IP/Wi-Fi/3G sources remain available as coarse fallback. Firmware/prologue/binaries stay private on root; see `docs/GNSS.md`. AGPS/SUPL injection is not implemented yet. |
| USB-C (SuperSpeed 5 Gbps, OTG/DP altmode hardware) | **USB2 gadget + PD sink + USB2 host (OTG) working; USB3/DP untested** | CDC-NCM `usb0` up (`172.16.42.1`), SSH over it; host side sees USB 2 high-speed gadget. USB2 host (2026-12-26): TCPC connector dual-role (`try-power-role = sink`), DWC3 `dr_mode = otg` + role switch, external 5 V boost on MAX77759 GPIO5 as `vbus-ext-boost` (through TCPC EXTBST_CTRL load switch) and 5 V / 900 mA source PDO; verified from RAM initramfs: USB-C OTG adapter switches to source/host, xHCI enumerates a USB keyboard, reconnect PC cable restores gadget, and normal NFS boot with PC attached stays sink and charges normally. NFS root uses the same port, so everyday host use wants local/USB root; USB3 SuperSpeed (parked) and DP altmode untested. PD sink tested with 5 V/3 A and 9 V/2.2 A contracts on a wall charger; see `docs/HARDWARE.md`. |
| USB replug rescue (MAX77759) | **needs local-root retest** | `i2c-tools` now installed; `usbsw=0x09 vbus=1 udc=configured` reads valid; unplugging on NFS root removes the root filesystem itself, so test on a `userdata`-root boot |
| Multi-touch screen (Goodix Berlin) | **working** | `/dev/input/event1`; `evtest` showed `BTN_TOUCH`, `ABS_MT_POSITION_X/Y`, tracking IDs, swipes |
| Haptics (CS40L26) | **working** | firmware `v7.2.81` running, `/dev/input/event2`; `fftest` waveform vibrates |
| Fingerprint (under-display optical) | **kernel/panel/Trusty verified; blocked before RPMB by owner** | DT `fingerprint` node (gpa7-3 IRQ, gpp1-0 reset, LDO15S rail) + `goodix-fp.c` (`goodix,fingerprint` alias) flashed; `/dev/goodix_fp` probes and switches LDO15S on open/close. AK3B LHBM ported: `local_hbm_mode`/`local_hbm_max_timeout`/`allow_lhbm`, circle seen on screen and auto-off at 3 s. Trusty IPC up (`/dev/trusty-ipc-dev0`); `apploader`/`keymint`/`gatekeeper` ports open; vendor root (143 files, 34 MiB) extracted privately and akita runner preconditions met. **`storageproxyd`/RPMB not run** — owner declined 2026-12-24 because the shared Trusty/KeyMint state affects stock Android slot A too (not only fingerprint). `mfg_data` is all zeros (factory calibration unresolved). See `docs/FINGERPRINT.md`. |
| Accelerometer | **working via akita-sensor-proxy** | LSM6DSV (`/dev/lsm6dsv/0/accel`, USF type 1); D-Bus `net.hadess.SensorProxy` claim verified (`AccelerometerTilt=tilted-up`); 40-sensor registry + f2fs persist calibration loaded; see `docs/SENSORS.md` |
| Gyroscope | **working** | LSM6DSV (`/dev/lsm6dsv/0/gyro`, USF type 2), 15–480 Hz; `akita-gyro` stream verified at 240 Hz (228.6 Hz timestamps, median 1.55 ms latency, 0 drops) |
| Proximity sensor | **working via akita-sensor-proxy** | TMD3719 (`/dev/tmd3719/0/prox`, USF type 3); D-Bus claim verified (`ProximityNear=false`, far); display-info timing sent |
| Ambient light sensor | **working via akita-sensor-proxy** | TMD3719 (`/dev/tmd3719/0/als`, USF type 9); D-Bus `LightLevel` verified `4.04 lux` (fused auto-brightness type 48 returns UsfErr FAILED on akita) |
| Barometer | **working (listed)** | ICP20100 (`/dev/icp20100/0/baro` + temp, USF types 4/5) in the 40-sensor list; not exposed by the proxy |
| Magnetometer | **working via akita-sensor-proxy** | MMC56X3X (`/dev/mmc56x3x/0/mag`, USF type 6); D-Bus compass heading verified `341.8°` (fused orientation type 24 returns UsfErr FAILED) |
| Buttons (power/volume, gpio-keys) | **present; volume untested** | `/dev/input/event0: gpio-keys`; logind power-key drop-in installed |
| Suspend (s2idle) | **working** | `/sys/power/mem_sleep` = `[s2idle] deep`; owner-tested suspend + wake. 2026-12-27 on the NFS root with RTC wake: suspend entry/exit, USB/NFS recovery, AoC speaker/mic after resume, Wi-Fi, Bluetooth service and an active gyro claim all resumed cleanly (gyro drops samples while suspended, as expected) |
| GPU Mali-G715 (panthor) | **working** | `kmscube` on OpenGL ES 3.1 Mesa 26.3.2 / Mali-G715 MC7 (Panfrost), 120 fps |
| Water resistance IP67 | **hardware only / untestable** | no software test |
| Charger control / fingerprint / AoC sensors | **charger + AoC sensors working; fingerprint not enabled** | MAX77759 charging, PD sink and thermal guards validated (see charging row); fingerprint kernel/panel/Trusty verified but secure-storage step declined by owner (`docs/FINGERPRINT.md`); AoC sensors via persistent `akita-sensor-proxy.service` (iio-sensor-proxy D-Bus API), registry/calibration private, see `docs/SENSORS.md` |

## Probe notes (fresh boot, 2026-12-23)

- `akita-display.service`: `up: display`; `gs-decon 19470000.display-controller:
  flip-only KMS on DECON0, 1080x2400, up to 120 Hz (at 60 Hz)`, panel ID
  `1e 80 80`, backlight `1023` of `3175`; `modetest -M gs-decon` shows
  `DSI-1` connected with preferred 1080x2400@120 and a 60 Hz mode.
- `akita-aoc.service`: `up: Services : 94`; card `0 [googleakitaaocs]`;
  `cs40l26-vibra 1-0043` firmware running; input
  `Goodix Berlin Capacitive TouchScreen`.
- Wi-Fi fix: `phy_zuma_pcie` was removed from
  `userspace/modprobe.d/akita-modem.conf` and the root copy; fresh boot
  brought up `wlp1s0`/`brcmfmac` automatically. Modem startup still loads
  `phy_zuma_pcie` explicitly when needed.
- Bluetooth: `bluez` + `bluez-utils` installed; `bluetooth.service` active;
  `akita-bt-addr@hci0` succeeds and `bluetoothctl show` shows the bootloader
  address, powered on, name `akita`.
- Cameras: bring-up is in progress (details in `docs/CAMERA.md`). The
  S2MPG15 LDO12S/GPIOs, RT6160A, SLG51002, camera clocks and PERIC0
  USI1–3 are described; the zuma DC-PHY receiver (`google,zuma-mipi-dcphy-rx`)
  and CSIS links now bind, with `/dev/media*`, `/dev/video*` and sensor
  subdevices. Sensor IDs read: `0-001a` IMX787 `0x0787`, `1-001a` IMX712
  `0x0712`, `2-001a` IMX712 `0x0712`. The ultrawide on CSIS link 0 and the
  front on CSIS link 6 both stream and captured full 4208×3072 RAW10 frames
  (16,318,464 bytes) through the CSIS core/WDMA, including real
  (`test_pattern=0`) frames. The main IMX787 (`sony,imx787` on CSIS link 1,
  3-trio C-PHY) now probes, streams 2312×1736 RAW10 RGGB and captures
  frames; the app previews all three cameras at ~30 fps. Private sensor
  and DC-PHY data files are in `/usr/lib/firmware/akita/camera/` on the
  phone only, never committed.
  `v4l-utils` (`media-ctl`/`v4l2-ctl`) was installed in the test root.
  Flash LED (`lm3644`) probes and exposes `/sys/class/leds/white:torch`.
  Autofocus: the main module's LC898129DP (`hsi2c_1` `0x24`) is wired in
  the kernel/DT (`...gb4319d4ee196`) and linked to the IMX787; contrast AF
  verified on the phone (raw-sharpness peak ~1050–1125, AF landed ~1118).
  Full 4:3 4624×3472 (16 MP) 30 fps mode streams from re-windowed firmware;
  see `docs/CAMERA.md`. libcamera 0.8.0 and `/usr/bin/cam` are installed in
  the current root (simple pipeline + Software ISP); not yet run against the
  phone's devices.
  There is no `/dev/fb0`; a captured colour-bar frame was debayered and
  shown on the panel through the DRM/KMS display (`/dev/dri/card2`,
  `gs-decon`, connector 39 / CRTC 37 / plane 35) with a temporary KMS
  viewer. Real camera frames currently show only a dark featureless view
  (lens covered/dark), so a real-scene photo still needs a subject.
- Sensors: no `/sys/bus/iio/devices` (sensors are on the AoC, not AP buses).
  The akita DT now describes the real S2MPG15 LDO5S/LDO7S sensor rails
  (commit `804df66faba0`, fork `main`) and `akita-aoc-start` cycles them
  off/on before the firmware load. With the standalone USF client
  (`usf.py`, stdlib only) and the akita registry extracted from
  `stuff/vendor.img`, the AoC reports **40 sensors**: physical LSM6DSV
  accelerometer/gyro, TMD3719 ambient light/proximity/temperature,
  ICP20100 pressure/temperature, MMC56X3X magnetometer, plus virtual
  sensors. Accelerometer and ambient-light streams sampled successfully.
  The kit's persistent `akita-sensor-proxy.service` now exposes them over
  `net.hadess.SensorProxy`; cold-boot autostart verified 2026-12-24.
- NFC: working on the ST54L via `nxp-nci` (`st,st54l`) and the PMU clock
  pad; see `docs/NFC.md` and the NFC row above. GNSS: open-source
  `gnss-codeload` + `kepler-gnssd`, captured board prologue and a real fix
  work; boot services + GeoClue expose NMEA (see the GNSS row and
  `docs/GNSS.md`). Fingerprint: kernel/panel/Trusty verified, stopped
  before RPMB per owner decision (`docs/FINGERPRINT.md`).

## Open fixes / next tests

1. **Cameras**: app preview/photos work on all three cameras; full 4:3
   4624×3472 mode + LC898129 AF flashed and verified on kernel
   `...gb4319d4ee196`. Latest clean-room app changes are installed
   (`akita-cam` md5 `ff827584...`): 4-frame burst, light denoise, final
   colour grade, parallel hot loops, background save, highlight-protected
   AE. Quality remains below LineageOS Aperture: Aperture uses vendor
   HAL + hardware ISP single-frame output (no Google HDR+). Closing that
   gap needs vendor camera HAL/ISP bring-up (6–12 month class project).
   Also test libcamera/`cam` on phone, add libcamera AF controls, and
   clean residual WDMA/link error bits; see `docs/CAMERA.md` /
   `docs/CAMERA-HAL.md`.
2. **Fingerprint**: verified on the phone up to the pre-storage gate:
   akita DT node/pins/LDO15S, `goodix,fingerprint` alias, `/dev/goodix_fp`
   power/reset, Trusty IPC ports, AK3B LHBM circle, private akita vendor
   root/runner/bridge/shim, `akita-fp-chroot check` passes, and a fresh
   private NV backup exists. **Blocked by owner
   decision:** first `storageproxyd` writes shared Trusty/RPMB secure
   storage used by KeyMint/Gatekeeper too, risking stock Android slot A's
   decryption/requiring factory reset; owner said do not write RPMB on
   2026-12-24. TA/HAL/enrollment/match/fprintd not tested; `mfg_data` all
   zeros so factory calibration would still be needed if revisited. See
   `docs/FINGERPRINT.md`.
3. **Sensors**: persistent `akita-sensor-proxy.service` + neutral
   `akita-usf`/`akita-gyro` + `tools/provision-owner-data`/`install-sensor-registry`
   are implemented; private 7-script registry and 5 f2fs `persist`
   calibration scripts load automatically on each AoC boot (cold-boot
   verified 2026-12-24), 40 sensors, standard `net.hadess.SensorProxy`
   D-Bus claims verified (accel tilt, light 4 lux, proximity, compass, gyro
   240 Hz stream). Fresh Arch builds install `python-gobject`/`f2fs-tools`
   and build `neard`+`nfctool` automatically, and `--owner-image` provisions
   private firmware + registry in one command. Detail: `docs/SENSORS.md`.
   Remaining: suspend/resume, physical proximity/light tests, desktop
   autorotate. **NFC**: UID and Type 2 NDEF URI content read work, and the
   standard `neard`/`nfctool` D-Bus stack is installed/enabled
   (`docs/NFC.md`); Plasma Mobile's optional `neardevil`/applet await a
   desktop install; Type 4/ISO-DEP and NDEF write still to add. **GNSS**:
   kernel DT, Kepler codeload, CHPP transport, board session prologue,
   NMEA socket and a real fix work; services and GeoClue integration are
   in the kit (see `docs/GNSS.md`); AGPS/SUPL assistance remains future work.
4. **Flash torch**: verified (`/sys/class/leds/white:torch/brightness` lights the
   rear torch; exact LED channel not distinguished).
5. **USB replug rescue**: retest on a local-root (`userdata`) boot.
6. **Modem**: eSIM LTE data auto-boot, OEM/GEMS channels, CLAT and the
   native SIM PIN unlock are integrated (2026-12-26); remaining: calls/SMS,
   5G/NR and optional follow-ups (see `docs/MODEM.md`). GNSS is working (see
   `docs/GNSS.md`).
7. **Misc**: Bluetooth pairing/audio (kernel LE/RFCOMM + BlueZ/PipeWire
   packages are now in the kit; A2DP phone-to-PC was verified 2026-12-27,
   kernel rebuild for RFCOMM/HFP and the JBL battery-limited test remain;
   the NFS-root `efs` changed while booted in Android, so `akita-modem.service`
   refuses to start until a fresh owner NV backup is taken), Wi-Fi 6E/MIMO
   throughput, Plasma Mobile's optional
   `nfc-integration` (neardevil/applet) once a DE is installed, and call audio
   need their own follow-up.
8. **NFS-root boot time**: a cold NFS boot now reaches `sshd` in about 1–2
   minutes (measured 2026-12-26; earlier ~6–7 minutes was caused by the
   modem `wait_for()` bootdump_open/release log storm over NFS, fixed by
   holding `/dev/umts_boot0` open). Also keep the host's USB interface on a
   static `172.16.42.2/24` NetworkManager profile, not DHCP (see
   `docs/ROOT-ON-PC.md`).
9. **USB host/OTG on a local root**: verified from the RAM initramfs only so
   far; retest from a `userdata` root alongside gadget/charging (the PC/NFS
   root shares the same USB-C port).
