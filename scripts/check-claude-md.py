#!/usr/bin/env python3
# This file is part of Euryale — https://github.com/pob31/Euryale
#
# Copyright (C) 2026 Pierre-Olivier Boulant
#
# Euryale is free software: you can redistribute it and/or modify it under the
# terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version. Euryale is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
# or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
# (LICENSE, at the repository root) for more details.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# After go.dot's scripts/check-claude-md.py.
"""CLAUDE.md drift gate.

Produces: nothing. Exits 0 when each section CLAUDE.md quotes is identical to its
         source, 1 with a diff when one has drifted.
Usage:   python3 scripts/check-claude-md.py
Needs:   python3 only.

CLAUDE.md quotes rules from the PRD and the plan. The document wins, and
CLAUDE.md is fixed by copying the section again. A section runs from its heading
to the next heading of any level.
"""

import difflib
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
PRD = "docs/Euryale per-note spatial synth host PRD.md"
PLAN = "docs/Euryale devplan phase 1.md"

SECTIONS = [
    (PRD, "### Terms"),
    (PRD, "### Real-time rules"),
    (PLAN, "### The detach rule"),
]


def section(path: Path, heading: str) -> list[str] | None:
    lines = [line.rstrip() for line in path.read_text(encoding="utf-8").splitlines()]
    if heading not in lines:
        return None
    start = lines.index(heading)
    body = [heading]
    for line in lines[start + 1:]:
        if line.startswith("#"):
            break
        body.append(line)
    while not body[-1]:
        body.pop()
    return body


def main() -> int:
    failed = False
    for source, heading in SECTIONS:
        want = section(REPO_ROOT / source, heading)
        got = section(REPO_ROOT / "CLAUDE.md", heading)
        if want is None or got is None:
            where = source if want is None else "CLAUDE.md"
            print(f"FAILED  {where} has no line reading exactly: {heading}")
            failed = True
        elif want != got:
            print(f"FAILED  {heading} has drifted. Copy it again from {source}:")
            print("\n".join(difflib.unified_diff(want, got, source, "CLAUDE.md", lineterm="")))
            failed = True
        else:
            print(f"  ok  {heading}")
    print("check-claude-md:", "FAILED" if failed else "ok")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
