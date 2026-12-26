# SPDX-License-Identifier: MIT
# Any aarch64 Linux root you prepared yourself. Sourced by tools/build-rootfs.
#
# ROOTFS_SOURCE (or --rootfs) is either a directory tree or a tarball. The
# kit does not install a distribution for you: the tree must already boot on
# its own (an init, /etc/passwd; the kernel modules and the device support are
# added here). The image is ext4, so export a btrfs/xfs install to a tree
# first. A tarball keeps its numeric ownership; a directory is copied as the
# build user owns it, which is fine for a base system and wrong for one with
# unprivileged home directories.
#
# The device units expect systemd (udev, logind, networkd/NetworkManager). A
# non-systemd tree boots, but add the udev rules and start akita-usb-rescue
# from its own init system.

distro_prepare() {
  local src=$ROOTFS_SOURCE dec
  [ -e "$src" ] || die "no such rootfs: $src"
  if [ -d "$src" ]; then
    src=$(cd -- "$src" && pwd -P)
    say "Copying the rootfs tree $src"
    docker run --rm -v "$AKITA_VOLUME:/target" -v "$src:/src:ro" \
      debian:trixie-slim sh -c 'cp -a /src/. /target/' ||
      die "could not copy $src"
    return 0
  fi
  src=$(readlink -f "$src")
  case $src in
    *.tar) dec=cat ;;
    *.tar.gz|*.tgz) dec='gzip -dc' ;;
    *.tar.xz) dec='xz -dc' ;;
    *.tar.zst) dec='zstd -dc' ;;
    *) die "ROOTFS_SOURCE must be a directory or a .tar[.gz|.xz|.zst] archive" ;;
  esac
  need ${dec%% *}
  say "Extracting $src into the build volume"
  $dec "$src" |
    docker run --rm -i -v "$AKITA_VOLUME:/target" debian:trixie-slim \
      tar -xpf - -C /target --numeric-owner || die "could not extract $src"
}
