#!/usr/bin/env python3
"""Merge the staging solutions into Appendix C.

Chapter 1 already lives in the manual; Chapters 2-37 arrive as
appendices/solutions/sol-chNN.md. A staging file starts with the worked
solution body (a leading `### Chapter` or `#` heading is dropped), so the merge
inserts exactly one chapter heading and one separator.
"""
from __future__ import annotations

import importlib.util
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANUAL = ROOT / "appendices/app-c-solutions-manual.md"

spec = importlib.util.spec_from_file_location(
    "scaffold", ROOT / "scripts/scaffold_chapters.py")
scaffold = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scaffold)
TITLES = {c["n"]: c["title"] for c in scaffold.CATALOGUE}
FILES = {c["n"]: c["file"] for c in scaffold.CATALOGUE}


def strip_staging(text: str) -> str:
    lines = text.splitlines()
    while lines and (not lines[0].strip() or
                     lines[0].startswith("# ") or
                     lines[0].startswith("### Chapter")):
        lines.pop(0)
    return "\n".join(lines).strip() + "\n"


def main() -> int:
    if not MANUAL.is_file():
        print("missing Appendix C", file=sys.stderr)
        return 1
    text = MANUAL.read_text(encoding="utf-8")
    # Keep the front matter and Chapter 1, cut any previously merged chapters.
    marker = re.search(r"^### Chapter 2\b", text, re.MULTILINE)
    if marker:
        text = text[:marker.start()].rstrip() + "\n"

    missing: list[int] = []
    for n in range(2, 38):
        sol = ROOT / "appendices/solutions" / f"sol-ch{n:02d}.md"
        if not sol.is_file():
            missing.append(n)
            continue
        body = strip_staging(sol.read_text(encoding="utf-8"))
        text += f"\n### Chapter {n} — {TITLES[n]}\n\n{body}"

    MANUAL.write_text(text, encoding="utf-8")
    words = len(re.findall(r"\b[\w'’µ-]+\b", text))
    print(f"merged Appendix C: {words} words")
    if missing:
        print("missing staging solutions: " +
              ", ".join(f"ch{n:02d}" for n in missing))
    return 0


if __name__ == "__main__":
    sys.exit(main())