# Typefaces

Every face is free and open-source, and all are installed with TeX Live or the
system font packages described below. No licence fees, no web fonts, no runtime
downloads.

| Role | Typeface | Licence | Used for |
|:--|:--|:--|:--|
| Body text | **TeX Gyre Pagella** | GUST Font License (GFL) | the 10 pt Palatino-style body, all prose |
| Headings, tables, labels | **TeX Gyre Heros** | GUST Font License (GFL) | chapter titles, running heads, callout titles, cover display type |
| Code | **JetBrains Mono** (Nerd Font patch) | SIL OFL 1.1 | inline code, file names, and every C++ listing |
| Mathematics | **TeX Gyre Pagella Math** | GUST Font License (GFL) | all LaTeX maths, so formulas match the body |
| Glyph fallback | **DejaVu Sans** | DejaVu licence (free, Bitstream Vera derivative) | the few symbols the design fonts lack, pulled in by the preamble (`► ◄ ▼`) |
| Cover display | **Lato** | SIL OFL 1.1 | the cover's display and back-cover type (see below) |

## Why these

- **Pagella** has the generous x-height and open counters that an 8 × 10 in page
  with a wide measure needs. Its italic is genuinely cursive, which matters
  because the book italicises every introduced term.
- **Heros** is a Helvetica-class sans with a full weight range. It carries the
  hierarchy without competing with the serif.
- **JetBrains Mono** is designed for code: unambiguous `0/O`, `1/l/I`, a tall
  x-height that survives the 0.78 scale the preamble applies, and the Nerd Font
  patch adds the box-drawing and arrow glyphs the manuscript's dispatch diagrams
  use. The face is selected by `mono-font:` in `book/metadata.yaml`, so a
  machine with a different preferred code font can change it in one place.
- **Pagella Math** completes the family, so `$O(N \log N)$` sits in the same
  colour and rhythm as the sentence around it.
- **DejaVu Sans** is the safety net: the preamble maps the handful of glyphs
  Pagella and JetBrains Mono lack (`⁵ ⁻ ► ◄ ▼`) to this face or to synthesized
  superscripts. `scripts/check_fonts.py` (run by `./scripts/preflight.sh`)
  asserts that no other glyph is missing.

## Installing on Debian/Ubuntu

```bash
sudo apt install texlive-fonts-recommended fonts-texgyre fonts-lato fonts-dejavu-core
fc-cache -f
```

`fonts-texgyre` provides the TeX Gyre families as OpenType, which is what
XeLaTeX and fontspec need. `fc-list | grep -i "tex gyre"` should list Pagella,
Heros, and Pagella Math; if it does not, the fonts are only available to
pdfLaTeX and the interior will fall back to a default face.

JetBrains Mono with the Nerd Font patch is not in apt. Download the release zip
from <https://www.nerdfonts.com/font-downloads> (or the
`ryanoasis/nerd-fonts` GitHub release for `JetBrainsMono`), unzip it, and:

```bash
mkdir -p ~/.local/share/fonts
cp JetBrainsMonoNerdFont-*.ttf ~/.local/share/fonts/
fc-cache -f ~/.local/share/fonts
fc-match "JetBrainsMono Nerd Font"
```

If you prefer the unpatched face, `sudo apt install fonts-jetbrains-mono` and
change `mono-font:` in `book/metadata.yaml` to `"JetBrains Mono"`; the glyph
guard will tell you if the manuscript then uses a glyph it lacks. The cover
generator looks for the Regular and Bold files under
`/usr/local/share/fonts/JetBrainsMonoNerdFont-*.ttf` first and falls back to
DejaVu Sans Mono.

## What the generator needs

`scripts/build_cover.py` looks for these files, in order, and falls back to
`fc-match` if a path is missing:

```
/usr/share/fonts/truetype/lato/Lato-Black.ttf        display
/usr/share/fonts/truetype/lato/Lato-Bold.ttf         bold labels
/usr/share/fonts/truetype/lato/Lato-Regular.ttf      sans
/usr/share/fonts/truetype/lato/Lato-Light.ttf        back-cover body
/usr/share/texmf/fonts/opentype/public/tex-gyre/texgyrepagella-regular.otf
/usr/share/texmf/fonts/opentype/public/tex-gyre/texgyrepagella-italic.otf
/usr/local/share/fonts/JetBrainsMonoNerdFont-Regular.ttf
/usr/local/share/fonts/JetBrainsMonoNerdFont-Bold.ttf
```

The cover uses **Lato** (SIL OFL 1.1) for display type because a book cover
wants more weight contrast than a page of prose does.

## Licence obligations

The GUST Font License permits modification and redistribution provided the
fonts are not sold on their own and the name is not changed. The SIL Open Font
License permits embedding and redistribution under the same conditions; the
DejaVu licence is likewise permissive. All allow embedding in a commercial
printed book and in an EPUB, which is what this project does. The full licences
ship with TeX Live under `/usr/share/doc/texlive-fonts-extra/` and with the
font packages.
