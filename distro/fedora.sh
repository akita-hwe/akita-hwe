# SPDX-License-Identifier: MIT
# Fedora aarch64: a minimal system in a Fedora container with dnf
# --installroot. Sourced by tools/build-rootfs.
#
# FEDORA_RELEASE (or --fedora-release) picks the release. The package list is
# deliberately small: systemd, the networking and SSH a phone needs, the
# i2c/Bluetooth tools the device support uses, the PipeWire/WirePlumber audio
# stack for Bluetooth (and built-in) audio, e2fsprogs for the image, and the
# sensor/NFC runtime pieces (python3-gobject, f2fs-tools, neard +
# neard-tools for nfctool). Fedora packages neard 0.19, so unlike Arch it
# does not need a source build; its package does not ship /etc/neard/main.conf,
# so the default-powered/constant-poll config is written when missing.
# No desktop is installed; add one later with dnf. Private Google firmware
# and the sensor registry are provisioned by --owner-image, the same way as
# in the Arch image.

distro_prepare() {
  local rel=${FEDORA_RELEASE:-41}
  [[ $rel =~ ^[0-9]+$ ]] || die "FEDORA_RELEASE must be a number"
  say "Building a Fedora $rel root with dnf --installroot (aarch64 container)"
  docker run --rm --platform linux/arm64 --security-opt label=disable \
    -v "$AKITA_VOLUME:/target" -e REL="$rel" "fedora:$rel" \
    bash -euo pipefail -c '
      dnf -y --installroot=/target --releasever="$REL" --use-host-config \
        --setopt=install_weak_deps=False --setopt=tsflags=nodocs \
        install \
          systemd systemd-networkd bash coreutils util-linux shadow-utils \
          e2fsprogs kmod openssh-server NetworkManager i2c-tools bluez \
          pipewire pipewire-pulseaudio wireplumber \
          python3-gobject f2fs-tools neard neard-tools \
          procps-ng iproute iputils sudo dnf tar zstd findutils grep sed
      if [ ! -f /target/etc/neard/main.conf ]; then
        install -d -m 755 /target/etc/neard
        printf "%s\n" "[General]" "ConstantPoll = true" \
          "DefaultPowered = true" "ResetOnError = true" \
          >/target/etc/neard/main.conf
      fi
      dnf -y --installroot=/target --use-host-config clean all
    ' || die "dnf --installroot failed (is Docker running with aarch64 emulation?)"
}
