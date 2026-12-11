# Building the book

## Toolchain

The build was developed and tested with:

| Tool | Version | Purpose |
|:--|:--|:--|
| Pandoc | 3.1 or later | Markdown → LaTeX and EPUB |
| XeLaTeX | TeX Live 2023 or later | PDF typesetting |
| Python | 3.10 or later | generators and validators |
| Pillow, NumPy | current | cover and motif rendering |
| `pdfinfo` | poppler-utils | page count and trim verification |
| `fc-match` | fontconfig | font fallback for the cover |

Fonts used by the interior:

- **TeX Gyre Pagella** — body text and mathematics
- **TeX Gyre Heros** — headings and running heads
- **JetBrains Mono** — code listings

The cover generator falls back to Lato, Liberation Sans, DejaVu Sans Mono, and
TeX Gyre Pagella when the preferred fonts are absent. Install the TeX Gyre and
JetBrains Mono packages to reproduce the intended design exactly.

## First build

```bash
python3 scripts/make_highlight_theme.py
python3 scripts/scaffold_chapters.py --check
./build.sh pdf
```

The first command writes `book/styles/embedded.theme` and
`book/styles/embedded-mono.theme`; they are committed, so it only needs to run
after a palette change. The PDF lands in `dist/embedded-systems-can-rtos-color.pdf`.

## Build targets

| Command | Result |
|:--|:--|
| `./build.sh pdf` | Colour interior PDF |
| `./build.sh pdf --mode mono` | Black-ink interior PDF |
| `./build.sh epub` | Reflowable EPUB in `dist/` |
| `./build.sh cover` | Paperback wrap, ebook cover, interior motifs |
| `./build.sh check` | KDP interior validation of the current PDF |
| `./build.sh all` | Both interiors, cover, EPUB, then both checks |
| `./build.sh clean` | Remove generated files |

`--paper`, `--trim-w`, `--trim-h`, and `--body-pt` override the values in
`book/config.env` for a one-off build; the defaults are the published ones.

## How the PDF is assembled

1. `book/contents.txt` lists the body sources relative to the repository root.
2. `build.sh` concatenates them into `dist/book-body.md`.
3. Markdown front matter in `book/frontmatter/` is rendered separately, because
   it uses different page styles and numbering.
4. Pandoc renders the body with `book/book-template.tex`, `book/styles/preamble.tex`,
   the four Lua filters, and the selected highlight theme.
5. XeLaTeX runs three times from the repository root; the template includes the
   designed title, copyright, dedication, epigraph, contents, and colophon pages.

Missing files in `assets/art/` are tolerated: the title and volume ornaments
degrade to rules. Run `./build.sh cover` after the final page count is known,
because the spine width depends on it.

## Page count and trim

The interior is 8 × 10 in at 10 pt on white paper. The combined reference
edition is 1,068 pages. KDP's page cap depends on trim and paper, and an 8 × 10
white-paper paperback is capped at 828 pages, so a print edition must be split
into the seven volumes. `scripts/kdp_interior_check.py` enforces the current
limits and reports low-ink or margin problems; for the combined PDF it reports
the page-count cap while confirming the trim, margins, fonts, and image
resolution.

## Cross-compiling the code

The library under `code/` is header-only. Host tests use the normal compiler:

```bash
make verify-code
```

For a Cortex-M4F target:

```bash
cmake -S code -B code/build-arm \
      -DCMAKE_TOOLCHAIN_FILE=code/toolchains/cortex-m4f.cmake
cmake --build code/build-arm -j
```

The cross build compiles the headers but skips the host test executables. A full
target image needs the startup code, linker script, and vendor headers supplied
by the chapter's lab.

## Troubleshooting

- **`missing required tool: xelatex`** — install TeX Live and ensure `xelatex`
  is on `PATH`.
- **Font not found** — install `tex-gyre` and `fonts-jetbrains-mono`, or adjust
  the font names in `book/styles/preamble.tex`.
- **Overfull hbox warnings** — the build prints the count and the log path; a
  code block or a long identifier is the usual cause.
- **Cover generation fails** — check Pillow and NumPy are installed; the fonts
  have fallbacks, so a font error usually means none of the candidates exist.
- **Duplicated content in one interior** — the PDF and EPUB targets both
  assemble `dist/book-body.md`, so do not run them concurrently; run
  `./build.sh pdf`, then `./build.sh pdf --mode mono`, then `./build.sh epub`.
- **`contents.txt lists a missing file`** — run
  `python3 scripts/scaffold_chapters.py` to regenerate the manifest, or restore
  the missing chapter.