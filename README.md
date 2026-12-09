# Embedded Systems with CAN and RTOS

*A Practical Guide to Real-Time Firmware, CAN Networking, and Concurrent System
Design* — 17 chapters in 3 volumes, written in Markdown, typeset with Pandoc and
XeLaTeX, implemented in freestanding C++20.

This repository is the initial scaffold: the catalogue, the build pipeline, the
front matter, the code model, and the tests are in place. Chapter bodies are
stubs carrying a `.draftnote` block; remove that block as each chapter is
written and the generator will leave the file alone.

## Volumes

| Volume | Chapters | Subject |
|:--|:--|:--|
| **I — Bare Metal Foundations** | 1–6 | Boot and linker scripts, zero-overhead C++20, NVIC latency, DMA ordering, timers and PID, watchdog supervision |
| **II — RTOS Safety** | 7–10 | Context switching, scheduling and response-time analysis, zero-copy synchronization, functional safety and MISRA |
| **III — CAN Protocols** | 11–17 | Bit timing, CAN FD and M_CAN, fault confinement, DBC and codegen, SAE J1939, CANopen CiA 301, ISO-TP and secure boot |

Appendices: **A** Cortex-M registers, **B** STM32 FDCAN map, **C** solutions
manual.

## Layout

```
volume-1-bare-metal/      Chapters 1–6 and the Volume I opener
volume-2-rtos-safety/     Chapters 7–10 and the Volume II opener
volume-3-can-protocols/   Chapters 11–17 and the Volume III opener
appendices/               Appendices A–C
book/                     Pandoc template, styles, filters, config, front matter
code/                     header-only C++20 library and host tests
scripts/                  scaffold generator, cover generator, validators
assets/                   cover art and generated interior motifs
docs/                     build notes
dist/                     build output (git-ignored)
```

`SPEC.md` is the contract for names, types, and terminology. `AGENTS.md` is the
working agreement for changing the repository.

## Build the book

Requirements: Pandoc 3.x, XeLaTeX (TeX Live 2023 or later), Python 3 with Pillow
and NumPy, and the fonts named in `book/styles/preamble.tex` (TeX Gyre Pagella,
TeX Gyre Heros, JetBrains Mono). See `docs/BUILDING.md` for details.

```bash
python3 scripts/make_highlight_theme.py   # syntax-highlighting themes
python3 scripts/scaffold_chapters.py      # refresh stubs and book/contents.txt
./build.sh pdf                            # colour interior -> dist/
./build.sh pdf --mode mono                # black-ink interior
./build.sh epub                           # reflowable EPUB
./build.sh cover                          # KDP wrap, ebook cover, interior motifs
./build.sh check                          # KDP interior validation
```

The physical book is configured in `book/config.env` (8 × 10 in, 10 pt body,
white paper). Metadata lives in `book/metadata.yaml`. The PDF build assembles
the body from `book/contents.txt`; the running order is generated from the
catalogue in `scripts/scaffold_chapters.py`, not hand-edited.

## Build and test the code

```bash
make verify-code        # CMake + ctest on the host
```

The library is header-only and lives in `code/include/`; the tests are in
`code/tests/`. A Cortex-M4F toolchain file is provided in
`code/toolchains/cortex-m4f.cmake` for compiling a listing for the target.

## Check the manuscript

```bash
python3 scripts/scaffold_chapters.py --check   # catalogue consistency
make check-links                               # relative Markdown links
```

## Status

- [x] Three-volume catalogue, 17 chapters, appendices, generated contents
- [x] Pandoc/XeLaTeX build, colour and mono interiors, EPUB, KDP check
- [x] Front matter, volume openers, chapter and appendix stubs
- [x] Header-only C++20 model with host tests
- [x] Cover and interior-motif generator
- [ ] Chapter prose and worked labs
- [ ] Figures and final cover art
- [ ] ISBN assignment and final proof

The C++ listings in this book are released under the MIT licence. See the
copyright page in `book/frontmatter/01-copyright.tex`.