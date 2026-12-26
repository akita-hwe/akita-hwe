<!-- SPDX-License-Identifier: MIT -->
# AGENTS.md

## Workflow

- **Never recursively scan huge directories yourself** — not `$HOME`, `/`, `/usr`, or the whole workspace — with `find`, `grep -r`, globs, etc. Ask the human where the file is or to narrow the search. Moderately large, specific source trees (e.g. the Lineage kernel source) are fine; don't wander outside known paths.
