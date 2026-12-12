# Why G0_status.txt stays READY_FOR_REVIEW when G0_signoff.txt is SIGNED

The G0 record has two parts, by design.

- `G0_status.txt` is the technical state. `g0_freeze.sh` writes
  `READY_FOR_REVIEW` when all input checks pass and no input is missing.
- `G0_signoff.txt` is the signature. Gridworkz signs it with `SIGNED` and the
  manifest hash.

G0 is signed when both are true: the status is `READY_FOR_REVIEW`, and the
signoff is `SIGNED` with a matching manifest hash. The status is not the
signature. The signoff does not replace the input checks.

Do not change `G0_status.txt` to `SIGNED`. The G2 gate requires the exact
`READY_FOR_REVIEW` value before it checks the signoff. A different status
blocks G2.

Current evidence (2026-12-12): the status is `READY_FOR_REVIEW`; the signoff is
`SIGNED` by Dave Cook (Gridworkz); the manifest hash `15f623f5...` matches
`input_sha256.txt`; and the GDS, SPEF, CDL and DEF match the frozen hashes. The
G2 gate passed these checks and stopped only at the missing pmap-capable image.
The `owner=Design lead (unassigned)` label is the old role label from the
freeze; the signed signoff is the authority.
