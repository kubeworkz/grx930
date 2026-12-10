#!/usr/bin/env bash
# Rebuild E0 from the pinned image. Run from anywhere; paths are worktree-relative.
set -euo pipefail
export MSYS_NO_PATHCONV=1
HOST_WORKTREE=${HOST_WORKTREE:-C:/Users/kubew/grx930-n7}
IMAGE=openroad/orfs@sha256:f9aecc32b6c4557b4744998ac249704057c9962327a0437b569736573cb001a3
L=/work/c930/asic_n7/asap7/lib/NLDM
LIBS="$L/asap7sc7p5t_AO_RVT_%C%_nldm_211120.lib.gz $L/asap7sc7p5t_INVBUF_RVT_%C%_nldm_220122.lib.gz $L/asap7sc7p5t_OA_RVT_%C%_nldm_211120.lib.gz $L/asap7sc7p5t_SEQ_RVT_%C%_nldm_220123.lib $L/asap7sc7p5t_SIMPLE_RVT_%C%_nldm_211120.lib.gz"

for corner in TT SS; do
  echo "== synth $corner =="
  docker run --rm --entrypoint bash -v "$HOST_WORKTREE:/work" "$IMAGE" -lc "
    export PATH=/OpenROAD-flow-scripts/tools/install/yosys/bin:\$PATH
    cd /work/c930/asic_n7
    mkdir -p build
    SECONDS=0
    yosys -Q -s scripts/e0_synth_$corner.ys > build/e0_synth_$corner.log 2>&1
    rc=\$?
    echo YOSYS_EXIT=\$rc SECONDS=\$SECONDS >> build/e0_synth_$corner.log
    echo YOSYS_EXIT=\$rc SECONDS=\$SECONDS
    exit \$rc"
  libs=${LIBS//%C%/$corner}
  echo "== sta $corner =="
  docker run --rm --entrypoint bash -v "$HOST_WORKTREE:/work" "$IMAGE" -lc "
    export PATH=/OpenROAD-flow-scripts/tools/install/OpenROAD/bin:\$PATH
    cd /work/c930/asic_n7
    export E0_CORNER=$corner
    export E0_LIBS='$libs'
    openroad -exit scripts/e0_sta.tcl > build/e0_sta_$corner.log 2>&1
    rc=\$?
    echo OPENROAD_EXIT=\$rc
    grep -E 'E0_|wns|tns|Design area' build/e0_sta_$corner.log
    exit \$rc"
done
