#!/usr/bin/env python3
"""Check that every production listing in the manuscript is copied from the tree.

The authoring contract says a production listing is a compiled header or test
verbatim, a contiguous excerpt of one, or an @@INCLUDE / @@EXCERPT directive
that the Pandoc filter expands. "Production" means the `### Implementation`
section; illustrative snippets elsewhere are allowed to be shorter.

This script enforces the contract mechanically: every ```cpp fence inside an
Implementation section must equal a whole file under code/include or code/tests,
or the exact inclusive line range named by its @@EXCERPT directive, after
normalising line endings and trailing whitespace. Directives are validated
wherever they appear.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

SOURCE_FILES = sorted(
    list((ROOT / "code/include").rglob("*.hpp"))
    + list((ROOT / "code/tests").rglob("*.cpp"))
)


def normalise(text: str) -> str:
    lines = [line.rstrip() for line in text.replace("\r\n", "\n").split("\n")]
    while lines and not lines[0]:
        lines.pop(0)
    while lines and not lines[-1]:
        lines.pop()
    return "\n".join(lines)


INDEX: dict[str, list[Path]] = {}
for path in SOURCE_FILES:
    key = normalise(path.read_text(encoding="utf-8"))
    INDEX.setdefault(key, []).append(path)

EXCERPT = re.compile(r"^@@EXCERPT:([^:]+):(\d+):(\d+)@@$")


def excerpt_text(target: Path, first: int, last: int) -> str | None:
    """Return the normalised inclusive slice, or None for an invalid range."""
    lines = target.read_text(encoding="utf-8").replace("\r\n", "\n").split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    if first < 1 or last < first or last > len(lines):
        return None
    return normalise("\n".join(lines[first - 1:last]))


def check_directive(content: str, label: str, line: int,
                    problems: list[str]) -> bool:
    """Validate one directive block. Return True when it matches a source."""
    include = re.fullmatch(r"@@INCLUDE:(.+)@@", content.strip())
    if include:
        target = ROOT / include.group(1).strip()
        if not target.is_file():
            problems.append(
                f"{label}:{line}: missing include {include.group(1).strip()}")
            return False
        return True

    excerpt = EXCERPT.fullmatch(content.strip())
    if excerpt:
        path, first, last = excerpt.group(1), int(excerpt.group(2)), int(excerpt.group(3))
        target = ROOT / path
        if not target.is_file():
            problems.append(f"{label}:{line}: missing excerpt {path}")
            return False
        if excerpt_text(target, first, last) is None:
            problems.append(
                f"{label}:{line}: excerpt {path}:{first}:{last} is out of range")
            return False
        return True

    return False


def markdown_files() -> list[Path]:
    return sorted(ROOT.glob("volume-*/*.md")) + sorted(ROOT.glob("appendices/*.md"))


def implementation_sections(text: str) -> list[tuple[int, str]]:
    """Return (line offset, section text) for each Implementation section."""
    sections: list[tuple[int, str]] = []
    for match in re.finditer(r"^###\s+Implementation\b.*$", text, re.MULTILINE):
        rest = text[match.end():]
        end = re.search(r"^###\s+", rest, re.MULTILINE)
        chunk = rest[:end.start()] if end else rest
        offset = text[:match.end()].count("\n")
        sections.append((offset, chunk))
    return sections


def check_section(label: str, offset: int, chunk: str,
                  problems: list[str]) -> tuple[int, int]:
    checked = 0
    matched = 0
    in_fence = False
    language = ""
    start = 0
    body: list[str] = []

    for number, line in enumerate(chunk.split("\n"), start=offset + 1):
        if line.startswith("```"):
            if in_fence:
                in_fence = False
                if language in ("cpp", "hpp", "cc", "cxx"):
                    checked += 1
                    content = normalise("\n".join(body))
                    if content.startswith("@@"):
                        if check_directive(content, label, start, problems):
                            matched += 1
                    elif content in INDEX:
                        matched += 1
                    else:
                        first = next(
                            (ln.strip() for ln in body if ln.strip()), "")
                        problems.append(
                            f"{label}:{start}: {len(body)}-line cpp block is "
                            f"neither a whole source file nor an excerpt; "
                            f"starts with: {first[:70]}")
            else:
                in_fence = True
                stripped = line[3:].strip()
                language = stripped.split()[0] if stripped else ""
                start = number
                body = []
            continue
        if in_fence:
            body.append(line)

    if in_fence:
        problems.append(f"{label}: unclosed fence at line {start}")
    return checked, matched


def main() -> int:
    problems: list[str] = []
    checked = 0
    matched = 0

    for path in markdown_files():
        text = path.read_text(encoding="utf-8")
        for offset, chunk in implementation_sections(text):
            c, m = check_section(path.name, offset, chunk, problems)
            checked += c
            matched += m

        for match in re.finditer(r"@@INCLUDE:([^@\n]+)@@", text):
            target = ROOT / match.group(1).strip()
            if not target.is_file():
                problems.append(
                    f"{path.name}: missing include {match.group(1).strip()}")

        for match in re.finditer(r"@@EXCERPT:([^:]+):(\d+):(\d+)@@", text):
            target = ROOT / match.group(1).strip()
            first, last = int(match.group(2)), int(match.group(3))
            if not target.is_file():
                problems.append(
                    f"{path.name}: missing excerpt {match.group(1).strip()}")
            elif excerpt_text(target, first, last) is None:
                problems.append(
                    f"{path.name}: excerpt {match.group(1).strip()}:"
                    f"{first}:{last} is out of range")

    print(f"checked {checked} production cpp blocks against "
          f"{len(SOURCE_FILES)} source files: {matched} verified")
    if problems:
        print(f"LISTINGS: {len(problems)} problem(s)")
        for problem in problems:
            print(" -", problem)
        return 1
    print("LISTINGS: verbatim")
    return 0


if __name__ == "__main__":
    sys.exit(main())