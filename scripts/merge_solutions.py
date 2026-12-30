#!/usr/bin/env python3
"""Merge the staging solutions into Appendix C.

Chapter 1 already lives in the manual; Chapters 2-37 arrive as
appendices/solutions/sol-chNN.md. A staging file starts with the worked
solution body (a leading `### Chapter` or `#` heading is dropped), so the merge
inserts exactly one chapter heading and one separator.

Three outputs are written from the same staging files:

* appendices/app-c-solutions-manual.md   — the combined book (all 37 chapters)
* appendices/app-c-solutions-book-one.md — Book One (Chapters 1-17)
* appendices/app-c-solutions-book-two.md — Book Two (Chapters 18-37)

The header table is regenerated from scripts/scaffold_chapters.py so the row
list cannot drift from the catalogue.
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

BOOK_ONE = (1, 17)
BOOK_TWO = (18, 37)

SCOPE_NOTE = {
    "one": "This book carries the worked solutions for Chapters 1–17; the "
           "companion volume carries Chapters 18–37.",
    "two": "This book carries the worked solutions for Chapters 18–37; the "
           "companion volume carries Chapters 1–17.",
}


def strip_staging(text: str) -> str:
    lines = text.splitlines()
    while lines and (not lines[0].strip() or
                     lines[0].startswith("# ") or
                     lines[0].startswith("### Chapter")):
        lines.pop(0)
    return "\n".join(lines).strip() + "\n"


def chapter_1_block(manual: str) -> str:
    """The Chapter 1 heading and body, which exist only in the manual."""
    marker = re.search(r"^### Chapter 1\b.*$", manual, re.MULTILINE)
    if not marker:
        raise SystemExit("Appendix C has no '### Chapter 1' heading")
    end = re.search(r"^### Chapter 2\b", manual, re.MULTILINE)
    stop = end.start() if end else len(manual)
    return manual[marker.start():stop].rstrip() + "\n"


def staging(n: int) -> str | None:
    path = ROOT / "appendices/solutions" / f"sol-ch{n:02d}.md"
    if not path.is_file():
        return None
    return strip_staging(path.read_text(encoding="utf-8"))


def chapter_block(n: int, body: str) -> str:
    return f"\n### Chapter {n} — {TITLES[n]}\n\n{body}"


def merged(start: int, end: int, head: str, ch1: str,
           missing: list[int]) -> str:
    text = head + (("\n" + ch1) if ch1 else "")
    for n in range(max(start, 2), end + 1):
        body = staging(n)
        if body is None:
            missing.append(n)
            continue
        text += chapter_block(n, body)
    return text.rstrip() + "\n"


def words(text: str) -> int:
    return len(re.findall(r"\b[\w'’µ-]+\b", text))


def main() -> int:
    if not MANUAL.is_file():
        print("missing Appendix C", file=sys.stderr)
        return 1
    manual = MANUAL.read_text(encoding="utf-8")
    ch1 = chapter_1_block(manual)

    missing: list[int] = []
    outputs = {
        MANUAL: merged(1, 37, scaffold.appendix_c_md(), ch1, missing),
        ROOT / "appendices/app-c-solutions-book-one.md": merged(
            BOOK_ONE[0], BOOK_ONE[1],
            scaffold.appendix_c_md(list(range(BOOK_ONE[0], BOOK_ONE[1] + 1)),
                                   SCOPE_NOTE["one"]),
            ch1, missing),
        ROOT / "appendices/app-c-solutions-book-two.md": merged(
            BOOK_TWO[0], BOOK_TWO[1],
            scaffold.appendix_c_md(list(range(BOOK_TWO[0], BOOK_TWO[1] + 1)),
                                   SCOPE_NOTE["two"]),
            "", missing),
    }

    for path, text in outputs.items():
        path.write_text(text, encoding="utf-8")
        print(f"wrote {path.relative_to(ROOT)}: {words(text)} words")

    if missing:
        print("missing staging solutions: " +
              ", ".join(f"ch{n:02d}" for n in sorted(set(missing))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
