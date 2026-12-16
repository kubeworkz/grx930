#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# heal_mac.sh -- run as root inside WSL. Restores the node-locked-license MAC
# on eth0 (fix-wsl-mac.sh can lose the boot race on a fresh VM) and repairs
# the routing state that a mid-boot MAC change leaves behind:
#   * WSL's DHCP client grants the lease but sometimes installs the IPv4LL
#     fallback as the default route instead of a via-gateway route
#   * dhcpcd's re-lease adds a stray 169.254.x IPv4LL address
#
# The MAC is read from the licence FlexNet will actually use, not hard-coded:
# the constant this script used to carry was the August WebPACK licence's
# hostid, while the December Enterprise licence in ~/.Xilinx/Xilinx.lic is
# locked to a different MAC, so "healing" to the old value left Vivado unable
# to launch. See mac_from_license.sh.
#
# After this: eth0 has that MAC, the 172.25.x DHCP address, and
# `default via 172.25.32.1`.
# -----------------------------------------------------------------------------
set -x
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -r "$here/mac_from_license.sh" ] && . "$here/mac_from_license.sh"
MAC=$(licensed_mac 2>/dev/null) || MAC=00:15:5d:56:1f:89

# ---- Kernel tuning for Vivado TM ----
# Vivado TM peaks at ~7 GB RSS on a 7.6 GB WSL VM. Without these,
# the OOM killer fires and kills vivado, or page allocation fails.
sysctl -w vm.overcommit_memory=1 >/dev/null 2>&1
sysctl -w vm.swappiness=100 >/dev/null 2>&1
sysctl -w vm.zone_reclaim_mode=0 >/dev/null 2>&1
GW=172.25.32.1

cur=$(cat /sys/class/net/eth0/address 2>/dev/null)
if [ "$cur" != "$MAC" ]; then
    ip link set dev eth0 down
    ip link set dev eth0 address "$MAC"
    ip link set dev eth0 up
    sleep 3
    dhcpcd -k eth0 >/dev/null 2>&1
    sleep 1
    dhcpcd eth0 >/dev/null 2>&1
    sleep 4
fi

# Stray IPv4LL address from the re-lease (delete by exact address).
lladdr=$(ip -4 addr show dev eth0 | awk '/169\.254\./{print $2}')
[ -n "$lladdr" ] && ip addr del "$lladdr" dev eth0 2>/dev/null

# Default route: replace an IPv4LL link-scope default with a via-gateway one.
ip route del default dev eth0 2>/dev/null
ip route replace default via "$GW" dev eth0

echo "heal done: MAC=$(cat /sys/class/net/eth0/address) addr=$(ip -4 addr show dev eth0 | awk '/172\.25/{print $2}') route=$(ip route show default)"

# FlexNet insurance: a dummy interface with the licensed MAC, so license
# checks pass even if eth0 drifts again (module recreate is idempotent).
modprobe dummy >/dev/null 2>&1
if ! ip link show dummy0 >/dev/null 2>&1; then
    ip link add dummy0 type dummy 2>/dev/null
fi
# Set the address even when dummy0 already exists: one left over from an earlier
# run can still be carrying the MAC of a licence that has since been replaced.
ip link set dummy0 address "$MAC" 2>/dev/null
ip link set dummy0 up 2>/dev/null
