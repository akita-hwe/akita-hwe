<!-- SPDX-License-Identifier: MIT -->

# Modem (Samsung S5300) on the Pixel 8a

Status as of 2026-12-26: the modem, the owner's new data eSIM and IPv4
CLAT are integrated into the kit and boot automatically (see the 2026-12-25
and 2026-12-26 updates below). The physical SIM's PIN is now unlocked through
a native ModemManager SIT `SIM_VERIFY_PIN1` operation (owner-verified
2026-12-26); calls/SMS remain untested and nothing was called or texted.


## Update 2026-12-25: neutral boot integration + working eSIM data + CLAT

The modem stack is now wired into boot and the owner's **new data eSIM**
(activated in Android 2026-12-25) works end to end in Arch Linux:

- **Neutral paths and boot units:** the private root bring-up lives under
  `/usr/lib/akita-vendor/` (profile and `akita-vendor-chroot`,
  `akita-modem-cp`, `akita-modem-nv-overlay`), `/etc/akita/modem-nv.sha256`,
  `/var/lib/akita-vendor/modem/` and `/run/akita-modem/`. The obsolete
  alternate sit daemon package was removed. `akita-modem-oem.service` starts
  the open-source `exynos-modem` daemon (OEM/GEMS channels, see below) before
  `akita-modem.service`, which loads `phy_zuma_pcie`,
  `pcie_gs201_cp allow_hw=1`, `shm_ipc`, `cpif`, writes the bootloader
  `cdt_hwid` (via `/usr/bin/akita-modem-cdt`) and runs the private
  vendor-chroot modem profile; `akita-modem-online.service` waits for CP
  ONLINE and gates ModemManager (ModemManager drop-in
  `20-akita-modem-order.conf`).
- **OEM/GEMS channel (needed for stable data):** the CP streams UECAP
  config and userspace logs over `/dev/oem_ipc1`, radio-ext indications over
  `/dev/oem_ipc0` and GIPC temperature/stats over `/dev/oem_ipc3`. With
  nobody reading those channels, `cpif` logged `oem_ipc1 is not opened`, the
  CP's LTE-RRC queue could overflow (`PAL_QUEUE_FULL`), and mobile data
  stalled or the network implicitly detached the UE (3GPP cause 10 / CP
  dropped data call) every 1–6 minutes. `akita-modem-oem.service` runs
  `/usr/local/sbin/exynos-modem --boot-dev none --rfs-dev none` on those
  three nodes; it serves the owner's UECAP `*.binarypb` files from
  `/usr/share/samsung-sit/uecapconfig` (also symlinked at
  `/vendor/firmware/uecapconfig`; extracted privately from the owner's
  `vendor.img`, never shipped), acknowledges the CP's file/property traffic
  and spools CP-written files under `/var/lib/exynos-modem`. The daemon is
  built from the `exynos-modem` workspace (`akita-hwe/exynos-modem` fork,
  branch `sd-libsamsung-sit`; GPL-2.0-or-later, based on commit `eba1e23`):
  it uses `poll()` on the vendor cpif chardev and keeps the port
  open when `read()` returns 0. Without it, cpif `read()` returns 0 after its
  100 ms timeout, so the daemon closes/reopens the port every second, drops
  requests and floods the kernel log with `NO data in RXQ`; with the patch the
  channel stays open and the kernel log is quiet. The unit is ordered before
  `akita-modem.service` so the channels are already draining when `cbd` boots
  the CP, and it is enabled only when the private chroot, `/etc/akita/modem-nv.sha256`,
  `/usr/local/sbin/exynos-modem` and the UECAP directory are present.
- **NV hashes:** activating the eSIM in Android changed `efs`, `efs_backup`,
  `persist` and `modem_userdata`; the live read-only hashes (with unchanged
  `modem_a`/`modem_b`) were written to `/etc/akita/modem-nv.sha256`. Never
  write the partitions.
- **eSIM data:** the eSIM is stack 1 (`modem1` / `/dev/umts_ipc1`) and
  registers LTE roaming on its `rmnet` bearer. The NetworkManager connection
  is local operator configuration (the eSIM stack's interface and the
  carrier's APN; the kit scripts do not hardcode APN/interface/address/prefix).
  Keep
  `gsm.initial-eps-bearer-configure` off (do not enable initial EPS bearer
  configuration on this NM version): enabling it made MM power-cycle the
  modem and time out restoring radio power. With the OEM/GEMS channel
  answered, a clean boot served the wildcard, operator-specific and common
  UECAP config files to the CP and brought the bearer up automatically.
- **Stability check (2026-12-25):** with the OEM/GEMS daemon serving the
  CP, a 10.7-minute monitor loop (30 probes about 21 s apart) kept
  `umts_ipc1` connected with IPv6 ping 1/1 and IPv4 `HTTP 204` through
  `clat` on every probe; ModemManager logged no cause-10 detach and no CP
  data-call drop, and `cpif` logged no unopened OEM channel or queue errors.
  Before GEMS was answered, boots dropped the data call every 55–376 s.
  The persistent ordering (`akita-modem-oem.service` before
  `akita-modem.service`, enabled) was validated on a full clean reboot
  2026-12-25: `exynos-modem` opened `/dev/oem_ipc{0,1,3}` before the CP
  booted, served the UECAP files, ModemManager connected the eSIM and
  `akita-modem-clat` brought CLAT up on `rmnet16`.
- **IPv4 via 464XLAT CLAT:** the eSIM bearer is IPv6-only. `akita-modem-clat`
  (runtime discovery of the `rmnet*` device, NAT64 prefix, DNS and interface;
  no hardcoded carrier/prefix) starts `clatd` + `tayga` when an IPv6-only
  bearer appears and pins `clat` to `192.0.0.1/32`. Verified 2026-12-25:
  native IPv6 ping/HTTPS works, and IPv4 `curl --interface clat
  http://cp.cloudflare.com` returns `204`; IPv4 DNS via `clat` succeeds.
  Dependencies installed in the root: `clatd` and `tayga` (Debian arm64
  packages, licenses under `/usr/share/licenses/{clatd,tayga}`) plus Arch
  `perl-net-ip`; `ndisc6`/`rdisc6` is optional for PREF64.
- **Boot registration fix (2026-12-26):** `akita-modem-online.service` now
  waits up to 240 s (cold CP boot on NFS root can exceed 120 s), and
  `ModemManager.service` requires it (`Requires=`), so MM never starts before
  the CP is ONLINE. `wait_for()` holds `/dev/umts_boot0` open for the whole
  wait instead of opening/closing it every 0.25 s; the old poll storm logged
  `cpif: bootdump_open/release` continuously and over the NFS root could
  stall the USB link. The MM drop-in's udev net trigger is limited to
  `--sysname-match=rmnet*`; triggering all of `net` also re-ran `usb0` and
  could stall an NFS root on the USB gadget. Verified by a clean reboot:
  CP ONLINE at ~62 s with no bootdump storm, both S5300 modems registered,
  eSIM auto-connected on `umts_ipc1`, CLAT up, IPv6 ping working, and no
  manual restart.
- **Native SIM PIN unlock (2026-12-26):** the Samsung SIT plugin now implements
  SIM `SendPin` over SIT `SIM_VERIFY_PIN1` (0x0201), using the USIM
  application's AID and the same 38-byte layout as `akita-sit-pin`. No PIN
  retry is done by the plugin; a rejection maps to ModemManager's
  `INCORRECT_PASSWORD`, and invalid PIN lengths are rejected locally before
  touching the CP. `mmcli -i 0 --pin=<PIN>` (physical SIM is SIM/0 under
  `modem0`; eSIM is SIM/1) moves `modem0` from `locked` to `disabled` ->
  `enabled`, and the core lock-info refresh reinitialises it. Owner-verified
  on 2026-12-26: modem0 registered roaming (packet attached); the
  invalid-format test left the PIN retries unchanged (3). The earlier
  standalone `akita-sit-pin` helper is no longer installed; the PM-driven
  ModemManager path is the supported one. The PIN work is in the forks
  `akita-hwe/ModemManager` and `akita-hwe/exynos-modem` (branch
  `sd-libsamsung-sit`).
- **NV state (2026-12-26):** booting stock Android for the USB3 cable test
  and a later accidental slot-A boot changed `efs`, `efs_backup`,
  `modem_userdata` and `persist`; the current read-only snapshot is kept
  privately outside the kit (all 9 partitions, mode 600; an earlier snapshot
  is retained too) and `/etc/akita/modem-nv.sha256` matches the live
  read-only partitions (`modem_a`/`modem_b` unchanged).
- **Still untested/blocked:** 5G/NR is untested, and calls/SMS remain untested
  per owner instruction. Physical SIM stack 0 unlocks through the native
  ModemManager PIN path above and registers roaming; no NetworkManager profile
  is configured for it. Sections below preserve the earlier bring-up history.

### Fresh-root provisioning for mobile data

All owner/vendor data stays private on the PC/root and is never committed to
the kit:

1. **Vendor chroot:** extract the owner's factory `vendor.img` with the
   `modem` profile (stock `cbd`/`rfsd` + bionic libs) into the private
   `/usr/lib/akita-vendor/` tree (`akita-vendor-chroot` profile). Keep
   `/etc/akita/modem-nv.sha256` in sync with live read-only NV checksums
   (refresh after any stock Android boot; never write the NV partitions).
2. **Carrier and UECAP configs:** extract `/firmware/carrierconfig` and
   `/firmware/uecapconfig` from the owner's `vendor.img` (private) to
   `/usr/share/samsung-sit/{carrierconfig,uecapconfig}` (root:root, dirs
   0755/files 0644), then link both under `/vendor/firmware/` (the udev rule
   points ModemManager at `/vendor/firmware/carrierconfig`, and the chroot's
   rfsd serves the same files to the CP). For example:
   `debugfs -R 'rdump /firmware/uecapconfig /tmp/uecap' stuff/vendor.img`
   and `debugfs -R 'rdump /firmware/carrierconfig /tmp/carrier' stuff/vendor.img`,
   then copy each `.../.` into place.
3. **`exynos-modem` daemon:** build from the `akita-hwe/exynos-modem` fork
   (branch `sd-libsamsung-sit`, GPL-2.0-or-later), and install
   `/usr/local/sbin/exynos-modem` (0755 root:root). On an
   x86_64 host, add the `aarch64-unknown-linux-gnu` rustup target and link
   with `aarch64-linux-gnu-gcc --sysroot=<root> -L<root>/usr/lib -L<root>/lib
   -Wl,-rpath-link,<root>/usr/lib` (so it binds the target's glibc), or build
   natively on the phone:
   `cargo build --release -p exynos-modem --target aarch64-unknown-linux-gnu`.
4. **CLAT tools:** install `clatd` (2.1.0), `tayga` (0.9.2), Perl
   `Net::IP` and optionally `ndisc6`/`rdisc6`; the kernel needs `tun`.
5. **Services/config:** `tools/install-device-support` installs the units,
   the udev rule that tags the cpif SIT ports/rmnet data ports (and sets
   `ID_MM_SIT_CARRIER_CONFIG_DIRECTORY=/vendor/firmware/carrierconfig`), and
   the ModemManager drop-ins (clear the container condition, reload/trigger
   udev for the virtual cpif/net devices, order after the CP is ONLINE). It
   enables `akita-modem-oem.service` when `exynos-modem` + UECAP dir are
   present (it warns and leaves GEMS unanswered otherwise), plus
   `akita-modem.service`, `akita-modem-online.service`,
   `akita-modem-clat.service` and ModemManager. The operator's carrier
   connection profile belongs in NetworkManager on the root, not in the kit.

## What is verified

- **Kernel modem link** (`out/kernel-audio/images`, release
  `7.3.0-rc6-akita-g7614a2c5b6a3`, branch `akita-modem`): `pcie_0` at
  `0x12100000`, two-lane zuma PHY, stock akita control lines, boot
  config/control lines verified.
- With the debugfs bring-up sequence (`cp_on` → `link_up` → `atu` → `id` →
  `cp_off` → `pda_off`) the link trained **Gen1 x1** and read endpoint
  **`144d:a5a5` (Samsung S5300)**, class 0. Afterwards all 11 control lines
  were 0, PERST# asserted, PHY isolated, no faults, no UFS errors.
- **CP firmware boot**: `cbd` (via the vendor-chroot profile built
  from the owner's `vendor.img`) booted the S5300 to `ONLINE`; `rfsd` serves
  its NV from verified RAM copies. The link later moved to Gen3 x2.
- **CPIF** creates `/dev/umts_ipc0`, `/dev/umts_ipc1`, `/dev/umts_rfs0`,
  `/dev/umts_boot0`, `rmnet0..29`, `oem_ipc0..7`, etc. `modem_state` is
  `ONLINE`; `sim/ds_detect` is 2 (DSDS).
- **PIN unlock (initial bring-up)**: the earlier standalone `akita-sit-pin`
  helper sent SIT `SIM_VERIFY_PIN1` (0x0201) to `/dev/umts_ipc0` with the
  USIM AID; the hidden PIN entry returned `PIN accepted`, and
  `GET_SIM_STATUS` then showed the physical SIM as `ready`. The supported
  path is now ModemManager's native SIT `SIM_VERIFY_PIN1` (see the 2026-12-26
  update above); the standalone helper was removed. The card's PIN lock is
  still enabled, so unlocking is required after every CP boot until disabled
  elsewhere.
- **ModemManager fork**: the pixel-mainline ModemManager (1.25.95, commit
  `bb0686d`, built with the two `8a_direct_rendering` cpif patches) is built
  and installed. It finds both cpif stacks via udev and creates two S5300
  modems (`modem0` physical on `umts_ipc0`, `modem1` eSIM on
  `umts_ipc1`), loads both SIMs, sends the boot-config batch
  (`SET_AP_SYSTEM_TIME`, `DEVICE_INFO`, `GET_IMEISV`/`OEM_CONFIG`,
  `SET_MODEM_CONFIG`, `SET_RADIO_POWER`), carrier manifest and SIM reads.
  Startup sometimes shows no modems for 1–2 minutes (SIT command timeouts);
  waiting/restarting MM clears it.
- **Carrier config path fix (2026-12-23, key blocker resolved)**:
  ModemManager sends `CARRIER_CONFIG_MANIFEST` (0x4600) with the directory
  from udev `ID_MM_SIT_CARRIER_CONFIG_DIRECTORY`. That path is consumed by
  `rfsd` **inside the vendor chroot**, where the database is
  `/vendor/firmware/carrierconfig`, not `/usr/share/samsung-sit/carrierconfig`.
  The old rule made rfsd fail every manifest open (`RFS_OPEN ... Failed to
  open file ... No such file or directory`). Fixed in the installed root
  (the udev rule is in `userspace/udev/rules.d/`):
  - udev rule now sets `ID_MM_SIT_CARRIER_CONFIG_DIRECTORY="/vendor/firmware/carrierconfig"`;
  - host root has `/vendor/firmware/carrierconfig` →
    `/usr/share/samsung-sit/carrierconfig` symlink, so ModemManager can read
    `cfg.db` while the chroot's rfsd reads files at the sent path.
  After the fix, rfsd opens manifest/confseq files cleanly and the CP
  reports `OEM_IND_CARRIER_CONFIG_STATUS` (0x4601) `(status 0, cause 1)`.
- **Physical SIM registration (2026-12-23, fresh CP boot)**:
  `modem0` reached:

  ```
  state: registered
  power state: on
  access tech: lte
  signal quality: 88–89%
  operator id: <local operator MCC/MNC>
  operator name: <local operator>
  registration: roaming
  packet service state: attached
  carrier config: wildcard (143710b5df209a34a423b0e91010504eec92971c)
  ```

  The working sequence after the path fix also included setting the CP's
  NR mode to `0` (`SET_NR_MODE` 0x0748 payload `00`; it had been `02`),
  sending `SET_INITIAL_ATTACH_APN` (0x0603) with the operator's APN / IPv4v6,
  then restarting ModemManager with the fixed udev property. The restart
  resends boot config + carrier manifest with the correct directory and
  cycles the radio; registration lands shortly after `modem initialized`.
  Manual AT+CFUN radio cycles alone did not register before the manifest
  path fix.
- **Data bearer**: with `modem0` registered, created a bearer with the
  operator's APN, IPv4v6 and roaming allowed. The first connect
  attempt timed out on `SET_PREFERRED_DATA_MODEM` (0x0740) because the CP
  was busy applying the re-sent carrier manifest (~11 s response vs a
  shorter MM timeout); the next attempt succeeded. `Bearer/1` is
  **connected** on `rmnet1` with static IPv4 CGNAT `/32`, carrier DNS and
  MTU 1500 (IPv4v6 requested; no IPv6 configuration was returned).
  `rmnet1` had only IPv6 link-local; NetworkManager did not manage the
  bearer. After adding the bearer IPv4 `/32` and a host route via `rmnet1`,
  a UDP DNS query to the carrier DNS server over `rmnet1` succeeded
  (`rcode=0`, 2 answers), verifying the mobile data path. An ICMP echo to
  1.1.1.1 through `rmnet1` got 0 replies (ICMP likely filtered/blocked on
  this roaming path). No calls/SMS were attempted.
- **Historical (old eSIM, superseded 2026-12-25):** the stock eSIM was
  expired (owner confirmed). It was visible as SIM state READY but did not
  register; the owner activated a new data eSIM on 2026-12-25, which now
  registers and passes data (see update above). The **physical SIM's
  operator** has no cfg.db manifest entry, so `wildcard` (`143710b5…`) is
  selected; the CP accepts it once the directory path is correct.

## Current state / next steps (2026-12-23, historical)

At the time of writing the phone was on the same boot (CP ONLINE, PIN
unlocked, ModemManager debug unit active, Bearer/1 connected on `rmnet1`,
DNS over mobile data verified). SSH had been slow/flaky earlier but worked
for the final checks. Any suspend or reboot discards the CP's RAM NV state
and requires a fresh CP boot + PIN unlock.

Next steps: kit integration (no calls/SMS; ICMP ping attempt already made):

1. If the same boot is still alive, no further data test is needed; the
   bearer is connected and DNS works.
2. If rebooted:
   - check `showmount -e localhost` / the PC root mount;
   - load `phy_zuma_pcie`, `pcie_gs201_cp allow_hw=1`, `shm_ipc`, `cpif`;
   - start the vendor-chroot CP unit, wait for `modem_state` = `ONLINE`;
   - unlock the physical SIM with `mmcli -i 0 --pin=<PIN>` (the current
     native ModemManager path; the earlier `akita-sit-pin` helper is gone) —
     do not retry a rejection;
   - make sure the udev rule still points to
     `/vendor/firmware/carrierconfig` and the host-root symlink exists;
   - optionally ensure NR mode 0 while MM is stopped
     (`mm-sit-tool --no-proxy -d /dev/umts_ipc0 payload 0x0748 00`) and
     initial attach APN from the local operator profile / IPv4v6;
   - start ModemManager debug unit (`mm-debug`) and wait 1–2 min; restart
     if `mmcli -L` stays empty or registration is stuck;
   - verify `modem0` registered roaming on LTE, then create/connect a
     bearer with the operator APN, IPv4v6 and roaming allowed (retry once if
     `SET_PREFERRED_DATA_MODEM` times out), configure `rmnet1`; verify with
     a DNS query (ICMP may be filtered).
3. After verification: wire the udev path/symlink and modem bring-up into
   the kit (neutral naming), clean temporary units, and update docs. The
   `akita-modem` kernel commits are already pushed to the fork `main`.

## Kernel changes

Branch `akita-modem` in `work/kernel-src`, two commits on top of sound/
display `279d2d082`, pushed to the fork `main` as `7614a2c5b6a3`:

- `4aaaa9541` **PCI: gs201-cp: support zuma's modem link and its two-lane PHY**
  - adds `google,zuma-pcie-cp` (zuma-family controller steps in
    `pcie-gs201-cp.c`) and `google,zuma-pcie-gen3x2-phy` (existing channel-0
    two-lane PHY ops in `phy-zuma-pcie.c`);
  - Zuma's stock `pcie_0` has the same registers, IRQs, PMU bit (`0x3ec4`)
    and host-programmed iATU as zumapro.
- `7614a2c5b` **arm64: dts: exynos: google: zuma-akita: add the S5300 modem
  link and CPIF nodes**
  - new `arch/arm64/boot/dts/exynos/google/zuma-akita-modem.dtsi` included
    by `zuma-akita.dts`; stock akita values from the board's vendor DT:
    - `&soc` `pcie_0` (elbi/dbi/config, ranges, ctrl+msi IRQs, pinctrl
      `active`, reset `gph0-0`, PMU `0x3ec4`, 2 lanes) and `pcie_0_phy`;
    - modem child node under `pcie_0` (control gpios: gph1-0/2/7/1,
      gpa0-2, gph0-2/3, gpa0-1, gpa6-4/5, gpa7-0; memory regions
      `cp_rmem`, `cp_msi_rmem`, `cp_rmem_1`). **The modem child must stay
      `disabled`** so `pcie-gs201-cp` leaves the lines to CPIF;
    - `cp-shmem` and `cpif` nodes (AK3 link attrs `0x37c8`, uncached IPC/
      packet regions/no IOCC, same iodevs as tegu);
    - pinctrl groups for `pcie0_perst`/`clkreq` and CP2AP float/wakeup;
    - labels on the three zuma reserved cp memory nodes in `zuma.dtsi`.
  - Earlier test build `g72d3dcd6ac01` had the modem child `okay` to let the
    link driver own lines for the debugfs link test; final base DT disables
    it for CPIF. If the debugfs link test is repeated, enable it via a
    temporary overlay/DT change.
- Modules are blacklisted by `/usr/lib/modprobe.d/akita-modem.conf`
  (`pcie_gs201_cp`, `shm_ipc`, `cpif`), so boot touches nothing until the
  start command loads them. `phy_zuma_pcie` is **not** blacklisted: the
  Wi-Fi PCIe controller uses the same PHY driver.
- These two commits are in the fork's `main` (`7614a2c5b6a3`, fast-forward
  from `279d2d082`), together with the audio PR series and display PR #330.
- After the DT cell-count bug (zuma `soc@0` is 1/1 address/size cells, not
  2/2), node resources must be 2-cell `reg` entries; otherwise the devices
  appear as `0.pcie`/`0.phy` with bogus resources.

## Firmware, chroot and NV safety

- **Vendor chroot** extracted from the owner's factory image
  (`stuff/image-akita-cp2a.260805.005.zip`, vendor fingerprint
  `google/akita/akita:17/CP2A.260805.005/15828068:user/release-keys`) with
  `extract-vendor-chroot -p modem`. It contains stock `cbd`, `rfsd`,
  Android linker/bionic, `fstab.modem`, init scripts and carrier configs.
  Source output: `work/vendor-chroot-modem/` (root + MANIFEST + SOURCE,
  about 23 MB); installed under the root's vendor-chroot directory.
- **Property shim** built with host clang 23.1.7
  against a shallow AOSP `platform/bionic` tree (saved in
  `work/build-src/bionic/`) and the chroot's bionic libc/libdl — no NDK
  download was needed. Installed alongside the vendor chroot.
- **Carrier config DB** copied from the extracted vendor image to
  `/usr/share/samsung-sit/carrierconfig` (cfg.db + manifests + confseqs,
  root-owned, world-readable). The udev rule points ModemManager at
  `/vendor/firmware/carrierconfig`; `/vendor/firmware/carrierconfig` is a
  symlink to `/usr/share/samsung-sit/carrierconfig` on the phone root so
  both ModemManager (host side) and rfsd (inside the vendor chroot) can
  read it.
- **`cdt_hwid`**: the board id lives in `/proc/bootconfig` as
  `androidboot.cdt_hwid`; written on the phone into the vendor-state
  `props.conf` (mode 600, value never printed/copied to the PC). Without it
  `cbd` hangs the S5300 after INIT_END.
- **NV safety**: never write `efs`, `efs_backup`, `modem_userdata`,
  `persist`, `modem_a`, `modem_b`. The vendor-chroot profile copies them
  read-only into RAM, checks them against the root's `modem-nv.sha256`
  checksum file (from the owner's backup) and mounts loop images inside its
  private namespace; it powers the CP off before rfsd stops. Partitions
  remain `ro=1` and unmounted (storage guard).
- **Fresh verified read-only NV backup** (kept privately outside the kit;
  all 9 partitions: efs, efs_backup, modem_userdata, persist, modem_a,
  modem_b, devinfo, trusty_persist, trusty_userdata; hashes verified against
  the live phone). The CP refused the first start of this boot because
  `efs`, `efs_backup`, `modem_userdata`, `persist` differed from the Dec 22
  backup (likely a stock Android boot in the gap; `modem_a`/`modem_b`
  matched). The root's `modem-nv.sha256` now holds the new six
  NV/firmware sums. Both backups are private (IMEI/calibration); never
  share/commit. If stock Android is booted again, take a fresh read-only
  backup before modem work.

## Userspace stack

- **ModemManager fork** built natively on the phone (in `/tmp/build`,
  removed on reboot):
  - source: `work/build-src/ModemManager` (from
    `git.deusch.me/pixel-mainline/ModemManager` branch `sd-libsamsung-sit`,
    commit `bb0686d`, with the two patches
    `8a_direct_rendering/device/patches/mm-samsung-sit-{vendor-cpif,call-reload}.patch`
    applied);
  - `exynos-modem` Rust workspace at `eba1e23` built for
    `sit-tool`, `sit-proxy`, `exynos-modem`, `sit-client`, `samsung-sit-ffi`,
    `sit-lpa`; `libsamsung_sit_ffi.a`, header and `.pc` installed under
    `/usr`;
  - plugins installed under `/usr/lib/ModemManager`, including
    `libmm-plugin-samsung-sit.so`; built with `-Dmbim=false -Dqmi=false
    -Dqrtr=false -Dpolkit=no -Dsystemd_journal=false` etc. Existing stock
    `mbim/qmi` plugins emit harmless "undefined symbol" warnings.
- **Udev rule** `/etc/udev/rules.d/78-mm-samsung-sit-cpif.rules` tags
  `umts_ipc0/1` as `ID_MM_PORT_TYPE_SIT` with stack numbers and splits
  `rmnet0..15` (stack 0) / `rmnet16..29` (stack 1), and sets
  `ID_MM_SIT_CARRIER_CONFIG_DIRECTORY="/vendor/firmware/carrierconfig"`.
  (Work copy in `work/modem-research/patches/`.)
- **Systemd drop-in**
  `/etc/systemd/system/ModemManager.service.d/10-akita-modem.conf`: clears
  `ConditionVirtualization`, reloads udev rules and re-triggers
  `cpif`/`net` (virtual class devices need the trigger before MM opens its
  udev client). `30-akita-modem-radio-reset.conf` runs
  `akita-modem-radio-reset` (`mm-sit-tool --no-proxy -d /dev/umts_ipc0 radio
  off/on`) before the SIT ports open, clearing a stale Android CS attach for
  CS/CSFB calls and classic SMS; the script is a no-op if `mm-sit-tool` is
  absent.
- **Known MM fork quirks seen here**:
  - plugin does not consume `0x4601` carrier-status or `0x4602` SIM-info
    indications; it sends `0x4600` proactively during setup and connect;
  - no `SET_PS_SERVICE`/`ALLOW_DATA` (0x0710) or
    `SET_MOBILE_DATA_STATE` (0x0625) builder; `GET_PS_SERVICE` was already
    `1` on a fresh CP boot;
  - on bearer connect it may resend 0x4600, then `SET_PREFERRED_DATA_MODEM`
    (0x0740) with a short timeout while the CP is busy applying the
    manifest (~11 s), so the first connect attempt can time out; retrying
    works;
  - `mmcli -m 0 --list-bearers` returned "no actions specified" in this
    build; bearer paths are listed by `mmcli -m 0` under `Bearer`.
- **Alternate SIT daemon package** was also installed with its Python
  library and service, but should **not** be used while ModemManager runs.
  Its `sitd` service is not enabled; it failed/stopped. A systemd drop-in
  pointed it at `/dev/umts_ipc1` during eSIM experiments; remove/ignore it.
- **`akita-sit-pin` (removed)**: the earlier standalone helper at
  `/usr/local/bin/akita-sit-pin` read `GET_SIM_STATUS` (0x0200) on
  `/dev/umts_ipc0`, prompted a hidden PIN (4-8 digits), sent
  `SIM_VERIFY_PIN1` (0x0201) with the USIM AID, and printed only
  accepted/rejected. It was removed; use `mmcli -i 0 --pin=<PIN>` with
  ModemManager's native SIT path instead.
- **`gdbus-codegen`** is missing from the Arch ARM `glib2` package; a copy
  of host `/usr/bin/gdbus-codegen` + `/usr/share/glib-2.0/codegen` was
  installed into the root to run `meson setup`. `qemu-aarch64-static` was
  also copied to `/usr/bin` in the root for PC-side pacman via qemu-user
  (can be removed later).
- **Pacman on the NFS boot**: the phone sees NFS `frsize=1 MiB`, which makes
  pacman's free-space check reject an 11.5 GB transaction for a 942 MB
  install. Workaround used: run aarch64 pacman on the PC inside Docker with
  `qemu-aarch64-static` and the root bind-mounted; statfs sees the local
  ext4. Installed build packages: `rust`, `gcc`, `make`, `meson`, `ninja`,
  `pkgconf`, `libxslt`, `modemmanager`, `python3`.
- NetworkManager is installed; `mm-debug`/ModemManager were run by hand.
  NM did not configure the manually connected SIT bearer (`umts_ipc0`
  remained disconnected in NM); bearer setup on `rmnet1` was manual.
- Running ModemManager at DEBUG over the NFS root produces heavy journal
  traffic from periodic SIT indications and may contribute to sluggish SSH;
  stop debug logging when not diagnosing.

## Open fixes to carry into the kit

- The fixed `78-mm-samsung-sit-cpif.rules` is in `userspace/`; make sure
  fresh root provisioning creates the `/vendor/firmware/carrierconfig`
  symlink in the root/image so new installs get the correct carrier-config
  directory.
- Decide where NR mode 0 and the initial attach APN (the operator's APN, not
  hardcoded generally) belong — MM initial EPS bearer settings, a small SIT
  bring-up step, or a neutral kit hook.
- Consider a small ModemManager plugin/patch for the 0x4600→0x4601 wait
  and the `SET_PREFERRED_DATA_MODEM` timeout/retry.
- Configure the bearer on `rmnet1` (or add a NetworkManager profile) after
  the one-ping verification.

## Local bring-up files (not part of the kit)

| Path | Content |
| --- | --- |
| `docs/MODEM.md` | this record |
| `work/modem-research/` | research copies: protocol notes, scripts, logs, stock DT/DTBO excerpts, Google zuma PCIe source, patches; see `2026-12-23-session.md` |
| `work/kernel-src` (branch `akita-modem`) | kernel checkout; two modem commits now in fork `main` `7614a2c5b6a3` |
| `work/vendor-chroot-modem/` | extracted vendor chroot (not redistributable) |
| `work/build-src/` | `exynos-modem`, patched `ModemManager`, `bionic` headers |
| `out/kernel-audio/images` | final CPIF kernel images, release `7.3.0-rc6-akita-g7614a2c5b6a3` |
| `out/kernel-modem-link-images` | earlier link-test images `g72d3dcd6ac01` |
| `out/kernel-audio-279-images` | sound-only kernel backup images `g279d2d082573` |
| `out/akita-firmware` | owner's firmware staged for the root (Wi-Fi/Bluetooth/haptics/audio) |
| private NV backups (outside the kit) | verified read-only snapshots of the 9 NV partitions |
| the PC-side root image (`out/pc-root/akita-pc-root.img`, mounted at the kit's default `out/pc-root/mnt` or `--mount DIR`) | installed development root files |

At the moment of writing the phone was still on the same boot with the
modem registered and `Bearer/1` connected, but SSH was slow/flaky on both
USB and Wi-Fi and the authorized single ICMP ping had not been sent. If the
phone suspends/reboots, RAM NV copies are lost (no NV partition was written)
and the bring-up needs a fresh CP boot + PIN unlock.

## Credentials / constraints

- **Do not place calls or send SMS** (owner instruction, still active).
  Registration, one ICMP ping attempt and the DNS check were the authorized
  tests; do not send more traffic without asking.
- Never write NV partitions; never publish IMEI/IMSI/ICCID/EID/serial/
  `cdt_hwid`/vendor blobs.
- Credits: kernel modem plumbing was already in the upstream reference
  fork; `8a_direct_rendering` supplied the ModemManager patches and
  the diagnostic findings used locally; the kit additions (zuma PCie/PHY
  compat, akita modem DT) are Copyright (c) 2026 mgytr.
