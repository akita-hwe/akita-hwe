<!-- SPDX-License-Identifier: MIT -->

# userspace

Everything the phone needs inside a Linux root, independent of the
distribution. `tools/install-device-support` copies it; nothing here is
built for a package manager.

| Path | Installs to | What it does |
| --- | --- | --- |
| `udev/rules.d/10-akita-storage.rules` | `/usr/lib/udev/rules.d` | Hides the whole UFS disk and every Android partition except `userdata` from desktop tools. The initramfs already made them read-only. |
| `udev/rules.d/72-akita-feedbackd.rules` | `/usr/lib/udev/rules.d` | Lets `feedbackd` drive the CS40L26 haptics. |
| `udev/rules.d/80-akita-bt-addr.rules` | `/usr/lib/udev/rules.d` | Starts `akita-bt-addr@` when the BCM4383 controller appears. |
| `udev/rules.d/78-mm-samsung-sit-cpif.rules` | `/usr/lib/udev/rules.d` | Tags the vendor cpif SIT control nodes (`umts_ipc0/1`) and split `rmnet0..29` data ports for ModemManager, sets the stack numbers and points ModemManager at `/vendor/firmware/carrierconfig`. |
| `systemd/system/akita-usb-rescue.service` | `/usr/lib/systemd/system`, enabled | Keeps the USB link across an unplug by restoring the MAX77759 data switch. |
| `systemd/system/akita-bt-addr@.service` | `/usr/lib/systemd/system`, udev-activated | Sets the controller's real address from the bootloader's device tree. |
| `systemd/system/akita-firstboot.service` | `/usr/lib/systemd/system`, enabled | Creates the owner's account from `/etc/akita/firstboot.conf` on the first boot (no-op without it). |
| `systemd/network/20-usb-gadget.network` | `/usr/lib/systemd/network` | Gives `usb0` 172.16.42.1/24 after the initramfs hands over. |
| `systemd/logind.conf.d/10-akita-power-key.conf` | `/usr/lib/systemd/logind.conf.d` | A short power press does not power the phone off. |
| `systemd/sleep.conf.d/10-akita.conf` | `/usr/lib/systemd/sleep.conf.d` | Suspend is `s2idle`; no hibernation. |
| `NetworkManager/conf.d/10-akita-usb.conf` | `/etc/NetworkManager/conf.d` | NetworkManager leaves `usb0` to systemd-networkd. |
| `NetworkManager/conf.d/zz-akita-wifi-powersave.conf` | `/etc/NetworkManager/conf.d` | Wi-Fi power save on for the BCM4383. |
| `modprobe.d/akita-max77759.conf` | `/usr/lib/modprobe.d` | Loads the MAX77759 GPIO cell (external OTG VBUS boost enable) with the charger and TCPC; only the NVMEM cell stays blacklisted. |
| `modprobe.d/akita-charger.conf` | `/usr/lib/modprobe.d` | Enables the MAX77759 charger with 500 mA default input, battery temperature guard and CPU/GPU thermal guard; DTB limits are 4.48 V / 2 A; needs the gauge model from the owner factory image in the DTB (`build-images --owner-image`). |
| `modprobe.d/akita-clk-acpm.conf` | `/usr/lib/modprobe.d` | Sets the ACPM GPU cap to 723 MHz. |
| `modules-load.d/akita-bluetooth.conf` | `/usr/lib/modules-load.d` | Loads `uhid`, `hidp` and `rfcomm` for Bluetooth HID and HFP/HSP audio. |
| `bin/akita-modem-cdt` | `/usr/bin` | Reads the bootloader `cdt_hwid` from `/proc/bootconfig` into the modem profile props (mode 600; value never printed). |
| `bin/akita-modem-clat` + `libexec/akita-modem-clat-probe.py` | `/usr/bin`, `/usr/libexec` | 464XLAT CLAT supervisor for IPv6-only mobile bearers: discovers the `rmnet*` device, NAT64 prefix and DNS at runtime, starts `clatd`/`tayga`; no carrier/interface/prefix hardcoded. Needs `clatd`, `tayga`, Perl `Net::IP`. |
| `systemd/system/akita-modem.service` + `akita-modem-online.service` | `/usr/lib/systemd/system`, enabled | Loads zuma PCIe/CPIF in order, writes `cdt_hwid`, starts the private modem vendor-chroot profile, waits for CP ONLINE, then orders ModemManager after it. Pulled in after `akita-modem-oem.service`. |
| `systemd/system/akita-modem-oem.service` | `/usr/lib/systemd/system`, enabled when provisioned | Runs `/usr/local/sbin/exynos-modem` (built from the `akita-hwe/exynos-modem` fork, branch `sd-libsamsung-sit`, GPL-2.0-or-later) for the CP's OEM/GEMS channels (`oem_ipc1` UECAP/files/props, `oem_ipc0` radioext, `oem_ipc3` GIPC) before the CP boots; needs the owner's UECAP configs at `/usr/share/samsung-sit/uecapconfig`. Unanswered GEMS requests make the CP drop mobile data. |
| `systemd/system/akita-modem-clat.service` | `/usr/lib/systemd/system`, enabled | Runs the CLAT supervisor; starts once an IPv6-only `rmnet` bearer appears. |
| `systemd/system/ModemManager.service.d/10-akita-modem.conf` + `20-akita-modem-order.conf` + `30-akita-modem-radio-reset.conf` | `/etc/systemd/system/ModemManager.service.d` | Clears container conditions, re-triggers udev for the virtual `cpif` ports and `rmnet*` netdevs (not `usb0`) before ModemManager starts, requires/orders it after `akita-modem-online.service`, and power-cycles the physical SIT radio before the ports open so CS/CSFB calls and classic SMS are not blocked by a stale Android CS attach (`bin/akita-modem-radio-reset`, needs `mm-sit-tool`). |
| `bin/akita-usb-rescue` | `/usr/bin` | The USB replug rescue; needs `i2c-tools`. |
| `bin/akita-bt-addr` | `/usr/bin` | Reads `/chosen/config/bt_addr`; needs `bluez` (`btmgmt`). Bluetooth audio uses the distribution's BlueZ + PipeWire/WirePlumber packages in the user session; `install-device-support` enables `bluetooth.service` when present but does not create or enable any audio-session unit. |
| `bin/akita-display-start` + `systemd/system/akita-display.service` | `/usr/bin`, `/usr/lib/systemd/system`, enabled | Loads `gs_decon` after allowing the AK3B panel's DSI commands; the Pixel 8a display driver. |
| `modprobe.d/akita-display.conf` | `/usr/lib/modprobe.d` | Keeps `gs_decon` from autoloading before the display start enables `allow_tx`. |
| `bin/akita-aoc-start` + `systemd/system/akita-aoc.service` | `/usr/bin`, `/usr/lib/systemd/system`, enabled | Loads Trusty, the GSA and the AoC in order, starts `aoc.bin`, then binds the speakers and the AoC sound card. If a boot dies mid-bring-up, the next boot retries once automatically before leaving the AoC off for manual `--retry`. |
| `modprobe.d/akita-audio.conf` | `/usr/lib/modprobe.d` | Keeps Trusty, the GSA, the AoC modules and the CS35L41 driver from autoloading out of order. |
| `alsa/ucm2/Google/akita/HiFi.conf` + `conf.d/aoc-snd-card/google,akita-aoc-snd-card.conf` | `/usr/share/alsa/ucm2` | The ALSA UCM profile for the AoC card: speaker, earpiece and mic. |
| `wireplumber/wireplumber.conf.d/55-akita-aoc.conf`, `56-akita-headless.conf` | `/usr/share/wireplumber/wireplumber.conf.d` | PipeWire/WirePlumber properties for the AoC card's deep-buffer speaker path; keeps the BlueZ monitor enabled for headless (lingering, no-seat) owner sessions. Global for all users, no service units created or enabled. |
| `systemd/system/akita-gnss-codeload.service` + `akita-gnss.service` | `/usr/lib/systemd/system`, enabled when provisioned | Loads the private GNSS firmware and runs `gnss-codeload` + `kepler-gnssd`; requires `/usr/local/sbin/{gnss-codeload,kepler-gnssd}`, `/usr/lib/firmware/kepler.bin` and `/etc/kepler-gnssd/session-prologue.bin`. |
| `geoclue/conf.d/90-akita-gnss.conf` + `systemd/system/geoclue.service.d/10-akita-gnss.conf` | `/etc/geoclue/conf.d`, `/etc/systemd/system/geoclue.service.d` | Exposes the GNSS NMEA source to GeoClue; the unit drop-in is installed only when `geoclue.service` is present. |
| `dbus/net.hadess.SensorProxy.conf` + `lib/akita-sensors/*` + `bin/akita-sensor-proxy`, `akita-usf`, `akita-gyro` + `systemd/system/akita-sensor-proxy.service` | `/etc/dbus-1/system.d`, `/usr/lib/akita-sensors`, `/usr/bin`, `/usr/lib/systemd/system`, enabled | AoC sensor hub proxy on `net.hadess.SensorProxy` plus USF/gyro bring-up clients; calibration is read live, read-only, from `persist`. |
| `bin/akita-nfc.c` | compiled to `/usr/bin/akita-nfc` | Small raw NFC bring-up tool (UID + Type 2 NDEF read); the standard stack is the distribution's `neard` + `nfctool`. |
| `bin/reboot-to.c` | compiled to `/usr/bin/reboot-to` | Reboot with a reason the bootloader understands. |
| `libexec/akita-firstboot` | `/usr/libexec` | The first-boot consumer described above. |

`tools/install-device-support` enables the modem units only when the private
vendor chroot and `/etc/akita/modem-nv.sha256` are present; it enables
`akita-modem-oem.service` only when `/usr/local/sbin/exynos-modem` and
`/usr/share/samsung-sit/uecapconfig` are present, and warns otherwise
(unanswered GEMS requests make the CP drop mobile data). `docs/MODEM.md`
describes the private provisioning (vendor chroot, UECAP extraction, NV
checksums, `exynos-modem` build, `clatd`/`tayga`/Perl `Net::IP`).

The units need systemd and udev. On a non-systemd root the files are copied
but inert; use the udev rules from that init system and start
`akita-usb-rescue` yourself.
