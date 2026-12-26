# SPDX-License-Identifier: MIT
# A tool's --help from its own header comment: the comment lines from line 3
# (after the shebang and the SPDX line) up to the first line that isn't a
# comment, so help cannot drift from the header.
#
#   source tools/lib/usage.sh
#   usage_from_header FILE [PARAGRAPHS]
#     prints the header of FILE, with each line's "#" and one space after it
#     taken off. With PARAGRAPHS, only that many paragraphs of it (a bare "#"
#     line ends one).
usage_from_header() {
  local raw=0
  [ "${1:-}" = --raw ] && { raw=1; shift; }
  local name=${1:?usage_from_header FILE [PARAGRAPHS]}
  awk -v raw="$raw" -v paras="${2:-0}" '
    NR <= 2 { next }
    !/^#/ { exit }
    /^#[ \t]*$/ && ++blank == paras { exit }
    { if (!raw) sub(/^# ?/, ""); print }' "$(dirname -- "${BASH_SOURCE[0]}")/../${name##*/}"
}
