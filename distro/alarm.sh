# SPDX-License-Identifier: MIT
# Arch Linux ARM: the verified base tarball plus the userspace packages the
# kit's services need at runtime (python-gobject, f2fs-tools, BlueZ and the
# PipeWire/WirePlumber audio stack) and neard with nfctool, which Arch Linux
# ARM does not package. Sourced by
# tools/build-rootfs. neard is built from the akita-hwe/neard fork (v0.20
# plus the empty-NDEF Type 4 fix). The runtime packages and neard are
# installed in an arm64 container because they are aarch64 binaries; private
# owner data stays a separate owner-run step (--owner-image /
# tools/provision-owner-data).

NEARD_VERSION=0.20
NEARD_COMMIT=01cb68e2e16466ea14a32662c891e0a1390ea101
NEARD_URL=https://github.com/akita-hwe/neard/archive/$NEARD_COMMIT.tar.gz
NEARD_SHA256=fc6e4fa1071d33ebe220825b72eb677bedd4dac50c91e964b40055b012c8649c
NEARD_TARBALL=neard-$NEARD_VERSION-$NEARD_COMMIT.tar.gz

alarm_prepare_neard() {
  local dir=${ALARM_CACHE}/neard src
  mkdir -p "$dir"
  src=$dir/$NEARD_TARBALL
  if [ ! -f "$src" ]; then
    need curl "install curl"
    say "Downloading neard $NEARD_VERSION (akita fork) source (cached)"
    curl -fsSL -o "$src.part" "$NEARD_URL" || die "could not download $NEARD_URL"
    echo "$NEARD_SHA256  $src.part" | sha256sum -c - >/dev/null ||
      { rm -f "$src.part"; die "neard source checksum mismatch"; }
    mv "$src.part" "$src"
  fi
  echo "$NEARD_SHA256  $src" | sha256sum -c - >/dev/null ||
    die "cached neard source $src has the wrong checksum; remove it and retry"
}

distro_prepare() {
  alarm_fetch
  say "Extracting Arch Linux ARM into the build volume"
  err=$(docker run --rm -v "$AKITA_VOLUME:/target" -v "$ALARM_TARBALL:/in.tar.gz:ro" \
    debian:trixie-slim tar -xpf /in.tar.gz -C /target --numeric-owner 2>&1) ||
    die "could not extract $ALARM_TARBALL: $err"

  alarm_prepare_neard
  local cache=$ALARM_CACHE/support
  mkdir -p "$cache"
  say "Installing Arch runtime packages and neard in the aarch64 root"
  docker run --rm --platform linux/arm64 --security-opt label=disable \
    -v "$AKITA_VOLUME:/target" \
    -v "$ALARM_CACHE/neard/$NEARD_TARBALL:/in/neard.tar.gz:ro" \
    -v "$cache:/cache" \
    -v "$HERE/distro/alarm-support:/src/alarm-support:ro" \
    debian:trixie-slim bash /src/alarm-support ||
    die "could not install the Arch runtime packages/neard"
}
