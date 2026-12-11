#!/usr/bin/env bash
# ===========================================================================
#  build.sh — Embedded Systems with CAN and RTOS
#
#  Usage
#    ./build.sh pdf              typeset the colour interior (dist/*-color.pdf)
#    ./build.sh pdf --mode mono  typeset the black-ink interior
#    ./build.sh epub             build the reflowable EPUB
#    ./build.sh cover            generate KDP cover artwork + interior motifs
#    ./build.sh check [--mode M] validate an interior PDF against KDP rules
#    ./build.sh all              both interiors, cover, epub, then validate
#    ./build.sh clean            remove generated files
#
#    --book one | --book two     build a split edition instead of the combined
#                                book: per-book manifest, front matter, page
#                                numbering, cover copy, and output names.
# ===========================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

DIST="$ROOT/dist"
BOOK="$ROOT/book"
SLUG="embedded-systems-can-rtos"

# --- physical book settings, from the single source of truth ----------------
CONFIG="$BOOK/config.env"
if [[ -f "$CONFIG" ]]; then
  # shellcheck disable=SC1090
  set -a; . "$CONFIG"; set +a
fi
CP_TRIM_W="${CP_TRIM_W:-8}"
CP_TRIM_H="${CP_TRIM_H:-10}"
CP_PAPER="${CP_PAPER:-white}"
CP_MODE="${CP_MODE:-color}"
CP_BODY_PT="${CP_BODY_PT:-10}"

MODE="$CP_MODE"
PAPER="$CP_PAPER"

# ---------------------------------------------------------------- helpers ---
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }
say()  { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33mwarn:\033[0m %s\n' "$*" >&2; }

need() {
  command -v "$1" >/dev/null 2>&1 || die "missing required tool: $1"
}

tex_path() { printf '%s/%s-%s.tex' "$DIST" "$STEM" "$1"; }
pdf_path() { printf '%s/%s-%s.pdf' "$DIST" "$STEM" "$1"; }

check_mode() {
  case "$1" in
    color|mono) ;;
    *) die "unknown mode '$1' (use color or mono)" ;;
  esac
}

check_body_pt() {
  case "$CP_BODY_PT" in
    ''|*[!0-9.]*|*.*.*) die "body size must be a number of points (got '$CP_BODY_PT')" ;;
  esac
}

class_pt() {
  awk -v size="$CP_BODY_PT" \
    'BEGIN { print (size < 10.5) ? 10 : ((size < 11.5) ? 11 : 12) }'
}

# ------------------------------------------------------------ assemble ------
assemble_body() {
  local manifest="$1" out="$2"
  [[ -f "$manifest" ]] || die "missing $manifest"
  # Build into a private temporary file and rename it into place so that a
  # concurrent invocation can never observe (or interleave with) a half-written
  # body file. Same-edition builds should still be run one at a time.
  local tmp="$out.tmp.$$"
  : > "$tmp"
  local line file
  while IFS= read -r line; do
    line="${line%%#*}"
    line="$(printf '%s' "$line" | sed 's/[[:space:]]*$//')"
    [[ -z "$line" ]] && continue
    file="$ROOT/$line"
    [[ -f "$file" ]] || die "manifest ${manifest#$ROOT/} lists a missing file: $line"
    cat "$file" >> "$tmp"
    printf '\n\n' >> "$tmp"
  done < "$manifest"
  mv -f "$tmp" "$out"
  say "assembled body from $(grep -cve '^[[:space:]]*$' "$manifest") manifest lines"
}

# Resolve the Markdown front-matter sources in reading order. A per-book
# overlay directory may replace any shared section by basename; everything
# else falls back to book/frontmatter.
front_sources() {
  local f base
  while IFS= read -r f; do
    base="$(basename "$f")"
    if [[ -n "$FRONT_DIR" && -f "$FRONT_DIR/$base" ]]; then
      printf '%s\n' "$FRONT_DIR/$base"
    else
      printf '%s\n' "$f"
    fi
  done < <(find "$BOOK/frontmatter" -maxdepth 1 -name '*.md' | sort)
}

# Render the Markdown front matter to LaTeX.
render_frontmatter() {
  local out="$FRONT_TEX" tmp="$FRONT_TEX.tmp.$$"
  local sources=() f
  while IFS= read -r f; do sources+=("$f"); done < <(front_sources)
  [[ ${#sources[@]} -gt 0 ]] || die "no front matter found in book/frontmatter"
  : > "$tmp"
  for f in "${sources[@]}"; do
    pandoc "$f" \
      --from=markdown+tex_math_single_backslash \
      --lua-filter="$BOOK/filters/unnumbered.lua" \
      --lua-filter="$BOOK/filters/boxes.lua" \
      --lua-filter="$BOOK/filters/include-listings.lua" \
      --lua-filter="$BOOK/filters/tables.lua" \
      --lua-filter="$BOOK/filters/inlinecode.lua" \
      --top-level-division=chapter \
      -t latex >> "$tmp"
    printf '\n' >> "$tmp"
  done
  mv -f "$tmp" "$out"
  say "rendered ${#sources[@]} front-matter sections"
}

# ---------------------------------------------------------------- pdf -------
build_pdf() {
  local mode="$1"; check_mode "$mode"
  need pandoc; need xelatex
  mkdir -p "$DIST"
  assemble_body "$MANIFEST" "$BODY"
  render_frontmatter

  local tex pdf theme extra=()
  tex="$(tex_path "$mode")"
  pdf="$(pdf_path "$mode")"
  if [[ "$mode" == "mono" ]]; then
    theme="$BOOK/styles/embedded-mono.theme"
    extra=(--metadata mono-highlight=true)
    say "rendering the black-ink interior at ${CP_BODY_PT} pt"
  else
    theme="$BOOK/styles/embedded.theme"
    say "rendering the colour interior at ${CP_BODY_PT} pt"
  fi

  say "pandoc -> ${tex#$ROOT/}"
  pandoc "$BODY" \
    --standalone \
    --from=markdown+tex_math_single_backslash \
    --output="$tex" \
    --template="$BOOK/book-template.tex" \
    --metadata-file="$METADATA" \
    --metadata print-mode="$mode" \
    --metadata trim-width="$CP_TRIM_W" \
    --metadata trim-height="$CP_TRIM_H" \
    --metadata body-pt="$CP_BODY_PT" \
    --metadata class-pt="$(class_pt)" \
    --top-level-division=part \
    --lua-filter="$BOOK/filters/boxes.lua" \
    --lua-filter="$BOOK/filters/include-listings.lua" \
    --lua-filter="$BOOK/filters/marks.lua" \
    --lua-filter="$BOOK/filters/tables.lua" \
    --lua-filter="$BOOK/filters/inlinecode.lua" \
    --highlight-style="$theme" \
    --include-before-body="$FRONT_TEX" \
    --resource-path="$ROOT:$BOOK:$ROOT/assets" \
    --columns=72 \
    "${extra[@]}"

  local stem log
  stem="${tex%.tex}"
  log="$stem.log"
  rm -f "$stem.aux" "$stem.toc" "$stem.out"
  local pass
  for pass in 1 2 3; do
    say "xelatex pass $pass/3 ($mode)"
    if ! xelatex -interaction=nonstopmode -halt-on-error \
        -output-directory="$DIST" "$tex" > /dev/null 2>&1; then
      warn "xelatex failed on pass $pass; first errors:"
      grep -n -A4 '^!' "$log" | head -40 || true
      die "see ${log#$ROOT/} for the full log"
    fi
  done

  [[ -f "$pdf" ]] || die "xelatex produced no PDF"
  local overfull
  overfull="$(grep -c 'Overfull \\hbox' "$log" || true)"
  [[ "$overfull" != "0" ]] && warn "$overfull overfull hbox warning(s) — see ${log#$ROOT/}"

  say "wrote ${pdf#$ROOT/}"
  pdf_summary "$pdf"
}

pdf_summary() {
  command -v pdfinfo >/dev/null 2>&1 || return 0
  local pages size
  pages="$(pdfinfo "$1" | awk '/^Pages:/ {print $2}')"
  size="$(pdfinfo "$1" | awk -F': *' '/^Page size:/ {print $2}')"
  say "interior: $pages pages, $size"
}

# --------------------------------------------------------------- cover ------
build_cover() {
  need python3
  local pages="" args=() pdf m
  for m in color mono; do
    pdf="$(pdf_path "$m")"
    if [[ -f "$pdf" ]] && command -v pdfinfo >/dev/null 2>&1; then
      pages="$(pdfinfo "$pdf" | awk '/^Pages:/ {print $2}')"
      say "using page count from ${pdf#$ROOT/}: $pages"
      break
    fi
  done
  [[ -n "$pages" ]] || warn "no interior PDF found; using the default page count"
  args=(--edition "$EDITION" --out "$COVER_OUT" --art "$ROOT/assets/art"
        --paper "$PAPER" --trim-w "$CP_TRIM_W" --trim-h "$CP_TRIM_H")
  [[ -n "$pages" ]] && args+=(--pages "$pages")
  python3 "$ROOT/scripts/build_cover.py" "${args[@]}"
}

# ---------------------------------------------------------------- epub ------
build_epub() {
  need pandoc
  mkdir -p "$DIST"
  assemble_body "$MANIFEST" "$BODY"
  local cover=() inputs=() f
  [[ -f "$EPUB_COVER" ]] && cover=(--epub-cover-image="$EPUB_COVER")

  while IFS= read -r f; do inputs+=("$f"); done < <(front_sources)
  inputs+=("$BODY")

  say "pandoc -> ${EPUB#$ROOT/}"
  pandoc "${inputs[@]}" \
    --output="$EPUB" \
    --from=markdown+tex_math_single_backslash \
    --metadata-file="$METADATA" \
    --mathml \
    --lua-filter="$BOOK/filters/boxes.lua" \
    --lua-filter="$BOOK/filters/include-listings.lua" \
    --lua-filter="$BOOK/filters/tables.lua" \
    --css="$BOOK/styles/epub.css" \
    --toc --toc-depth=2 \
    --split-level=1 \
    --resource-path="$ROOT:$BOOK:$ROOT/assets" \
    "${cover[@]}"
  say "wrote ${EPUB#$ROOT/}"
}

# --------------------------------------------------------------- check ------
check_pdf() {
  local mode="$1"; check_mode "$mode"
  local pdf; pdf="$(pdf_path "$mode")"
  [[ -f "$pdf" ]] || die "no $mode interior to check; run ./build.sh pdf --mode $mode"
  need python3
  python3 "$ROOT/scripts/kdp_interior_check.py" "$pdf" \
    --paper "$PAPER" --trim-w "$CP_TRIM_W" --trim-h "$CP_TRIM_H" --mode "$mode"
}

# --------------------------------------------------------------- clean ------
clean() {
  say "removing generated files"
  rm -f "$DIST"/*.aux "$DIST"/*.log "$DIST"/*.out "$DIST"/*.toc \
        "$DIST"/*.lof "$DIST"/*.lot "$DIST"/*.tex "$DIST"/*.md \
        "$DIST"/*.pdf "$DIST"/*.epub
  rm -f "$ROOT/assets/art"/*.png
  rm -rf "$ROOT/assets/art/mono"
  rmdir "$DIST" 2>/dev/null || true
}

# ---------------------------------------------------------------- main ------
cmd="${1:-help}"; shift || true

BOOK_SEL=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    --book=*)   BOOK_SEL="${1#*=}"; shift ;;
    --book)     BOOK_SEL="${2:?--book needs a value}"; shift 2 ;;
    --mode=*)   MODE="${1#*=}"; shift ;;
    --mode)     MODE="${2:?--mode needs a value}"; shift 2 ;;
    --paper=*)  PAPER="${1#*=}"; shift ;;
    --paper)    PAPER="${2:?--paper needs a value}"; shift 2 ;;
    --trim-w=*) CP_TRIM_W="${1#*=}"; shift ;;
    --trim-w)   CP_TRIM_W="${2:?--trim-w needs a value}"; shift 2 ;;
    --trim-h=*) CP_TRIM_H="${1#*=}"; shift ;;
    --trim-h)   CP_TRIM_H="${2:?--trim-h needs a value}"; shift 2 ;;
    --body-pt=*) CP_BODY_PT="${1#*=}"; shift ;;
    --body-pt)  CP_BODY_PT="${2:?--body-pt needs a value}"; shift 2 ;;
    *)          die "unknown option '$1'" ;;
  esac
done
check_mode "$MODE"
case "$PAPER" in cream|white) ;; *) die "unknown paper '$PAPER' (use cream or white)" ;; esac
check_body_pt

# Resolve the build target. The default is the combined book; --book one or
# --book two selects a split edition with its own manifest, front matter,
# metadata, output names, and cover directory.
case "$BOOK_SEL" in
  "")
    STEM="$SLUG"
    MANIFEST="$BOOK/contents.txt"
    BODY="$DIST/book-body.md"
    FRONT_TEX="$DIST/frontmatter.tex"
    FRONT_DIR=""
    METADATA="$BOOK/metadata.yaml"
    EDITION="combined"
    COVER_OUT="$ROOT/assets/cover"
    EPUB_COVER="$ROOT/assets/cover/ebook-cover.jpg"
    EPUB="$DIST/$SLUG.epub"
    ;;
  one|two)
    STEM="$SLUG-book-$BOOK_SEL"
    MANIFEST="$BOOK/contents-book-$BOOK_SEL.txt"
    BODY="$DIST/book-$BOOK_SEL-body.md"
    FRONT_TEX="$DIST/book-$BOOK_SEL-frontmatter.tex"
    FRONT_DIR="$BOOK/frontmatter/book-$BOOK_SEL"
    METADATA="$BOOK/metadata-book-$BOOK_SEL.yaml"
    EDITION="$BOOK_SEL"
    COVER_OUT="$ROOT/assets/cover-book-$BOOK_SEL"
    EPUB_COVER="$COVER_OUT/ebook-cover.jpg"
    EPUB="$DIST/$SLUG-book-$BOOK_SEL.epub"
    ;;
  *) die "unknown book '$BOOK_SEL' (use --book one or --book two)" ;;
esac
[[ -f "$METADATA" ]] || die "missing metadata file: ${METADATA#$ROOT/}"
[[ -f "$MANIFEST" ]] || die "missing manifest: ${MANIFEST#$ROOT/}"

case "$cmd" in
  pdf)       build_pdf "$MODE" ;;
  pdf-color) build_pdf color ;;
  pdf-mono)  build_pdf mono ;;
  epub)      build_epub ;;
  cover)     build_cover ;;
  check)     check_pdf "$MODE" ;;
  all)       build_pdf color; build_pdf mono; build_cover; build_epub
             check_pdf color; check_pdf mono ;;
  clean)     clean ;;
  help|-h|--help)
    awk 'NR > 2 { if ($0 !~ /^#/) exit; sub(/^#  ?/, "");
                 if ($0 !~ /^[=#]*$/) print }' "${BASH_SOURCE[0]}"
    ;;
  *) die "unknown command '$cmd' (try: pdf, pdf-mono, epub, cover, check, all, clean)" ;;
esac