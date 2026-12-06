#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# check_mac_pinning.sh -- guard against the two ways the licensed MAC went
# stale and broke Vivado licensing:
#
#  1. A script hard-codes a MAC instead of deriving it from the licence. The one
#     sanctioned literal is the fallback on a line that also calls licensed_mac
#     -- the correct MAC and a dead one are the same shape, so a bare constant
#     cannot be told from a good one by inspection.
#  2. The grx930-build worktree drifts from this repo. The scheduled task runs
#     c930/synth_xilinx from there, so a fix committed here changes nothing
#     until that worktree is brought up to date, and the old copies there still
#     heal to the August hostid.
#
# The drift half is delegated to sync_deployed.sh --check, which compares with
# git rather than a file list, so the two scripts cannot disagree about which
# files matter.
#
# Usage: check_mac_pinning.sh [worktree]
# Exits 0 when clean, 1 when anything is hard-coded or out of sync.
# -----------------------------------------------------------------------------
set -u

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
status=0

mac_re='([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}'

echo "== hard-coded licensed MAC in $here =="
hard=0
for f in "$here"/*.sh; do
    [ -f "$f" ] || continue
    # Drop the three legitimate sources of a MAC-looking string: comment prose
    # (including the notes explaining why the old constant was wrong), the
    # documented fallback on a licensed_mac line, and the all-zero sentinel
    # mac_watchdog uses to reject an unset address.
    hits=$(grep -nE "$mac_re" "$f" 2>/dev/null |
           grep -vE '^[0-9]+:[[:blank:]]*#' |
           grep -v 'licensed_mac' |
           grep -v '00:00:00:00:00:00')
    [ -n "$hits" ] || continue
    while IFS= read -r hit; do
        ln=${hit%%:*}
        text=${hit#*:}
        trimmed=$(printf '%s' "$text" | sed 's/^[[:blank:]]*//;s/[[:blank:]]*$//')
        printf 'FAIL %s:%s hard-codes a MAC: %s\n' "${f#"$here"/}" "$ln" "$trimmed"
        hard=$((hard + 1))
        status=1
    done <<< "$hits"
done
if [ "$hard" -eq 0 ]; then
    echo "PASS every MAC literal is derived (no bare constant found)"
fi

echo "== worktree vs repo =="
if [ $# -ge 1 ]; then
    deployed=$1
else
    deployed=$(cd "$here/../.." && pwd)/../grx930-build
fi
if [ ! -d "$deployed" ]; then
    echo "SKIP no worktree at $deployed (nothing to drift)"
    drift=no-worktree
else
    if "$here/sync_deployed.sh" --check "$deployed"; then
        drift="in sync"
    else
        drift=drift
        status=1
    fi
fi

if [ "$status" -eq 0 ]; then
    echo "RESULT: clean (hard-coded MAC lines: $hard, worktree: $drift)"
else
    echo "RESULT: hard-coded MAC lines: $hard, worktree: $drift"
fi
exit "$status"
