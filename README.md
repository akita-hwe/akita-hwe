<!-- SPDX-License-Identifier: MIT -->
# !! AI SLOP WARNING !!
# Akita HWE

Akita HWE is distro-neutral Linux support for the Google Pixel 8a (`akita`,
Tensor G3 / zuma). It provides the phone-specific pieces: a kernel config
fragment and board overlay, an initramfs with a fail-closed storage guard and
USB networking/SSH, slot boot images (slot A or B) with the AVB footers the
unlocked bootloader wants, a userspace support layer for any Linux root, and
builders for Arch Linux ARM, Fedora aarch64 or your own rootfs.

There is no desktop, no shell, no project-run package repository and no
distribution lock-in. The initramfs hands over to whatever Linux is installed
on `userdata`, or (optionally) mounts a PC-side root over NFS.

## Choose how to run Linux

| Path | Default? | What gets written | Guide |
| --- | --- | --- | --- |
| **PC-side root over NFS** | **yes** (`tools/install-phone` default) | slot B's five boot images only; `userdata` untouched; stock Android on slot A stays intact | [docs/ROOT-ON-PC.md](docs/ROOT-ON-PC.md) |
| **Install on `userdata`** | opt-in (`--target userdata` / `AKITA_TARGET=userdata`) | slot A's five boot images by default (replacing stock Android) + `userdata` (erases it); `--slot b` installs beside Android on slot B | [docs/INSTALL.md](docs/INSTALL.md) |

`tools/install-phone` never writes `userdata` unless you explicitly ask for
it: select the NFS or userdata target with `--target nfs|userdata` or the
`AKITA_TARGET` environment variable. The target slot defaults to **A for a
userdata install** (replacing stock Android) and **B for the NFS target**
(keeping Android on A intact); override it with `--slot a|b` or
`AKITA_SLOT=a|b`. Both targets use the same boot images and device support;
only the root filesystem location differs.

## What you need

- A Pixel 8a with an unlocked bootloader. The NFS target leaves stock
  Android on slot A (and its data) intact. A userdata install replaces
  slot A's boot images by default and erases `userdata`; keep your factory
  image for the way back if you replace Android.
- A Linux build machine (x86_64 is fine) with Docker, `curl`, `gpg`,
  `e2fsprogs`, `lz4`, `cpio`, `zstd`; on x86_64 also aarch64 emulation
  (`qemu-user-static-binfmt`) for the arm64 package/neard build container.
- A Linux kernel tree that already carries the Pixel 8a board file
  (`arch/arm64/boot/dts/exynos/google/zuma-akita.dts`, built into
  `zuma-akita.dtb`) and its drivers. The kit configures and builds a kernel;
  it does not patch one. `tools/fetch-kernel` fetches the tree named in
  `kernel.lock` (the akita-hwe fork's `main`, or an exact commit if one is
  pinned); see [docs/KERNEL.md](docs/KERNEL.md).
- An aarch64 compiler for `reboot-to` and the initramfs:
  `aarch64-linux-gnu-gcc` on a cross build machine.
- `fastboot` for flashing. The NFS target also needs a PC NFS server
  (`nfs-kernel-server` or `nfs-utils`) and `sudo` on the PC.

## Quick start: PC root over NFS (default)

```sh
# 1. Kernel, device trees and modules
tools/fetch-kernel                      # or point --kernel-dir at your tree
tools/build-kernel --kernel-dir work/kernel-src

# 2. Pinned AOSP boot-image scripts (needed to pack the images)
tools/fetch-boot-tools

# 3. Build the PC root image, the NFS-root initramfs and the boot images.
#    --owner-image provisions private firmware + sensor registry and merges
#    the battery gauge model into the boot DTB.
tools/install-phone --target nfs --build-rootfs --distro alarm \
  --owner-image /path/to/image-akita-...zip

# Add --ssh-key ~/.ssh/id_ed25519.pub if you have no default SSH key.
# With the phone in fastboot, the build ends with a read-only flash plan;
# nothing has been written to the phone yet.

# 4. Write slot B (never userdata), set it active, reboot and start serving
tools/install-phone --write --activate --reboot
```

The installer refuses an NFS install if the initramfs has no NFS root baked
in. The default NFS target uses slot B, so `--target nfs` can be omitted;
`--yes` skips the codename prompt for scripted runs, and `tools/flash-slot-b`
is the lower-level flasher it calls.

The default PC mount is `out/pc-root/mnt`; override with `--mount DIR` and
`--host-ip IP`. With `--reboot`, `tools/boot-slot-b` starts
`tools/root-on-pc serve` while the phone boots. You can also use those tools
directly: turn the phone off and run `sudo tools/root-on-pc stop` when done.

See [docs/ROOT-ON-PC.md](docs/ROOT-ON-PC.md) and the full walkthrough
[docs/ARCH-NO-USERDATA.md](docs/ARCH-NO-USERDATA.md).

## Install on userdata (opt-in)

Installing on the phone itself erases `userdata` and replaces stock Android's
boot images on **slot A by default**. Select it explicitly with
`--target userdata` or `AKITA_TARGET=userdata`; pass `--slot b` (or
`AKITA_SLOT=b`) to install beside Android on slot B instead:

```sh
# 1. Kernel, device trees and modules
tools/fetch-kernel                      # or point --kernel-dir at your tree
tools/build-kernel --kernel-dir work/kernel-src

# 2. Boot-image tools and the normal (userdata) initramfs
tools/fetch-boot-tools
tools/build-initramfs

# 3. Pack the boot images. The owner image merges the private battery gauge
#    model into the DTB (needed for real temperature + charger guard).
tools/build-images --owner-image /path/to/image-akita-...zip

# 4. Build the root image. Arch Linux ARM is the default; the owner image
#    provisions private firmware + sensor registry automatically.
#    Add `--ssh-key ~/.ssh/id_ed25519.pub` if you have no default SSH key.
tools/build-rootfs --distro alarm --owner-image /path/to/image-akita-...zip

# Optional: put the owner's answers (user, password hash, host name, SSH key)
# in a copy of the image before flashing.
tools/write-firstboot out/rootfs/akita-rootfs-alarm-*.img.zst firstboot.conf

# 5. Read the plan first (with the phone in fastboot; writes nothing)
tools/install-phone --target userdata --images out/kernel/images \
  --root-image out/rootfs/akita-rootfs-alarm-*.img.zst --dry-run

# 6. Write slot A and userdata, then boot (add --slot b for slot B)
tools/install-phone --target userdata --images out/kernel/images \
  --root-image out/rootfs/akita-rootfs-alarm-*.img.zst \
  --write --activate --reboot
```

The build steps can also be driven through the installer:

```sh
AKITA_TARGET=userdata tools/install-phone --build-initramfs --build-images \
  --build-rootfs --distro alarm --ssh-key ~/.ssh/id_ed25519.pub \
  --owner-image /path/to/image-akita-...zip
```

Add `--write --activate --reboot` to actually flash. The installer refuses a
`userdata` install if the initramfs still has an NFS root baked in; pass
`--build-initramfs` (or rebuild it with `tools/build-initramfs`) to get the
normal one.

After the first boot the phone answers on the USB link at `172.16.42.1`:

```sh
ssh root@172.16.42.1
```

Root has the public key from `tools/build-rootfs`; its password is locked.
Create your day-to-day account from there, or use `tools/write-firstboot`
(see [docs/INSTALL.md](docs/INSTALL.md)).

If the kernel build is somewhere else, pass `--kernel-out DIR` or set
`KERNEL_OUT` (for example when reusing an existing build directory). No
host-specific or drive-specific paths are assumed.

## Supported userspace bases

| Base | How | Notes |
| --- | --- | --- |
| Arch Linux ARM | `--distro alarm` | Verified base tarball plus official `python-gobject`/`f2fs-tools`, BlueZ + PipeWire/WirePlumber audio, and the `akita-hwe/neard` fork + `nfctool` built automatically; systemd, OpenSSH, base tools. |
| Fedora aarch64 | `--distro fedora --fedora-release 41` | Minimal `dnf --installroot` system with systemd, NetworkManager, sshd, `i2c-tools`, `bluez`, PipeWire/WirePlumber audio, `python3-gobject`, `f2fs-tools`, `neard` + `neard-tools`. `--owner-image` provisions private firmware + sensor registry the same as Arch. No desktop. |
| Your own rootfs | `--rootfs PATH` | A directory or `.tar[.gz|.xz|.zst]`. The tree must bring its own init and userspace; the kit adds the phone support and the kernel modules. |

The device units need systemd (udev, logind, networkd/NetworkManager). A
non-systemd root boots, but its own init system has to use the udev rules and
start `akita-usb-rescue` itself.

## Layout

| Path | What |
| --- | --- |
| `device.conf` | The phone's values: codename, DTB, partition list, storage-guard allowlist, AVB sizes, panel size |
| `config/` | Kernel option fragments merged on top of arm64 `defconfig` |
| `overlays/` | The board DTBO source and optional bring-up overlays |
| `initramfs/init` | The shared init: storage guard, USB gadget, SSH, handover to `userdata` or NFS |
| `userspace/` | Everything installed into the root: units, rules, drop-ins, scripts |
| `tools/` | Kernel, initramfs, image, rootfs, install, PC-root and flash tools |
| `distro/` | The Arch Linux ARM, Fedora and custom-rootfs adapters |
| `docs/` | Install, PC-root, device, hardware and safety notes |
| `tests/` | Offline tests for the tools and scripts (`tests/all`) |

The related source forks live in the `akita-hwe` org: `ModemManager`,
`exynos-modem`, `libcamera` and `neard`. They are not vendored in this
repository.

## Main tools

| Tool | What it does |
| --- | --- |
| `tools/install-phone` | One-command installer: default PC/NFS target (slot B); opt-in userdata target (`--target userdata` / `AKITA_TARGET=userdata`, slot A by default, `--slot b` for slot B) |
| `tools/build-kernel` | Build the kernel, DTB and modules tarball from a kernel tree |
| `tools/build-initramfs` | Pack the Alpine initramfs (normal userdata boot; `--nfsroot` for NFS) |
| `tools/build-images` | Pack the five boot images with AVB footers |
| `tools/build-rootfs` | Build an Arch/Fedora/custom ext4 root image |
| `tools/flash-slot-b` | Low-level fastboot writer: target slot's images (slot B default without `--rootfs`, slot A default with `--rootfs`) and, with `--rootfs`, `userdata` |
| `tools/root-on-pc`, `tools/boot-slot-b` | PC-side NFS root build, serve/stop/status and boot helper |
| `tools/install-device-support` | Install `userspace/` support files into any Linux root |
| `tools/provision-owner-data` | Extract the owner's private firmware/sensor registry from their factory image |
| `tools/write-firstboot` | Put account/SSH/Wi-Fi answers into a root image before flashing |
| `tools/fetch-kernel`, `tools/fetch-boot-tools` | Fetch the pinned kernel tree / AOSP boot-image scripts |

## Documentation

| Document | What it covers |
| --- | --- |
| [docs/INSTALL.md](docs/INSTALL.md) | Full install walkthrough (userdata opt-in target and the shared build stages): kernel, initramfs, images, rootfs, owner data, first boot, updates |
| [docs/SAFETY.md](docs/SAFETY.md) | What the kit writes, the storage guard, backups, risky hardware work |
| [docs/ROOT-ON-PC.md](docs/ROOT-ON-PC.md) | Default PC-side NFS root tool reference |
| [docs/ARCH-NO-USERDATA.md](docs/ARCH-NO-USERDATA.md) | Complete Arch Linux ARM NFS-root walkthrough |
| [docs/KERNEL.md](docs/KERNEL.md) | What a kernel tree must provide and how to fetch/build it |
| [docs/DEVICE.md](docs/DEVICE.md) | `device.conf` keys and what the kit does and does not do |
| [docs/STATE.md](docs/STATE.md) | Current per-feature test status and verification notes |
| [docs/HARDWARE.md](docs/HARDWARE.md) | Hardware feature inventory derived from the board sources |
| [docs/MODEM.md](docs/MODEM.md) | S5300 modem architecture, CP boot, eSIM data, SIM PIN, NV backups |
| [docs/GNSS.md](docs/GNSS.md) | GNSS codeload + kepler-gnssd stack and GeoClue exposure |
| [docs/SENSORS.md](docs/SENSORS.md) | AoC sensor hub, sensor proxy and private registry provisioning |
| [docs/NFC.md](docs/NFC.md) | ST54L NFC bring-up and `neard`/`akita-nfc` |
| [docs/CAMERA.md](docs/CAMERA.md) | Camera bring-up: MIPI receiver, sensors, capture and app |
| [docs/CAMERA-HAL.md](docs/CAMERA-HAL.md) | Camera HAL/tuning research and offline stock-IQ notes |
| [docs/FINGERPRINT.md](docs/FINGERPRINT.md) | Fingerprint research, vendor stack and storage/RPMB gates |
| [userspace/README.md](userspace/README.md) | Every file installed into the Linux root and what it does |

## Safety

- Only the target slot's five boot partitions (`boot_*`, `init_boot_*`,
  `vendor_boot_*`, `vendor_kernel_boot_*`, `dtbo_*`) and, with
  `--target userdata`, `userdata` are ever written.
- `tools/install-phone` never writes `userdata` unless `--target userdata`
  (or `AKITA_TARGET=userdata`) is given explicitly. The default NFS target
  writes slot B only and keeps stock Android on slot A untouched. A userdata
  install defaults to slot A (replacing stock Android); `--slot b` keeps it
  on slot B.
- `userdata` holds irreplaceable per-phone calibration data next to the root
  filesystem; the initramfs marks every Android partition read-only before
  anything else runs; only `userdata` and the running slot's boot images
  stay writable (NFS-root boots keep the whole UFS read-only).
- Read [docs/SAFETY.md](docs/SAFETY.md) before the first write, and keep an
  off-device backup of `efs`, `efs_backup`, `modem_userdata`, `persist`,
  `modem_a`, `modem_b`, `devinfo`, `trusty_persist` and `trusty_userdata`.
- Google's proprietary firmware, calibration, registry and vendor files are
  never shipped in the kit; they are extracted from the owner's own factory
  image (`--owner-image`) or kept private on the phone.

## Hardware status

The kit boots the selected slot from a mainline-style kernel, hands over to Linux on
`userdata` (or the PC-side NFS root), keeps the storage guard up, and offers
USB CDC-NCM networking/SSH, simple-framebuffer console, USB replug rescue,
Bluetooth address setup, s2idle suspend, display/GPU, AoC audio and sensors,
NFC, charging plus USB-C PD sink and USB2 host/OTG, GNSS, and the modem with
auto-booted eSIM LTE data and native ModemManager SIM PIN unlock. Camera
bring-up is in progress (RAW capture and preview work; stock-quality output
needs the vendor HAL/ISP). Fingerprint is not enabled; the owner declined the
RPMB/`storageproxyd` step. Wireless charging and 5G/NR are unsupported or
untested.

See [docs/STATE.md](docs/STATE.md) for per-feature verification status,
[docs/HARDWARE.md](docs/HARDWARE.md) for the source-derived inventory and
[docs/DEVICE.md](docs/DEVICE.md) for configured values and limits.

## Licence

MIT, except where a file says otherwise. The kernel is GPL-2.0 and fetched
separately from the fork; its display work is PR #330 by DarekM (aninmucek)
and its zuma AoC work is PR #313 by Lef, W4HO and Magnus Eickhoff, with
authorship preserved. The kit's own additions are Copyright (c) 2026 mgytr.
Parts of this kit are derived from Omamobile, Copyright (c) 2026 Derek Ross
and Omamobile contributors, under the MIT License; see [NOTICE](NOTICE) and
[LICENSE](LICENSE). The AOSP boot-image scripts fetched by
`tools/fetch-boot-tools` are Apache-2.0 and are never committed. Google's
proprietary firmware is not in this repository; extract it from your own
factory image.
