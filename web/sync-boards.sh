#!/usr/bin/env bash
# Copy each board definition from hardware/<board>/board/ into web/boards/, where the page
# fetches it. hardware/ holds the sources; the copies are checked in only so the page can be
# served as plain static files with no build step. Edit the source, then run this.
#
#   web/sync-boards.sh           copy the sources over the web copies
#   web/sync-boards.sh --check   change nothing; exit 1 if any copy differs from its source
#                                (web/test/smoke.mjs runs this, so `npm test` fails on a stale copy)
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/.." && pwd)"

# source (from the repository root)              copy (from web/)
PAIRS=(
    "hardware/density-proto/board/layout.json"   "boards/proto.json"
    "hardware/density-proto/board/config.json"   "boards/proto.config.json"
)

check=0
[ "${1:-}" = "--check" ] && check=1
stale=0
for ((i = 0; i < ${#PAIRS[@]}; i += 2)); do
    src="$REPO/${PAIRS[i]}"; dst="$HERE/${PAIRS[i+1]}"
    if [ "$check" = 1 ]; then
        if ! cmp -s "$src" "$dst"; then
            echo "stale: web/${PAIRS[i+1]} differs from ${PAIRS[i]} (run web/sync-boards.sh)" >&2
            stale=1
        fi
    else
        mkdir -p "$(dirname "$dst")"
        cp "$src" "$dst"
        echo "${PAIRS[i]} -> web/${PAIRS[i+1]}"
    fi
done
exit "$stale"
