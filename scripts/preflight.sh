#!/usr/bin/env bash
# ===========================================================================
#  scripts/preflight.sh — fast checks run before a long build starts.
#
#  Called by build.sh before every pdf / epub / all run. Anything
#  environment-shaped that would otherwise fail late — a missing tool, a
#  missing font, a manuscript glyph the design fonts cannot draw — is caught
#  here in a second or two.
#
#    ./scripts/preflight.sh
# ===========================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

say() { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

# --- tools -------------------------------------------------------------------
say "preflight: tools"
missing=()
for tool in pandoc xelatex python3 fc-match; do
  command -v "$tool" >/dev/null 2>&1 || missing+=("$tool")
done
if [[ ${#missing[@]} -gt 0 ]]; then
  die "missing tool(s): ${missing[*]} — see docs/BUILDING.md for what to install"
fi

# --- fonts visible to fontconfig --------------------------------------------
say "preflight: fonts"
check_font() {
  local family="$1" label="$2" resolved
  resolved="$(fc-match -f '%{family}' "$family" | head -n 1 | cut -d, -f1)"
  [[ "$resolved" == "$family" ]] || \
    die "font '$family' ($label) is not installed — fc-match fell back to '$resolved'; see book/styles/FONTS.md"
}
check_font "TeX Gyre Pagella"    "body serif"
check_font "TeX Gyre Heros"      "headings sans"
check_font "DejaVu Sans"         "glyph fallback"
check_font "JetBrainsMono Nerd Font" "inline code / listings"

# --- glyph coverage guard ----------------------------------------------------
# The manuscript mixes Greek, math operators, arrows and box-drawing marks; the
# design fonts must cover every one (or the preamble must declare a fallback
# for it). check_fonts.py is the machine check for that contract.
say "preflight: glyph coverage"
python3 scripts/check_fonts.py

say "preflight: ok"
