<!-- SPDX-License-Identifier: MIT -->

# Root on the PC, boot over NFS

`tools/install-phone` defaults to this target and uses slot B by default.
Installing on the phone's `userdata` partition is opt-in with
`--target userdata` or `AKITA_TARGET=userdata`; that install defaults to slot
A (replacing stock Android) and erases `userdata` (see [INSTALL.md](INSTALL.md)).

For a complete Arch Linux ARM walkthrough (from kernel build to first login),
see [ARCH-NO-USERDATA.md](ARCH-NO-USERDATA.md).

This keeps the Pixel 8a's root filesystem in an ext4 image on your computer
and boots the phone into it over the USB link. Nothing is written to the
phone's `userdata`; Android on slot A keeps its data, and the initramfs marks
every UFS partition read-only before it mounts the NFS root.

It is a development and rescue setup: the phone needs the PC awake and
serving, and the root lives in a file you can back up, copy or throw away.

## What you need

On the PC:

- NFS server tools: `nfs-kernel-server` on Debian/Ubuntu, `nfs-utils` on
  Arch Linux or Fedora, and `rpcbind`.
- Root (the tool re-runs itself with `sudo`).
- The PC's end of the USB link: the initramfs gives the phone
  `172.16.42.1/24`; this tool puts `172.16.42.2/24` on the USB interface.
- A kernel build, as for any other install: `tools/fetch-kernel` (if needed)
  and `tools/build-kernel`; see [KERNEL.md](KERNEL.md).

## Build the PC root

```sh
tools/root-on-pc build --distro alarm --image-mb 8192 \
  --owner-image /path/to/image-akita-...zip
```

`--owner-image` is optional; with it the owner's private firmware and AoC
sensor registry are extracted from their own factory image into the root
automatically, and the battery gauge model extracted from its `dtbo.img` is
merged privately into the boot DTB (needed for real battery temperature and
the charger's temperature guard). Never shipped in the kit. An Arch Linux
ARM build also installs the runtime packages (`python-gobject`,
`f2fs-tools`) and builds `neard`/`nfctool` automatically in an aarch64
container; on an x86_64 PC that needs `qemu-user-static-binfmt`.

or Fedora:

```sh
tools/root-on-pc build --distro fedora --image-mb 8192
```

or your own tree:

```sh
tools/root-on-pc build --rootfs /path/to/rootfs-dir --image-mb 8192
```

It writes:

- `out/pc-root/akita-pc-root.img`: the ext4 root image on the PC,
- `out/pc-root/state.env`: the image, mount point and address,
- `out/kernel/initramfs.cpio.lz4`: an initramfs with
  `172.16.42.2:<mount>` baked in (default mount `out/pc-root/mnt`),
- `out/kernel/images/`: the boot images (flashed to slot B by default).

It does not touch the phone. Use `--image-mb` to leave room for packages and
home directories; `--mount DIR` changes the PC mount point (an absolute path
is required); the image is a real file of that size.

## Flash slot B only

```sh
tools/install-phone --write --activate --reboot
```

or the equivalent lower-level steps:

```sh
tools/flash-slot-b --images out/kernel/images --write --activate --reboot
```

Do **not** pass `--rootfs`: that is the option that writes and erases
`userdata`. `--target nfs` never writes `userdata`.

## Start serving

After the phone starts booting, its USB gadget appears as a network
interface on the PC. Start the server:

```sh
sudo tools/root-on-pc serve --iface <the USB interface>
```

With one obvious CDC-NCM interface, `--iface` can be omitted:

```sh
sudo tools/root-on-pc serve
```

It mounts the image read-write at `--mount DIR` (default `out/pc-root/mnt` in
the kit), exports it to `172.16.42.1` with `no_root_squash`, puts
`172.16.42.2/24` on the interface, and starts `rpcbind` and the NFS server.
The export is added at runtime with `exportfs -o`; **no file is written under
`/etc`**. If the NFS server is restarted, run `serve` again to re-add it. It
waits up to 60 seconds for the phone's USB interface to appear, so you can
start it before the phone finishes booting (`--wait 0` disables the wait).
The initramfs retries the mount for about 30 seconds.

The phone then switches root into the PC's image. SSH works as usual:

```sh
ssh root@172.16.42.1
```

Two host/boot notes from the current NFS-root bring-up:

- On the PC, the phone's USB network interface should use a **static**
  NetworkManager profile with `172.16.42.2/24` (and not the default route),
  not a DHCP profile. A DHCP profile keeps retrying, can flush the address
  `serve` configured, and fails with `ip configuration was unavailable`;
  `nmcli connection up` on a static connection shows `connected:<name>`.
- A cold NFS boot now reaches `sshd` in about **1–2 minutes** (the earlier
  ~6–7 minute boot was a modem poll-storm issue, fixed; see `docs/STATE.md`).
  The link is reachable earlier, so do not assume the boot failed if port 22
  is closed for a minute or two.

To do the reboot into slot B and the serving in one command:

```sh
tools/boot-slot-b
```

It reboots the phone from Android to the bootloader with `adb` if needed,
waits for fastboot, sets slot B active, reboots, and runs
`tools/root-on-pc serve`, which waits for the USB interface and serves the
root. `--serial` and `--iface` are accepted.

`--dry-run` prints every command without changing the host:

```sh
tools/root-on-pc serve --iface <iface> --dry-run
```

## Stop

Turn the phone off first, then:

```sh
sudo tools/root-on-pc stop
```

It removes the export and unmounts the image. The image keeps every change
the phone wrote, like a disk.

`tools/root-on-pc status` shows the image, mount, interface and export
without changing anything.

## Back to Android

Switch the active slot back and reboot:

```sh
fastboot --set-active=a
fastboot reboot
```

Android's `userdata` was never touched, so it boots as before.

## Caveats

- The PC must stay awake and on the same USB link; if the NFS server goes
  away the phone stays in the initramfs rescue shell.
- NFS over USB is slower than the phone's UFS. It is fine for bring-up,
  testing and low-I/O work.
- The image is fixed at `--image-mb`; growing it later is an `e2fsck` +
  `resize2fs` on the host.
- Do not have the phone write while `stop` is unmounting it. Turn the phone
  off first.
- This does not share `userdata` with Android: Android and Linux remain
  separate systems, selected by the boot slot.
