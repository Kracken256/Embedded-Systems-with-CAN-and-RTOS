# Embedded Systems with CAN and RTOS

*A Practical Guide to Real-Time Firmware, CAN Networking, and Concurrent System
Design* — 37 chapters in 7 volumes, written in Markdown, typeset with Pandoc and
XeLaTeX, implemented in freestanding C++20.

The manuscript is complete: 37 chapters in seven volumes, Appendices A–D, 111
labs, and five worked solutions for every chapter exercise. The colour and mono
interiors and the reflowable EPUB are built from the same Markdown sources, and
every production C++ listing is extracted verbatim from a compiled header or
host test.

For print, the material is published as **two books**. Book One carries
Volumes I–III (Chapters 1–17) and Book Two carries Volumes IV–VII (Chapters
18–37); each builds a standalone KDP-ready interior with its own cover while
keeping the book-wide part and chapter numbering. The combined interior remains
available as a single reference edition.

## Volumes

| Volume | Chapters | Subject |
|:--|:--|:--|
| **I — Bare Metal Foundations** | 1–6 | Boot and linker scripts, zero-overhead C++20, NVIC latency, DMA ordering, timers and PID, watchdog supervision |
| **II — RTOS Safety** | 7–10 | Context switching, scheduling and response-time analysis, zero-copy synchronization, functional safety and MISRA |
| **III — CAN Protocols** | 11–17 | Bit timing, CAN FD and M_CAN, fault confinement, DBC and codegen, SAE J1939, CANopen CiA 301, ISO-TP and secure boot |
| **IV — Board-Level Serial** | 18–22 | UART/RS-485 framing, Modbus RTU/TCP, SPI/QSPI and DMA, I2C/SMBus/I3C, 1-Wire/LIN/SENT |
| **V — Industrial Fieldbuses** | 23–27 | PROFIBUS DP/PA, DeviceNet/CIP, HART and the 4–20 mA loop, BACnet MS/TP, ISO 11783 ISOBUS |
| **VI — Deterministic Industrial Ethernet** | 28–32 | Ethernet MAC/PHY and PTP, EtherCAT, PROFINET RT/IRT, EtherNet/IP CIP Sync, TSN and OPC UA PubSub |
| **VII — Automotive, Safety & Wireless** | 33–37 | FlexRay, automotive Ethernet and SOME/IP, black-channel safety, BLE and LoRa, protocol gateways |

Appendices: **A** Cortex-M registers, **B** STM32 FDCAN map, **C** solutions
manual, **D** protocol comparison matrix. Both books carry Appendices A and B;
the solutions manual is split (Book One covers Chapters 1–17, Book Two Chapters
18–37), and Appendix D ships in Book Two.

| Print book | Volumes | Chapters | Pages | ISBN-13 |
|:--|:--|:--|:--|:--|
| Book One — Bare Metal Foundations, RTOS Safety, and CAN Protocols | I–III | 1–17 | 478 | 978-1-2345-6789-7 |
| Book Two — Board-Level Serial, Fieldbuses, Industrial Ethernet, and Automotive Wireless | IV–VII | 18–37 | 624 | 978-1-2345-6790-3 |

The ISBNs are example allocations with valid EAN-13 check digits; replace them
with the publisher-assigned numbers before retail release.

## Layout

```
volume-1-bare-metal/      Chapters 1–6 and the Volume I opener
volume-2-rtos-safety/     Chapters 7–10 and the Volume II opener
volume-3-can-protocols/   Chapters 11–17 and the Volume III opener
volume-4-board-level-serial/          Chapters 18–22 and the Volume IV opener
volume-5-industrial-fieldbuses/       Chapters 23–27 and the Volume V opener
volume-6-industrial-ethernet/         Chapters 28–32 and the Volume VI opener
volume-7-automotive-safety-wireless/  Chapters 33–37 and the Volume VII opener
appendices/               Appendices A–D and the per-book solutions split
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
python3 scripts/scaffold_chapters.py      # refresh stubs and the manifests
./build.sh pdf                            # colour interior -> dist/
./build.sh pdf --mode mono                # black-ink interior
./build.sh epub                           # reflowable EPUB
./build.sh cover                          # KDP wrap, ebook cover, interior motifs
./build.sh check                          # KDP interior validation

./build.sh all --book one                 # Book One: interiors, cover, EPUB, checks
./build.sh all --book two                 # Book Two: same
```

The physical book is configured in `book/config.env` (8 × 10 in, 10 pt body,
white paper). The combined build reads `book/metadata.yaml` and the running
order in `book/contents.txt`; a split build reads
`book/metadata-book-{one,two}.yaml` and `book/contents-book-{one,two}.txt`, and
resolves its front matter against `book/frontmatter/book-{one,two}/` before the
shared directory. The running order is generated from the catalogue in
`scripts/scaffold_chapters.py`, not hand-edited.

The combined interior is a reference edition. It is 1,068 pages. KDP caps an
8 × 10 white-paper paperback at 828 pages, so the print edition is published as
the two books above: Book One is 478 pages and Book Two 624 pages, identical in
the colour and mono modes. `./build.sh check --book one` and `--book two`
validate each interior against the same trim, margin, and page-count rules.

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

- [x] Seven-volume catalogue, 37 chapters, Appendices A–D, generated contents
- [x] Chapter prose, derivations, diagrams, three labs, pitfalls, and exercises
- [x] Five worked solutions per chapter in Appendix C
- [x] Header-only C++20 model with 45 passing host tests
- [x] 215 production C++ listings verified verbatim against the sources
- [x] Pandoc/XeLaTeX build, colour and mono interiors, reflowable EPUB
- [x] Cover and interior-motif generator
- [x] Two-book print split for KDP: Book One (Volumes I–III) and Book Two
      (Volumes IV–VII), each with its own cover, front matter, and page offsets
- [ ] ISBN assignment and final proof

The C++ listings in this book are released under the MIT licence. See the
copyright page in `book/frontmatter/01-copyright.tex`.