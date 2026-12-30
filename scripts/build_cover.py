#!/usr/bin/env python3
"""Cover artwork and interior motifs for Embedded Systems with CAN and RTOS.

Everything is generated procedurally with Pillow + NumPy: no stock art, no
external fonts to install, no ImageMagick.

What it produces
----------------
assets/cover/                       the combined book's cover set
assets/cover-book-one/              the Book One split edition's cover set
assets/cover-book-two/              the Book Two split edition's cover set
    paperback-cover-<N>pp.pdf      KDP paperback full wrap (back + spine + front)
    paperback-cover-<N>pp.png      300 dpi proof of the same file
    front-cover-preview.png        front cover only, for thumbnails
    ebook-cover.jpg                1600 x 2560 RGB JPEG for the Kindle edition
    cover-spec.md                  every measurement KDP asks for
assets/art/
    title-motif.png                transparent motif for the title page
    part-0X-*.png                  transparent motif for each part page

The back-cover headline and body copy come from `back-headline` and `back-copy`
in book/metadata.yaml (with the edition overlay applied by build.sh); the
built-in copy of each edition is the fallback when those keys are absent.

Amazon KDP rules implemented here
---------------------------------
*   Trim size comes from book/config.env (8 x 10 in for this edition, with the
    interior set at 10 pt so that the book fits that trim's 828-page cap). Cover
    file = (0.125 + trim + spine + trim + 0.125) wide x (trim + 0.25) tall.
*   Bleed: 0.125 in on the top, bottom, and outside edges.
*   Spine width: pages x 0.002252 in (white paper) or x 0.0025 in (cream paper).
*   Safety margin: 0.25 in from every trim edge; spine text needs 0.0625 in of
    clearance and is only allowed from 79 pages up.
*   Barcode keep-out: 2 x 1.2 in, 0.25 in in from the bottom-right of the back
    cover.
*   Single flattened PDF, all fonts rasterised into the artwork, 300 dpi,
    sRGB (no colour profile attached), no crop marks.
*   eBook cover: JPEG, RGB, 1.6:1, 1600 x 2560 px (KDP recommends 2560 x 1600
    and accepts any size with at least 1000 px on the long edge).

Usage
-----
    python3 scripts/build_cover.py --pages 640 --edition book-one
    python3 scripts/build_cover.py --art-only
    python3 scripts/build_cover.py --spec-only
"""

from __future__ import annotations

import argparse
import math
import random
import re
import struct
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent

# book/config.env is the single source of truth for the trim and paper stock.
# It is plain KEY=VALUE text, parsed here through scripts/book_config.py.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from book_config import load_config  # noqa: E402

_CONFIG = load_config()


# ---------------------------------------------------------------------------
#  Metadata — book/metadata.yaml (+ edition overrides), no YAML dependency
# ---------------------------------------------------------------------------
def _unquote(value: str) -> str:
    value = value.strip()
    if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
        return value[1:-1]
    return value


def read_metadata(paths: list[Path]) -> dict[str, str]:
    """Read simple `key: value` scalars and literal/folded block scalars.

    Files are read in order and later files win, so an edition override can
    replace any base field without repeating the ones it keeps.
    """
    meta: dict[str, str] = {}
    key_re = re.compile(r"^([A-Za-z0-9_-]+)\s*:\s*(.*)$")
    for path in paths:
        if not path or not path.is_file():
            continue
        lines = path.read_text(encoding="utf-8").splitlines()
        i = 0
        while i < len(lines):
            line = lines[i]
            if not line or line.lstrip().startswith("#") or line[0].isspace():
                i += 1
                continue
            match = key_re.match(line)
            if not match:
                i += 1
                continue
            key, raw = match.group(1), match.group(2).strip()
            if raw in ("|", ">", "|-", ">-", "|+", ">+"):
                block: list[str] = []
                i += 1
                while i < len(lines):
                    nxt = lines[i]
                    if nxt.strip() == "":
                        block.append("")
                        i += 1
                        continue
                    if not nxt[0].isspace():
                        break
                    block.append(nxt.strip())
                    i += 1
                joiner = " " if raw.startswith(">") else "\n"
                meta[key] = joiner.join(block).strip()
                continue
            meta[key] = _unquote(raw)
            i += 1
    return meta


def metadata_paths(explicit: list[Path]) -> list[Path]:
    if explicit:
        return explicit
    base = ROOT / "book" / "metadata.yaml"
    return [base] if base.is_file() else []


def back_copy_paragraphs(text: str) -> list[str]:
    """Split `back-copy` into one paragraph per blank line, whitespace folded."""
    paragraphs = re.split(r"\n\s*\n", text)
    return [" ".join(p.split()) for p in paragraphs if p.strip()]


# ---------------------------------------------------------------------------
#  Book geometry (inches)
# ---------------------------------------------------------------------------
TRIM_W = float(_CONFIG.get("BK_TRIM_W", "8"))
TRIM_H = float(_CONFIG.get("BK_TRIM_H", "10"))
DEFAULT_PAPER = _CONFIG.get("BK_PAPER", "white")
BLEED = 0.125
SAFE = 0.25           # KDP safety margin from the trim edge
SPINE_CLEAR = 0.0625  # clearance between spine text and the fold
BARCODE_W = 2.0
BARCODE_H = 1.2
SPINE_FACTOR = {"white": 0.002252, "cream": 0.0025}
MIN_SPINE_TEXT_PAGES = 79

# ---------------------------------------------------------------------------
#  Palette — shared with book/styles/preamble.tex and the highlight theme
# ---------------------------------------------------------------------------
INK = (16, 24, 40)
NAVY_DEEP = (8, 13, 26)
NAVY = (22, 35, 63)
INDIGO = (43, 58, 103)
TEAL = (14, 110, 98)
TEAL_LIGHT = (58, 167, 154)
AMBER = (180, 119, 26)
AMBER_LIGHT = (224, 163, 62)
CREAM = (245, 242, 234)
PAPER = (244, 241, 233)
SLATE = (140, 154, 176)


@dataclass
class Geometry:
    """Every measurement of the printed cover, in inches and in pixels."""

    pages: int
    paper: str = "cream"
    dpi: int = 300
    trim_w: float = TRIM_W
    trim_h: float = TRIM_H

    spine: float = field(init=False)
    width: float = field(init=False)
    height: float = field(init=False)

    def __post_init__(self) -> None:
        self.spine = round(self.pages * SPINE_FACTOR[self.paper], 4)
        self.width = round(2 * BLEED + 2 * self.trim_w + self.spine, 4)
        self.height = round(self.trim_h + 2 * BLEED, 4)

    def px(self, inches: float) -> int:
        return int(round(inches * self.dpi))

    @property
    def size(self) -> tuple[int, int]:
        return self.px(self.width), self.px(self.height)

    @property
    def spine_x0(self) -> float:
        return BLEED + self.trim_w

    @property
    def front_x0(self) -> float:
        return BLEED + self.trim_w + self.spine

    @property
    def front_x1(self) -> float:
        return BLEED + self.trim_w + self.spine + self.trim_w

    @property
    def spine_text_ok(self) -> bool:
        return self.pages >= MIN_SPINE_TEXT_PAGES

    def box(self, x0: float, y0: float, x1: float, y1: float) -> tuple[int, int, int, int]:
        return (self.px(x0), self.px(y0), self.px(x1), self.px(y1))


# ---------------------------------------------------------------------------
#  Fonts — all free / open licensed (see book/styles/FONTS.md)
# ---------------------------------------------------------------------------
FONT_CANDIDATES = {
    "display": [
        "/usr/share/fonts/truetype/lato/Lato-Black.ttf",
        "/usr/share/fonts/truetype/lato/Lato-Heavy.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
    ],
    "sans_bold": [
        "/usr/share/fonts/truetype/lato/Lato-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
    ],
    "sans": [
        "/usr/share/fonts/truetype/lato/Lato-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    ],
    "sans_light": [
        "/usr/share/fonts/truetype/lato/Lato-Light.ttf",
        "/usr/share/fonts/truetype/lato/Lato-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    ],
    "serif": [
        "/usr/share/texmf/fonts/opentype/public/tex-gyre/texgyrepagella-regular.otf",
        "/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf",
    ],
    "serif_italic": [
        "/usr/share/texmf/fonts/opentype/public/tex-gyre/texgyrepagella-italic.otf",
        "/usr/share/fonts/truetype/liberation/LiberationSerif-Italic.ttf",
    ],
    "mono": [
        "/usr/local/share/fonts/JetBrainsMonoNerdFont-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    ],
    "mono_bold": [
        "/usr/local/share/fonts/JetBrainsMonoNerdFont-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
    ],
}


def resolve_font(role: str) -> str:
    for path in FONT_CANDIDATES[role]:
        if Path(path).exists():
            return path
    query = {"display": "Lato:style=Black", "mono": "DejaVu Sans Mono"}.get(role, "Lato")
    try:
        found = subprocess.run(["fc-match", "-f", "%{file}", query],
                               capture_output=True, text=True, check=True).stdout
        if found and Path(found).exists():
            return found
    except (OSError, subprocess.CalledProcessError):
        pass
    sys.exit(f"error: no font found for role '{role}'")


FONTS = {role: resolve_font(role) for role in FONT_CANDIDATES}


class FontBook:
    """Caches PIL font objects at a given pixel size."""

    def __init__(self, dpi: int) -> None:
        self.dpi = dpi
        self._cache: dict[tuple[str, int], ImageFont.FreeTypeFont] = {}

    def pt(self, points: float) -> int:
        return max(6, int(round(points * self.dpi / 72)))

    def get(self, role: str, points: float) -> ImageFont.FreeTypeFont:
        size = self.pt(points)
        key = (role, size)
        if key not in self._cache:
            self._cache[key] = ImageFont.truetype(FONTS[role], size)
        return self._cache[key]


# ---------------------------------------------------------------------------
#  Drawing primitives
# ---------------------------------------------------------------------------
def lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def mix(c1: tuple[int, int, int], c2: tuple[int, int, int], t: float) -> tuple[int, int, int]:
    return tuple(int(round(lerp(a, b, t))) for a, b in zip(c1, c2))


def vertical_gradient(size: tuple[int, int], top: tuple[int, int, int],
                      bottom: tuple[int, int, int]) -> Image.Image:
    """A smooth, band-free vertical gradient built with NumPy."""
    w, h = size
    ramp = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None]
    top_arr = np.array(top, dtype=np.float32)
    bottom_arr = np.array(bottom, dtype=np.float32)
    rows = top_arr + (bottom_arr - top_arr) * ramp
    arr = np.repeat(rows[:, None, :], w, axis=1).astype(np.uint8)
    return Image.fromarray(arr, "RGB")


def diagonal_gradient(size: tuple[int, int], a: tuple[int, int, int],
                      b: tuple[int, int, int], angle: float = 60.0) -> Image.Image:
    w, h = size
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    theta = math.radians(angle)
    proj = xx * math.cos(theta) + yy * math.sin(theta)
    proj = (proj - proj.min()) / max(1e-6, proj.max() - proj.min())
    arr = (np.array(a, np.float32) + (np.array(b, np.float32) - np.array(a, np.float32))
           * proj[..., None]).astype(np.uint8)
    return Image.fromarray(arr, "RGB")


def radial_glow(size: tuple[int, int], centre: tuple[float, float], radius: float,
                colour: tuple[int, int, int], strength: float = 1.0,
                supersample: int = 4) -> Image.Image:
    """Additive soft light: an RGBA layer holding a radial falloff.

    The falloff is mathematically smooth, so it is evaluated on a grid
    `supersample` times smaller and then scaled up. That keeps cover generation
    to a few seconds even at 300 dpi.
    """
    w, h = size
    sw, sh = max(8, w // supersample), max(8, h // supersample)
    yy, xx = np.mgrid[0:sh, 0:sw].astype(np.float32)
    sx, sy = sw / w, sh / h
    cx, cy = centre[0] * sx, centre[1] * sy
    dist = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / max(1.0, radius * sx)
    falloff = np.clip(1.0 - dist, 0.0, 1.0) ** 2.2
    alpha = (falloff * 255.0 * strength).astype(np.uint8)
    rgb = np.zeros((sh, sw, 3), dtype=np.uint8)
    rgb[..., 0], rgb[..., 1], rgb[..., 2] = colour
    layer = Image.fromarray(np.dstack([rgb, alpha]), "RGBA")
    return layer.resize(size, Image.BILINEAR)


def screen(base: Image.Image, layer: Image.Image) -> Image.Image:
    """Screen blend that respects the layer's alpha channel.

    Converting RGBA to RGB silently drops the alpha, which would screen a full
    disc of colour into the background instead of a soft falloff. The layer is
    therefore composited over black first, so that alpha *scales* the colour.
    """
    rgb = layer.convert("RGB") if layer.mode == "RGB" else layer.convert("RGB")
    if "A" in layer.getbands():
        rgb = Image.composite(rgb, Image.new("RGB", layer.size, (0, 0, 0)),
                              layer.getchannel("A"))
    return ImageChops.screen(base.convert("RGB"), rgb)


def dot_grid(size: tuple[int, int], step: int, colour: tuple[int, int, int],
             alpha: int = 22, radius: int = 2) -> Image.Image:
    """A faint Cartesian grid of dots — the book's structural texture."""
    layer = Image.new("RGBA", size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(layer)
    for y in range(step // 2, size[1], step):
        for x in range(step // 2, size[0], step):
            draw.ellipse((x - radius, y - radius, x + radius, y + radius),
                         fill=colour + (alpha,))
    return layer


def vignette_mask(size: tuple[int, int], strength: float = 0.5,
                  supersample: int = 6) -> Image.Image:
    w, h = size
    sw, sh = max(8, w // supersample), max(8, h // supersample)
    yy, xx = np.mgrid[0:sh, 0:sw].astype(np.float32)
    nx = (xx - sw / 2) / (sw / 2)
    ny = (yy - sh / 2) / (sh / 2)
    r = np.sqrt(nx ** 2 + ny ** 2) / math.sqrt(2)
    alpha = np.clip((r - 0.30) / 0.70, 0.0, 1.0) ** 1.7 * 255 * strength
    black = np.zeros((sh, sw, 3), dtype=np.uint8)
    layer = Image.fromarray(np.dstack([black, alpha.astype(np.uint8)]), "RGBA")
    return layer.resize(size, Image.BILINEAR)


def grain(size: tuple[int, int], amount: float = 3.0, seed: int = 7) -> Image.Image:
    """Fine print-like noise, as a low-alpha overlay."""
    rng = np.random.default_rng(seed)
    noise = rng.normal(0.0, amount, size=(size[1], size[0]))
    grey = np.clip(128 + noise, 0, 255).astype(np.uint8)
    rgb = np.dstack([grey, grey, grey])
    alpha = np.full((size[1], size[0]), 14, dtype=np.uint8)
    return Image.fromarray(np.dstack([rgb, alpha]), "RGBA")


def text_width(draw: ImageDraw.ImageDraw, text: str, font: ImageFont.FreeTypeFont,
               tracking: float = 0.0) -> float:
    if tracking == 0.0:
        return draw.textlength(text, font=font)
    return sum(draw.textlength(ch, font=font) + tracking for ch in text) - tracking


def draw_tracked(draw: ImageDraw.ImageDraw, xy: tuple[float, float], text: str,
                 font: ImageFont.FreeTypeFont, fill, tracking: float = 0.0) -> float:
    """Draw letter-spaced text; returns the advance width."""
    x, y = xy
    for ch in text:
        draw.text((x, y), ch, font=font, fill=fill)
        x += draw.textlength(ch, font=font) + tracking
    return x - xy[0]


def wrap_text(draw: ImageDraw.ImageDraw, text: str, font: ImageFont.FreeTypeFont,
              max_width: float) -> list[str]:
    words, lines, current = text.split(), [], ""
    for word in words:
        trial = f"{current} {word}".strip()
        if draw.textlength(trial, font=font) <= max_width or not current:
            current = trial
        else:
            lines.append(current)
            current = word
    if current:
        lines.append(current)
    return lines


def draw_paragraph(draw: ImageDraw.ImageDraw, xy: tuple[float, float], text: str,
                   font: ImageFont.FreeTypeFont, fill, max_width: float,
                   leading: float) -> float:
    x, y = xy
    for line in wrap_text(draw, text, font, max_width):
        draw.text((x, y), line, font=font, fill=fill)
        y += leading
    return y


def arc_points(cx: float, cy: float, rx: float, ry: float,
               start: float, end: float, steps: int = 48) -> list[tuple[float, float]]:
    return [(cx + rx * math.cos(start + (end - start) * i / steps),
             cy + ry * math.sin(start + (end - start) * i / steps))
            for i in range(steps + 1)]


def bow_points(p0: tuple[float, float], p1: tuple[float, float],
               height: float, steps: int = 32) -> list[tuple[float, float]]:
    """A quadratic arc between two points, bulging perpendicular to the chord."""
    mx, my = (p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2
    dx, dy = p1[0] - p0[0], p1[1] - p0[1]
    length = math.hypot(dx, dy) or 1.0
    nx, ny = -dy / length, dx / length
    ctrl = (mx + nx * height, my + ny * height)
    pts = []
    for i in range(steps + 1):
        t = i / steps
        x = (1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * ctrl[0] + t ** 2 * p1[0]
        y = (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * ctrl[1] + t ** 2 * p1[1]
        pts.append((x, y))
    return pts


class Pen:
    """Draws the same geometry twice: once as a soft glow, once crisply.

    `scale` is the number of pixels that one design unit (roughly one percent
    of the motif's width) is worth, which keeps line weights consistent whether
    the artwork is rendered at 2 inches or at cover size.
    """

    def __init__(self, glow: Image.Image, crisp: Image.Image, scale: float) -> None:
        self.glow = ImageDraw.Draw(glow)
        self.crisp = ImageDraw.Draw(crisp)
        self.scale = scale

    def line(self, pts, colour, width: float = 1.0, alpha: int = 235,
             glow: float = 5.0, glow_alpha: int = 60) -> None:
        w = max(1, int(round(self.scale * width)))
        if len(pts) > 1:
            self.glow.line(pts, fill=colour + (glow_alpha,), width=max(1, int(w * glow)),
                           joint="curve")
        self.crisp.line(pts, fill=colour + (alpha,), width=w, joint="curve")

    def ellipse(self, centre, radius: float, colour, alpha: int = 255,
                glow: float = 5.0, glow_alpha: int = 70, outline: bool = False) -> None:
        r = self.scale * radius
        x, y = centre
        box = (x - r, y - r, x + r, y + r)
        width = max(1, int(self.scale * 0.35)) if outline else 0
        if outline:
            self.glow.ellipse(box, outline=colour + (glow_alpha,),
                              width=max(1, int(width * glow)))
            self.crisp.ellipse(box, outline=colour + (alpha,), width=width)
        else:
            self.glow.ellipse((x - r * 1.7, y - r * 1.7, x + r * 1.7, y + r * 1.7),
                              fill=colour + (glow_alpha,))
            self.crisp.ellipse(box, fill=colour + (alpha,))

    def rect(self, box, colour, width: float = 0.6, alpha: int = 220) -> None:
        w = max(1, int(round(self.scale * width)))
        self.glow.rectangle(box, outline=colour + (50,), width=max(1, w * 3))
        self.crisp.rectangle(box, outline=colour + (alpha,), width=w)

    def fill_rect(self, box, colour, alpha: int = 60, radius: int = 0) -> None:
        self.crisp.rounded_rectangle(box, radius=radius, fill=colour + (alpha,))


# ---------------------------------------------------------------------------
#  Motif painters — one per part of the book, plus the shared cover artwork
# ---------------------------------------------------------------------------
def paint_strings(pen: Pen, box, rng: random.Random, pal: dict, rows: int = 5,
                  columns: int = 13) -> None:
    """Rows of characters with arcs linking repeated substrings."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    for r in range(rows):
        y = y0 + h * (r + 0.5) / rows
        xs = [x0 + w * (i + 0.5) / columns for i in range(columns)]
        for x in xs:
            pen.ellipse((x, y), 0.60, pal["dim"], alpha=230)
        for _ in range(2):
            i = rng.randrange(0, max(1, columns - 5))
            j = i + rng.randrange(2, 5)
            if j >= columns:
                continue
            height = -h / rows * (0.16 + 0.16 * rng.random())
            colour = pal["accent"] if rng.random() < 0.40 else pal["ink"]
            pen.line(bow_points((xs[i], y), (xs[j], y), height), colour, 0.42,
                     alpha=210, glow_alpha=45)


def paint_ranges(pen: Pen, box, rng: random.Random, pal: dict, cells: int = 16) -> None:
    """An array of cells with a segment tree growing above it."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    cw = w / cells
    base = y0 + h * 0.90

    query = (rng.randrange(2, 6), rng.randrange(9, 14))
    gap = cw * 0.16
    for i in range(cells):
        left, right = x0 + i * cw + gap, x0 + (i + 1) * cw - gap
        pen.rect((left, base - h * 0.09, right, base), pal["ink"], 0.55, alpha=225)
        if query[0] <= i <= query[1]:
            pen.fill_rect((left, base - h * 0.09, right, base), pal["accent"], 90)

    # Segment-tree brackets: every level splits the spans of the level below,
    # with a visible gap between siblings so the nesting reads at small sizes.
    for level in range(1, 5):
        span = cells / (2 ** level)
        if span < 1:
            break
        y = base - h * (0.09 + 0.155 * level)
        for c in range(int(round(cells / span))):
            xa = x0 + c * span * cw + gap
            xb = x0 + (c + 1) * span * cw - gap
            colour = pal["accent"] if level >= 3 else pal["ink"]
            pen.line([(xa, y), (xb, y)], colour, 0.55, alpha=225, glow_alpha=45)
            pen.line([(xa, y), (xa, y + h * 0.022)], colour, 0.45, alpha=200)
            pen.line([(xb, y), (xb, y + h * 0.022)], colour, 0.45, alpha=200)


def paint_graphs(pen: Pen, box, rng: random.Random, pal: dict, nodes: int = 12) -> None:
    """A ring of vertices, a spanning cycle, chords, and one highlighted tour."""
    x0, y0, x1, y1 = box
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    rx = (x1 - x0) * 0.42
    ry = (y1 - y0) * 0.42
    pts = [(cx + rx * math.cos(2 * math.pi * i / nodes - math.pi / 2),
            cy + ry * math.sin(2 * math.pi * i / nodes - math.pi / 2))
           for i in range(nodes)]

    for i in range(nodes):
        pen.line([pts[i], pts[(i + 1) % nodes]], pal["ink"], 0.34, alpha=190, glow_alpha=35)

    for _ in range(5):
        a, b = rng.sample(range(nodes), 2)
        pen.line([pts[a], pts[b]], pal["dim"], 0.22, alpha=110, glow_alpha=18)

    for i in range(0, nodes, 3):
        pen.line([pts[i], pts[(i + 3) % nodes]], pal["accent"], 0.40, alpha=215,
                 glow_alpha=55)

    inner = [(cx + rx * 0.42 * math.cos(2 * math.pi * i / 5 + 0.4),
              cy + ry * 0.42 * math.sin(2 * math.pi * i / 5 + 0.4)) for i in range(5)]
    for i in range(5):
        pen.line([inner[i], inner[(i + 1) % 5]], pal["ink"], 0.26, alpha=150, glow_alpha=30)

    for point in pts:
        pen.ellipse(point, 0.95, pal["ink"], alpha=245)
    for point in inner:
        pen.ellipse(point, 0.62, pal["dim"], alpha=210)
    pen.ellipse(pts[0], 1.5, pal["accent"], alpha=250)


def paint_windows(pen: Pen, box, rng: random.Random, pal: dict, columns: int = 14,
                  window: int = 5) -> None:
    """A row of elements with one highlighted sliding window and its ghost."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    mid_y = y0 + h * 0.52
    xs = [x0 + w * (i + 0.5) / columns for i in range(columns)]

    for x in xs:
        pen.ellipse((x, mid_y), 0.62, pal["dim"], alpha=225)

    start = max(0, min(columns - window, rng.randrange(1, columns - window)))
    left, right = xs[start], xs[start + window - 1]
    pad = (xs[1] - xs[0]) * 0.55

    for i in range(start, start + window):
        pen.ellipse((xs[i], mid_y), 0.95, pal["accent"], alpha=240)

    for y, colour, alpha in ((mid_y + h * 0.13, pal["accent"], 235),
                             (mid_y - h * 0.20, pal["dim"], 130)):
        pen.line([(left - pad, y), (right + pad, y)], colour, 0.42, alpha=alpha,
                 glow_alpha=50)
        pen.line([(left - pad, y), (left - pad, y - h * 0.035)], colour, 0.34, alpha=alpha)
        pen.line([(right + pad, y), (right + pad, y - h * 0.035)], colour, 0.34, alpha=alpha)

    pen.line([(x0, mid_y + h * 0.20), (x1, mid_y + h * 0.20)], pal["ink"], 0.20,
             alpha=90, glow_alpha=0)
    for k in range(1, 4):
        x = x0 + w * k / 4
        pen.line([(x, mid_y + h * 0.20), (x, mid_y + h * 0.16)], pal["ink"], 0.22,
                 alpha=110, glow_alpha=0)


def paint_search(pen: Pen, box, rng: random.Random, pal: dict, rows: int = 11) -> None:
    """A column of sorted elements bisected by nested lo/hi brackets."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    column_x = x0 + w * 0.34
    ys = [y0 + h * (i + 0.5) / rows for i in range(rows)]

    for y in ys:
        pen.ellipse((column_x, y), 0.52, pal["dim"], alpha=225)

    brackets = 4
    lo, hi = 0, rows - 1
    for level in range(brackets):
        mid = (lo + hi) // 2
        x = x0 + w * (0.46 + 0.135 * level)
        pen.line([(x, ys[lo]), (x, ys[hi])], pal["ink"], 0.30, alpha=185,
                 glow_alpha=35)
        pen.line([(x, ys[lo]), (x + w * 0.05, ys[lo])], pal["ink"], 0.30, alpha=185)
        pen.line([(x, ys[hi]), (x + w * 0.05, ys[hi])], pal["ink"], 0.30, alpha=185)
        pen.ellipse((column_x, ys[mid]), 0.85, pal["accent"], alpha=240)
        pen.line([(column_x + w * 0.05, ys[mid]), (x, ys[mid])], pal["accent"], 0.30,
                 alpha=210, glow_alpha=45)
        if level % 2 == 0:
            hi = mid
        else:
            lo = mid



def paint_dp(pen: Pen, box, rng: random.Random, pal: dict, rows: int = 9) -> None:
    """A triangular DP table with one highlighted path through the states."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    step = w / (rows + 2)
    cx = (x0 + x1) / 2
    grid = []
    for r in range(rows):
        y = y0 + h * (r + 0.5) / rows
        count = r + 1
        row = [(cx + (c - (count - 1) / 2) * step, y) for c in range(count)]
        grid.append(row)
        pen.line([(row[0][0], y), (row[-1][0], y)], pal["dim"], 0.18, alpha=70,
                 glow_alpha=0)
        for point in row:
            pen.ellipse(point, 0.40, pal["dim"], alpha=195)

    column = 0
    path = [grid[0][0]]
    for r in range(rows - 1):
        if column + 1 < len(grid[r + 1]) and rng.random() < 0.45:
            column += 1
        path.append(grid[r + 1][column])

    for a, b in zip(path, path[1:]):
        pen.line([a, b], pal["accent"], 0.46, alpha=225, glow_alpha=60)
    for point in path:
        pen.ellipse(point, 0.66, pal["accent"], alpha=245)


def paint_numbers(pen: Pen, box, rng: random.Random, pal: dict, grid: int = 12) -> None:
    """A small sieve: primes solid, composites faint, multiples highlighted."""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    step = min(w, h) / (grid + 1)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    limit = grid * grid

    primes = set()
    sieve = [True] * (limit + 1)
    sieve[0] = sieve[1] = False
    for p in range(2, limit + 1):
        if sieve[p]:
            primes.add(p)
            for multiple in range(p * p, limit + 1, p):
                sieve[multiple] = False

    for row in range(grid):
        for col in range(grid):
            value = row * grid + col + 1
            point = (cx + (col - (grid - 1) / 2) * step,
                     cy + (row - (grid - 1) / 2) * step)
            if value in primes:
                pen.ellipse(point, 0.55, pal["ink"], alpha=235)
            else:
                pen.ellipse(point, 0.28, pal["dim"], alpha=150)

    for i in range(0, grid, 2):
        pen.line([(cx + (i - (grid - 1) / 2) * step, cy + (0 - (grid - 1) / 2) * step),
                  (cx + (i - (grid - 1) / 2) * step, cy + (grid - 1 - (grid - 1) / 2) * step)],
                 pal["accent"], 0.22, alpha=90, glow_alpha=25)

    for radius in (0.33, 0.30, 0.27):
        r = min(w, h) * radius
        pen.line(arc_points(cx, cy, r, r, 0.2, 5.4), pal["accent"], 0.20, alpha=80,
                 glow_alpha=0)


PAINTERS = {
    "strings": paint_strings,
    "ranges": paint_ranges,
    "graphs": paint_graphs,
    "dp": paint_dp,
    "numbers": paint_numbers,
    "windows": paint_windows,
    "search": paint_search,
}


def render_motif(kind: str, size: int, palette: dict, seed: int = 0,
                 padding: float = 0.06, glow: bool = True) -> Image.Image:
    """Render one transparent motif (RGBA) at `size` x `size` pixels.

    `glow=False` drops the soft halos, which is what the mono interior wants:
    the black line-art is drawn clean so it prints as crisp marks rather than a
    screen of grey around every shape.
    """
    glow_layer = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    crisp = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    pad = size * padding
    pen = Pen(glow_layer, crisp, scale=size / 88.0)
    PAINTERS[kind](pen, (pad, pad, size - pad, size - pad), random.Random(seed), palette)
    if not glow:
        return crisp
    glow_layer = glow_layer.filter(ImageFilter.GaussianBlur(max(2, size // 55)))
    return Image.alpha_composite(glow_layer, crisp)


def render_cover_art(width: int, height: int, palette: dict, seed: int = 3) -> Image.Image:
    """The wide front-cover composition: three structural bands, stacked."""
    glow = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    crisp = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    pen = Pen(glow, crisp, scale=width / 100.0)
    rng = random.Random(seed)

    paint_strings(pen, (width * 0.02, height * 0.00, width * 0.98, height * 0.27),
                  rng, palette, rows=3, columns=17)
    paint_windows(pen, (width * 0.03, height * 0.29, width * 0.97, height * 0.53),
                  rng, palette, columns=17, window=6)
    paint_graphs(pen, (width * 0.04, height * 0.56, width * 0.96, height * 1.00),
                 rng, palette, nodes=13)

    glow = glow.filter(ImageFilter.GaussianBlur(max(3, width // 60)))
    return Image.alpha_composite(glow, crisp)


# ---------------------------------------------------------------------------
#  Cover composition
# ---------------------------------------------------------------------------
COVER_PAL = {"ink": (206, 218, 236), "dim": (96, 120, 152), "accent": AMBER_LIGHT}
PRINT_PAL = {"ink": (28, 42, 74), "dim": (92, 106, 130), "accent": (170, 108, 20)}
# Pure black line-art for the mono interior: black ink, a mid grey for the
# secondary marks, solid black for the accents (which carry the meaning).
MONO_PAL = {"ink": (0, 0, 0), "dim": (74, 74, 74), "accent": (0, 0, 0)}


def fit_font(draw: ImageDraw.ImageDraw, text: str, role: str, book: FontBook,
             max_points: float, max_width: float) -> ImageFont.FreeTypeFont:
    """Largest point size at which `text` still fits `max_width`."""
    points = max_points
    while points > 8:
        font = book.get(role, points)
        if draw.textlength(text, font=font) <= max_width:
            return font
        points -= 1
    return book.get(role, 8)


def rotated_text(text: str, font: ImageFont.FreeTypeFont, fill,
                 tracking: float = 0.0) -> Image.Image:
    """Render text into a tightly cropped RGBA strip, rotated to read upwards."""
    probe = ImageDraw.Draw(Image.new("RGBA", (8, 8)))
    width = int(text_width(probe, text, font, tracking)) + 8
    ascent, descent = font.getmetrics()
    height = ascent + descent + 8
    strip = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    draw_tracked(ImageDraw.Draw(strip), (4, 4), text, font, fill, tracking)
    return strip.rotate(90, expand=True)


def background(geom: Geometry) -> Image.Image:
    """The wrap-wide background: gradient, structural glow, dot grid."""
    base = vertical_gradient(geom.size, (10, 16, 30), (28, 43, 76))
    w, h = geom.size
    base = screen(base, radial_glow((w, h), (geom.px(geom.front_x0 + 1.2), h * 0.30),
                                    w * 0.55, (16, 42, 66), 0.62))
    base = screen(base, radial_glow((w, h), (w * 0.18, h * 0.86), w * 0.30,
                                    (58, 34, 10), 0.55))
    base = screen(base, radial_glow((w, h), (w * 0.52, h * 0.12), w * 0.28,
                                    (12, 40, 40), 0.40))
    grid = dot_grid((w, h), geom.px(0.25), (150, 180, 210), alpha=16, radius=2)
    base = Image.alpha_composite(base.convert("RGBA"), grid).convert("RGB")
    return base


def draw_front(cover: Image.Image, geom: Geometry, book: FontBook,
               edition: dict) -> Image.Image:
    draw = ImageDraw.Draw(cover, "RGBA")
    x0 = geom.px(geom.front_x0)
    x1 = geom.px(geom.front_x1)
    left = x0 + geom.px(0.55)
    right = x1 - geom.px(0.45)
    avail = right - left

    # Category kicker
    kicker_font = book.get("sans_bold", 8.0)
    draw_tracked(draw, (left, geom.px(0.98)), "EMBEDDED SYSTEMS  ·  REAL-TIME  ·  C++20",
                 kicker_font, (150, 168, 192) + (255,), tracking=geom.px(0.014))

    # Accent rule
    draw.rectangle((left, geom.px(1.30), left + geom.px(0.95), geom.px(1.30) + geom.px(0.028)),
                   fill=AMBER_LIGHT + (255,))

    # Title, three lines, auto-fitted
    title_lines = ["EMBEDDED", "SYSTEMS", "WITH CAN & RTOS"]
    title_font = fit_font(draw, max(title_lines, key=len), "display", book, 58,
                          avail)
    y = geom.px(1.52)
    leading = int(title_font.size * 0.94)
    for line in title_lines:
        draw.text((left, y), line, font=title_font, fill=CREAM + (255,))
        y += leading

    # Subtitle
    subtitle_font = book.get("serif_italic", 12.5)
    y += int(title_font.size * 0.30)
    for line in ("A Practical Guide to Real-Time Firmware, CAN Networking,",
                 "and Concurrent System Design"):
        draw.text((left, y), line, font=subtitle_font, fill=(190, 202, 220, 255))
        y += int(subtitle_font.size * 1.35)

    # Split-edition band: which book this covers, and the volumes it carries.
    extra = edition["subtitle_extra"]
    if extra:
        band_font = book.get("serif_italic", 11.0)
        y += int(subtitle_font.size * 0.16)
        for line in extra:
            draw.text((left, y), line, font=band_font,
                      fill=(148, 196, 188, 255))
            y += int(band_font.size * 1.38)

    # Generative artwork panel
    art_w = int(avail)
    art_h = int(geom.px(2.30))
    art = render_cover_art(art_w, art_h, COVER_PAL, seed=11)
    art_y = int(geom.px(4.62))
    cover.paste(Image.alpha_composite(cover.crop((left, art_y, left + art_w,
                                                 art_y + art_h)).convert("RGBA"), art).convert("RGB"),
                (left, art_y))
    draw = ImageDraw.Draw(cover, "RGBA")

    # Tagline + author + hairline, anchored to the foot of the trim so the
    # composition holds its balance at any trim height.
    tag_font = book.get("mono", 8.6)
    draw_tracked(draw, (left, geom.px(geom.trim_h - 2.09)),
                 edition["tagline"],
                 tag_font, AMBER_LIGHT + (255,), tracking=geom.px(0.010))

    author_font = book.get("sans_bold", 21.0)
    draw_tracked(draw, (left, geom.px(geom.trim_h - 1.63)), "WESLEY JONES",
                 author_font, CREAM + (255,), tracking=geom.px(0.030))

    # Hairline above the bottom safe margin
    draw.rectangle((left, geom.px(geom.trim_h - 0.83), right,
                    geom.px(geom.trim_h - 0.83) + geom.px(0.012)),
                   fill=(70, 92, 126, 255))
    return cover


BACK_HEADLINE = "Make the worst case visible before the hardware does."

_OPENING = (
    "A real-time system is not fast. It is predictable. This book treats the "
    "worst case as the primary object of design: the interrupt that must "
    "arrive, the task that must complete, and the frame that must win "
    "arbitration before the deadline expires."
)

_LABS = (
    "Every chapter states a problem, isolates the invariant that solves it, "
    "implements the mechanism in freestanding C++20, and exercises it through "
    "three graduated labs. The code is header-only and compiles on a host as "
    "well as on Cortex-M targets."
)

VOLUME_BLURB = {
    1: "Bare metal foundations: boot, linker, interrupts, DMA, timers, watchdogs",
    2: "RTOS safety: context switching, scheduling, synchronization, MISRA",
    3: "CAN protocols: bit timing, FD, fault confinement, DBC, J1939, CANopen",
    4: "Board-level serial: UART, RS-485, Modbus, SPI/QSPI, I2C/I3C, 1-Wire/LIN/SENT",
    5: "Industrial fieldbuses: PROFIBUS, DeviceNet/CIP, HART, BACnet, ISOBUS",
    6: "Deterministic Ethernet: MAC/PHY, PTP, EtherCAT, PROFINET, EtherNet/IP, TSN",
    7: "Automotive & wireless: FlexRay, SOME/IP, black channel, BLE/LoRa, gateways",
}

# One entry per published product, keyed by the edition slug build.sh passes
# with --edition: `combined` for the full book, `book-one`/`book-two` for the
# split paperbacks whose covers must stand alone. `back_body` is the fallback
# back-cover copy; `back-headline` and `back-copy` from book/metadata.yaml
# (+ the edition overlay) override it when present.
EDITIONS = {
    "combined": {
        "label": "",
        "subtitle_extra": [],
        "tagline": "37 CHAPTERS  ·  7 VOLUMES  ·  C++20",
        "spine_suffix": "",
        "back_body": [
            _OPENING,
            ("The material is organised into seven volumes, from the "
             "machine-level contract of Volume I through the RTOS kernel, the "
             "CAN and serial protocol stacks, the industrial fieldbuses, "
             "deterministic Ethernet, and the automotive, safety, and "
             "wireless buses of Volume VII. Appendices gather the register "
             "maps, the worked solutions, and the comparison matrix."),
            _LABS,
        ],
        "back_parts": [(n, VOLUME_BLURB[n]) for n in range(1, 8)],
    },
    "book-one": {
        "label": "Book One",
        "subtitle_extra": ["Book One · Bare Metal Foundations,",
                           "RTOS Safety, and CAN Protocols"],
        "tagline": "17 CHAPTERS  ·  3 VOLUMES  ·  C++20",
        "spine_suffix": "  ·  BOOK ONE",
        "back_body": [
            _OPENING,
            ("This is Book One of a two-book set. Three volumes build the "
             "foundation: the machine-level contract of Volume I, the "
             "schedulable kernel of Volume II, and the CAN protocol stack of "
             "Volume III. Chapters 1–17, with the register maps and the "
             "worked solutions for this book."),
            _LABS,
        ],
        "back_parts": [(n, VOLUME_BLURB[n]) for n in (1, 2, 3)],
    },
    "book-two": {
        "label": "Book Two",
        "subtitle_extra": ["Book Two · Board-Level Serial, Fieldbuses,",
                           "Industrial Ethernet, and Automotive Wireless"],
        "tagline": "20 CHAPTERS  ·  4 VOLUMES  ·  C++20",
        "spine_suffix": "  ·  BOOK TWO",
        "back_body": [
            _OPENING,
            ("This is Book Two of a two-book set. Four volumes complete the "
             "arc: board-level serial protocols, industrial fieldbuses, "
             "deterministic industrial Ethernet, and the automotive, safety, "
             "and wireless buses. Chapters 18–37, with the comparison matrix "
             "for the whole set."),
            _LABS,
        ],
        "back_parts": [(n, VOLUME_BLURB[n]) for n in (4, 5, 6, 7)],
    },
}


def draw_back(cover: Image.Image, geom: Geometry, book: FontBook,
              edition: dict) -> Image.Image:
    draw = ImageDraw.Draw(cover, "RGBA")
    left = geom.px(geom.spine_x0 - 0.05 - 4.55)   # back cover text starts here
    left = max(geom.px(BLEED + SAFE), left)
    width = geom.px(4.35)

    draw_tracked(draw, (left, geom.px(0.92)), "EMBEDDED SYSTEMS WITH CAN AND RTOS",
                 book.get("mono", 7.6), TEAL_LIGHT + (255,), tracking=geom.px(0.016))

    headline_font = book.get("serif", 17.5)
    y = geom.px(1.38)
    for line in wrap_text(draw, edition.get("headline") or BACK_HEADLINE,
                          headline_font, width):
        draw.text((left, y), line, font=headline_font, fill=CREAM + (255,))
        y += int(headline_font.size * 1.22)

    body_font = book.get("sans_light", 10.0)
    y += geom.px(0.20)
    for paragraph in edition["back_body"]:
        y = draw_paragraph(draw, (left, y), paragraph, body_font,
                           (206, 214, 228, 255), width, int(body_font.size * 1.52))
        y += geom.px(0.16)

    # "Inside" list
    label_font = book.get("sans_bold", 8.2)
    draw_tracked(draw, (left, y), "INSIDE", label_font, AMBER_LIGHT + (255,),
                 tracking=geom.px(0.018))
    y += geom.px(0.26)
    item_font = book.get("sans", 9.6)
    for number, part in edition["back_parts"]:
        marker_x = left
        marker_y = y + int(item_font.size * 0.42)
        draw.rectangle((marker_x, marker_y - geom.px(0.018), marker_x + geom.px(0.075),
                        marker_y + geom.px(0.018)), fill=AMBER_LIGHT + (235,))
        draw.text((left + geom.px(0.22), y), f"Volume {number}: {part}",
                  font=item_font, fill=(214, 222, 236, 255))
        y += int(item_font.size * 1.62)

    return cover


def draw_barcode_zone(cover: Image.Image, geom: Geometry) -> Image.Image:
    """A clean white 2 x 1.2 in panel, 0.25 in in from the back-cover trim edges.

    Drawn last, after the vignette and grain, so that nothing darkens the area
    KDP prints its barcode into.
    """
    draw = ImageDraw.Draw(cover, "RGBA")
    bx1 = geom.px(BLEED + geom.trim_w - SAFE)
    by1 = geom.px(geom.height - BLEED - SAFE)
    bx0, by0 = bx1 - geom.px(BARCODE_W), by1 - geom.px(BARCODE_H)
    draw.rectangle((bx0, by0, bx1, by1), fill=(255, 255, 255, 255))
    return cover


def draw_spine(cover: Image.Image, geom: Geometry, book: FontBook,
               edition: dict) -> Image.Image:
    draw = ImageDraw.Draw(cover, "RGBA")
    sx0 = geom.px(geom.spine_x0)
    sx1 = geom.px(geom.spine_x0 + geom.spine)
    centre = (sx0 + sx1) // 2

    # A subtle lighter panel marks the spine without a hard edge.
    draw.rectangle((sx0, 0, sx1, geom.px(geom.height)), fill=(255, 255, 255, 8))

    if geom.spine < 0.22 or not geom.spine_text_ok:
        return cover

    title = rotated_text("EMBEDDED SYSTEMS WITH CAN AND RTOS" +
                         edition["spine_suffix"],
                         book.get("sans_bold", 10.2), CREAM + (255,),
                         tracking=geom.px(0.012))
    cover.paste(title, (centre - title.width // 2, geom.px(1.35)), title)

    author = rotated_text("WESLEY JONES", book.get("sans", 8.0),
                          (176, 190, 210, 255), tracking=geom.px(0.012))
    cover.paste(author, (centre - author.width // 2,
                         geom.px(geom.height) - geom.px(1.45) - author.height), author)

    # A small amber rule marks the tail of the spine.
    draw.rectangle((centre - max(1, geom.px(0.011)), geom.px(geom.height) - geom.px(0.95),
                    centre + max(1, geom.px(0.011)),
                    geom.px(geom.height) - geom.px(0.95) + geom.px(0.34)),
                   fill=AMBER_LIGHT + (200,))
    return cover


def compose_wrap(geom: Geometry, book: FontBook,
                 edition: dict) -> Image.Image:
    cover = background(geom)
    cover = draw_front(cover, geom, book, edition)
    cover = draw_back(cover, geom, book, edition)
    cover = draw_spine(cover, geom, book, edition)
    cover = Image.alpha_composite(cover.convert("RGBA"),
                                  vignette_mask(geom.size, 0.32)).convert("RGB")
    cover = Image.alpha_composite(cover.convert("RGBA"),
                                  grain(geom.size, 3.2)).convert("RGB")
    cover = draw_barcode_zone(cover, geom)
    return cover


# ---------------------------------------------------------------------------
#  Kindle (eBook) cover — 1600 x 2560, RGB JPEG, 1.6:1
# ---------------------------------------------------------------------------
EBOOK_W, EBOOK_H = 1600, 2560


def compose_ebook(edition: dict) -> Image.Image:
    dpi = EBOOK_W / 6.0
    book = FontBook(dpi)

    def px(inches: float) -> int:
        return int(round(inches * dpi))

    base = vertical_gradient((EBOOK_W, EBOOK_H), (10, 16, 30), (32, 48, 82))
    base = screen(base, radial_glow((EBOOK_W, EBOOK_H),
                                    (EBOOK_W * 0.28, EBOOK_H * 0.22),
                                    EBOOK_W * 0.9, (18, 48, 74), 0.95))
    base = screen(base, radial_glow((EBOOK_W, EBOOK_H),
                                    (EBOOK_W * 0.85, EBOOK_H * 0.80),
                                    EBOOK_W * 0.55, (60, 34, 8), 0.75))
    base = Image.alpha_composite(base.convert("RGBA"),
                                 dot_grid((EBOOK_W, EBOOK_H), px(0.25),
                                          (150, 180, 210), alpha=14, radius=2))
    cover = base.convert("RGB")
    draw = ImageDraw.Draw(cover, "RGBA")

    left = px(0.62)
    width = EBOOK_W - 2 * left

    draw_tracked(draw, (left, px(0.62)),
                 "EMBEDDED SYSTEMS  ·  REAL-TIME  ·  C++20",
                 book.get("sans_bold", 10.5), (152, 170, 194, 255),
                 tracking=px(0.016))
    draw.rectangle((left, px(1.00), left + px(1.15), px(1.00) + px(0.032)),
                   fill=AMBER_LIGHT + (255,))

    title_lines = ["EMBEDDED", "SYSTEMS", "WITH CAN & RTOS"]
    title_font = fit_font(draw, max(title_lines, key=len), "display", book, 46, width)
    y = px(1.28)
    for line in title_lines:
        draw.text((left, y), line, font=title_font, fill=CREAM + (255,))
        y += int(title_font.size * 0.94)

    subtitle_font = book.get("serif_italic", 15.0)
    y += int(title_font.size * 0.30)
    for line in ("A Practical Guide to Real-Time Firmware, CAN Networking,",
                 "and Concurrent System Design"):
        draw.text((left, y), line, font=subtitle_font, fill=(190, 202, 220, 255))
        y += int(subtitle_font.size * 1.34)

    # Split-edition band; each extra line pushes the art panel down and makes
    # it shorter so the text can never run under the panel.
    extra = edition["subtitle_extra"]
    if extra:
        band_font = book.get("serif_italic", 13.0)
        y += int(subtitle_font.size * 0.16)
        for line in extra:
            draw.text((left, y), line, font=band_font,
                      fill=(148, 196, 188, 255))
            y += int(band_font.size * 1.38)

    art = render_cover_art(int(width), int(px(2.75 - 0.34 * len(extra))),
                           COVER_PAL, seed=11)
    art_y = int(px(3.95 + 0.34 * len(extra)))
    region = cover.crop((left, art_y, left + art.width, art_y + art.height))
    cover.paste(Image.alpha_composite(region.convert("RGBA"), art).convert("RGB"),
                (left, art_y))
    draw = ImageDraw.Draw(cover, "RGBA")

    draw_tracked(draw, (left, px(7.30)), edition["tagline"],
                 book.get("mono", 10.0), AMBER_LIGHT + (255,), tracking=px(0.012))
    draw_tracked(draw, (left, px(7.82)), "WESLEY JONES", book.get("sans_bold", 26.0),
                 CREAM + (255,), tracking=px(0.038))
    draw.rectangle((left, px(8.72), left + width, px(8.72) + px(0.014)),
                   fill=(70, 92, 126, 255))

    cover = Image.alpha_composite(cover.convert("RGBA"),
                                  vignette_mask((EBOOK_W, EBOOK_H), 0.30)).convert("RGB")
    return cover


# ---------------------------------------------------------------------------
#  PDF writer — one page, one JPEG, 300 dpi, no transparency, no colour profile
# ---------------------------------------------------------------------------
def image_to_pdf(image: Image.Image, path: Path, dpi: int, quality: int = 95) -> None:
    import io

    rgb = image.convert("RGB")
    buffer = io.BytesIO()
    rgb.save(buffer, format="JPEG", quality=quality, subsampling=0, optimize=True)
    jpeg = buffer.getvalue()

    width_pt = round(rgb.width * 72.0 / dpi, 3)
    height_pt = round(rgb.height * 72.0 / dpi, 3)

    content = f"q {width_pt} 0 0 {height_pt} 0 0 cm /Im0 Do Q".encode()
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        (f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {width_pt} {height_pt}] "
         f"/TrimBox [0 0 {width_pt} {height_pt}] "
         f"/Resources << /XObject << /Im0 5 0 R >> >> /Contents 4 0 R >>").encode(),
        b"<< /Length " + str(len(content)).encode() + b" >>\nstream\n"
        + content + b"\nendstream",
        (f"<< /Type /XObject /Subtype /Image /Width {rgb.width} "
         f"/Height {rgb.height} /ColorSpace /DeviceRGB /BitsPerComponent 8 "
         f"/Filter /DCTDecode /Length {len(jpeg)} >>\nstream\n").encode()
        + jpeg + b"\nendstream",
        (b"<< /Title (Embedded Systems with CAN and RTOS - cover) "
         b"/Author (Wesley Jones) /Creator (build_cover.py) "
         b"/Producer (Pillow) >>"),
    ]

    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = []
    for index, body in enumerate(objects, start=1):
        offsets.append(len(out))
        out += f"{index} 0 obj\n".encode() + body + b"\nendobj\n"

    xref = len(out)
    out += f"xref\n0 {len(objects) + 1}\n".encode()
    out += b"0000000000 65535 f \n"
    for offset in offsets:
        out += f"{offset:010d} 00000 n \n".encode()
    out += (f"trailer\n<< /Size {len(objects) + 1} /Root 1 0 R /Info 6 0 R >>\n"
            f"startxref\n{xref}\n%%EOF\n").encode()
    path.write_bytes(bytes(out))


# ---------------------------------------------------------------------------
#  Interior artwork + spec sheet
# ---------------------------------------------------------------------------
# One motif per volume of the book (volume-*/00-front-matter.md).
PART_MOTIFS = [
    ("part-01-bare-metal", "ranges", 101),
    ("part-02-rtos-safety", "windows", 102),
    ("part-03-can-protocols", "graphs", 103),
    ("part-04-board-level-serial", "strings", 104),
    ("part-05-industrial-fieldbuses", "dp", 105),
    ("part-06-industrial-ethernet", "numbers", 106),
    ("part-07-automotive-safety-wireless", "search", 107),
]


def export_art(art_dir: Path, size: int = 1200) -> list[Path]:
    """Transparent PNG motifs used by the title page and the part pages.

    Two sets are written: the colour set into `art_dir`, and a pure black
    line-art set into `art_dir/mono` that the black-ink interior uses (see
    \\bkArtPath in book/styles/preamble.tex).
    """
    art_dir.mkdir(parents=True, exist_ok=True)
    mono_dir = art_dir / "mono"
    mono_dir.mkdir(parents=True, exist_ok=True)
    written: list[Path] = []

    for name, kind, seed in PART_MOTIFS:
        render_motif(kind, size, PRINT_PAL, seed=seed).save(art_dir / f"{name}.png")
        render_motif(kind, size, MONO_PAL, seed=seed, glow=False).save(
            mono_dir / f"{name}.png")
        written.append(art_dir / f"{name}.png")

    render_motif("graphs", size, PRINT_PAL, seed=42, padding=0.04).save(
        art_dir / "title-motif.png")
    render_motif("graphs", size, MONO_PAL, seed=42, padding=0.04, glow=False).save(
        mono_dir / "title-motif.png")
    written.append(art_dir / "title-motif.png")
    return written


def spec_sheet(geom: Geometry, edition: dict) -> str:
    w_px, h_px = geom.size
    spine_note = ("spine text included (79 pages or more)"
                  if geom.spine_text_ok else "spine text omitted (fewer than 79 pages)")
    label = edition["label"] or "combined"
    return f"""# Cover specification — Embedded Systems with CAN and RTOS ({label})

Generated by `scripts/build_cover.py`. Every number below is the value used to
draw the artwork, so this file doubles as the KDP submission record.

## Interior assumptions

| Item | Value |
|:--|:--|
| Edition | {label} |
| Trim size | {geom.trim_w:g} × {geom.trim_h:g} in ({geom.trim_w * 2.54:.2f} × {geom.trim_h * 2.54:.2f} cm) |
| Page count | {geom.pages} |
| Paper / ink | {geom.paper} paper, black ink |
| Spine factor | {SPINE_FACTOR[geom.paper]} in per page |
| Resolution | {geom.dpi} dpi |

The interior is produced in two interchangeable editions from one source: a
colour interior and a black-ink (mono) interior. The wrap below is unchanged by
that choice — KDP prints covers in colour regardless.

## Paperback full wrap

| Item | Value |
|:--|:--|
| Spine width | {geom.spine:.4f} in ({geom.spine * 25.4:.2f} mm) |
| Bleed (top, bottom, outside) | {BLEED:g} in ({BLEED * 25.4:.2f} mm) |
| Full cover width | {geom.width:.4f} in |
| Full cover height | {geom.height:.4f} in |
| Pixels at {geom.dpi} dpi | {w_px} × {h_px} |
| Safety margin from trim | {SAFE:g} in ({SAFE * 25.4:.1f} mm) |
| Spine text | {spine_note} |
| Spine clearance | {SPINE_CLEAR:g} in each side of the fold |
| Barcode keep-out | {BARCODE_W:g} × {BARCODE_H:g} in, {SAFE:g} in from the trim edges |

Panel boundaries, measured from the left edge of the file:

| Panel | From | To |
|:--|:--|:--|
| Back cover | {BLEED:.3f} in | {BLEED + geom.trim_w:.3f} in |
| Spine | {geom.spine_x0:.4f} in | {geom.spine_x0 + geom.spine:.4f} in |
| Front cover | {geom.front_x0:.4f} in | {geom.front_x1:.4f} in |

## Kindle eBook cover

| Item | Value |
|:--|:--|
| File | `ebook-cover.jpg` |
| Pixel size | {EBOOK_W} × {EBOOK_H} (1:{EBOOK_H / EBOOK_W:.2f}) |
| Colour | RGB JPEG, quality 92 |
| KDP minimum | 1000 px on the long edge; 2560 × 1600 recommended |

## Submission checklist

- [ ] Upload `paperback-cover-{geom.pages}pp.pdf` (one page: back + spine + front).
- [ ] The PDF is already flattened, 300 dpi, with no transparency and no crop marks.
- [ ] No colour profile is attached.
- [ ] The barcode area on the back cover is clear.
- [ ] Regenerate after the final proofread: the spine width follows the page count.
- [ ] Upload `ebook-cover.jpg` as the Kindle cover image.

## Updating

```bash
./build.sh pdf            # establishes the page count
./build.sh cover          # regenerates every file in this folder
python3 scripts/build_cover.py --pages {geom.pages} --paper {geom.paper}
```
"""


# ---------------------------------------------------------------------------
#  CLI
# ---------------------------------------------------------------------------
def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Generate KDP cover artwork and interior motifs.")
    parser.add_argument("--pages", type=int, default=320,
                        help="interior page count (the spine width depends on it)")
    parser.add_argument("--paper", choices=sorted(SPINE_FACTOR), default=DEFAULT_PAPER,
                        help="paper stock; changes the spine factor")
    parser.add_argument("--trim-w", type=float, default=TRIM_W,
                        help="trim width in inches (default from book/config.env)")
    parser.add_argument("--trim-h", type=float, default=TRIM_H,
                        help="trim height in inches (default from book/config.env)")
    parser.add_argument("--dpi", type=int, default=300, help="output resolution")
    parser.add_argument("--out", type=Path, default=ROOT / "assets" / "cover",
                        help="cover output directory")
    parser.add_argument("--art", type=Path, default=ROOT / "assets" / "art",
                        help="interior motif output directory")
    parser.add_argument("--metadata", type=Path, action="append", default=[],
                        help="metadata YAML file (repeatable; later files win; "
                             "defaults to book/metadata.yaml)")
    parser.add_argument("--spec-only", action="store_true",
                        help="print the specification and exit")
    parser.add_argument("--art-only", action="store_true",
                        help="refresh the interior motifs and exit")
    parser.add_argument("--edition", choices=sorted(EDITIONS), default="combined",
                        help="cover copy for the combined book or a split edition")
    args = parser.parse_args(argv)

    # --art-only writes only the interior motifs, so it must not create the
    # cover output directory or the spec sheet on the way.
    if args.art_only:
        motifs = export_art(args.art)
        print(f"interior art : {len(motifs)} colour motifs + a mono set -> {args.art}")
        return 0

    # Cover text: the edition's built-in copy, overridden by metadata keys
    # (`back-headline`, `back-copy`) when the files provide them. build.sh
    # passes the base metadata first and the edition overlay second, so the
    # split covers get the split copy and the combined cover the base copy.
    meta = read_metadata(metadata_paths(args.metadata))
    edition = dict(EDITIONS[args.edition])
    if meta.get("back-headline"):
        edition["headline"] = meta["back-headline"]
    if meta.get("back-copy"):
        paragraphs = back_copy_paragraphs(meta["back-copy"])
        if paragraphs:
            edition["back_body"] = paragraphs

    geom = Geometry(pages=args.pages, paper=args.paper, dpi=args.dpi,
                    trim_w=args.trim_w, trim_h=args.trim_h)
    args.out.mkdir(parents=True, exist_ok=True)

    spec = spec_sheet(geom, edition)
    (args.out / "cover-spec.md").write_text(spec, encoding="utf-8")
    if args.spec_only:
        print(spec)
        return 0

    print(f"trim size    : {geom.trim_w:g} x {geom.trim_h:g} in")
    print(f"edition      : {edition['label'] or 'combined'}")
    print(f"page count   : {geom.pages} ({geom.paper} paper)")
    print(f"spine width  : {geom.spine:.4f} in")
    print(f"full wrap    : {geom.width:.4f} x {geom.height:.4f} in "
          f"= {geom.size[0]} x {geom.size[1]} px at {geom.dpi} dpi")

    motifs = export_art(args.art)
    print(f"interior art : {len(motifs)} colour motifs + a mono set -> {args.art}")

    book = FontBook(args.dpi)
    wrap = compose_wrap(geom, book, edition)
    stem = f"paperback-cover-{geom.pages}pp"
    wrap.save(args.out / f"{stem}-{geom.dpi}dpi.png", dpi=(args.dpi, args.dpi),
              optimize=True)
    image_to_pdf(wrap, args.out / f"{stem}.pdf", args.dpi)
    print(f"wrap proof   : {stem}-{geom.dpi}dpi.png")
    print(f"wrap pdf     : {stem}.pdf")

    # A wrap drawn for a different page count is a file that can be uploaded by
    # mistake, so leave only the set just written (the PDF and the 300 dpi proof).
    stale = [p for p in args.out.glob("paperback-cover-*")
             if not p.name.startswith(stem)]
    for path in stale:
        path.unlink()
    if stale:
        print(f"stale removed: {', '.join(sorted(p.name for p in stale))}")

    front = wrap.crop(geom.box(geom.front_x0, BLEED, geom.front_x1,
                               BLEED + geom.trim_h))
    front.save(args.out / "front-cover-preview.png", dpi=(args.dpi, args.dpi),
               optimize=True)
    print("front preview: front-cover-preview.png")

    ebook = compose_ebook(edition)
    ebook.save(args.out / "ebook-cover.jpg", format="JPEG", quality=92,
               subsampling=0, optimize=True, dpi=(300, 300))
    print(f"ebook cover  : ebook-cover.jpg ({ebook.width} x {ebook.height})")
    print(f"spec sheet   : {args.out / 'cover-spec.md'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())











