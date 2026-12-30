#!/usr/bin/env python3
"""
check_fonts.py — Verify that the book's fonts cover every non-ASCII character
used anywhere in the manuscript.

The Markdown source mixes plain ASCII with Greek letters, math operators,
dispatch diagrams (box drawing, arrows) and typographic punctuation in prose.
The design fonts (book/styles/preamble.tex) cover almost all of it; the
handful of exceptions are patched with \\newunicodechar fallbacks there, and
this script is the machine check that the patch list is complete — an
uncovered glyph would otherwise render as a blank/tofu box in the PDF.

The script inventories every unique non-ASCII character in the manuscript,
then reports which of the configured font groups (grouped exactly as the
preamble composes them) provide each glyph.

Sources are discovered from the book manifests: every `book/contents*.txt`
(one source path per line, relative to the repository root) plus every
Markdown front matter page under `book/frontmatter/`. If no manifest exists
yet, it falls back to all Markdown under `book/`. The mono face is read from
`mono-font:` in `book/metadata.yaml` (and any `book/metadata-*.yaml`, later
files win) so a book that changes its code face is checked against the right
font.

A character counts as covered for a group if *any* font in that group supplies
it (this mirrors how XeLaTeX falls back across the main + DejaVu Sans pair).
Characters the preamble draws another way are ignored by the group checks and
reported separately — see PREAMBLE_PATCHES.

Usage:
    python3 scripts/check_fonts.py                  # check the designed font set
    python3 scripts/check_fonts.py --font <name|path> ...   # check specific fonts
    python3 scripts/check_fonts.py --list           # print every unique non-ASCII char

Exit status is 0 when every glyph is covered, 1 when any are missing.
"""
import argparse
import glob
import os
import re
import subprocess
import sys
import unicodedata

from fontTools.ttLib import TTFont, TTCollection

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOOK = os.path.join(ROOT, "book")

# Glyphs the design fonts lack but that book/styles/preamble.tex draws anyway
# (synthesized superscripts and DejaVu Sans arrows). Keep this list in step
# with the \\newunicodechar patches in the preamble: it only says "the preamble
# guarantees this character", not "some font has it".
PREAMBLE_PATCHES = {
    0x2075: "⁵ → \\textsuperscript{5}",
    0x207B: "⁻ → \\textsuperscript{−}",
    0x25BA: "► → DejaVu Sans",
    0x25C4: "◄ → DejaVu Sans",
    0x25BC: "▼ → DejaVu Sans",
}


def manifest_sources():
    """Return body + front-matter Markdown paths named by the manifests.

    Manifest paths are relative to the repository root (see build.sh), so the
    body sources live beside `book/` rather than inside it.
    """
    paths = []
    manifests = sorted(glob.glob(os.path.join(BOOK, "contents*.txt")))
    for manifest in manifests:
        with open(manifest, encoding="utf-8") as fh:
            for raw in fh:
                line = raw.split("#", 1)[0].strip()
                if not line:
                    continue
                paths.append(os.path.normpath(os.path.join(ROOT, line)))
    paths.extend(sorted(glob.glob(os.path.join(BOOK, "frontmatter", "**", "*.md"),
                               recursive=True)))
    if not manifests:
        paths.extend(sorted(glob.glob(os.path.join(BOOK, "**", "*.md"),
                                      recursive=True)))
    # Preserve order, drop duplicates, and ignore anything that does not exist
    # (a manifest may name a file that is added later).
    seen, out = set(), []
    for p in paths:
        if p not in seen and os.path.isfile(p):
            seen.add(p)
            out.append(p)
    return out


def configured_mono_font():
    """Read `mono-font:` from the metadata files; later files win."""
    value = "JetBrainsMono Nerd Font"
    metadata_files = [os.path.join(BOOK, "metadata.yaml")]
    metadata_files.extend(sorted(glob.glob(os.path.join(BOOK, "metadata-*.yaml"))))
    key_re = re.compile(r"""^\s*mono-font\s*:\s*(.+?)\s*$""")
    for path in metadata_files:
        if not os.path.isfile(path):
            continue
        with open(path, encoding="utf-8") as fh:
            for line in fh:
                match = key_re.match(line)
                if match:
                    raw = match.group(1).strip()
                    if len(raw) >= 2 and raw[0] == raw[-1] and raw[0] in "\"'":
                        raw = raw[1:-1]
                    if raw:
                        value = raw
    return value


def default_groups():
    mono = configured_mono_font()
    # Mirror of the font groups declared in book/styles/preamble.tex. The
    # serif face (main prose) is TeX Gyre Pagella; it lacks a handful of prose
    # glyphs, which the preamble patches with explicit fallbacks (and pulls
    # ► ◄ ▼ from DejaVu Sans if they ever occur outside a code block). The mono
    # face is configured by `mono-font:` in book/metadata.yaml.
    return [
        ("main serif (prose): Pagella + DejaVu Sans fallback",
         ["TeX Gyre Pagella", "DejaVu Sans"]),
        ("sans (headings): Heros + DejaVu Sans fallback",
         ["TeX Gyre Heros", "DejaVu Sans"]),
        (f"mono (code): {mono}",
         [mono]),
    ]


def collect_chars(paths):
    """Return the sorted set of every non-ASCII character in the sources."""
    chars = set()
    for p in paths:
        with open(p, encoding="utf-8", errors="replace") as fh:
            chars.update(ch for ch in fh.read() if not ch.isascii())
    return chars


def resolve_font_path(font):
    """Return an absolute file path for a font family name or file path."""
    if os.path.isfile(font):
        return font
    out = subprocess.run(
        ["fc-match", "-f", "%{file}", font],
        capture_output=True, text=True, check=True,
    ).stdout.strip()
    return out or None


def cmap_for(path):
    """Return the union of unicode codepoints mapped by every cmap in a font."""
    cmaps = set()
    fonts = TTCollection(path, lazy=True).fonts if path.endswith(".ttc") \
        else [TTFont(path, lazy=True)]
    for f in fonts:
        for table in f["cmap"].tables:
            if table.isUnicode():
                cmaps.update(table.cmap.keys())
    return cmaps


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", action="append", default=[],
                    help="font family name or file path (repeatable); "
                         "defaults to the designed group set")
    ap.add_argument("--list", action="store_true",
                    help="list every unique non-ASCII character and exit")
    args = ap.parse_args()

    paths = manifest_sources()
    chars = collect_chars(paths)

    if args.list:
        print(f"{len(chars)} unique non-ASCII characters "
              f"across {len(paths)} source file(s):")
        for ch in sorted(chars):
            print(f"  U+{ord(ch):04X}  {ch}  {unicodedata.name(ch, '?')}")
        return 0

    if args.font:
        groups = [(f, [f]) for f in args.font]
    else:
        groups = default_groups()

    # Characters the preamble draws itself never count against a group; list
    # the ones the manuscript actually uses so the patch list stays visible.
    patched = sorted(ch for ch in chars if ord(ch) in PREAMBLE_PATCHES)

    all_ok = True
    for label, fonts in groups:
        cmap = set()
        for font in fonts:
            path = resolve_font_path(font)
            if not path:
                print(f"[missing-font] {label}: could not resolve '{font}'")
                all_ok = False
                continue
            cmap |= cmap_for(path)
        # U+200B (zero-width space) is invisible and needs no glyph, and the
        # preamble-patched characters are covered by construction.
        missing = sorted(ch for ch in chars
                         if ch != "\u200b" and ord(ch) not in cmap
                         and ord(ch) not in PREAMBLE_PATCHES)
        status = "OK" if not missing else "MISSING"
        print(f"[{status}] {label}")
        for ch in missing:
            print(f"        missing U+{ord(ch):04X}  {ch}  "
                  f"{unicodedata.name(ch, '?')}")
        if missing:
            all_ok = False

    for ch in patched:
        print(f"[patch] U+{ord(ch):04X}  {ch}  "
              f"{unicodedata.name(ch, '?')}  ({PREAMBLE_PATCHES[ord(ch)]})")

    print(f"checked {len(chars)} unique non-ASCII character(s) "
          f"in {len(paths)} source file(s)")
    print("\nEvery required glyph is covered." if all_ok
          else "\nAt least one glyph is NOT covered by the configured fonts.")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
