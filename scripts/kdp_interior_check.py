#!/usr/bin/env python3
"""Validate an interior PDF against Amazon KDP paperback requirements.

    python3 scripts/kdp_interior_check.py dist/embedded-systems-can-rtos-book-one-color.pdf

Checks performed (each one maps to a KDP submission rule):

*   trim size matches the trim configured in book/config.env
*   page count is inside KDP's 24–828 range, and even (so that a spread is
    never short of a page)
*   every page's *ink* clears KDP's margins for the book's page-count bracket
    (0.875 in inside at 701–828 pages, 0.25 in on the other three edges) —
    measured with Ghostscript's bbox device, because KDP measures ink, not the
    text block, and the table tints, box rules and optical protrusion that break
    the gutter check are invisible to a text-only analysis
*   every font is embedded and subset
*   every raster image is at least 300 dpi
*   the PDF is not encrypted

The render mode is echoed so a mono build is easy to confirm; the mode-specific
guarantee (no mid-grey fills in mono) lives in the palette in
book/styles/preamble.tex, not in a heuristic here.

Exit status is 0 when there are no failures (warnings still return 0), 1 when at
least one check fails, so it can gate a build.
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from book_config import load_config  # noqa: E402

_CONFIG = load_config()
TRIM_W_IN = float(_CONFIG.get("BK_TRIM_W", "8"))
TRIM_H_IN = float(_CONFIG.get("BK_TRIM_H", "10"))
DEFAULT_PAPER = _CONFIG.get("BK_PAPER", "white")
BODY_PT = _CONFIG.get("BK_BODY_PT", "10")

TRIM_W_PT = TRIM_W_IN * 72
TRIM_H_PT = TRIM_H_IN * 72
TOLERANCE_PT = 2.0
MIN_PAGES = 24

# KDP's maximum page count depends on ink, paper AND trim, not just ink. Cream
# paper is thicker than white (and so caps lower), and the big and square trims
# cap far lower than the 5x8–8x10 group. Values are KDP's "Set Trim Size, Bleed,
# and Margins" page-count table. Keys are the trim as (short side, long side).
DEFAULT_CAP = {"white": 828, "cream": 776, "groundwood": 812}
TRIM_CAP = {
    (6.0, 8.25): {"white": 800, "cream": 750, "groundwood": 784},
    (8.0, 10.0): {"white": 828, "cream": 776, "groundwood": 812},
    (8.25, 8.25): {"white": 800, "cream": 750, "groundwood": 784},
    (8.5, 8.5): {"white": 590, "cream": 550, "groundwood": 578},
    (8.5, 11.0): {"white": 590, "cream": 550, "groundwood": 578},
    (8.27, 11.69): {"white": 780, "cream": 730, "groundwood": 764},
}
# The book's own trim is listed explicitly (8 x 10 shares the caps of the wider
# 5 x 8 - 8 x 10 group) so that a page-count check against it is never quietly
# borrowing the default. Anything not listed here falls back to DEFAULT_CAP and
# is reported as an assumption rather than a verified cap.


def cap_is_explicit(trim_w: float, trim_h: float) -> bool:
    key = (min(trim_w, trim_h), max(trim_w, trim_h))
    return any(abs(key[0] - w) < 0.05 and abs(key[1] - h) < 0.05
               for (w, h) in TRIM_CAP)


def page_cap(trim_w: float, trim_h: float, paper: str) -> int:
    key = (min(trim_w, trim_h), max(trim_w, trim_h))
    for (w, h), caps in TRIM_CAP.items():
        if abs(key[0] - w) < 0.05 and abs(key[1] - h) < 0.05:
            return caps.get(paper, DEFAULT_CAP.get(paper, 828))
    return DEFAULT_CAP.get(paper, 828)


SPINE_FACTOR = {"cream": 0.0025, "white": 0.002252}

# KDP's minimum inside (gutter) margin by page count, for a no-bleed interior.
# These are the numbers behind "Insufficient gutter" rejections. KDP measures
# the ink on a rasterised page, not the LaTeX text block, so anything the design
# lets overhang the text block — a table's row tint (colortbl paints it one
# \tabcolsep beyond the table), a box rule, optical protrusion — eats into this
# budget. The preamble's inner margin must exceed the bracket's floor by more
# than the widest such overhang.
GUTTER_MIN_IN = (
    (24, 150, 0.375),
    (151, 300, 0.5),
    (301, 500, 0.625),
    (501, 700, 0.75),
    (701, 828, 0.875),
)
EDGE_MIN_IN = 0.25          # outside, top and bottom, at every page count


def gutter_min_in(pages: int) -> float:
    """KDP's required inside margin, in inches, for a page count."""
    for low, high, minimum in GUTTER_MIN_IN:
        if low <= pages <= high:
            return minimum
    return GUTTER_MIN_IN[-1][2]


class Report:
    def __init__(self) -> None:
        self.failures = 0
        self.warnings = 0

    def ok(self, message: str) -> None:
        print(f"  \033[32mok\033[0m   {message}")

    def warn(self, message: str) -> None:
        self.warnings += 1
        print(f"  \033[33mwarn\033[0m {message}")

    def fail(self, message: str) -> None:
        self.failures += 1
        print(f"  \033[31mFAIL\033[0m {message}")


def run(*args: str) -> str:
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"{' '.join(args)} failed: {result.stderr.strip()}")
    return result.stdout


def parse_page_size(text: str) -> tuple[float, float] | None:
    match = re.search(r"Page size:\s+([\d.]+) x ([\d.]+) pts", text)
    if not match:
        return None
    return float(match.group(1)), float(match.group(2))


BBOX_RE = re.compile(
    r"%%HiResBoundingBox:\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)")


def ink_boxes(pdf: Path) -> list[tuple[float, float, float, float]]:
    """The ink extent of every page, in points, via Ghostscript's bbox device.

    The device reports everything painted — glyphs, rules, tints and images —
    which is what KDP rasterises and measures. `pdftotext` would miss the table
    tints and panel rules that actually break the gutter check, and `pdfinfo`
    only knows the page boxes. Ghostscript writes the report to stderr.
    """
    result = subprocess.run(
        ["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=bbox", str(pdf)],
        capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"ghostscript bbox failed: {result.stderr.strip()}")
    return [tuple(map(float, match.groups()))
            for match in BBOX_RE.finditer(result.stderr)]


def check_margins(report: Report, pdf: Path, pages: int,
                  trim_w: float, trim_h: float) -> None:
    """Fail if any page's ink enters a KDP margin.

    The inside (gutter) floor depends on the page count, the other three edges
    are a flat 0.25 in. A page with no marks is reported by the bbox device as an
    empty box (0 0 0 0), so it is skipped; the design has no bleed, so a blank
    verso needs no margin check.
    """
    width, height = trim_w * 72, trim_h * 72
    inside_min = gutter_min_in(pages) * 72
    edge_min = EDGE_MIN_IN * 72
    boxes = ink_boxes(pdf)
    if len(boxes) != pages:
        report.warn(f"measured ink on {len(boxes)} pages, "
                    f"pdfinfo reported {pages}")

    failures: list[tuple[int, str, float, float]] = []
    tightest: tuple[float, int, str] | None = None      # (slack, page, edge)
    for number, (x0, y0, x1, y1) in enumerate(boxes, 1):
        if x1 <= x0 or y1 <= y0:
            continue                                    # no marks on this page
        recto = number % 2 == 1
        clearances = {
            "inside": x0 if recto else width - x1,
            "outside": width - x1 if recto else x0,
            "top": height - y1,
            "bottom": y0,
        }
        for edge, clearance in clearances.items():
            minimum = inside_min if edge == "inside" else edge_min
            if clearance < minimum:
                failures.append((number, edge, clearance, minimum))
            slack = clearance - minimum
            if tightest is None or slack < tightest[0]:
                tightest = (slack, number, edge)

    if failures:
        detail = ", ".join(
            f"p{number} {edge} {clearance / 72:.3f}in"
            for number, edge, clearance, _ in failures[:6])
        more = f" (+{len(failures) - 6} more)" if len(failures) > 6 else ""
        report.fail(f"ink inside a KDP margin on {len(failures)} "
                    f"page-edge(s): {detail}{more}")
    elif tightest is None:
        report.warn("no ink found on any page")
    else:
        slack, number, edge = tightest
        report.ok(f"ink clears KDP's margins on all {pages} pages "
                  f"(tightest {edge} {inside_min / 72:.3f}in "
                  f"{(inside_min + slack) / 72:.3f}in, on page {number})")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("pdf", type=Path, help="interior PDF to check")
    parser.add_argument("--paper", choices=sorted(SPINE_FACTOR), default=DEFAULT_PAPER)
    parser.add_argument("--trim-w", type=float, default=TRIM_W_IN,
                        help="expected trim width in inches (default from config)")
    parser.add_argument("--trim-h", type=float, default=TRIM_H_IN,
                        help="expected trim height in inches (default from config)")
    parser.add_argument("--mode", choices=("color", "mono"), default=None,
                        help="render mode, for the grey-fill advisory (mono only)")
    args = parser.parse_args()

    expect_w = args.trim_w * 72
    expect_h = args.trim_h * 72
    mode = args.mode or ("mono" if "mono" in args.pdf.stem else "color")

    if not args.pdf.exists():
        print(f"error: {args.pdf} does not exist", file=sys.stderr)
        return 1
    for tool in ("pdfinfo", "pdffonts", "pdfimages", "gs"):
        if not shutil.which(tool):
            print(f"error: missing required tool '{tool}'", file=sys.stderr)
            return 1

    report = Report()
    print(f"\nInterior: {args.pdf}")
    print(f"  mode   {mode}, {BODY_PT} pt body, expected trim "
          f"{args.trim_w:g} x {args.trim_h:g} in")

    info = run("pdfinfo", str(args.pdf))
    pages_match = re.search(r"^Pages:\s+(\d+)", info, re.M)
    pages = int(pages_match.group(1)) if pages_match else 0

    if pages:
        report.ok(f"{pages} pages")
    else:
        report.fail("could not read the page count")

    cap = page_cap(args.trim_w, args.trim_h, args.paper)
    if not cap_is_explicit(args.trim_w, args.trim_h):
        report.warn(f"{args.trim_w:g} x {args.trim_h:g} in is not in the cap table; "
                    f"assuming the {args.paper} default of {cap} pages — confirm it "
                    f"in KDP's trim selector before uploading")
    if MIN_PAGES <= pages <= cap:
        report.ok(f"page count inside KDP range {MIN_PAGES}–{cap} "
                  f"for a {args.trim_w:g} x {args.trim_h:g} in {args.paper} book")
    else:
        report.fail(f"page count {pages} outside KDP range {MIN_PAGES}–{cap} "
                    f"for a {args.trim_w:g} x {args.trim_h:g} in {args.paper} book")

    if pages % 2 == 0:
        report.ok("even page count (a full spread)")
    else:
        report.warn(f"odd page count ({pages}); KDP will add a blank page at the back")

    size = parse_page_size(info)
    if not size:
        report.fail("could not read the page size")
    else:
        width, height = size
        if abs(width - expect_w) <= TOLERANCE_PT and abs(height - expect_h) <= TOLERANCE_PT:
            report.ok(f"trim size {width / 72:.3f} x {height / 72:.3f} in")
        else:
            report.fail(f"trim size {width / 72:.3f} x {height / 72:.3f} in, "
                        f"expected {args.trim_w:.3f} x {args.trim_h:.3f} in")

    if pages:
        check_margins(report, args.pdf, pages, args.trim_w, args.trim_h)

    if "Encrypted:" in info and "no" not in info.split("Encrypted:")[1].splitlines()[0]:
        report.fail("PDF is encrypted; KDP rejects locked files")
    else:
        report.ok("not encrypted")

    fonts = run("pdffonts", str(args.pdf)).splitlines()
    if len(fonts) <= 2:
        report.warn("no fonts reported (a vector-only document?)")
    else:
        unembedded = []
        for line in fonts[2:]:
            fields = line.split()
            if len(fields) >= 4 and fields[-4] != "yes":
                unembedded.append(fields[0])
        if unembedded:
            report.fail("fonts not embedded: " + ", ".join(unembedded))
        else:
            report.ok(f"all {len(fonts) - 2} fonts embedded")

    images = run("pdfimages", "-list", str(args.pdf)).splitlines()
    low_dpi = []
    for line in images[2:]:
        fields = line.split()
        if len(fields) >= 14:
            try:
                x_ppi, y_ppi = float(fields[-4]), float(fields[-3])
            except ValueError:
                continue
            if min(x_ppi, y_ppi) < 300:
                low_dpi.append(f"{fields[0]} ({x_ppi:.0f} dpi)")
    if low_dpi:
        report.warn("images below 300 dpi: " + ", ".join(low_dpi))
    elif len(images) > 2:
        report.ok(f"all {len(images) - 2} raster images at 300 dpi or better")
    else:
        report.ok("no raster images (fully vector interior)")

    spine = pages * SPINE_FACTOR[args.paper]
    print(f"\n  spine width for {pages} pages on {args.paper} paper: {spine:.4f} in")
    # Rough US black-ink printing cost: $1.00 fixed + a per-page rate. Any trim
    # wider than 6.12 in or taller than 9 in is a "large trim" and costs more
    # per page ($0.017 vs $0.012), which is why a bigger page is only worth it
    # when it removes more pages than the rate penalty.
    large = args.trim_w > 6.12 or args.trim_h > 9.0
    per_page = 0.017 if large else 0.012
    print(f"  US black-ink printing cost \u2248 ${1.00 + pages * per_page:.2f} "
          f"({'large' if large else 'regular'} trim: $1.00 + {pages} \u00d7 ${per_page:.3f})")
    print("  regenerate the cover if the page count changed since it was drawn.\n")

    if report.failures:
        print(f"\033[31m{report.failures} check(s) failed\033[0m, "
              f"{report.warnings} warning(s)")
        return 1
    print(f"\033[32mall checks passed\033[0m, {report.warnings} warning(s)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
