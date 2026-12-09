#!/usr/bin/env python3
"""Generate the two Pandoc syntax-highlighting themes used by the interiors.

Pandoc ships ready-made themes (pygments, tango, kate, ...). None of them match
the book's palette, so this script starts from Pandoc's own `pygments` theme and
re-colours the tokens.

Two themes are written, one per render mode (see book/config.env):

    book/styles/embedded.theme        colour interior
    book/styles/embedded-mono.theme   black-ink interior

The colour theme uses the muted navy / signal-green / amber palette defined in
`book/styles/preamble.tex`. The mono theme deliberately uses no colour and no
background fill: tokens are separated by weight, slant and a few clearly
distinct grey levels, so a black-ink printing stays crisp and a tinted code
panel can never become a grey block.

Alongside each theme, LaTeX fallbacks for Pandoc's token macros are written, so
that code in the separately-rendered front matter is styled even though the body
defines the macros:

    book/styles/highlighting-macros.tex
    book/styles/highlighting-macros-mono.tex

Usage
-----
    python3 scripts/make_highlight_theme.py
"""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STYLES_DIR = ROOT / "book" / "styles"

# Palette (keep in sync with book/styles/preamble.tex — colour mode)
INK = "#101828"
NAVY = "#16233F"
INDIGO = "#2B3A67"
TEAL = "#0E6E62"
AMBER = "#8A5A17"
PLUM = "#7B2E56"
SLATE = "#6B7280"
OPERATOR = "#444C5C"
RED = "#B3261E"
PAPER = "#F5F4EF"
RULE = "#CFC8B8"

# Grayscale palette (keep in sync with book/styles/preamble.tex — mono mode)
MONO_INK = "#000000"
MONO_DARK = "#333333"
MONO_MID = "#5A5A5A"
MONO_OP = "#1A1A1A"
MONO_PAGE = "#FFFFFF"


def style(colour: str, *, bold: bool = False, italic: bool = False) -> dict:
    return {
        "text-color": colour,
        "background-color": None,
        "bold": bold,
        "italic": italic,
        "underline": False,
    }


# Colour token map: token -> (colour, bold, italic).
COLOR_STYLES = {
    "Alert": (RED, True, False),
    "Annotation": (SLATE, False, True),
    "Attribute": (INDIGO, False, False),
    "BaseN": (TEAL, False, False),
    "BuiltIn": (AMBER, False, False),
    "Char": (AMBER, False, False),
    "Comment": (SLATE, False, True),
    "CommentVar": (SLATE, False, True),
    "Constant": (PLUM, False, False),
    "ControlFlow": (PLUM, True, False),
    "DataType": (TEAL, False, False),
    "DecVal": (TEAL, False, False),
    "Documentation": (SLATE, False, True),
    "Error": (RED, True, False),
    "Extension": (INK, False, False),
    "Float": (TEAL, False, False),
    "Function": (INDIGO, False, False),
    "Import": (NAVY, True, False),
    "Information": (SLATE, False, True),
    "Keyword": (NAVY, True, False),
    "Normal": (INK, False, False),
    "Operator": (OPERATOR, False, False),
    "Other": (INK, False, False),
    "Preprocessor": (AMBER, False, False),
    "RegionMarker": (SLATE, False, True),
    "SpecialChar": (AMBER, False, False),
    "SpecialString": (AMBER, False, False),
    "String": (AMBER, False, False),
    "Variable": (INK, False, False),
    "VerbatimString": (AMBER, False, False),
}

# Grayscale token map: no colour; structure carried by weight, slant and grey.
# Keywords and control flow go bold black (the strongest signal); comments grey
# italic (the quietest); literals and identifiers a clearly readable dark grey.
MONO_STYLES = {
    "Alert": (MONO_INK, True, False),
    "Annotation": (MONO_MID, False, True),
    "Attribute": (MONO_INK, False, False),
    "BaseN": (MONO_DARK, False, False),
    "BuiltIn": (MONO_DARK, False, False),
    "Char": (MONO_DARK, False, False),
    "Comment": (MONO_MID, False, True),
    "CommentVar": (MONO_MID, False, True),
    "Constant": (MONO_DARK, False, False),
    "ControlFlow": (MONO_INK, True, False),
    "DataType": (MONO_DARK, False, False),
    "DecVal": (MONO_DARK, False, False),
    "Documentation": (MONO_MID, False, True),
    "Error": (MONO_INK, True, False),
    "Extension": (MONO_INK, False, False),
    "Float": (MONO_DARK, False, False),
    "Function": (MONO_INK, False, False),
    "Import": (MONO_INK, True, False),
    "Information": (MONO_MID, False, True),
    "Keyword": (MONO_INK, True, False),
    "Normal": (MONO_INK, False, False),
    "Operator": (MONO_OP, False, False),
    "Other": (MONO_INK, False, False),
    "Preprocessor": (MONO_DARK, False, False),
    "RegionMarker": (MONO_MID, False, True),
    "SpecialChar": (MONO_DARK, False, False),
    "SpecialString": (MONO_DARK, False, False),
    "String": (MONO_DARK, False, False),
    "Variable": (MONO_INK, False, False),
    "VerbatimString": (MONO_DARK, False, False),
}


def base_theme() -> dict:
    """Pandoc's pygments theme, loaded from the installed pandoc."""
    try:
        raw = subprocess.run(
            ["pandoc", "--print-highlight-style", "pygments"],
            check=True, capture_output=True, text=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f"error: could not read pandoc's pygments theme: {exc}")
    return json.loads(raw)


def build_theme(styles: dict, *, text: str, background: str,
                line_number: str, line_number_bg: str) -> dict:
    theme = base_theme()
    theme["text-color"] = text
    theme["background-color"] = background
    theme["line-number-color"] = line_number
    theme["line-number-background-color"] = line_number_bg
    for token, (colour, bold, italic) in styles.items():
        theme["text-styles"][token] = style(colour, bold=bold, italic=italic)
    return theme


def emit(name: str, styles: dict, *, text: str, background: str,
         line_number: str, line_number_bg: str, macros: str) -> None:
    theme = build_theme(styles, text=text, background=background,
                        line_number=line_number, line_number_bg=line_number_bg)
    theme_path = STYLES_DIR / f"{name}.theme"
    theme_path.write_text(json.dumps(theme, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {theme_path.relative_to(ROOT)} "
          f"({len(theme['text-styles'])} token styles)")
    write_latex_macros(theme, STYLES_DIR / macros)


def main() -> None:
    STYLES_DIR.mkdir(parents=True, exist_ok=True)

    emit("embedded", COLOR_STYLES,
         text=INK, background=PAPER,
         line_number=SLATE, line_number_bg=RULE,
         macros="highlighting-macros.tex")

    emit("embedded-mono", MONO_STYLES,
         text=MONO_INK, background=MONO_PAGE,
         line_number=MONO_MID, line_number_bg=MONO_PAGE,
         macros="highlighting-macros-mono.tex")


def write_latex_macros(theme: dict, path: Path) -> None:
    r"""Emit LaTeX fallbacks for pandoc's syntax-highlighting token macros.

    Pandoc defines \AlertTok, \KeywordTok and friends in the document preamble,
    but only when the body itself contains highlighted code. The front matter is
    rendered as a separate markdown document, so without these fallbacks its
    code blocks would fail with "Undefined control sequence".
    """
    lines = [
        "% Generated by scripts/make_highlight_theme.py — do not edit by hand.",
        "% Fallback definitions for pandoc's highlighting token macros, in the",
        "% book's palette. Pandoc's own definitions take precedence when the",
        "% document body contains highlighted code.",
        "",
    ]
    for token, spec in theme["text-styles"].items():
        colour = spec.get("text-color") or theme.get("text-color") or "#101828"
        hexcolour = colour.lstrip("#").upper()
        prefix = ""
        if spec.get("bold"):
            prefix += r"\bfseries "
        if spec.get("italic"):
            prefix += r"\itshape "
        arg = "{" + r"\color[HTML]{" + hexcolour + "}" + prefix + "#1}"
        lines.append("\\providecommand{\\" + token + "Tok}[1]{" + arg + "}")
    lines.append("")
    path.write_text("\n".join(lines), encoding="utf-8")
    print(f"wrote {path.relative_to(ROOT)}")


if __name__ == "__main__":
    main()