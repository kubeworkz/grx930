#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# sync_deployed.sh -- copy the licence/MAC scripts this checkout owns into the
# tree the Windows scheduled task actually runs, and report drift when asked.
#
# The task \grx930_build_retry runs retry_task.cmd from
# /mnt/c/Users/kubew/grx930-build/c930/synth_xilinx, not from this checkout. A
# fix committed here therefore changes nothing until it is copied there, and the
# old copies in that tree kept healing eth0 to the August hostid long after the
# constant was fixed here. Making the copy an explicit, repeatable step is the
# point of this script.
#
# Usage: sync_deployed.sh [--check] [deployed-tree]
#   --check   report drift and exit 1 if any, changing nothing
#   default   copy drifted/missing files, then verify the result
# Exits 0 when the two trees agree, 1 otherwise.
# -----------------------------------------------------------------------------
set -u

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

# The files the scheduled task and the WSL boot hook consume. Kept here so the
# list has exactly one home: check_mac_pinning.sh sources this file for it.
deployed_files_default=/mnt/c/Users/kubew/grx930-build/c930/synth_xilinx
deployed_files=(
    mac_from_license.sh
    fix-wsl-mac.sh
    heal_mac.sh
    mac_watchdog.sh
    run_full_wsl_retry.sh
    run_impl_wsl.sh
    retry_task.cmd
)

# Sourced by check_mac_pinning.sh: expose the list and do nothing else.
if [ "${BASH_SOURCE[0]}" != "$0" ]; then
    return 0 2>/dev/null || exit 0
fi

check_only=0
deployed=$deployed_files_default
for arg in "$@"; do
    case $arg in
        --check|-n) check_only=1 ;;
        -h|--help)
            cat <<'USAGE'
Usage: sync_deployed.sh [--check] [deployed-tree]
  --check   report drift and exit 1 if any, changing nothing
  default   copy drifted/missing files, then verify the result
USAGE
            exit 0 ;;
        -*) echo "unknown option: $arg" >&2; exit 2 ;;
        *) deployed=$arg ;;
    esac
done

if [ ! -d "$deployed" ]; then
    echo "ERROR: deployed tree not found: $deployed" >&2
    echo "       (expected the grx930-build work copy; pass the path explicitly)" >&2
    exit 1
fi

drift=()
for name in "${deployed_files[@]}"; do
    if [ ! -f "$here/$name" ]; then
        echo "ERROR: $name is missing from this checkout" >&2
        exit 1
    fi
    if [ ! -f "$deployed/$name" ]; then
        drift+=("$name"); echo "MISSING  $name"
    elif ! cmp -s "$here/$name" "$deployed/$name"; then
        drift+=("$name"); echo "DIFFERS  $name"
    fi
done

if [ "${#drift[@]}" -eq 0 ]; then
    echo "in sync: ${#deployed_files[@]} files match $deployed"
    exit 0
fi

if [ "$check_only" -eq 1 ]; then
    echo "drift: ${#drift[@]} file(s) differ -- run $0 to copy them"
    exit 1
fi

for name in "${drift[@]}"; do
    cp -p "$here/$name" "$deployed/$name" || { echo "ERROR: copy failed: $name" >&2; exit 1; }
    cmp -s "$here/$name" "$deployed/$name" || { echo "ERROR: copy did not verify: $name" >&2; exit 1; }
    echo "copied   $name"
done
echo "deployed ${#drift[@]} file(s) to $deployed"
exit 0
