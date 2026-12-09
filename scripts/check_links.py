#!/usr/bin/env python3
"""Check that every relative Markdown link resolves.

The manuscript is a set of Markdown files spread over the volume directories,
`appendices/`, and `book/frontmatter/`. A link such as
`../../code/include/can/frame.hpp` is easy to break when a file moves, so this
check runs in CI and from `make check-links`.

External links (http, https, mailto) and pure anchors are ignored. Fenced code
blocks are skipped: a shell transcript may legitimately contain brackets.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parent.parent

INLINE_LINK = re.compile(r"!?\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
REFERENCE_DEFINITION = re.compile(r"^\s{0,3}\[[^\]]+\]:\s*(\S+)", re.MULTILINE)
FENCE = re.compile(r"^\s*(```|~~~)")


def markdown_files(root: Path) -> list[Path]:
    files: list[Path] = []
    for path in sorted(root.rglob("*.md")):
        relative = path.relative_to(root)
        if relative.parts[:1] in {("dist",), ("code",)}:
            continue
        if "build" in relative.parts:
            continue
        files.append(path)
    return files


def stripped_lines(text: str) -> list[str]:
    """Drop fenced code blocks, preserving line count for diagnostics."""
    lines = text.splitlines()
    kept: list[str] = []
    inside = False
    fence = ""
    for line in lines:
        match = FENCE.match(line)
        if match:
            marker = match.group(1)
            if not inside:
                inside = True
                fence = marker
            elif marker == fence:
                inside = False
            kept.append("")
            continue
        kept.append("" if inside else line)
    return kept


def targets(text: str) -> list[str]:
    body = "\n".join(stripped_lines(text))
    found = [match.group(1) for match in INLINE_LINK.finditer(body)]
    found.extend(match.group(1) for match in REFERENCE_DEFINITION.finditer(body))
    return found


def is_external(target: str) -> bool:
    lowered = target.lower()
    return (lowered.startswith(("http://", "https://", "mailto:", "tel:"))
            or lowered.startswith("#"))


def check(root: Path) -> list[str]:
    problems: list[str] = []
    for path in markdown_files(root):
        text = path.read_text(encoding="utf-8")
        for target in targets(text):
            if is_external(target):
                continue
            clean = unquote(target.split("#", 1)[0].strip())
            if not clean:
                continue
            resolved = (path.parent / clean).resolve()
            try:
                resolved.relative_to(root.resolve())
            except ValueError:
                problems.append(
                    f"{path.relative_to(root)}: link escapes the repository: {target}")
                continue
            if not resolved.exists():
                problems.append(
                    f"{path.relative_to(root)}: missing target: {target}")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=ROOT,
                        help="repository root (default: parent of scripts/)")
    args = parser.parse_args()

    problems = check(args.root)
    for problem in problems:
        print(problem, file=sys.stderr)
    files = markdown_files(args.root)
    print(f"checked {len(files)} Markdown files: "
          + ("all relative links resolve" if not problems
             else f"{len(problems)} broken link(s)"))
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())