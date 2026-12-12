#!/usr/bin/env bash
set -euo pipefail
export MSYS_NO_PATHCONV=1
# Set HOST_WORKTREE to the checkout root if this is not your path.
HOST_WORKTREE=${HOST_WORKTREE:-C:/Users/kubew/grx930-n7}
IMAGE=openroad/orfs@sha256:f9aecc32b6c4557b4744998ac249704057c9962327a0437b569736573cb001a3

for corner in TT SS; do
  echo "== synth $corner attr =="
  docker run --rm --entrypoint bash -v "$HOST_WORKTREE:/work" "$IMAGE" -lc "
    export PATH=/OpenROAD-flow-scripts/tools/install/yosys/bin:\$PATH
    cd /work/c930/asic_n7
    yosys -Q -s scripts/e0b_synth_${corner}_attr.ys > build/e0b_synth_${corner}_attr.log 2>&1
    rc=\$?
    echo YOSYS_EXIT=\$rc >> build/e0b_synth_${corner}_attr.log
    echo YOSYS_EXIT=\$rc
    exit \$rc"
done
