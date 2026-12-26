<!-- SPDX-License-Identifier: MIT -->

# Pixel 8a (akita) NFC — bring-up notes

Status: 2026-12-24 (late). **Working for tag/UID discovery and NDEF content
reading, exposed through the standard Linux `neard` D-Bus service** (NCI
over I2C through the mainline `nxp-nci` ST54L driver, `neard` 0.20 with its
`nfctool`, and `akita-nfc` for raw bring-up). Tested on the phone against a
Flipper Zero emulating an NFC-A / MIFARE (Type 2) tag with a URL NDEF
record; both the raw reader and `org.neard` D-Bus exposed the URI. No
desktop/Plasma is installed on this root; payments/applets are out of scope
and the eSE is untouched.

## Hardware and stock stack

- NFC controller: ST **ST54L** combo (NFC + eSE), same controller family as
  the Pixel 8 Pro (`zuma-husky`) and Pixel 9a (`zumapro-tegu`). Stock vendor
  firmware files are `st54l_fw.bin` and `st54l_conf.bin`; stock DTBO node is
  `st21nfc@8` with compatible `"st,st21nfc"`, on `hsi2c_0` at address `0x08`
  (shared with the CS40L26 haptics at `0x43`), 400 kHz.
- Stock pins from the DTBO (fragments 26/28):
  - IRQ `gpa7-6` (interrupt-level high in the mainline driver), pinctrl
    `nfc-irq`/`nfc-pidle` naming in stock: IRQ is actually enabled via
    `interrupts`; the pinctrl group `nfc-pidle` is `gph1-3`, pull-down.
  - enable/reset `gph1-6`, active high (`enable-gpios`), pin group
    `nfc-en` on HSI1.
  - power-idle `gph1-3`, pull-down.
  - reference clock: PMU `PAD_CTRL_CLKOUT1` register `0x3e84`
    (`pmu_clk_pad = <0x3e84>`), clock 0 of `pmu_system_controller`, through
    the built-in `exynos-clkout` driver (zuma variant, EXTPAD_EN bit 16).
- eSE side: separate SPI/reset (`gph1-5` on stock) deliberately **not**
  described or touched. Never add `ese-present`/`uicc-present`, never run
  `nfctool -w` / firmware download, never flash `st54l_fw.bin` from Linux.
  The controller keeps the firmware Android installed.
- The NFC node has no supply property; its rail is left as stock/ABL set
  it. Do not toggle unknown PMIC rails while testing NFC.

## Mainline driver choice

- The working controller support is **`nxp-nci` with `"st,st54l"`** (plain
  NCI over I2C), not `st-nci`/ST21NFCD NDLC framing. `drivers/nfc/nxp-nci`
  already in `work/kernel-src` contains ST54L quirks: `PROP_NFC_MODE_SET`
  0x02 after init, CORE_INIT 2.0, and the HAL's proprietary config (0xa1,
  0xa2, 0x80 and TOTAL_DURATION 500 ms), so tags are reported reliably.
- Kernel config (in `config/common.config`): `CONFIG_NFC_NXP_NCI=m`,
  `CONFIG_NFC_NXP_NCI_I2C=m` (`CONFIG_NFC=m`, `CONFIG_NFC_NCI=m` are in
  arm64 defconfig); the existing `CONFIG_NFC_ST_NCI_I2C=m` and
  `CONFIG_EXYNOS_CLKOUT=y` remain.
- Kernel DT (`zuma-akita.dts`, pushed on `origin/main` as `92e725d1f`):

  ```dts
  &pinctrl_hsi1 {
      nfc_en: nfc-en-pins { samsung,pins = "gph1-6"; ... };
      nfc_pidle: nfc-pidle-pins { samsung,pins = "gph1-3"; ... };
  };

  &hsi2c_0 {
      nfc: nfc@8 {
          compatible = "st,st54l", "nxp,nxp-nci-i2c";
          reg = <0x08>;
          clocks = <&pmu_system_controller 0>;
          interrupts-extended = <&gpa7 6 IRQ_TYPE_LEVEL_HIGH>;
          enable-gpios = <&gph1 6 GPIO_ACTIVE_HIGH>;
          pinctrl-0 = <&nfc_en &nfc_pidle>;
          pinctrl-names = "default";
          status = "okay";
      };
  };
  ```

  The node is enabled in the DTB, but `nxp_nci_i2c` is blacklisted in
  `userspace/modprobe.d/akita-nfc.conf` so it does not autoload at boot;
  load it by hand for bring-up. (Probe only claims the enable GPIO and
  enables the PMU clock pad; NCI traffic starts at `DEV_UP`.)

## Test results (2026-12-24)

- Booted the rebuilt slot B DTB; `/proc/device-tree/.../nfc@8` present and
  `status = "okay"`.
- `modprobe nxp_nci_i2c`: `nfc0` registered under `5-0008`, rfkill switch
  `nfc` unblocked/unblocked, PMU `pmu-clkout0` consumer `5-0008` and
  hardware enable `Y`; no I2C errors, haptics unaffected.
- `akita-nfc up 0`: NCI power-up succeeded (`powered=1`); dmesg only had
  the expected ST proprietary notification `nci_ntf_packet: unknown ntf
  opcode 0x107` ignored.
- Polling with Flipper emulating an NFC-A / MIFARE tag found a target:
  `protocols=MIFARE`, `sens_res=0044`, `sel_res=00`, and a 7-byte NFCID1
  UID. The target UID matched the emulated tag.
- `akita-nfc ndef`: activated the Type 2 target over an `AF_NFC`
  `SOCK_SEQPACKET`/`NFC_SOCKPROTO_RAW` socket, sent MIFARE READ (`0x30`)
  per page, parsed the Type 2 capability container/NDEF TLV and the NDEF
  URI record, and printed the full URL from the Flipper emulation. Both UID
  and NDEF content reading are verified.
- Standard Linux stack: built/installed `neard` 0.20 (host cross-build with
  aarch64 gcc + the installed root as sysroot, using the `akita-hwe/neard`
  fork with the empty-NDEF Type 4 fix) into the current root: `/usr/lib/neard/nfc/neard`, `/usr/bin/nfctool`,
  `/usr/bin/nciattach`, `/usr/lib/systemd/system/neard.service`,
  `/etc/dbus-1/system.d/org.neard.conf`, `/etc/neard/main.conf`
  (`DefaultPowered=true`, `ConstantPoll=true`). Enabled `neard.service`
  (multi-user target wants symlink). Removed the `nxp_nci_i2c` blacklist so
  udev autoloads it; verified unload + `udevadm trigger` reloads it.
- With neard running, `nfctool -l` shows `nfc0` powered; calling
  `org.neard.Adapter.StartPollLoop` through D-Bus exposed the Flipper tag at
  `/org/neard/nfc0/tag0` (`Type 2`, `MIFARE`, UID) and record at
  `/org/neard/nfc0/tag0/record0` (`Type URI`, URI =
  `https://youtu.be/dQw4w9WgXcQ`). A normal (`alarm`) user could read adapter
  properties through the system bus policy.
- `neard` does not start polling by itself (`DefaultPowered` only powers
  the adapter; `ConstantPoll` restarts polling after tag loss). A client
  (Qt NFC/neard client, Plasma `neardevil`/applet, or manually
  `StartPollLoop`) starts it, which is standard neard behaviour.
- Power-down/up, rfkill block refuse, and re-power worked; after testing,
  the controller was powered down and `nxp_nci_i2c`/`nxp_nci` unloaded
  (PMU clock pad back to enable count 0).
- No firmware download, no eSE access, no `i2cdetect`.

## Userspace

- `userspace/bin/akita-nfc.c`, compiled statically to `/usr/bin/akita-nfc`
  on the phone (and built by `tools/install-device-support`):

  ```sh
  modprobe nxp_nci_i2c
  akita-nfc up 0
  akita-nfc list
  akita-nfc poll 0 10        # prints target protocols/sens_res/sel_res/nfcid1
  akita-nfc ndef 0 10        # Type-2 read + NDEF URI/Text parse
  akita-nfc down 0
  ```

  It uses raw `NETLINK_GENERIC` (family `nfc`) and the kernel uapi headers;
  it never sends `NFC_CMD_FW_DOWNLOAD`. This raw tool is for bring-up/debug
  and conflicts with `neard` polling; for normal use use `neard`/`nfctool`.
- Standard Linux (headless or desktop):
  - `systemctl status neard`; `/usr/bin/nfctool -l` lists `nfc0`.
  - Apps use the system D-Bus `org.neard` API (`/org/neard/nfc0` adapter,
    `/org/neard/nfc0/tag*`, `/org/neard/nfc0/tag*/record*`); a manual scan
    is `busctl --system call org.neard /org/neard/nfc0 org.neard.Adapter
    StartPollLoop s Initiator` (or stop the service and use `nfctool -p`).
  - `nfctool -d nfc0 -1/-0` powers the controller; never `nfctool -w`.
- Plasma Mobile: as of 2026-08 KDE has `nfc-integration` (Volker Krause):
  `neardevil` (kded module: registers NDEF/handover agents with neard,
  notifications/actions for URLs/Text/vCard/Wi-Fi/Bluetooth tags) plus a
  Plasma applet for NFC power/polling. It requires Qt6 `NFC` built against
  the `neard` backend, KF6 (`BluezQt`, `Contacts`,
  `NetworkManagerQt`, ...) and Plasma. This root currently has **no
  desktop/Plasma/KDE/Qt6**, so those components are not installed; once
  Plasma Mobile is installed, build `nfc-integration` against this running
  `neard` service (source: `invent.kde.org/vkrause/nfc-integration`,
  README notes it is early prototype code). Do not install a full DE merely
  for NFC; headless apps/tools work with `neard` now.
- `akita-nfc ndef` is currently Type-2 focused; Type 4/ISO-DEP NDEF and Felica /
  ISO15693 content use `neard`/`nfctool` (installed from the `akita-hwe/neard`
  fork with the empty-NDEF Type 4 fix). Never run `nfctool -w`.
- `rfkill block nfc` blocks power-up (verified: `Operation not possible
  due to RF-kill`); unblocking allows it again.

## Open items

- Standard Linux stack: `neard` 0.20 + `nfctool` are installed and
  `neard.service` is enabled; `akita-nfc` remains the small bring-up tool.
- NDEF write and tag types beyond Type 2 NFC-A/MIFARE (Type 4/ISO-DEP,
  Felica, ISO15693, etc.) untested; read-only NDEF URI/Text on Type 2 is
  verified.
- Suspend/resume with NFC, battery impact of leaving the PMU clock consumer
  loaded, and card-emulation/target mode not tested.
- Commits: the NFC DT change is pushed on `origin/main` as `92e725d1f`
  (fork main at `574f9966e`); kernel config was already in
  `config/common.config`; docs updated in `docs/STATE.md`.
