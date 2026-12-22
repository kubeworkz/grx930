#!/bin/bash
# Run the DDR5 bridge smoke config with nonzero signal integrity and analog
# training enabled, check the golden response latencies, and check that the
# fixed training sequence runs before the first normal commands. Run from WSL.
# Requires DRAMSYS_ROOT to point at a built DRAMSys 5.7.0 tree with the DDR5
# patch applied (default: $HOME/DRAMSys).
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
C930_DIR="$(cd "$HERE/../.." && pwd)"
DRAMSYS_ROOT="${DRAMSYS_ROOT:-$HOME/DRAMSys}"
BUILD_DIR="${BUILD_DIR:-$C930_DIR/build/dramsys_si_training_bridge}"
CONFIG="$HERE/configs/ddr5-bridge-smoke-si-train.json"
DATABASE="$BUILD_DIR/ddr5-bridge-smoke-si-train.tdb"

if [ ! -f "$DRAMSYS_ROOT/build/lib/libdramsys.so" ]; then
  echo "libdramsys.so not found under $DRAMSYS_ROOT/build/lib" >&2
  exit 1
fi

rm -f "$DATABASE"

set +e
output="$(DRAMSYS_ROOT="$DRAMSYS_ROOT" BUILD_DIR="$BUILD_DIR" bash "$HERE/run_bridge_test.sh" "$CONFIG" 2>&1)"
rc=$?
set -e

if [ "$rc" -ne 0 ]; then
  echo "[si-train-bridge] FAIL: bridge exited with status $rc" >&2
  printf '%s\n' "$output" | tail -20 >&2
  exit 1
fi

check_line() {
  if ! printf '%s\n' "$output" | grep -Fxq "$1"; then
    echo "[si-train-bridge] FAIL: missing expected line: $1" >&2
    printf '%s\n' "$output" | tail -20 >&2
    exit 1
  fi
}

check_line "[tb] PASS"
check_line "[tb] write id=0 addr=0x4000 bresp=0 latency_cycles=1195"
check_line "[tb] write id=1 addr=0x6000 bresp=0 latency_cycles=1276"
check_line "[tb] write id=2 addr=0x8000 bresp=0 latency_cycles=1356"
check_line "[tb] write id=3 addr=0x12000 bresp=0 latency_cycles=1437"
check_line "[tb] write id=4 addr=0x10000 bresp=0 latency_cycles=326"
check_line "[tb] read id=0 addr=0x4000 rresp=0 latency_cycles=93 data=match"
check_line "[tb] read id=1 addr=0x6000 rresp=0 latency_cycles=140 data=match"
check_line "[tb] read id=2 addr=0x8000 rresp=0 latency_cycles=187 data=match"
check_line "[tb] read id=3 addr=0x10000 rresp=0 latency_cycles=37 data=match"
check_line "[tb] read id=4 addr=0x12000 rresp=0 latency_cycles=197 data=match"

if [ ! -f "$DATABASE" ]; then
  echo "[si-train-bridge] FAIL: missing database $DATABASE" >&2
  exit 1
fi

python3 - "$DATABASE" <<'PY'
import sqlite3
import sys

database = sys.argv[1]
connection = sqlite3.connect(database)
command_rows = connection.execute(
    "SELECT c.name, cs.begin, cs.rank FROM command_strobes cs "
    "JOIN commands c ON c.id = cs.command_id "
    "ORDER BY cs.begin, cs.id").fetchall()
read_response = connection.execute(
    "SELECT nt.timestamp FROM command_strobes cs "
    "JOIN commands c ON c.id = cs.command_id "
    "JOIN nb_transports nt ON nt.transaction_id = cs.transaction_id "
    "JOIN phases p ON p.id = nt.phase_id "
    "WHERE c.name = 'RD' AND p.name = 'BEGIN_RESP' "
    "ORDER BY cs.begin LIMIT 1").fetchone()
connection.close()


def fail(message):
    print("[si-train-bridge] FAIL: " + message, file=sys.stderr)
    sys.exit(1)


training_names = {"MPC", "MRW", "VREFCA", "VREFCS"}
training = [(name, begin, rank) for name, begin, rank in command_rows
            if name in training_names]
expected = ["MPC"] * 5 + ["VREFCA", "VREFCS", "MRW", "MPC", "MPC"]
if [name for name, _, _ in training] != expected:
    fail("training sequence is " + ",".join(name for name, _, _ in training))
if any(rank != 0 for _, _, rank in training):
    fail("training command on an unexpected rank")
last_training_begin = max(begin for _, begin, _ in training)


def first_begin(command):
    return min((begin for name, begin, _ in command_rows if name == command),
               default=None)


first_act = first_begin("ACT")
first_wr = first_begin("WR")
first_rd = first_begin("RD")
if first_act is None or first_wr is None or first_rd is None:
    fail("missing ACT, WR, or RD command in database")
if read_response is None:
    fail("missing RD BEGIN_RESP timestamp in database")
read_response_begin = read_response[0]
for label, value in (("ACT", first_act), ("WR", first_wr), ("RD", first_rd),
                     ("RD BEGIN_RESP", read_response_begin)):
    if value <= last_training_begin:
        fail(label + " begins before the training sequence ends")

print("[si-train-bridge] training_order=" + ",".join(expected)
      + " last_training_begin=" + str(last_training_begin)
      + " first_act_begin=" + str(first_act)
      + " first_wr_begin=" + str(first_wr)
      + " first_rd_begin=" + str(first_rd)
      + " read_response_begin=" + str(read_response_begin))
PY

echo "[si-train-bridge] PASS"
