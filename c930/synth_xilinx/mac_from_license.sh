#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# mac_from_license.sh -- sourced by the MAC-pinning scripts. Prints, as
# aa:bb:cc:dd:ee:ff, the MAC that the Vivado licence in use is nodelocked to.
#
# Why this is derived instead of hard-coded: the constant the scripts used to
# carry (00:15:5d:c5:ac:f9) was the hostid of the August WebPACK licence at the
# repo root. On 2026-12-03 a Vivado Enterprise licence was generated from
# whatever MAC WSL happened to have that boot (00:15:5d:56:1f:89) and installed
# as ~/.Xilinx/Xilinx.lic, which is the file Vivado actually reads when
# XILINXD_LICENSE_FILE is unset. Pinning the old MAC therefore restored a hostid
# Vivado stopped accepting: after any WSL restart, heal_mac.sh "succeeded" and
# Vivado then refused to launch ("a valid license was not found"). Reading the
# hostid back from the licence keeps the pin correct across licence renewals.
#
# Returns 1 when no node-locked hostid can be found, so callers can fall back.
# -----------------------------------------------------------------------------

licensed_mac() {
    local lic hostid cands=() d

    # What Vivado will read: XILINXD_LICENSE_FILE when set (a ':'-separated
    # list; the first entry is the one that matters here), else the invoking
    # user's ~/.Xilinx/Xilinx.lic.
    [ -n "$XILINXD_LICENSE_FILE" ] && cands+=("${XILINXD_LICENSE_FILE%%:*}")
    # Real users' licences come BEFORE root's own, because these scripts are
    # run as root on behalf of the user who launches Vivado. /root/.Xilinx can
    # hold a stale copy that Vivado never reads, and preferring $HOME made a
    # root-run heal restore the dead August MAC while the active licence named
    # a different one.
    for d in /home/*; do
        [ -d "$d" ] && cands+=("$d/.Xilinx/Xilinx.lic")
    done
    [ -n "$HOME" ] && cands+=("$HOME/.Xilinx/Xilinx.lic")

    for lic in "${cands[@]}"; do
        [ -r "$lic" ] || continue
        # Node-locked lines look like "HOSTID=00155d561f89". HOSTID=ANY,
        # HOSTID=DISPLAY and hostids longer than 12 hex digits are not MACs, so
        # requiring exactly 12 hex digits followed by a non-hex character skips
        # them without parsing the rest of the FlexNet syntax.
        hostid=$(grep -hoiE 'HOSTID=[0-9a-f]{12}([^0-9a-f]|$)' "$lic" 2>/dev/null |
                 head -1 | cut -d= -f2 | tr 'A-F' 'a-f' | cut -c1-12)
        [ -n "$hostid" ] || continue
        printf '%s:%s:%s:%s:%s:%s\n' "${hostid:0:2}" "${hostid:2:2}" \
            "${hostid:4:2}" "${hostid:6:2}" "${hostid:8:2}" "${hostid:10:2}"
        return 0
    done

    return 1
}
