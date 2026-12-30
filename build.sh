#!/usr/bin/env bash
# ===========================================================================
#  build.sh — Embedded Systems with CAN and RTOS (shared build system).
#
#  Usage
#    ./build.sh pdf              typeset every edition's colour interior
#    ./build.sh pdf --mode mono  ... in the black-ink (mono) mode
#    ./build.sh pdf-color        the colour interiors   (dist/<slug>-<edition>-color.pdf)
#    ./build.sh pdf-mono         the black-ink interiors
#    ./build.sh epub             one reflowable EPUB per edition (dist/<slug>-<edition>.epub)
#    ./build.sh cover            KDP cover artwork + interior motifs (assets/)
#    ./build.sh check            validate the built interiors against KDP rules
#    ./build.sh all              both interiors, covers, EPUBs, then validate
#    ./build.sh clean            remove generated files (the top-level dist/ only)
#
#  Options (any command)
#    --mode color|mono    interior to render (default from book/config.env)
#    --paper cream|white  paper stock (spine, tint, page cap)
#    --trim-w / --trim-h  trim size in inches (default from book/config.env)
#    --body-pt N          body type size in points
#    --edition SLUG       restrict to one edition listed in book/editions.txt,
#                         or `combined` for the one-volume book
#    --book one|two|combined   compatibility alias: one -> book-one,
#                              two -> book-two, combined -> combined
#    --jobs N             run up to N independent steps at once (default 1)
#
#  Editions
#    The two split editions are listed one slug per line in book/editions.txt
#    and are what `all` and `check` build by default — they are the KDP-valid
#    paperbacks, each under KDP's page cap for 8 x 10 in on white paper. A
#    split edition reuses the shared book/contents.txt with its own
#    contents-<slug>.txt manifest, metadata-<slug>.yaml overlay and
#    book/frontmatter/<slug>/ pages.
#
#    The combined one-volume book is not listed: build it explicitly with
#    `--edition combined` (or `--book combined`). At 8 x 10 in on white paper
#    it exceeds KDP's 828-page cap, so its `check` is expected to fail the
#    page-count test — see docs/BUILDING.md.
#
#  The trim size, body type size, paper stock, default mode, preprocessors,
#  highlight theme, artwork directory and parallelism all come from
#  book/config.env, which is sourced below, so nothing about the book is
#  hard-coded here.
#
#  Requirements (see docs/BUILDING.md)
#    pandoc >= 3.1, xelatex (TeX Live 2023+), python3 + Pillow + NumPy,
#    poppler-utils (pdfinfo, pdffonts, pdfimages) and ghostscript for `check`.
# ===========================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

DIST="$ROOT/dist"
BOOK="$ROOT/book"

# ---------------------------------------------------------------- helpers ---
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }
say()  { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33mwarn:\033[0m %s\n' "$*" >&2; }
need() { command -v "$1" >/dev/null 2>&1 || die "missing required tool: $1"; }

# The combined one-volume book is represented by the slug `combined`; the
# empty string behaves the same way, so any call without an edition resolves
# to the combined book and its unsuffixed output names.
is_combined() { [[ -z "${1:-}" || "$1" == "combined" ]]; }

edition_label() { printf '%s' "${1:-combined}"; }
stem_for() {
  if is_combined "$1"; then printf '%s' "$BK_SLUG"
  else printf '%s-%s' "$BK_SLUG" "$1"; fi
}
work_dir_for() { printf '%s/%s' "$DIST" "$(stem_for "$1")"; }
cover_out_for() {
  if is_combined "$1"; then printf '%s/assets/cover' "$ROOT"
  else printf '%s/assets/cover-%s' "$ROOT" "$1"; fi
}
cover_key_for() {
  if is_combined "$1"; then printf 'combined'
  else printf '%s' "$1"; fi
}
map_book() {   # --book one|two|combined -> EDITION_FILTER
  case "$1" in
    one)      EDITION_FILTER="book-one" ;;
    two)      EDITION_FILTER="book-two" ;;
    combined) EDITION_FILTER="combined" ;;
    *) die "--book must be one, two or combined (got '$1')" ;;
  esac
}

check_mode() {
  case "$1" in
    color|mono) ;;
    *) die "unknown mode '$1' (use color or mono)" ;;
  esac
}
check_paper() {
  case "$1" in
    cream|white) ;;
    *) die "unknown paper '$1' (use cream or white)" ;;
  esac
}
check_top_division() {
  case "$1" in
    chapter|part|section) ;;
    *) die "BK_TOP_DIVISION must be chapter, part or section (got '$1')" ;;
  esac
}
check_body_pt() {
  case "$BK_BODY_PT" in
    ''|*[!0-9.]*|*.*.*) die "body size must be a number of points (got '$BK_BODY_PT')" ;;
  esac
}
check_jobs() {
  case "$JOBS" in
    ''|*[!0-9]*) die "--jobs must be a positive integer (got '$JOBS')" ;;
  esac
  (( JOBS >= 1 )) || die "--jobs must be at least 1"
}

# The standard LaTeX classes know 10, 11 and 12 pt only, so the nearest of
# those is passed as the class option. A fractional body size (9.5) is applied
# on top of it by book/styles/preamble.tex, which is also where every other
# size in the design is derived from the body.
class_pt() {
  awk -v size="$BK_BODY_PT" \
    'BEGIN { print (size < 10.5) ? 10 : ((size < 11.5) ? 11 : 12) }'
}

# --- physical book settings, from the single source of truth ----------------
CONFIG="$BOOK/config.env"
if [[ -f "$CONFIG" ]]; then
  # shellcheck disable=SC1090
  set -a; . "$CONFIG"; set +a
fi
BK_SLUG="${BK_SLUG:-$(basename "$ROOT")}"
BK_TRIM_W="${BK_TRIM_W:-8}"
BK_TRIM_H="${BK_TRIM_H:-10}"
BK_PAPER="${BK_PAPER:-white}"
BK_MODE="${BK_MODE:-color}"
BK_BODY_PT="${BK_BODY_PT:-10}"
BK_TOP_DIVISION="${BK_TOP_DIVISION:-part}"
BK_EPUB_TOC_DEPTH="${BK_EPUB_TOC_DEPTH:-2}"
BK_EPUB_SPLIT_LEVEL="${BK_EPUB_SPLIT_LEVEL:-1}"
BK_JOBS="${BK_JOBS:-1}"
BK_PREPROCESS="${BK_PREPROCESS:-}"
BK_HIGHLIGHT_THEME="${BK_HIGHLIGHT_THEME:-embedded}"
BK_ART_DIR="${BK_ART_DIR:-assets/art}"

# Editions: one slug per line in book/editions.txt. No file (or an empty one)
# means a single anonymous default edition — the empty string, which adds no
# name segment to any output file. The combined book is not listed; it is
# selected explicitly with `--edition combined` (see selected_editions).
EDITIONS=()
if [[ -f "$BOOK/editions.txt" ]]; then
  while IFS= read -r line; do
    line="${line%%#*}"
    line="$(printf '%s' "$line" | sed 's/^[[:space:]]*//; s/[[:space:]]*$//')"
    [[ -z "$line" ]] && continue
    case "$line" in
      *[!A-Za-z0-9._-]*) die "bad edition slug in book/editions.txt: '$line'" ;;
    esac
    EDITIONS+=("$line")
  done < "$BOOK/editions.txt"
fi
[[ ${#EDITIONS[@]} -eq 0 ]] && EDITIONS=("")

# Defaults that command-line flags may override.
MODE="$BK_MODE"
PAPER="$BK_PAPER"
JOBS="$BK_JOBS"
EDITION_FILTER=""

# --------------------------------------------------------- preprocessors ----
# BK_PREPROCESS is a space-separated list of scripts. Each reads Markdown on
# stdin and writes Markdown on stdout; they run in order over every markdown
# source before Pandoc parses it — the assembled body and each front-matter
# page. An executable script (shebang) is run directly; anything else is run
# with python3.
list_preprocessors() {
  local p
  for p in $BK_PREPROCESS; do
    [[ -f "$ROOT/$p" ]] || die "BK_PREPROCESS lists a missing script: $p"
    printf '%s\n' "$ROOT/$p"
  done
}

run_preprocessors() {   # < in > out
  local -a procs=()
  local p tmp next
  while IFS= read -r p; do procs+=("$p"); done < <(list_preprocessors)
  if [[ ${#procs[@]} -eq 0 ]]; then cat; return 0; fi
  tmp="$(mktemp "$DIST/.pp.XXXXXX")"
  cat > "$tmp"
  for p in "${procs[@]}"; do
    next="$(mktemp "$DIST/.pp.XXXXXX")"
    local -a runner=()
    if [[ -x "$p" ]]; then runner=("$p"); else runner=(python3 "$p"); fi
    if ! "${runner[@]}" < "$tmp" > "$next"; then
      rm -f "$tmp" "$next"
      die "preprocessor failed: ${p#$ROOT/}"
    fi
    mv -f "$next" "$tmp"
  done
  cat "$tmp"
  rm -f "$tmp"
}

# --------------------------------------------------------------- prepare ----
# Everything that turns the source tree into one edition's build inputs. The
# two modes of an edition share these files, so this runs once per edition.
prepare_edition() {
  local edition="$1" work
  work="$(work_dir_for "$edition")"
  rm -rf "$work"
  mkdir -p "$work/frontmatter"
  assemble_body "$edition"
  materialise_frontmatter "$edition"
  render_frontmatter "$edition"
}

prepare_all_editions() {
  local e
  while IFS= read -r e; do prepare_edition "$e"; done < <(selected_editions)
}

# Concatenate the body sources in the order given by the edition's manifest.
# The manifests are relative to the repository root, not to book/.
assemble_body() {
  local edition="$1" manifest out raw line file count=0
  manifest="$BOOK/contents.txt"
  if ! is_combined "$edition" && [[ -f "$BOOK/contents-$edition.txt" ]]; then
    manifest="$BOOK/contents-$edition.txt"
  fi
  [[ -f "$manifest" ]] || die "missing $manifest"
  out="$(work_dir_for "$edition")/body.md"
  raw="$DIST/.body.$$.md"
  : > "$raw"
  while IFS= read -r line; do
    line="${line%%#*}"                       # strip comments
    line="$(printf '%s' "$line" | sed 's/[[:space:]]*$//')"
    [[ -z "$line" ]] && continue
    file="$ROOT/$line"
    [[ -f "$file" ]] || die "manifest ${manifest#$ROOT/} lists a missing file: $line"
    cat "$file" >> "$raw"
    printf '\n\n' >> "$raw"
    count=$((count + 1))
  done < "$manifest"
  run_preprocessors < "$raw" > "$out"
  rm -f "$raw"
  say "assembled the $(edition_label "$edition") body from $count source files"
}

# Materialise the edition's front-matter pages: everything in
# book/frontmatter/, with book/frontmatter/<edition>/ replacing same-named
# files (the combined book has no overlay). The materialised directory is what
# the LaTeX template reads (\bkFrontmatterDir), so the template itself never
# needs to know about editions.
materialise_frontmatter() {
  local edition="$1" src="$BOOK/frontmatter" overlay dest f
  dest="$(work_dir_for "$edition")/frontmatter"
  mkdir -p "$dest"
  [[ -d "$src" ]] || return 0
  overlay=""
  if ! is_combined "$edition" && [[ -d "$src/$edition" ]]; then
    overlay="$src/$edition"
  fi
  while IFS= read -r f; do cp -f "$f" "$dest/"; done \
    < <(find "$src" -maxdepth 1 -type f | sort)
  if [[ -n "$overlay" ]]; then
    while IFS= read -r f; do cp -f "$f" "$dest/"; done \
      < <(find "$overlay" -maxdepth 1 -type f | sort)
  fi
}

# Render the markdown front matter (preface, how-to, notation, ...) to LaTeX,
# one pandoc run per file so each starts its own section.
render_frontmatter() {
  local edition="$1" work out f found=0
  work="$(work_dir_for "$edition")"
  out="$work/frontmatter.tex"
  : > "$out"
  while IFS= read -r f; do
    found=$((found + 1))
    run_preprocessors < "$f" | pandoc - \
      --from=markdown+tex_math_single_backslash \
      --lua-filter="$BOOK/filters/unnumbered.lua" \
      --lua-filter="$BOOK/filters/boxes.lua" \
      --lua-filter="$BOOK/filters/include-listings.lua" \
      --lua-filter="$BOOK/filters/tables.lua" \
      --lua-filter="$BOOK/filters/inlinecode.lua" \
      --top-level-division=chapter \
      -t latex >> "$out"
    printf '\n' >> "$out"
  done < <(find "$work/frontmatter" -maxdepth 1 -type f -name '*.md' | sort)
  if (( found == 0 )); then
    warn "no front-matter markdown for $(edition_label "$edition"); the front matter will have its designed pages only"
  else
    say "rendered $found front-matter section(s) for $(edition_label "$edition")"
  fi
}

# ---------------------------------------------------------------- pdf -------
typeset_pdf() {
  local edition="$1" mode="$2"
  check_mode "$mode"
  need pandoc; need xelatex
  local stem work tex pdf
  stem="$(stem_for "$edition")"
  work="$(work_dir_for "$edition")"
  [[ -f "$work/body.md" ]] || die "missing $work/body.md — run ./build.sh once to prepare the edition"
  tex="$DIST/$stem-$mode.tex"
  pdf="$DIST/$stem-$mode.pdf"

  # Syntax highlighting: the theme pair lives in book/styles/, named by
  # BK_HIGHLIGHT_THEME (empty = Pandoc's default). The mono interior loads the
  # mono theme and tells the template to input the mono token macros.
  local -a extra=()
  if [[ -n "$BK_HIGHLIGHT_THEME" ]]; then
    local theme="$BOOK/styles/$BK_HIGHLIGHT_THEME.theme"
    if [[ "$mode" == mono && -f "$BOOK/styles/$BK_HIGHLIGHT_THEME-mono.theme" ]]; then
      theme="$BOOK/styles/$BK_HIGHLIGHT_THEME-mono.theme"
    fi
    if [[ -f "$theme" ]]; then
      extra+=(--highlight-style="$theme")
    else
      warn "$theme not found — falling back to Pandoc's default highlight theme"
    fi
    [[ "$mode" == mono ]] && extra+=(--metadata mono-highlight=true)
  fi

  # Book metadata, then the edition's overrides (later files win).
  local -a meta_args=(--metadata-file="$BOOK/metadata.yaml")
  if ! is_combined "$edition" && [[ -f "$BOOK/metadata-$edition.yaml" ]]; then
    meta_args+=(--metadata-file="$BOOK/metadata-$edition.yaml")
  fi

  say "pandoc → ${tex#$ROOT/} ($(edition_label "$edition"), $mode)"
  pandoc "$work/body.md" \
    --standalone \
    --from=markdown+tex_math_single_backslash \
    --output="$tex" \
    --template="$BOOK/book-template.tex" \
    "${meta_args[@]}" \
    --metadata print-mode="$mode" \
    --metadata trim-width="$BK_TRIM_W" \
    --metadata trim-height="$BK_TRIM_H" \
    --metadata body-pt="$BK_BODY_PT" \
    --metadata class-pt="$(class_pt)" \
    --metadata frontmatter-dir="${work#$ROOT/}/frontmatter" \
    --metadata art-dir="$BK_ART_DIR" \
    --top-level-division="$BK_TOP_DIVISION" \
    --lua-filter="$BOOK/filters/boxes.lua" \
    --lua-filter="$BOOK/filters/include-listings.lua" \
    --lua-filter="$BOOK/filters/marks.lua" \
    --lua-filter="$BOOK/filters/tables.lua" \
    --lua-filter="$BOOK/filters/inlinecode.lua" \
    --include-before-body="$work/frontmatter.tex" \
    --resource-path="$ROOT:$BOOK:$ROOT/assets" \
    --columns=72 \
    "${extra[@]}"

  # Three passes: contents file, cross-references, then stabilise.
  local pass log
  log="$DIST/$stem-$mode.log"
  # A half-written .aux from an interrupted run poisons every later run
  # ("File ended while scanning use of \@newl@bel"), so start from a clean slate.
  rm -f "$DIST/$stem-$mode.aux" "$DIST/$stem-$mode.toc" "$DIST/$stem-$mode.out"
  for pass in 1 2 3; do
    say "xelatex pass $pass/3 ($(edition_label "$edition"), $mode)"
    if ! xelatex -interaction=nonstopmode -halt-on-error \
        -output-directory="$DIST" "$tex" > /dev/null 2>&1; then
      warn "xelatex failed on pass $pass — first errors:"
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
  local edition="$1"
  need python3
  [[ -f "$ROOT/scripts/build_cover.py" ]] || die "missing scripts/build_cover.py"
  local stem pages="" args=() pdf m out
  stem="$(stem_for "$edition")"
  for m in color mono; do
    pdf="$DIST/$stem-$m.pdf"
    if [[ -f "$pdf" ]] && command -v pdfinfo >/dev/null 2>&1; then
      pages="$(pdfinfo "$pdf" | awk '/^Pages:/ {print $2}')"
      say "using page count from ${pdf#$ROOT/}: $pages"
      break
    fi
  done
  [[ -n "$pages" ]] || warn "no interior PDF found for $(edition_label "$edition"); using the default page count"
  out="$(cover_out_for "$edition")"
  local art_dir="$BK_ART_DIR"
  [[ "$art_dir" = /* ]] || art_dir="$ROOT/$art_dir"
  args=(--edition "$(cover_key_for "$edition")" --out "$out" --art "$art_dir"
        --paper "$PAPER" --trim-w "$BK_TRIM_W" --trim-h "$BK_TRIM_H"
        --metadata "$BOOK/metadata.yaml")
  if ! is_combined "$edition" && [[ -f "$BOOK/metadata-$edition.yaml" ]]; then
    args+=(--metadata "$BOOK/metadata-$edition.yaml")
  fi
  [[ -n "$pages" ]] && args+=(--pages "$pages")
  python3 "$ROOT/scripts/build_cover.py" "${args[@]}"
}

# ---------------------------------------------------------------- epub ------
build_epub() {
  local edition="$1"
  need pandoc
  local stem work
  stem="$(stem_for "$edition")"
  work="$(work_dir_for "$edition")"
  [[ -f "$work/body.md" ]] || die "missing $work/body.md — run ./build.sh once to prepare the edition"

  local -a cover=() inputs=() meta_args=() f
  local cover_img
  cover_img="$(cover_out_for "$edition")/ebook-cover.jpg"
  [[ -f "$cover_img" ]] && cover=(--epub-cover-image="$cover_img")
  while IFS= read -r f; do inputs+=("$f"); done \
    < <(find "$work/frontmatter" -maxdepth 1 -type f -name '*.md' | sort)
  inputs+=("$work/body.md")
  meta_args=(--metadata-file="$BOOK/metadata.yaml")
  if ! is_combined "$edition" && [[ -f "$BOOK/metadata-$edition.yaml" ]]; then
    meta_args+=(--metadata-file="$BOOK/metadata-$edition.yaml")
  fi

  say "pandoc → ${DIST#$ROOT/}/$stem.epub ($(edition_label "$edition"))"
  # MathML is EPUB 3's native math and the only form of it Kindle can render.
  pandoc "${inputs[@]}" \
    --output="$DIST/$stem.epub" \
    --from=markdown+tex_math_single_backslash \
    "${meta_args[@]}" \
    --mathml \
    --lua-filter="$BOOK/filters/boxes.lua" \
    --lua-filter="$BOOK/filters/include-listings.lua" \
    --lua-filter="$BOOK/filters/tables.lua" \
    --css="$BOOK/styles/epub.css" \
    --toc --toc-depth="$BK_EPUB_TOC_DEPTH" \
    --split-level="$BK_EPUB_SPLIT_LEVEL" \
    --resource-path="$ROOT:$BOOK:$ROOT/assets" \
    "${cover[@]}"
  say "wrote ${DIST#$ROOT/}/$stem.epub"
}

# --------------------------------------------------------------- check ------
check_pdf() {
  local edition="$1" mode="$2"
  check_mode "$mode"
  local pdf
  pdf="$DIST/$(stem_for "$edition")-$mode.pdf"
  [[ -f "$pdf" ]] || die "no $mode interior to check for $(edition_label "$edition"); run ./build.sh pdf --mode $mode"
  need python3
  python3 "$ROOT/scripts/kdp_interior_check.py" "$pdf" \
    --paper "$PAPER" --trim-w "$BK_TRIM_W" --trim-h "$BK_TRIM_H" --mode "$mode"
}

# --------------------------------------------------------------- clean ------
clean() {
  say "removing generated files"
  rm -rf "$DIST"
  # assets/art/ is committed to the repository, so it is deliberately left
  # alone; refresh the motifs in place with `./build.sh cover` (or
  # `python3 scripts/build_cover.py --art-only`).
}

# ------------------------------------------------------------- job pool -----
# --jobs N runs independent steps (edition x mode typesets, covers, EPUBs,
# checks) through a small worker pool. Serial (1) keeps output live; with
# N > 1 each step logs to dist/.jobs/<tag>.log and failures are printed when
# the pool drains.
POOL_PIDS=(); POOL_TAGS=(); POOL_INFLIGHT=0; POOL_SEQ=0
POOL_DIR="$DIST/.jobs"

pool_init() {
  rm -rf "$POOL_DIR"
  mkdir -p "$POOL_DIR"
  POOL_PIDS=(); POOL_TAGS=(); POOL_INFLIGHT=0; POOL_SEQ=0
}

queue() {  # queue <label> <command...>
  local label="$1"; shift
  if (( JOBS <= 1 )); then
    "$@" || die "step failed: $label"
    return 0
  fi
  POOL_SEQ=$((POOL_SEQ + 1))
  local tag
  tag="$(printf '%02d-%s' "$POOL_SEQ" \
    "$(printf '%s' "$label" | tr -c 'A-Za-z0-9._-' '-')")"
  POOL_TAGS+=("$tag")
  say "queued: $label"
  (
    if "$@" >"$POOL_DIR/$tag.log" 2>&1; then
      printf '0\n'
    else
      printf '%s\n' "$?"
    fi >"$POOL_DIR/$tag.status"
  ) &
  POOL_PIDS+=($!)
  POOL_INFLIGHT=$((POOL_INFLIGHT + 1))
  if (( POOL_INFLIGHT >= JOBS )); then
    wait -n 2>/dev/null || true
    POOL_INFLIGHT=$((POOL_INFLIGHT - 1))
  fi
}

pool_drain() {  # wait for all queued steps; non-zero if any failed
  local p tag st failed=0
  for p in "${POOL_PIDS[@]}"; do wait "$p" 2>/dev/null || true; done
  for tag in "${POOL_TAGS[@]}"; do
    st="$(cat "$POOL_DIR/$tag.status" 2>/dev/null || printf '1')"
    if [[ "$st" == "0" ]]; then
      say "done: $tag"
    else
      failed=1
      warn "step failed ($tag)"
      if [[ -s "$POOL_DIR/$tag.log" ]]; then
        tail -n 40 "$POOL_DIR/$tag.log" >&2
      fi
    fi
  done
  POOL_PIDS=(); POOL_TAGS=(); POOL_INFLIGHT=0
  return $failed
}

# ------------------------------------------------------------ preflight -----
# Fails fast on anything environment-shaped (missing fonts, missing tools)
# before a long typesetting run starts.
preflight() {
  if [[ -f "$ROOT/scripts/preflight.sh" ]]; then
    say "preflight: scripts/preflight.sh"
    bash "$ROOT/scripts/preflight.sh"
  fi
}

# ------------------------------------------------------------ build flows ---
# The title page includes the generated motif in BK_ART_DIR when it exists, so
# the motifs must be on disk before typesetting — otherwise the first pass
# renders the fallback rule and only a second build picks up the artwork. The
# motifs are committed for this book; this regenerates them byte-identically
# when they are missing.
ensure_art() {
  [[ -f "$ROOT/scripts/build_cover.py" ]] || return 0
  command -v python3 >/dev/null 2>&1 || return 0
  local art="$BK_ART_DIR"
  [[ "$art" = /* ]] || art="$ROOT/$art"
  python3 "$ROOT/scripts/build_cover.py" --art-only --art "$art" > /dev/null \
    || warn "could not generate interior artwork (title page will use its fallback rule)"
}

build_for_mode() {
  local mode="$1" e
  ensure_art
  pool_init
  prepare_all_editions
  while IFS= read -r e; do
    queue "pdf-$mode ($(edition_label "$e"))" typeset_pdf "$e" "$mode"
  done < <(selected_editions)
  pool_drain
}

build_all() {
  local e m
  ensure_art
  pool_init
  prepare_all_editions
  for m in color mono; do
    while IFS= read -r e; do
      queue "pdf-$m ($(edition_label "$e"))" typeset_pdf "$e" "$m"
    done < <(selected_editions)
  done
  pool_drain || die "interior build failed"
  while IFS= read -r e; do
    queue "cover ($(edition_label "$e"))" build_cover "$e"
  done < <(selected_editions)
  while IFS= read -r e; do
    queue "epub ($(edition_label "$e"))" build_epub "$e"
  done < <(selected_editions)
  pool_drain || die "cover or EPUB build failed"
  for m in color mono; do
    while IFS= read -r e; do
      queue "check-$m ($(edition_label "$e"))" check_pdf "$e" "$m"
    done < <(selected_editions)
  done
  pool_drain || die "KDP interior checks failed"
}

# EPUBs only: prepare each edition (assembled body + rendered front matter),
# then produce dist/<slug>[-<edition>].epub.
build_epubs() {
  local e
  pool_init
  prepare_all_editions
  while IFS= read -r e; do
    queue "epub ($(edition_label "$e"))" build_epub "$e"
  done < <(selected_editions)
  pool_drain
}

# Cover artwork only (reads page counts from any interior PDFs already built).
build_covers() {
  local e
  pool_init
  while IFS= read -r e; do
    queue "cover ($(edition_label "$e"))" build_cover "$e"
  done < <(selected_editions)
  pool_drain
}

# Validate one mode's interiors against the KDP printing rules.
check_interiors() {
  local mode="$1" e
  check_mode "$mode"
  pool_init
  while IFS= read -r e; do
    queue "check-$mode ($(edition_label "$e"))" check_pdf "$e" "$mode"
  done < <(selected_editions)
  pool_drain
}

# Editions to act on: every listed edition, or the one --edition names. The
# combined book is always selectable even though it is not listed, because it
# is a derived view of the same sources rather than a published split.
selected_editions() {
  local e found=""
  if [[ -z "$EDITION_FILTER" ]]; then
    printf '%s\n' "${EDITIONS[@]}"
    return 0
  fi
  if [[ "$EDITION_FILTER" == "combined" ]]; then
    printf 'combined\n'
    return 0
  fi
  for e in "${EDITIONS[@]}"; do
    [[ "$e" == "$EDITION_FILTER" ]] && found=1
  done
  [[ -n "$found" ]] || die "unknown edition '$EDITION_FILTER' (known: $(printf '%s ' "${EDITIONS[@]}" | sed 's/ $//'), combined)"
  printf '%s\n' "$EDITION_FILTER"
}

# ---------------------------------------------------------------- main ------
cmd="${1:-help}"; shift || true

# Parse the shared options; anything else is an error.
while [[ $# -gt 0 ]]; do
  case "$1" in
    --mode=*)    MODE="${1#*=}"; shift ;;
    --mode)      MODE="${2:?--mode needs a value}"; shift 2 ;;
    --paper=*)   PAPER="${1#*=}"; shift ;;
    --paper)     PAPER="${2:?--paper needs a value}"; shift 2 ;;
    --trim-w=*)  BK_TRIM_W="${1#*=}"; shift ;;
    --trim-w)    BK_TRIM_W="${2:?--trim-w needs a value}"; shift 2 ;;
    --trim-h=*)  BK_TRIM_H="${1#*=}"; shift ;;
    --trim-h)    BK_TRIM_H="${2:?--trim-h needs a value}"; shift 2 ;;
    --body-pt=*) BK_BODY_PT="${1#*=}"; shift ;;
    --body-pt)   BK_BODY_PT="${2:?--body-pt needs a value}"; shift 2 ;;
    --edition=*) EDITION_FILTER="${1#*=}"; shift ;;
    --edition)   EDITION_FILTER="${2:?--edition needs a value}"; shift 2 ;;
    --book=*)    map_book "${1#*=}"; shift ;;
    --book)      map_book "${2:?--book needs a value}"; shift 2 ;;
    --jobs=*)    JOBS="${1#*=}"; shift ;;
    --jobs)      JOBS="${2:?--jobs needs a value}"; shift 2 ;;
    *)           die "unknown option '$1'" ;;
  esac
done
check_mode "$MODE"
check_paper "$PAPER"
check_top_division "$BK_TOP_DIVISION"
check_body_pt
check_jobs

# wait -n needs bash 4.3; older shells (macOS) fall back to serial.
if (( JOBS > 1 )); then
  if (( BASH_VERSINFO[0] < 4 || (BASH_VERSINFO[0] == 4 && BASH_VERSINFO[1] < 3) )); then
    warn "--jobs needs bash 4.3+ (wait -n); falling back to serial"
    JOBS=1
  fi
fi

case "$cmd" in
  pdf)       preflight; build_for_mode "$MODE" ;;
  pdf-color) preflight; build_for_mode color ;;
  pdf-mono)  preflight; build_for_mode mono ;;
  epub)      preflight; build_epubs ;;
  cover)     build_covers ;;
  check)     check_interiors "$MODE" ;;
  all)       preflight; build_all ;;
  clean)     clean ;;
  help|-h|--help)
    awk 'NR > 2 { if ($0 !~ /^#/) exit; sub(/^#  ?/, "");
                 if ($0 !~ /^[=#]*$/) print }' "${BASH_SOURCE[0]}"
    ;;
  *) die "unknown command '$cmd' (try: pdf, pdf-color, pdf-mono, epub, cover, check, all, clean)" ;;
esac
