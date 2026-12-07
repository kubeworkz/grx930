#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
"""Fail when the plan or cost estimate drops the September qualifier.

Both documents were written in September 2026 around a SKY130 ChipIgnite shuttle
and a TSMC N28 production path. The program moved to the GF180MCU vehicle, so
every heading and total that names one of those paths now says "September" --
either the September option, the September option study, or "not current". The
qualifier is the only thing distinguishing a recorded option from a live plan,
which makes it worth a check rather than a habit.

What is checked, in each file given (default: the two manufacturing documents):

  headings  every ## to #### heading that names SKY130, N28, ChipIgnite,
            Efabless or "first silicon" must also contain "September", unless the
            section is marked descriptive: a heading followed, after any blank
            line, by the marker line in DESCRIPTIVE_MARKER. A tool-flow
            description or a metric comparison asserts no commitment, and the
            marker says so deliberately -- so it survives a rename of the section
            and a commitment heading cannot inherit it by accident.

  totals    every table row whose label names "first silicon" or "first N28
            silicon", and every row labelled Total that names SKY130 or N28,
            must contain "September". This is the level at which the two
            documents actually commit to a figure, so it is the level the sweep
            had to fix last: "Grand Total (first silicon)" and
            "Total First-Silicon (SKY130)" were the regressions.

Figures are never parsed, only the label text in front of them, so the check
cannot disagree with a document about a price. It reads the markdown as a
text file: no build, no dependencies, no network.

Usage:
  python3 scripts/check_doc_dates.py                 # both manufacturing docs
  python3 scripts/check_doc_dates.py path/to/doc.md  # any file, same rules

Exit status: 0 when every heading and total is qualified, 1 listing each
offender as file:line: reason, 2 on an unreadable file. A passing run ends with
the line `DOC DATES: PASS`, which is the evidence string chip_gates.sh matches.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

DOC_DIR = Path(__file__).resolve().parent.parent / "doc"
DEFAULT_FILES = (
    DOC_DIR / "GRX930_manufacturing_plan.md",
    DOC_DIR / "GRX930_cost_estimate.md",
)

# A descriptive section -- a tool-flow description, a metric comparison -- names a
# foundry without committing to it, so it needs no date. It says so with a marker
# line under its heading, not with its wording: renaming the section keeps the
# exemption, and adding the marker is the deliberate act that grants it, so a
# commitment heading cannot pick one up by being titled "Comparison".
DESCRIPTIVE_MARKER = "<!-- check_doc_dates: descriptive -->"

FOUNDRY = re.compile(r"SKY130|N28|ChipIgnite|Efabless|first[-\s]?silicon", re.IGNORECASE)
FIRST_SILICON = re.compile(r"first[-\s]?silicon", re.IGNORECASE)
TOTAL_LABEL = re.compile(r"\btotal\b", re.IGNORECASE)
PATH_NAME = re.compile(r"SKY130|N28|ChipIgnite", re.IGNORECASE)
HEADING = re.compile(r"^(#{2,4})\s+(.*)$")
QUALIFIER = "september"


def normalise(text: str) -> str:
    """Fold the non-breaking hyphens these documents use into ASCII ones."""
    return text.replace("\u2011", "-").replace("\u2010", "-")


def next_content_line(lines: list[str], after: int) -> str:
    """The first non-blank line after index `after`, normalised and stripped."""
    for line in lines[after:]:
        text = normalise(line).strip()
        if text:
            return text
    return ""


def check_file(path: Path) -> list[str]:
    try:
        raw = path.read_text(encoding="utf-8")
    except OSError as exc:  # unreadable file is a setup error, not a finding
        print(f"{path}: cannot read: {exc}", file=sys.stderr)
        raise SystemExit(2)

    problems: list[str] = []
    lines = raw.splitlines()
    descriptive = False  # is the enclosing section marked descriptive?
    for number, line in enumerate(lines, start=1):
        text = normalise(line)
        lowered = text.lower()

        heading = HEADING.match(text)
        if heading:
            title = normalise(heading.group(2).strip())
            descriptive = next_content_line(lines, number) == DESCRIPTIVE_MARKER
            if FOUNDRY.search(title) and QUALIFIER not in lowered and not descriptive:
                problems.append(f"{path}:{number}: heading names a path but not its date: {title}")
            continue

        if not text.lstrip().startswith("|"):
            continue
        if descriptive:  # comparison rows under a marked section, not commitments
            continue
        cells = [cell.strip() for cell in text.strip().strip("|").split("|")]
        if not cells:
            continue
        label = normalise(cells[0].strip("* ").strip())
        if QUALIFIER in lowered:
            continue
        if FIRST_SILICON.search(label) or (TOTAL_LABEL.search(label) and PATH_NAME.search(label)):
            problems.append(f"{path}:{number}: total row names a path but not its date: {label}")

    return problems


def main(argv: list[str]) -> int:
    paths = [Path(arg) for arg in argv[1:]] or list(DEFAULT_FILES)

    problems: list[str] = []
    for path in paths:
        problems.extend(check_file(path))

    if problems:
        for problem in problems:
            print(problem)
        print(f"\n{len(problems)} unqualified label(s): say which September option the path is.", file=sys.stderr)
        return 1

    for path in paths:
        print(f"ok  {path}")
    # One stable line for a gate harness to match, independent of the checkout
    # path: c930/asic_gf180mcu/build/chip_gates.sh quotes it as this gate's
    # evidence, the same way the other gates quote their own verdict lines.
    print("DOC DATES: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
