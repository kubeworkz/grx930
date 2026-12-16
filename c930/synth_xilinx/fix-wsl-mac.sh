#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# fix-wsl-mac.sh -- WSL2 boot hook, installed as /usr/local/bin/fix-wsl-mac.sh
# and run by /etc/wsl.conf. Re-pins eth0 to the MAC the active Vivado licence is
# nodelocked to, because WSL2 gives the virtual NIC a fresh random MAC on every
# VM boot and that silently invalidates the licence.
#
# The MAC is read from the licence instead of being hard-coded. The old constant
# (00:15:5d:c5:ac:f9) was the hostid of the August WebPACK licence tracked at the
# repo root; the December Enterprise licence in ~/.Xilinx/Xilinx.lic is locked to
# 00:15:5d:56:1f:89, so pinning the old value left Vivado unable to launch after
# a restart.
#
# This runs as root before the user's drvfs mounts are guaranteed, so unlike the
# repo scripts it cannot source mac_from_license.sh; the one grep is inlined.
# heal_mac.sh repeats the job from the repo copy when this hook loses the boot
# race (it waits up to 30 s for eth0 to appear).
# -----------------------------------------------------------------------------
# Real users' licences first: this hook runs as root and its job is to satisfy
# the licence the user who launches Vivado reads. /root/.Xilinx, if present, is
# usually a stale copy with a hostid Vivado never sees.
MAC=$(grep -hoiE 'HOSTID=[0-9a-f]{12}([^0-9a-f]|$)' \
        /home/*/.Xilinx/Xilinx.lic /root/.Xilinx/Xilinx.lic 2>/dev/null |
      head -1 | cut -d= -f2 | tr 'A-F' 'a-f' | cut -c1-12)
[ -n "$MAC" ] || exit 0   # no readable licence: leave eth0 alone
MAC=$(printf '%s:%s:%s:%s:%s:%s' "${MAC:0:2}" "${MAC:2:2}" "${MAC:4:2}" \
        "${MAC:6:2}" "${MAC:8:2}" "${MAC:10:2}")

for i in $(seq 1 30); do
    if [ -e /sys/class/net/eth0 ]; then
        CUR=$(cat /sys/class/net/eth0/address)
        if [ "$CUR" != "$MAC" ]; then
            ip link set dev eth0 down
            ip link set dev eth0 address "$MAC"
            ip link set dev eth0 up
            sleep 5
            # Force DHCP rebinding so Windows re-establishes NAT for the new MAC
            dhcpcd -k eth0 2>/dev/null
            sleep 1
            dhcpcd eth0 2>/dev/null
            sleep 3
        fi
        exit 0
    fi
    sleep 1
done
exit 1
