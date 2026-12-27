<!-- SPDX-License-Identifier: MIT -->

# Pixel 8a (akita) hardware feature inventory

Status: 2026-12-26. This list is derived from the phone's **stock akita
device tree** (`private/devices/google/akita/dts` in the Lineage tree), the
**mainline akita DT**, the kit's kernel config fragments (`config/`), the
owner's extracted firmware filenames, and verified sysfs/logs on the phone.
It is not a Wikipedia/Marketing
spec sheet; where the hardware exists but the exact spec is not proven by a
primary source or test, it is marked untested.

## Compute, memory and security

| Hardware | Real part / interface | Kit status |
| --- | --- | --- |
| SoC | Google Tensor G3 (`zuma`) | **working** |
| CPU | 9 cores: 1× Arm Cortex-X3, 4× Cortex-A715, 4× Cortex-A510 (mainline DT `zuma.dtsi`) | **working** with DVFS |
| GPU | Arm Mali-G715 MC7 (Panthor/Panfrost path) | **working** (KMS/ES 3.1 kmscube, 120 fps); GPU OPP capped by kit |
| Security subsystem | Google GSA/GSC + Trusty TEE; KeyMint/Gatekeeper ports open | **probed**; Trusty IPC verified; secure storage/RPMB untouched |
| RAM | 8 GB LPDDR5X | **working** |
| Storage | UFS 3.1 (128/256 GB) | **working**; all partitions read-only under the initramfs storage guard |
| SIM | physical nano-SIM slot + eSIM | eSIM **working** (new data eSIM activated 2026-12-25; LTE roaming data, IPv6 + IPv4 via CLAT); physical SIM present and PIN-unlockable through ModemManager's native SIT `SIM_VERIFY_PIN1` (`mmcli -i 0 --pin=...`, owner-verified 2026-12-26) |
| Fingerprint | Goodix under-display optical sensor (SPI, LDO15S rail) | kernel/panel/Trusty verified, **not enabled**: owner declined `storageproxyd`/RPMB write |

## Display, touch and haptics

| Hardware | Real part / interface | Kit status |
| --- | --- | --- |
| Display | 6.1" 1080×2400 OLED, 60–120 Hz; panel `google,ak3b` (`google-ak3b.80801e`) | **working** (KMS, brightness, 120 fps); HDR untested |
| Touch | Goodix touchscreen controller on SPI (mainline `goodix,gt9895`/Berlin driver) | **working**: multitouch tracking verified |
| Haptics | Cirrus Logic CS40L26 haptic amplifier/controller, firmware v7.2.81 | **working** (`fftest` waveform) |
| Fingerprint LDO/panel HBM | LDO15S rail + LHBM mode | kernel/panel path tested; full fingerprint blocked (above) |

## Cameras and flash

| Hardware | Real part / interface | Kit status |
| --- | --- | --- |
| Rear main camera | 64 MP Sony IMX787, 16 MP binned output, LC898129 VCM autofocus, OIS hardware; CSIS link 1 (3-trio C-PHY) | **RAW capture + preview + photos**; AF verified; image quality below stock (stock uses vendor HAL + hardware ISP) |
| Rear ultrawide camera | 13 MP Sony IMX712; CSIS link 0 | **RAW capture + preview** |
| Front camera | 13 MP Sony IMX712; CSIS link 6 | **RAW capture + preview** |
| Rear flash | TI LM3644 (dual-channel LED driver) | **working torch** (`/sys/class/leds/white:torch`); camera flash sync not tested |
| Camera power/firmware | RT6160A buck, Dialog SLG51002 LDOs, S2MPG15 rails, private HAL firmware | bring-up verified; firmware/calibration stay private on the phone |

## Audio and sensors

| Hardware | Real part / interface | Kit status |
| --- | --- | --- |
| Always-on DSP / sensor hub | Google AoC (AoC firmware via Trusty/GSA, CS35L41/CS40L26 control) | **working**; `akita-aoc.service` starts every boot |
| Speakers | 2× Cirrus Logic CS35L41 smart amplifiers (top earpiece + bottom loudspeaker) | **working** (UCM + speaker test); protection firmware needs owner files |
| Microphones | 2 mics on the AoC audio path | **working** (capture/playback verified); call/noise-suppression paths untested |
| Accelerometer + gyroscope | ST LSM6DSV 6-axis | **working via akita-sensor-proxy**; gyro stream verified to 480 Hz |
| Ambient light + proximity | TI TMD3719 | **working via akita-sensor-proxy** (lux reading and prox far/near verified) |
| Magnetometer | MMC56X3X | **working via akita-sensor-proxy** (compass heading verified) |
| Barometer + temperature | ICP20100 | **present/AoC-listed**; not exposed by the proxy |
| Virtual sensors / gestures | AoC fusion + Goodix touch gestures; 40-sensor registry | **listed/loaded**; some fused sensors return `UsfErr FAILED` on akita; physical suspend/rotate/strong-light tests still pending |
| Thermal sensors | ACPM TMU `big`/`mid`/`little`/`gpu` zones + MAX17042 gauge temp | **working**; CPU/GPU zones used by charger thermal guard; stock S2MPG15 charger/board thermal ADC zones are not wired in mainline |

## Connectivity

| Hardware | Real part / interface | Kit status |
| --- | --- | --- |
| Wi-Fi | Broadcom BCM4383 on `pcie_1` (Wi-Fi 6E / HE80 / MIMO hardware) | **working basic**: `brcmfmac`, NetworkManager auto-connect; 6 GHz/MIMO throughput untested |
| Bluetooth | Broadcom BCM4383 on UART + BT sync GPIO, firmware `BCM4383A3` | **controller working; A2DP audio verified (phone to PC, 2026-12-27)**: `hci0`, `bluetooth.service`, bootloader-derived address; kernel LE/RFCOMM/HIDP and BlueZ/PipeWire/WirePlumber packages are enabled with a global headless WirePlumber drop-in + firstboot lingering; HFP/mic awaits the kernel rebuild |
| NFC | STMicroelectronics ST54L NCI controller (`st,st54l` via `nxp-nci`, PMU clockout), plus untouched eSE | **working**: UID + Type 2 NDEF read via `neard`/`nfctool`; Type 4/ISO-DEP, NDEF write, eSE unused; no firmware download |
| Modem | Samsung Exynos S5300 on PCIe `pcie_0` (two-lane zuma PHY); dual-SIM cpif stack | **working (eSIM LTE data auto-boot, 2026-12-25; clean reboot verified)**: CP booted by `akita-modem.service`; OEM/GEMS channels answered by `akita-modem-oem.service`/`exynos-modem` (UECAP configs from owner vendor image); eSIM `modem1`/`umts_ipc1` registers LTE roaming on `rmnet16`; IPv6 native + IPv4 via 464XLAT CLAT; physical SIM PIN unlocks natively in ModemManager (SIT `SIM_VERIFY_PIN1`, owner-verified 2026-12-26) and registers roaming; 5G/NR, calls/SMS untested |
| GNSS | Production akita MP uses **Samsung GNSS** through S5300/CPIF: `samsung,exynos-gnss` "KEPLER" + SPI21 `samsung,gnss-spi` (prototype boards also had a BCM4775X option) | **working (2026-12-26)**: DT/SPI/rails wired (`gnss_spi`, `gnssif`, `/dev/gnss_ipc`); private open-source `gnss-codeload` loads the owner's `kepler.bin`; `kepler-gnssd` with the captured board prologue serves NMEA on `/run/gnss-share.sock` and produced real fixes (~1 m at the final point); boot units + GeoClue `network-nmea` drop-in expose it to apps. See `docs/GNSS.md`; AGPS/SUPL injection not yet implemented |
| USB-C data | DWC3 + USBDP combo PHY; stock akita DT caps `usbdrd_dwc3` at **SuperSpeed (5 Gbps)** with `force_gen1`, plus eUSB2 repeater on `hsi2c_11@3e` | **working USB2 gadget** (CDC-NCM + ACM, SSH); USB3 5 Gbps untested; mainline currently high-speed only |
| USB-C OTG/host | DWC3 DRD + TCPC external OTG boost (`max77759,ext-otg-only`, MAX77759 GPIO5 BST_ON, TCPC `EXTBST_CTRL` load switch, source PDO 5 V/0.9 A) | **working USB2 host (2026-12-26)**: dual-role connector (`try-power-role = sink`), DWC3 `dr_mode = otg` with role switch, external 5 V boost as TCPC `vbus-supply` (`regulator-vbus-ext-boost` on `max77759_gpio` line 0) and EXTBST_CTRL load switch in `tcpci_maxim`. Tested from the RAM initramfs: PC cable stays sink/device and charges, USB-C OTG adapter switches to source/host, xHCI enumerates a USB keyboard (HID bound), and plugging the PC cable back restores the gadget. Because NFS root uses the same port, testing needs the RAM initramfs/local root; normal boot with PC attached stays sink. USB3 SuperSpeed/DP remains parked/untested |
| USB-C DisplayPort alt mode | Stock DT enables `drmdp` and advertises DisplayPort altmode on the TCPC (`svid 0xff01`, VDO `0x1cc6`) | **hardware plumbing in stock DT; untested/unimplemented in mainline** |

## Power, charging and physical

| Hardware | Real part / interface | Kit status |
| --- | --- | --- |
| Battery | 4486 mAh design, 4.48 V maximum; gauged by MAX17042-compatible fuel gauge on `hsi2c_11@36` | **working**; owner's private `atl-a1-1k` gauge model merged into DTB; real temp/current/capacity verified |
| USB-C wired charging / PD | MAX77759 charger (`max77759-charger` cell under MFD at `0x66`), MAX77759 TCPC at `0x25` via mainline TCPM/TCPCI (`maxim,max77759-tcpci` fallback `max33359`) | **working**: sink PDOs 5 V/3 A + 9 V/2.2 A; DTB limits 4.48 V / 2 A (charger CC register supports ~4 A); BC1.2 auto-input disabled (`NO_AUTOIBUS`); 5 V/9 V PD verified on wall and PC; temp + CPU/GPU thermal guards active; no PPS/higher-current path yet |
| Qi wireless charging | Renesas/IDT P9222/P9412 receiver at `hsi2c_9@61`, QI IRQs `gpa8-1/2`, enable `gph1-4`, `wcin_inlim_en` on MAX77759 GPIO0 | **hardware present, not supported**: no mainline driver/DT/FOD calibration; charger WCIN path explicitly disabled; skipped by owner |
| Reverse wireless charging / RTX | Not implemented by hardware/board config (`idt,has_rtx = <0>`); stock has no TX path | **not available** |
| Buttons | Power + volume keys (`gpio-keys`) | present; power key logind drop-in installed; volume keys untested |
| Water resistance | IP67 housing/coil/battery construction | hardware only; no software test |

## Definitely absent / not usable

- **UWB**: no UWB node/path in akita DT (unlike higher-end Pixels).
- **Reverse wireless charging**: `idt,has_rtx = <0>`, no TX path.
- **Wireless charging in the kit**: hardware present (P9222/P9412), unsupported by mainline driver/FOD calibration.
- **Fingerprint enrollment**: hardware/kernel/panel ready, blocked by owner's refusal of the RPMB/`storageproxyd` write; `mfg_data` is zeroed.
- **eSIM**: now usable with the owner's new data eSIM (activated 2026-12-25); old expired profile replaced.
- **3.5 mm analog audio**: not present in the DT (USB-C/Bluetooth audio only).

See [STATE.md](STATE.md) for per-feature verification logs and remaining
bring-up notes, and [DEVICE.md](DEVICE.md) for kit layout/limits.
