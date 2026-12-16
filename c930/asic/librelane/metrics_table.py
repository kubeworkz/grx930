#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
"""Print a LibreLane run's sign-off numbers as a Markdown table.

Reads one argument, the final/metrics.json of a run, and prints the area,
timing, routing, DRC, LVS and power rows. Per-corner duplicates are skipped.
Used by .github/workflows/build-gds.yml for the job summary.
"""
import json
import sys

# Prefixes, not exact names: LibreLane writes one key per corner where a
# corner exists (timing__setup__ws, timing__setup__ws__corner:ss_100C_1v60,
# ...), and the un-suffixed key is the worst case.
KEEP = (
    "design__instance__count",
    "design__instance__area",
    "design__die__bbox",
    "design__core__area",
    "design__instance__utilization",
    "design__max_slew",
    "timing__setup__ws",
    "timing__hold__ws",
    "timing__setup__tns",
    "timing__hold__tns",
    "clock__skew",
    "route__drc_errors",
    "route__wirelength",
    "magic__drc_error__count",
    "klayout__drc_error__count",
    "design__lvs_error__count",
    "design__lvs_unmatched",
    "antenna__violating",
    "power__total",
)


def main(argv):
    if len(argv) != 2:
        print(f"usage: {argv[0]} <metrics.json>", file=sys.stderr)
        return 2
    with open(argv[1]) as f:
        metrics = json.load(f)
    print("| metric | value |")
    print("|---|---|")
    for key in sorted(metrics):
        if "corner:" in key or not key.startswith(KEEP):
            continue
        print(f"| {key} | {metrics[key]} |")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
