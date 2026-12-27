<!-- SPDX-License-Identifier: MIT -->

# Installing a distribution on the Pixel 8a

This walks through what the tools do, in the order they do it. Read
[SAFETY.md](SAFETY.md) first. Everything runs on the build machine until the
final flash.

`tools/install-phone` defaults to the **PC-side NFS root** target, which
flashes slot B only and leaves `userdata` untouched (see
[ROOT-ON-PC.md](ROOT-ON-PC.md)). Installing a distribution on the phone's
`userdata` partition is opt-in: select it with `--target userdata` or
`AKITA_TARGET=userdata`. That target defaults to **slot A** (replacing stock
Android's boot images) and erases `userdata`; pass `--slot b` (or
`AKITA_SLOT=b`) to install beside Android on slot B instead. This page covers
the build stages and that opt-in `userdata` install.

## At a glance

| Stage | Tool | Output |
| --- | --- | --- |
| Kernel | `tools/fetch-kernel`, `tools/build-kernel` | `out/kernel/{Image,dtb,modules}` |
| Boot tools | `tools/fetch-boot-tools` | cached AOSP scripts in `~/.cache/akita/boot-tools` |
| Initramfs | `tools/build-initramfs` | `out/kernel/initramfs.cpio.lz4` (no NFS root unless `--nfsroot`) |
| Boot images | `tools/build-images` | `out/kernel/images/` |
| Root image | `tools/build-rootfs` | `out/rootfs/akita-rootfs-*.img.zst` |
| Flash | `tools/install-phone` | default: slot B only (NFS root); `--target userdata`: slot A (or `--slot b`) + `userdata`; never writes the phone without `--write` |

Target selection in `tools/install-phone` is `--target nfs|userdata` or the
`AKITA_TARGET` environment variable (`nfs` is the default; `userdata` must be
explicit). The slot defaults to A for `userdata` and B for `nfs`; override
with `--slot a|b` or `AKITA_SLOT=a|b`. One-command `userdata` form:

```sh
AKITA_TARGET=userdata tools/install-phone --build-initramfs --build-images \
  --build-rootfs --distro alarm --ssh-key ~/.ssh/id_ed25519.pub \
  --owner-image /path/to/image-akita-...zip
# then repeat with --write --activate --reboot (and --yes for scripts)
```

For the default NFS target, `tools/install-phone --build-rootfs ...` builds
the root image, NFS initramfs and boot images; see [ROOT-ON-PC.md](ROOT-ON-PC.md).

The individual stages below produce the same artifacts if you prefer to run
them one at a time. Pass `--kernel-out DIR` or set `KERNEL_OUT` if the kernel
build lives somewhere other than `out/kernel`.

## 1. The kernel

The kit does not carry a kernel tree. Point `--kernel-dir` at one that has
the Pixel 8a board source, its drivers and can build `zuma-akita.dtb`:

```sh
tools/fetch-kernel                 # tree from kernel.lock; work/kernel-src
tools/build-kernel --kernel-dir work/kernel-src
```

See [KERNEL.md](KERNEL.md) for what “kernel tree” means and which trees
work. Google's Android/GPL kernel from the factory image is not one of them.

Output in `out/kernel/`:

- `arch/arm64/boot/Image` and `arch/arm64/boot/dts/exynos/google/zuma-akita.dtb`
- `modules-<release>.tar.zst` (the root image gets these, or the kernel boots
  without its drivers)
- `include/config/kernel.release`

The fragments in `config/` are merged on top of arm64 `defconfig`. If you
need a driver the fragment leaves out, add a line to `config/akita.config`
and rebuild; do not edit a generated `.config`.

## 2. Boot tools and initramfs

```sh
tools/fetch-boot-tools        # mkbootimg, mkdtboimg, avbtool, test key
tools/build-initramfs         # Alpine + dropbear + e2fsprogs + reboot-to
```

`tools/fetch-boot-tools` pins each AOSP script by SHA-256 and caches it in
`~/.cache/akita/boot-tools`. `tools/build-initramfs` downloads Alpine's
minirootfs (pinned), adds the packages the init needs (including
`fbkeyboard` and the Goodix touchscreen + `uinput` modules), and packs the
shared init from `initramfs/init` with the storage-guard allowlist from
`device.conf`.

A plain `tools/build-initramfs` (no `--nfsroot`) produces the initramfs that
boots the Linux system on `userdata`. Passing `--nfsroot HOST:/PATH` (or
`AKITA_NFSROOT=HOST:/PATH`) bakes the PC NFS root into it; the default
`tools/install-phone` NFS target builds that through `tools/root-on-pc`. Do
not mix them: `tools/install-phone --target userdata` refuses an initramfs
that still has an NFS root.

The initramfs rescue shell is reachable over SSH at `root@172.16.42.1`. To
get an on-screen touch keyboard and interactive shell on the phone display,
SSH in and run:

```sh
akita-screen-shell          # start the touch keyboard on the phone display
akita-screen-shell stop     # stop it
```

The keyboard draws on the framebuffer and types into the shell on `tty1`.
`akita-screen-shell` also loads the MAX77759 charger (500 mA default input,
4.48 V / 2 A DTB battery limits, battery temperature + CPU/GPU thermal
guards), so the phone can be unplugged from the PC and charged from a wall
adapter while the initramfs stays up. Helpers on the phone:

- `bt` — show charger/battery/PD status and thermal zones
- `akita-charger [500|900]` — load the charger or reload it with a 500/900 mA
  default input limit (plain USB port fallback)
- `akita-pd` — load the mainline Type-C/PD stack (`tcpm`, `tcpci`,
  `tcpci_maxim`); with a wall charger this negotiates 5 V / 3 A or 9 V /
  2.2 A and the charger's input limit follows the PD contract
- `reboot-to bootloader` — reboot into fastboot from the rescue shell

The charger terminates at 300 mA with a 30 s top-off timer; the gauge shows
99 % while still charging and 100 % once the charger reports Full. The
installed root autoloads the charger, TCPC and MAX77759 GPIO cell at boot;
`akita-charger`/`akita-pd` remain initramfs control helpers.

For a rescue image without your build machine's SSH keys, add `--release`
and pass keys with `--ssh-key` (the root image builder does the same for the
installed system).

## 3. Boot images

```sh
tools/build-images --owner-image /path/to/image-akita-...zip
```

`--owner-image` is optional, but for charging it is important: it extracts
the battery pack's ModelGauge model (`maxim,fg-model` / `maxim,fg-params`)
from the owner's own factory `dtbo.img` and merges it into the board DTB in
this phone's boot image (private, never shipped). Without it the gauge's
temperature is stuck at 22.0 C and the charger's temperature guard cannot
be trusted. The default pack model is `atl-a1-1k`; pass
`--gauge-model cos-a1-2k|lwn-a1-4k|default-a1-0k` for a different pack.

The layout is the one `device.conf` describes: a kernel-only `boot.img`, an
`init_boot.img` carrying the OS version, `vendor_boot.img` with the command
line, `vendor_kernel_boot.img` with the DTB and the initramfs, and `dtbo.img`
with the board overlay. `boot` and `init_boot` get AVB hash footers sized to
their partitions; the unlocked bootloader accepts AOSP's test key.

`tools/build-images --dry-run` prints every command and writes nothing.

## 4. The root image

### Arch Linux ARM

```sh
tools/build-rootfs --distro alarm --ssh-key ~/.ssh/id_ed25519.pub \
  --owner-image /path/to/image-akita-...zip
```

It downloads Arch Linux ARM's official aarch64 tarball, checks it against
its MD5 file and detached signature by the project's build key, extracts the
base system, and then in an aarch64 container automatically:

- updates the base system and installs the runtime packages the kit's
  services use: `python-gobject` (for the sensor proxy's `gi`),
  `f2fs-tools` (`dump.f2fs` for reading calibration from `persist`), BlueZ
  (`bluez`, `bluez-utils`) and the PipeWire/WirePlumber audio stack
  (`pipewire`, `pipewire-audio`, `pipewire-pulse`, `wireplumber`, with
  `libfreeaptx`/`libldac` for optional A2DP codecs); the audio server stays
  per-user and is started by your desktop (or with `systemctl --user` on a
  headless session), not by a kit unit
- builds and installs `neard` 0.20 with `nfctool` from the
  `akita-hwe/neard` fork (v0.20 plus the empty-NDEF Type 4 fix; Arch Linux
  ARM does not package `neard`; the build is cached in
  `~/.cache/akita/alarm/support`)
- installs this kit's userspace support and the kernel modules
- if `--owner-image` is given, provisions the owner's private firmware and
  AoC sensor registry from that factory image; without it the image still
  boots, but AoC/audio firmware and sensor registry are missing

It locks every account and writes an ext4 image labelled `akita-root`.
Because the package/neard step runs an aarch64 container, an x86_64 build
machine needs aarch64 emulation (`qemu-user-static-binfmt` on Debian/Ubuntu;
`qemu-user-static` on Arch). After the first boot, add what you want:

```sh
pacman -Syu
pacman -S networkmanager i2c-tools sudo   # Wi-Fi, USB rescue (BlueZ/audio are in the image)
```

and a desktop of your choice. A base image has no Wi-Fi manager, so the
first boot is over USB. Sensor calibration is not installed: it stays on the
phone's `persist` partition and is read live, read-only, on each boot.

### Fedora aarch64

```sh
tools/build-rootfs --distro fedora --fedora-release 41 \
  --ssh-key ~/.ssh/id_ed25519.pub
```

It builds a minimal Fedora root with `dnf --installroot` inside an aarch64
Fedora container, then installs the same support. The container needs
aarch64 emulation on an x86 build machine (`qemu-user-static-binfmt`). The
package set is systemd, systemd-networkd, OpenSSH, NetworkManager,
`i2c-tools`, `bluez`, `e2fsprogs`, `python3-gobject`, `f2fs-tools`, `neard`,
`neard-tools` (for `nfctool`), `sudo` and the base utilities. No desktop.
`--owner-image` works the same as on Arch: private firmware and the AoC
sensor registry are provisioned in the same build. Fedora packages neard
0.19 + `neard-tools` (`nfctool`) rather than building Arch's 0.20 from
source, and the build writes the default-powered config when the package
does not ship it.

Fedora's toolchain expects SELinux. If the tree carries a policy, the image
is set to permissive and relabelled on the first boot; a real enforcing
policy needs policy modules for the kit's units, which this first pass does
not ship.

### Any other aarch64 rootfs

```sh
tools/build-rootfs --rootfs /path/to/rootfs-dir
# or
tools/build-rootfs --rootfs /path/to/rootfs.tar.zst
```

The tree must bring its own init, `/etc/passwd` and userspace. The kit adds
the device files, the kernel modules and an ext4 wrapper; it does not
configure the distribution. A btrfs or xfs image has to be exported to a
directory first, because the result is ext4.

### Owner data (private firmware, sensor registry)

Google's proprietary firmware and sensor registry are never shipped in the
kit. Pass the phone's own factory image (`image-akita-*.zip`) or `vendor.img`
to the image build, and it is provisioned automatically in the same command:

```sh
tools/build-rootfs --distro alarm --owner-image /path/to/image-akita-...zip
# or, for the default PC/NFS root:
tools/root-on-pc build --distro alarm --owner-image /path/to/image-akita-...zip
```

This extracts into the image (no manual copying or separate step):

- `/usr/lib/firmware/updates/`: `aoc.bin`, CS35L41 speaker firmware,
  CS40L26 haptics firmware, BCM4383 Wi-Fi/BT firmware (20 files)
- `/usr/share/akita/sensors/registry/`: the owner's AoC sensor registry
  (7 `.reg` scripts including `append/`, private, mode 700/600)

`tools/build-images --owner-image` also extracts the battery gauge model
from the same factory image into the boot DTB; `tools/root-on-pc build
--owner-image` passes it to both the root build and the boot-image build.
Basic charging needs both the charger modprobe policy (installed by
`install-device-support`) and the gauge model in the DTB. The installed root
autoloads `max77759_charger`, `tcpci_maxim` and `gpio_max77759` (the GPIO
cell drives the external OTG VBUS boost; only `nvmem_max77759` stays
blacklisted); keep the root modules matched to the kernel release in the
boot image.

For an existing root tree, PC root or running phone root, the same
provisioning can be run on its own:

```sh
tools/provision-owner-data --root DIR /path/to/image-akita-...zip
# or combine with device support installation:
tools/install-device-support --root DIR --owner-image /path/to/factory.zip
```

Sensor factory calibration is **not** copied: `akita-sensor-proxy` reads it
live, read-only, from the phone's `persist` partition (f2fs, via `dump.f2fs`)
on each AoC boot. In an Arch image build the runtime packages
(`python-gobject`, `f2fs-tools`) and `neard`/`nfctool` are installed
automatically as described above (and in a `--distro fedora` image build
through Fedora's packages); when installing only the support files into an
arbitrary/custom root, install those separately.

## 5. First boot

The image has root locked and your public key in `/root/.ssh/authorized_keys`.
sshd and the USB link start at boot. After the phone boots the installed slot
(slot A by default for a userdata install; slot B for the NFS target):

```sh
ssh root@172.16.42.1
```

Then make an account:

```sh
useradd -m -G wheel you
passwd you
```

### The firstboot file

Instead of creating the account by hand, put the answers into the image
before flashing:

```sh
tools/write-firstboot out/rootfs/akita-rootfs-alarm-*.img.zst firstboot.conf
```

That writes `/etc/akita/firstboot.conf` and the key into a copy of the image
named `...-firstboot.img.zst`. Flash that one. The `akita-firstboot` unit
reads and deletes the file, creates the user, enables lingering for it (so
the user PipeWire/WirePlumber session starts at boot; adds `audio`, `input`,
`video` and `render` groups when present, sets the host name and
time zone, installs the SSH key, and joins an optional Wi-Fi network:

```ini
USERNAME=you
PASSWORD_HASH=$6$...
HOSTNAME=akita
TIMEZONE=Europe/Paris
SSH_KEY=ssh-ed25519 AAAA... you@laptop
CREDENTIAL=password
# WIFI_SSID=my-network
# WIFI_PSK=...
```

Make the hash with `openssl passwd -6`. The unit runs only when the file
exists and holds at least one answer, so an image without it boots normally.

## 6. Every later kernel or rootfs update

- Kernel or boot images: rebuild `Image`, `dtbo`, modules and the normal
  initramfs with the tools, then write the installed slot's boot images only
  (no `--rootfs`, so `userdata` is not erased):
  - `tools/flash-slot-b --slot a --images out/kernel/images --write` for a
    userdata install on slot A (`--slot b` if installed on slot B)
  - `tools/flash-slot-b --images out/kernel/images --write` for the default
    NFS target on slot B.
  If the kernel release changed, rebuild the root image too and flash it with
  `tools/install-phone --target userdata --root-image FILE --write` (default
  slot A; add `--slot b` if installed on B). That erases `userdata`, so back
  up anything you care about first.
- Kernel modules live in the root image. A kernel and a root image built
  from different releases boot without drivers, so rebuild both from one
  tree (`tools/build-rootfs` reads `out/kernel/modules-<release>.tar.zst`).
- For the default NFS root, `tools/root-on-pc build` rebuilds the image,
  the NFS initramfs and the boot images; see [ROOT-ON-PC.md](ROOT-ON-PC.md)
  and [ARCH-NO-USERDATA.md](ARCH-NO-USERDATA.md).

## Troubleshooting

- **No USB/SSH after a boot.** The initramfs keeps a rescue shell on the
  screen and over USB. If USB never enumerates, the safety net crashes so the
  bootloader tries the other slot after about a minute. Check the screen
  (USB-C to HDMI or a serial adapter) or boot fastboot with Volume Down +
  Power. With SSH in the initramfs, `akita-screen-shell` starts an on-screen
  touch keyboard for the console shell on the phone display.
- **The root is not found.** The init looks for the GPT partition named
  `userdata`, mounts ext4/btrfs/xfs/f2fs, and needs an init in it. It does
  not use `/etc/fstab`.
- **The initramfs tries to mount NFS.** The images were built from an
  initramfs with `--nfsroot` baked in. Rebuild with
  `tools/build-initramfs --kernel-out DIR` (no `--nfsroot`), then rebuild
  the images or pass `--build-initramfs` to `tools/install-phone`.
- **The screen stays on the boot logo.** The framebuffer console needs
  `CONFIG_DRM_SIMPLEDRM`, `CONFIG_FB_SIMPLE` and the panel driver; rebuild
  the kernel with the fragments in `config/`.
- **`flash-slot-b` refuses the root image.** It checks the ext4 label
  (`akita-root` by default, override with `--label` and `device.conf`'s
  `ROOT_LABEL`). Rebuild the image with the same label.
- **`flash-slot-b` says the phone is not `akita` or is locked.** Stop; it
  only writes an unlocked Pixel 8a. For `--slot b`, if slot B is already
  active (an installed system), pass `--reinstall` only when you mean to
  replace it. Slot A installs replace stock Android without that gate (the
  codename prompt still applies).
