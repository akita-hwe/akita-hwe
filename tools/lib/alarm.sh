# SPDX-License-Identifier: MIT
# Arch Linux ARM's aarch64 root tarball: downloaded once, checked against its
# MD5 file and a detached signature by the Arch Linux ARM build key. Sourced
# by tools/build-rootfs; not a package manager.
#
# The tarball is the plain base system: systemd, OpenSSH, the base tools.
# No desktop and no extra repository is installed. ALARM_REFRESH=1 fetches
# the newest tarball; otherwise a verified cached one is reused.

ALARM_URL=${ALARM_URL:-http://os.archlinuxarm.org/os/ArchLinuxARM-aarch64-latest.tar.gz}
ALARM_KEY=${ALARM_KEY:-68B3537F39A313B3E574D06777193F152BDBE6A6}
ALARM_KEYSERVER=${ALARM_KEYSERVER:-hkps://keyserver.ubuntu.com}
ALARM_CACHE=${ALARM_CACHE:-${AKITA_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/akita}/alarm}
ALARM_TARBALL=$ALARM_CACHE/ArchLinuxARM-aarch64-latest.tar.gz

alarm_fetch() {
  local gnupg status
  mkdir -p "$ALARM_CACHE"
  need curl gpg md5sum
  if [ ! -f "$ALARM_TARBALL" ] || [ "${ALARM_REFRESH:-}" = 1 ]; then
    say "Downloading Arch Linux ARM's aarch64 root tarball"
    curl -fsSL -o "$ALARM_TARBALL.part" "$ALARM_URL" || die "could not download $ALARM_URL"
    curl -fsSL -o "$ALARM_TARBALL.md5" "$ALARM_URL.md5" || die "could not download the MD5 file"
    curl -fsSL -o "$ALARM_TARBALL.sig" "$ALARM_URL.sig" || die "could not download the signature"
    mv "$ALARM_TARBALL.part" "$ALARM_TARBALL"
  fi
  (cd "$ALARM_CACHE" && md5sum -c --quiet "${ALARM_TARBALL##*/}.md5") ||
    die "MD5 mismatch for $ALARM_TARBALL (remove it to download it again)"
  gnupg=$(mktemp -d)
  if [ ! -s "$ALARM_CACHE/alarm-builder.asc" ]; then
    GNUPGHOME=$gnupg gpg -q --batch --keyserver "$ALARM_KEYSERVER" --recv-keys "$ALARM_KEY" ||
      { rm -rf "$gnupg"; die "could not fetch the Arch Linux ARM build key $ALARM_KEY"; }
    GNUPGHOME=$gnupg gpg -q --batch --armor --export "$ALARM_KEY" >"$ALARM_CACHE/alarm-builder.asc"
  else
    GNUPGHOME=$gnupg gpg -q --batch --import "$ALARM_CACHE/alarm-builder.asc"
  fi
  status=$(GNUPGHOME=$gnupg gpg --batch --status-fd 1 --verify "$ALARM_TARBALL.sig" "$ALARM_TARBALL" 2>/dev/null || true)
  rm -rf "$gnupg"
  grep -Eq "^\[GNUPG:\] VALIDSIG .* $ALARM_KEY$" <<<"$status" ||
    die "bad or missing signature on $ALARM_TARBALL (expected key $ALARM_KEY)"
}
