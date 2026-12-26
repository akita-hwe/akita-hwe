<!-- SPDX-License-Identifier: MIT -->

# The kernel tree

The kit is the phone's **device and userspace** support: boot images, the
initramfs, the storage guard, udev/systemd files and rootfs builders. It does
not contain Linux itself, and it does not patch a kernel.

The Pixel 8a board support lives in a Linux source tree:

```text
arch/arm64/boot/dts/exynos/google/zuma-akita.dts   -> zuma-akita.dtb when built
drivers/...                                        UFS, display, USB, GPU, ...
```

`tools/build-kernel` compiles that tree with the kit's config fragments. If
the tree lacks the board file, the build stops with:

```text
error: no .../arch/arm64/boot/dts/exynos/google/zuma-akita.dtb
```

That is the test for “is this tree akita-capable?”.

## Get the reference tree

```sh
tools/fetch-kernel
# fetches the tree in kernel.lock into work/kernel-src
```

The source is in [`kernel.lock`](../kernel.lock). The default line follows
the `akita-hwe/linux` fork's `main` branch (commit column `-`), so it moves
with that fork. For a reproducible release, replace the `-` with the exact
commit: the boot images are built from those bytes.

That `main` carries the display work (PR #330, since `65a31966ac`),
built-in sound: the zuma AoC series from upstream PR #313 (authors
Lef, W4HO and Magnus Eickhoff) and the akita board file
(`zuma-akita-audio.dtsi`), and since `7614a2c5b6a3` the S5300 modem link
and CPIF nodes.

Then:

```sh
tools/build-kernel --kernel-dir work/kernel-src
```

The tree is the Pixel 8a bring-up work. It is GPL-2.0, lives in its own
directory, and is never committed to this kit. `tools/fetch-kernel` checks
the board file and, when the lock names a commit, that exact commit.

To use another tag or branch deliberately:

```sh
tools/fetch-kernel --ref <tag-or-branch> --dir work/kernel-other
```

## Use an existing tree

If you already have a clone or worktree from the bring-up, point at it:

```sh
tools/build-kernel --kernel-dir /path/to/your/kernel
```

Any tree works if it has the board file and the drivers. That can be:

- the reference tree above,
- your own clone of it,
- mainline Linux once the Pixel 8a board file and the drivers you need are
  merged there.

Do **not** use Google's Android/GPL kernel from the factory image: it is an
Android 6.1 tree, not the mainline-based tree this kit configures, and its
device tree is not the one these boot images expect.

## What the build produces

```text
out/kernel/arch/arm64/boot/Image
out/kernel/arch/arm64/boot/dts/exynos/google/zuma-akita.dtb
out/kernel/modules-<release>.tar.zst
out/kernel/include/config/kernel.release
```

The root image builder puts `modules-<release>.tar.zst` into
`/usr/lib/modules` and runs `depmod`. The boot image builder puts `Image` and
the DTB into the boot images (the slot is selected when flashing), and the
separate initramfs into `vendor_kernel_boot`.

## Updating the kernel

```sh
git -C work/kernel-src fetch --tags
git -C work/kernel-src checkout <tag-or-branch>
tools/build-kernel --kernel-dir work/kernel-src
```

Then rebuild the initramfs and images. For the opt-in `userdata` install
the initramfs has no NFS root:

```sh
tools/build-initramfs --kernel-out out/kernel
tools/build-images --kernel-out out/kernel
tools/install-phone --target userdata --images out/kernel/images \
  --root-image out/rootfs/akita-rootfs-*.img.zst --write
```

For the default PC/NFS root, `tools/root-on-pc build` bakes the NFS root in
itself (the default PC mount is `out/pc-root/mnt`; `--mount DIR` changes it):

```sh
tools/root-on-pc build --distro alarm
# or rebuild manually with --nfsroot 172.16.42.2:<the PC mount point>
tools/build-initramfs --kernel-out out/kernel \
  --nfsroot 172.16.42.2:/path/to/kit/out/pc-root/mnt
tools/build-images --kernel-out out/kernel
tools/flash-slot-b --images out/kernel/images --write --activate
```

The NFS root image needs the new modules too; see
[ARCH-NO-USERDATA.md](ARCH-NO-USERDATA.md) §7 or rebuild the PC root with
`tools/root-on-pc build`.

## Why not include the kernel here?

A kernel tree is hundreds of megabytes, has its own release cycle and is
GPL-2.0. Keeping it separate means this kit can rebuild the userspace side
without carrying a kernel, and you can move the kernel forward (or back)
without touching the device support.
