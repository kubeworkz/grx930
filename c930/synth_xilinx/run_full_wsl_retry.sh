#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# run_full_wsl_retry.sh -- In-VM retry driver for the full Vivado flow.
#
# This machine's Windows side tears down the WSL utility VM (or its biggest
# process) under host commit-limit pressure, which kills synthesis mid-run.
# A Windows Task Scheduler job (retry_task.cmd) invokes this script every
# few minutes; it is idempotent:
#
#   * exits immediately if the flow is already running (single instance)
#   * exits immediately if the routed checkpoint already exists (done)
#   * runs the MAC/deploy guard every tick, logging the verdict, but enforces
#     it only on a tick that would otherwise launch the flow
#   * heals eth0's MAC when a fresh VM boot races fix-wsl-mac.sh -- the
#     node-locked license HOSTID depends on it, and a wrong MAC makes
#     Vivado refuse to launch with a license error
#   * otherwise launches run_full_wsl.sh once and waits for it
#
# run_synth.tcl and create_and_synth.sh are resumable: a completed synth_1
# is reused, so a VM recycle costs at most the current run.
# -----------------------------------------------------------------------------

REPO=/mnt/c/Users/kubew/grx930-build/c930
# The checkout: the guard and the deploy sync run from it, and this driver runs
# in the worktree beside it.
CHECKOUT=/mnt/c/Users/kubew/grx930/c930
BUILD=$REPO/build/vivado
LOG=$BUILD/retry.log
# Licensed MAC read from the licence file (mac_from_license.sh), so a licence
# renewal does not leave this pinning a hostid Vivado no longer accepts.
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -r "$here/mac_from_license.sh" ] && . "$here/mac_from_license.sh"
MAC=$(licensed_mac 2>/dev/null) || MAC=00:15:5d:56:1f:89
FINAL_DCP=$BUILD/c930_artix7.runs/impl_1/c930_soc_top_routed.dcp
STAMP=$BUILD/.retry_running

mkdir -p "$BUILD" 2>/dev/null

# ---- single instance -------------------------------------------------------
# Validate the stamp against the process's cmdline: a bare kill -0 also passes
# for an unrelated process whose PID was recycled after the old driver died.
stamp_pid=$(cat "$STAMP" 2>/dev/null)
if [ -n "$stamp_pid" ] && grep -q "run_full_wsl_retry" "/proc/$stamp_pid/cmdline" 2>/dev/null; then
    exit 0
fi
rm -f "$STAMP"
echo $$ > "$STAMP"
trap 'rm -f "$STAMP"' EXIT

echo "=== retry driver tick $(date) ===" >> "$LOG"

# ---- pre-flight: MAC/deploy guard -------------------------------------------
# A stale worktree or a hard-coded licensed MAC must stop a launch rather than
# wait for someone to remember the guard, so run it on every tick, before the
# "already complete" early exit, and record the verdict in retry.log each time.
# It is only *enforced* at the launch below: with a routed checkpoint present
# there is nothing to build, and failing the tick every five minutes for drift
# that cannot affect the finished bitstream is noise, not a signal. Run the
# checkout's copy: from inside this worktree the guard would compare the tree
# with itself, and WSL's git cannot resolve this worktree's "C:/..." gitdir.
PREFLIGHT_RC=0
if [ -f "$CHECKOUT/synth_xilinx/check_mac_pinning.sh" ]; then
    echo "pre-flight: check_mac_pinning.sh" >> "$LOG"
    if bash "$CHECKOUT/synth_xilinx/check_mac_pinning.sh" "$(dirname "$REPO")" >> "$LOG" 2>&1; then
        echo "pre-flight passed" >> "$LOG"
    else
        PREFLIGHT_RC=1
        echo "pre-flight FAILED (enforced only if this tick reaches a launch) $(date)" >> "$LOG"
    fi
else
    echo "WARNING: no guard at $CHECKOUT/synth_xilinx -- pre-flight skipped" >> "$LOG"
fi

# ---- OOM protection ----
# Vivado TM peaks at ~7 GB RSS; protect this process and all children
# from the Linux OOM killer (8 GB WSL VM is tight).
for f in /proc/self/oom_score_adj /proc/$$/oom_score_adj; do
    echo -1000 > "$f" 2>/dev/null || true
done

# ---- already complete? ------------------------------------------------------
if [ -f "$FINAL_DCP" ]; then
    echo "routed checkpoint present -- nothing to do" >> "$LOG"
    exit 0
fi

# ---- flow already running? --------------------------------------------------
if pgrep -f "run_full_wsl.sh" >/dev/null 2>&1 || pgrep -x vivado >/dev/null 2>&1; then
    echo "flow already running -- standing down" >> "$LOG"
    exit 0
fi

# ---- always run heal_mac.sh (idempotent) ------------------------------------
# This applies kernel tuning (overcommit_memory, swappiness, etc.) on every
# tick, and heals the MAC if it drifted. The script checks the MAC internally
# so calling it when the MAC is already correct is a safe no-op for the heal.
echo "running heal_mac.sh (kernel tuning + MAC check)" >> "$LOG"
wsl.exe -u root -e bash "$REPO/synth_xilinx/heal_mac.sh" >> "$LOG" 2>&1
sleep 1
cur=$(cat /sys/class/net/eth0/address 2>/dev/null)
echo "MAC after heal: $cur" >> "$LOG"

# ---- keep the license MAC guarded for the whole run ------------------------
# The vSwitch re-asserts eth0's random MAC every few minutes; without the
# watchdog a license re-check inside a revert window kills the run. The
# watchdog must be root, so re-enter WSL as root to launch it detached.
# Match only the bash actually running the script: a bare 'mac_watchdog'
# match also hits an orphaned `wsl.exe ... bash -c "setsid nohup bash
# .../mac_watchdog.sh ..."` interop stub from an earlier launch (or a
# `tail -f mac_watchdog.log`), which kept the watchdog from ever starting and
# left eth0 spoofed after the flow.
if ! pgrep -f '^([^ ]*/)?bash [^ ]*/mac_watchdo[g]\.sh' >/dev/null 2>&1; then
    echo "starting mac watchdog" >> "$LOG"
    # The trailing sleep keeps the nested wsl.exe session alive long enough
    # for the daemonized child to finish detaching -- without it WSL kills
    # the watchdog when the parent session exits.
    wsl.exe -u root -e bash -c "setsid nohup bash $REPO/synth_xilinx/mac_watchdog.sh >/dev/null 2>&1 < /dev/null & sleep 3" >/dev/null 2>&1
fi

# ---- launch the flow --------------------------------------------------------
if [ "$PREFLIGHT_RC" -ne 0 ]; then
    echo "PRE-FLIGHT FAILED: MAC/deploy guard -- not launching the flow $(date)" >> "$LOG"
    exit 1
fi
echo "launching flow $(date)" >> "$LOG"
bash "$REPO/synth_xilinx/run_full_wsl.sh" >> "$LOG" 2>&1
rc=$?
echo "flow exited rc=$rc $(date)" >> "$LOG"

# create_and_synth.sh pipes vivado through tee, so rc alone is unreliable;
# the routed checkpoint is the only honest success signal.
if [ -f "$FINAL_DCP" ]; then
    echo "FLOW COMPLETE -- routed checkpoint present $(date)" >> "$LOG"
fi
