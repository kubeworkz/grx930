#!/usr/bin/env python3
"""Rebuild the synced copy of the pruned LVS deck that timed the compare.

The pruned deck (c930/asic_gf180mcu/build/lvs_chip/deck_pruned/gf180mcu.lvs) logs with
Logger.new($stdout). Ruby buffers that when stdout goes to a file, so klayout.log stops at
the last flushed line while the deck runs on. The synced copy adds 10 lines, only logging:

  * $stdout.sync = true and $stderr.sync = true (line buffering), after the logger line;
  * START/DONE markers around the substrate connections, align and compare steps, with
    the align and compare time in seconds.

The deck expands `# %include rule_decks/...` relative to its own directory, so this
script also copies the pruned deck's rule_decks beside the copy.  The generated files are
scratch: run this script when the timed log is needed, then pass
build/production/path_b/macro/lvs/deck_sync/gf180mcu.lvs as --deck.

    python build/production/path_b/macro/make_deck_sync.py   (python3 where available)
"""
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
SRC = ROOT / "c930/asic_gf180mcu/build/lvs_chip/deck_pruned"
OUT = ROOT / "build/production/path_b/macro/lvs/deck_sync"

EDITS = [
    ("logger = Logger.new($stdout)\n",
     "logger = Logger.new($stdout)\n$stdout.sync = true\n$stderr.sync = true\n"),
    ("# %include rule_decks/substrate_connections.lvs",
     "logger.info('START substrate connections')\n"
     "# %include rule_decks/substrate_connections.lvs\n"
     "logger.info('DONE substrate connections')"),
    ("\nalign\n",
     "\nt0 = Time.now\nlogger.info('START align')\nalign\n"
     "logger.info(\"DONE align #{Time.now - t0} s\")\n"),
    ("result = compare",
     "t1 = Time.now\nlogger.info('START compare')\nresult = compare\n"
     "logger.info(\"DONE compare #{Time.now - t1} s\")"),
]


def main():
    text = (SRC / "gf180mcu.lvs").read_text(newline="")
    for old, new in EDITS:
        if text.count(old) != 1:
            raise SystemExit("expected exactly one match for %r" % old)
        text = text.replace(old, new, 1)
    OUT.mkdir(parents=True, exist_ok=True)
    with open(OUT / "gf180mcu.lvs", "w", newline="\n") as fh:
        fh.write(text)
    shutil.copytree(SRC / "rule_decks", OUT / "rule_decks", dirs_exist_ok=True)
    print("wrote", OUT / "gf180mcu.lvs", "(10 added lines, LF)")
    print("copied rule_decks to", OUT / "rule_decks")


if __name__ == "__main__":
    main()
