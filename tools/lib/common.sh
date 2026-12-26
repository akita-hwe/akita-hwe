# SPDX-License-Identifier: MIT
# Shared helpers for the akita tools. Sourced, not run.
# The device descriptor is data: KEY=value lines, comments and blanks only.
# Values may be quoted with double quotes; nothing is evaluated.

say() { printf '\033[1m==> %s\033[0m\n' "$*"; }
note() { printf '    %s\n' "$*"; }
warn() { printf 'warning: %s\n' "$*" >&2; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "missing $1${2:+ ($2)}"; }

AKITA_ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)

declare -gA D=()
load_device() {
  local file=${1:-$AKITA_ROOT/device.conf} line key val
  [ -f "$file" ] || die "no device descriptor $file"
  D=()
  while IFS= read -r line || [ -n "$line" ]; do
    [[ $line =~ ^[[:space:]]*(#.*)?$ ]] && continue
    [[ $line =~ ^([A-Z][A-Z0-9_]*)=(.*)$ ]] || die "$file: not a KEY=value line: $line"
    key=${BASH_REMATCH[1]} val=${BASH_REMATCH[2]}
    if [[ $val =~ ^\"(.*)\"$ ]]; then val=${BASH_REMATCH[1]}; fi
    [[ $val != *'$('* && $val != *'`'* ]] || die "$file: $key may not run commands"
    [ -z "${D[$key]+x}" ] || die "$file: $key given twice"
    D[$key]=$val
  done <"$file"
  [ -n "${D[CODENAME]:-}" ] || die "$file: no CODENAME"
  [ -n "${D[DTB]:-}" ] || die "$file: no DTB"
}

# A descriptor value with a default: dev BOOT_IMAGES "boot init_boot"
dev() {
  local k=$1 d=${2-}
  if [ -n "${D[$k]+x}" ]; then printf '%s' "${D[$k]}"; else printf '%s' "$d"; fi
}

# The kernel build must carry its modules tarball, made by tools/build-kernel.
kernel_release() {
  local kout=$1
  [ -f "$kout/include/config/kernel.release" ] ||
    die "no kernel build in $kout (run tools/build-kernel)"
  cat "$kout/include/config/kernel.release"
}
