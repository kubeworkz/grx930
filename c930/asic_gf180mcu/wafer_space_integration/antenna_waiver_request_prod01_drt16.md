# Antenna waiver request — GRX930 `prod01_drt16.odb`

**VOID — CANCELLED. No wafer.space submission. Do not send.**

**To:** wafer.space — `info@wafer.space`  
**From:** Dave Cook, Gridworkz — `dave@gridworkz.com`  
**Date:** December 12, 2026  
**Subject:** Written antenna waiver request — 1,716 nets / 2,615 pins

Hello wafer.space team,

Gridworkz asks for a written waiver of the antenna residue in the GRX930 1×1 test chip, database `prod01_drt16.odb`. It does not claim that the antenna count is zero.

## Scope

The request covers `prod01_drt16.odb` only: 392,900,136 bytes, 19 Nov 2026, GF180MCU 1×1, 5 V, 5LM. SHA-256: `a433816bded175fec8a66090478399c447fcee2fc686ab79c0d89e3a9a40d07e`. The earlier 78 / 94 pre-DRT acceptance does not apply. It covers antenna only, not DRC, LVS, timing, or any other check.

## Measured residue

OpenROAD `check_antennas` on the routed database reports **1,716 nets / 2,615 pins**: 2,075 pins are below 2×, 517 are 2–5×, 19 are 5–10×, and 4 are 10× or more. The four pins at 10× or more are all on Metal4. No violating net name contains `clk`, `clock`, `rst`, `reset`, `vdd`, or `vss`.

## Risk

An antenna violation can damage the gate oxide during plasma etch. The damage can be latent. Probe cannot screen it, so a part can test good and drift later. The 5 V library has thicker oxide, and 79.4% of pins are below 2×. These facts reduce the risk but do not remove it. The 23 pins at 5× or more are the main concern. Gridworkz accepts this risk only if wafer.space accepts it in writing.

## Conditions and request

1. **Written acceptance.** The waiver must be in writing and name this database and count.
2. **Final-GDS report.** Before final tape-out submission, Gridworkz will run the KLayout antenna stage on the final GDS. It will attach that report and the net list in `antenna_waiver_net_list_prod01_drt16.txt` (1,716 nets / 2,615 pins, filtered to the violating pins).
3. **Scope limit.** The waiver is void if the database or count changes.
4. **Repair fallback.** If wafer.space requires work, Gridworkz will repair the nets with the 23 pins at 5× or more first. If wafer.space refuses, Gridworkz will run a bounded repair of three rounds and re-decide with the measured count.
5. **Response.** Please reply in writing within 14 days of the send date. If there is no written answer, Gridworkz will start the bounded repair.

Please confirm in writing whether wafer.space accepts this residue for the GRX930 1×1 submission, and state any condition you require. Please reply to Dave Cook at Gridworkz.

## Signature

Signed for Gridworkz:

______________________________  
**Dave Cook**  
Founder, Gridworkz  
Date: December 12, 2026 — **VOID — CANCELLED.**
