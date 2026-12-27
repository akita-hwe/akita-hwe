<!-- SPDX-License-Identifier: MIT -->

# Basic Arch Linux ARM on the Pixel 8a, without touching userdata

> This is the PC-side NFS-root setup and the default target of
> `tools/install-phone` (also selectable with `--target nfs` /
> `AKITA_TARGET=nfs`). Installing a root image on `userdata` is opt-in with
> `--target userdata` or `AKITA_TARGET=userdata`; see [INSTALL.md](INSTALL.md).

This guide boots the phone into a plain **Arch Linux ARM** root that lives
in an ext4 image on your PC and is served over NFS on the USB link. It does
**not** format, flash or mount `userdata`; Android on slot A keeps its data.

What gets written to the phone:

| Partition | Written? | Why |
| --- | --- | --- |
| `boot_b` | yes | Linux kernel |
| `init_boot_b` | yes | Android boot header (OS version) |
| `vendor_boot_b` | yes | vendor command line |
| `vendor_kernel_boot_b` | yes | device tree and initramfs |
| `dtbo_b` | yes | board overlay |
| `userdata` | **no** | stays stock Android's encrypted data |
| bootloader active-slot flag (`devinfo`) | yes, by `--activate` only | tells the bootloader to boot B |
| slot A, bootloader images, radio, `persist`, `efs*`, `modem*` | **no** | never touched |

The active-slot flag lives in the bootloader's own storage (`devinfo` on this
phone). `--activate` asks fastboot to change that one flag; the kit never
writes a `devinfo` image. Switching back to A returns to Android.

> **Unlocking the bootloader erases userdata.** This guide assumes the phone
> is **already unlocked**. If it is not, there is no way to install any
> custom boot image without wiping it. Check with `fastboot getvar unlocked`
> before starting.

---

## 0. What you need

### Phone

- Pixel 8a (`akita`), bootloader already unlocked.
- Stock Android on slot A.
- USB-C cable that carries data.
- `fastboot` on the PC (`android-tools` / `android-sdk-platform-tools`).

### PC

- Linux. x86_64 is fine.
- Docker.
- About 20 GB free: kernel build, an 8 GB PC root image, Docker images,
  and the downloaded Arch Linux ARM tarball.
- `curl`, `gnupg`, `zstd`, `lz4`, `cpio`, `python3`, `e2fsprogs`,
  `device-tree-compiler` (`dtc`), and an aarch64 compiler:
  `aarch64-linux-gnu-gcc` (cross) or a native aarch64 host.
- On an x86_64 PC, aarch64 emulation for the arm64 container that installs
  the runtime packages and builds `neard`: `qemu-user-static-binfmt`
  (Debian/Ubuntu) or `qemu-user-static` (Arch).
- NFS server tools: `nfs-kernel-server` on Debian/Ubuntu, `nfs-utils` on
  Arch or Fedora, plus `rpcbind`.
- A Linux kernel tree that already contains the Pixel 8a board file and its
  drivers. The file to look for is
  `arch/arm64/boot/dts/exynos/google/zuma-akita.dts`; the build turns it into
  `zuma-akita.dtb`. The kit configures and builds a kernel, but it does not
  include or patch one. If you do not have such a tree:

  ```sh
  tools/fetch-kernel
  # fetches the tree in kernel.lock into work/kernel-src
  ```

  See [KERNEL.md](KERNEL.md) for what “kernel tree” means, where to get one,
  and why Google's Android/GPL kernel from the factory image is not it.
- A public SSH key, usually `~/.ssh/id_ed25519.pub`.

The Arch root image is assembled in an amd64 Debian container with a cross
compiler, but the runtime packages and `neard` are installed in an aarch64
container, so an x86_64 PC needs qemu binfmt (the same as the Fedora path).

---

## 1. Check the phone before building

From Android, with USB debugging on:

```sh
adb shell getprop ro.product.device
# akita

adb reboot bootloader
fastboot devices
# SERIAL	fastboot

fastboot getvar product
# product: akita

fastboot getvar unlocked
# unlocked: yes
```

If `product` is not `akita`, stop. If `unlocked` is not `yes`, unlocking will
erase `userdata`; do that deliberately, not as part of this guide.

Leave the phone in Android for now; you only need fastboot at the flash step.

---

## 2. Build the kernel

```sh
cd /path/to/akita-hwe

tools/build-kernel --kernel-dir work/kernel-src
```

The default output is `out/kernel`. It must contain:

```text
out/kernel/arch/arm64/boot/Image
out/kernel/arch/arm64/boot/dts/exynos/google/zuma-akita.dtb
out/kernel/modules-<release>.tar.zst
out/kernel/include/config/kernel.release
```

If clang is not installed and you have a cross gcc instead:

```sh
tools/build-kernel --kernel-dir work/kernel-src --llvm 0
```

`tools/build-kernel` merges `config/common.config` and `config/akita.config`
over arm64 `defconfig`. If you need an extra driver, add it to
`config/akita.config` and rebuild; do not edit a generated `.config`.

---

## 3. Build the PC-side Arch root

First fetch the small AOSP boot-image scripts (pinned and checksummed):

```sh
tools/fetch-boot-tools
```

Then, with the phone's own factory image so private firmware and the AoC
sensor registry are provisioned automatically:

```sh
tools/root-on-pc build --distro alarm --image-mb 8192 \
  --owner-image /path/to/image-akita-...zip
```

`--owner-image` is optional; without it the build skips the private Google
files (AoC/audio firmware, sensor registry and battery gauge model) and
those features stay off/unreliable until you provision them.

If you have no `~/.ssh/*.pub`, add one explicitly:

```sh
tools/root-on-pc build --distro alarm --image-mb 8192 \
  --ssh-key ~/.ssh/id_ed25519.pub
```

What this does:

1. Downloads Arch Linux ARM's official aarch64 root tarball, checks it
   against its MD5 file and detached signature by the project's build key.
2. Extracts the base system (systemd, OpenSSH, pacman, base tools; no
   desktop), updates it, installs `python-gobject` + `f2fs-tools`, and builds
   `neard` 0.20 with `nfctool` in an aarch64 container.
3. Installs the kit's Pixel 8a support, the kernel modules, and (with
   `--owner-image`) the owner's private firmware + sensor registry. The same
   option also merges the battery gauge model privately into the boot DTB.
4. Locks every account; root is reachable only with the key.
5. Wraps it in `out/pc-root/akita-pc-root.img` (8 GiB here).
6. Builds `out/kernel/initramfs.cpio.lz4` with
   `172.16.42.2:out/pc-root/mnt` baked in.
7. Builds the boot images in `out/kernel/images` (flashed to slot B here).

Useful options:

```text
--owner-image FILE owner factory/image zip or vendor.img (private firmware +
                   sensor registry; never shipped)
--image-mb N       room for packages and files (default 8192)
--mount DIR        where the image is mounted on the PC (default out/pc-root/mnt in the kit)
--host-ip IP       the PC on the USB link (default 172.16.42.2)
--ssh-key FILE     repeatable
--no-ssh-keys      build without a key; only useful with a console
```

The image size is fixed at build time. An 8 GiB image fits a base system and
some packages; use 16 GiB or more if you plan a desktop.

---

## 4. Flash slot B only

Put the phone in fastboot:

```sh
adb reboot bootloader
# or: hold Volume Down + Power for about 20 seconds
```

Check the plan first, read-only:

```sh
tools/flash-slot-b --images out/kernel/images --dry-run
```

It checks the product, unlocked state, current slot, every partition size
and the AVB footer sizes, and prints every `fastboot flash` command. It
writes nothing.

Then write slot B and reboot into the initramfs:

```sh
tools/flash-slot-b --images out/kernel/images --write --activate --reboot
```

It asks you to type `akita`. `--activate` sets slot B active; `--reboot`
reboots. There is no `--rootfs`, so `userdata` is not written.

---

## 5. Serve the PC root

Install the NFS server if you have not:

```sh
# Debian / Ubuntu
sudo apt install nfs-kernel-server rpcbind

# Arch
sudo pacman -S nfs-utils rpcbind

# Fedora
sudo dnf install nfs-utils rpcbind
```

Start the server:

```sh
sudo tools/root-on-pc serve
```

It does the following:

- waits up to 60 seconds for the phone's USB network interface,
- sets `172.16.42.2/24` on it,
- loop-mounts `out/pc-root/akita-pc-root.img` at `out/pc-root/mnt` read-write,
- exports it to `172.16.42.1` with `no_root_squash` and `insecure`,
- starts `rpcbind` and the NFS server,
- opens `ufw`/`firewalld` for that interface if they are active.

If auto-detection picks the wrong interface, find it with:

```sh
ip -br link
```

and pass it:

```sh
sudo tools/root-on-pc serve --iface <interface>
```

The phone's initramfs retries the NFS mount for about 30 seconds. If you
start `serve` too late, the phone stays in the initramfs; reboot the phone
after the server is up.

`--dry-run` prints every host command and changes nothing:

```sh
tools/root-on-pc serve --iface <interface> --dry-run
```

---

## 6. First boot

When the initramfs finds the server, it switches root into the PC's image.
SSH in:

```sh
ssh root@172.16.42.1
```

Root has only the public key from the build; its password is locked.

### Initialise pacman

The Arch Linux ARM base tarball ships the keyring files but not an
initialised local keyring:

```sh
pacman-key --init
pacman-key --populate archlinuxarm
pacman -Syu
```

`pacman-key --init` can take a little time; that is normal.

### Create your account

```sh
useradd -m -G wheel you
passwd you
pacman -S sudo
install -d -m 755 /etc/sudoers.d
printf '%%wheel ALL=(ALL:ALL) ALL\n' > /etc/sudoers.d/10-wheel
chmod 440 /etc/sudoers.d/10-wheel
```

Arch's default `%wheel` line is commented out; the drop-in above is what the
kit's distribution-neutral firstboot writes too.

### Host name, time zone, locale

```sh
hostnamectl set-hostname akita

ln -sf /usr/share/zoneinfo/Europe/Paris /etc/localtime
hwclock --systohc

echo 'en_US.UTF-8 UTF-8' > /etc/locale.gen
locale-gen
echo 'LANG=en_US.UTF-8' > /etc/locale.conf
```

Use your own zone and locale; the above are examples.

### Services

The image already enables `sshd`, `systemd-networkd` (for `usb0`) and
`systemd-resolved` when they exist. Check:

```sh
systemctl status sshd
systemctl status systemd-networkd
ip -br addr show usb0
```

Optional phone support packages:

```sh
pacman -S i2c-tools bluez bluez-utils pipewire pipewire-audio pipewire-pulse wireplumber
systemctl enable --now bluetooth
timedatectl set-ntp true
```

- `i2c-tools` lets `akita-usb-rescue` restore the USB data switch after a
  replug.
- `bluez`/`bluez-utils` provide the Bluetooth daemon, `btmgmt` (used by
  `akita-bt-addr`) and `bluetoothctl`; PipeWire/WirePlumber provide Bluetooth
  audio. New kit images install all of these automatically and enable the
  per-user PipeWire session; `tools/install-device-support --root /` enables
  them on an existing root.

Wi-Fi is not in the base image and the kit does not ship the BCM4383
firmware; use the USB link for now.

---

## 7. Day-to-day use

### Stop and start

Turn the phone **off** before:

```sh
sudo tools/root-on-pc stop
```

That unexports and unmounts the image. Start again with:

```sh
sudo tools/root-on-pc serve
```

`tools/root-on-pc status` shows the image, mount, interface and export
read-only.

### Back up the root

Stop the server first, then copy the image:

```sh
sudo tools/root-on-pc stop
zstd -T0 -19 out/pc-root/akita-pc-root.img -o akita-pc-root-$(date +%F).img.zst
```

The image is the whole Arch system: users, packages, `/home`, everything.

### Grow the image

If `/` fills up, stop the server and enlarge the file, the filesystem, or
both:

```sh
sudo tools/root-on-pc stop
truncate -s 16G out/pc-root/akita-pc-root.img
e2fsck -f out/pc-root/akita-pc-root.img
resize2fs out/pc-root/akita-pc-root.img
```

`truncate` makes a sparse file when growing; the extra blocks are allocated
as the phone writes them.

### Kernel updates

The phone boots the kernel from slot B and gets its modules from the NFS
root. If you rebuild the kernel:

```sh
tools/build-kernel --kernel-dir work/kernel-src

# Keep the NFS root in the initramfs; do not omit --nfsroot.
# Use the PC mount point as an absolute path (the kit's default is
# out/pc-root/mnt; --mount DIR changes it).
tools/build-initramfs --kernel-out out/kernel \
  --nfsroot 172.16.42.2:/path/to/kit/out/pc-root/mnt

tools/build-images --kernel-out out/kernel \
  --owner-image /path/to/image-akita-...zip

# Phone in fastboot:
tools/flash-slot-b --images out/kernel/images --write --activate
```

Then put the new modules into the PC root image. With the server stopped:

```sh
sudo mount -o loop,rw out/pc-root/akita-pc-root.img /mnt
rel=$(cat out/kernel/include/config/kernel.release)
sudo rm -rf "/mnt/usr/lib/modules/$rel"
sudo zstd -dc "out/kernel/modules-$rel.tar.zst" |
  sudo tar -C /mnt/usr/lib/modules -xf -
sudo depmod -b /mnt -m /usr/lib/modules "$rel"
sudo umount /mnt
```

If you skip the modules, the phone boots a kernel whose drivers are missing
(the display and GPU among them).

### Arch updates

Run `pacman -Syu` inside the phone as usual. The root's `linux-aarch64`
package is not the kernel the phone boots; the kernel comes from slot B.
Installing it is harmless but unnecessary.

---

## 8. Back to Android

Power the phone off, stop the server, switch the slot back, and boot:

```sh
sudo tools/root-on-pc stop
fastboot --set-active=a
fastboot reboot
```

Android's `userdata` was never touched. To return to Arch later:

```sh
fastboot --set-active=b
sudo tools/root-on-pc serve
```

and reboot; the initramfs finds the server again.

---

## 9. Troubleshooting

| Symptom | What to check |
| --- | --- |
| `flash-slot-b` says the phone is not `akita` | You are in fastboot with the wrong device, or the product string is not `akita`. Stop. |
| `flash-slot-b` refuses `current-slot: b` | Slot B already holds a system. Pass `--reinstall` only if you mean to replace it. |
| `flash-slot-b` refuses an image size | `device.conf`'s `AVB_FOOTERS` must match the phone's partition sizes; do not force it. |
| No USB network interface on the PC | `ip -br link`; look for a CDC-NCM device after the phone starts. `dmesg | tail` shows `cdc_ncm`. Pass `--iface`. |
| Phone stays in the initramfs | The NFS mount failed. Is `serve` running? `tools/root-on-pc status`; `sudo exportfs -v`; firewall; wrong `--mount` in the initramfs. Reboot the phone after fixing. |
| `Permission denied` writing files in Arch | The export lost `no_root_squash`. `serve` sets it at runtime; check `sudo exportfs -v`. |
| `mount: access denied by server` | The firewall is blocking rpcbind/mountd/NFS, or the export path is wrong. `serve` opens ufw/firewalld; for nftables allow the USB interface. |
| `Permission denied (publickey)` | The image has no key for root. Rebuild with `--ssh-key`, or use a console. The root password is locked by design. |
| `pacman: keyring is not writable` / signature errors | `pacman-key --init && pacman-key --populate archlinuxarm`. |
| `Could not resolve host` | `resolvectl status`; `ping 1.1.1.1`. If resolved is not running, temporarily point `/etc/resolv.conf` at `nameserver 1.1.1.1`. |
| `No space left on device` | The PC image is full. Stop, grow it with `truncate` + `resize2fs`, or rebuild with a larger `--image-mb`. |
| Arch boots read-only | NFS export is `ro`, or the host filesystem/image is full. Fix the export and restart `serve`. |
| Android does not boot after switching back | Make sure slot A is active and you did not flash `userdata`. If recovery offers a factory reset, **decline it**; it would erase the data this guide preserved. |
| Phone will not enter fastboot | Volume Down + Power held about 20 seconds. |

---

## 10. What this setup is not

- It is not Arch stored on the phone. The phone boots from the PC; turn the
  PC off and the phone stays in the initramfs (or you switch back to
  Android).
- It is not a dual boot sharing one `userdata`. Android's `userdata` is
  encrypted and the two systems do not share it; they are selected by the
  boot slot.
- It does not drive the modem, charger, cameras, fingerprint or AoC
  audio/sensors. It is hardware enablement plus a basic Arch userland.
- Repartitioning `userdata` to store Arch on the phone is not supported by
  the kit.

For the generic PC-root workflow, see [ROOT-ON-PC.md](ROOT-ON-PC.md). For the
hardware values and support status, see [DEVICE.md](DEVICE.md). Read
[SAFETY.md](SAFETY.md) before the first write.
