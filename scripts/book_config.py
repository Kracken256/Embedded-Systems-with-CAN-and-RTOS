#!/usr/bin/env python3
"""Read `book/config.env`, the single source of truth for the book's trim size,
paper stock and default render mode.

`book/config.env` is deliberately plain `KEY=VALUE` text so that build.sh can
`source` it and the Python tools can parse it with no dependency on a YAML
library.

Usage
-----
    python3 scripts/book_config.py               # print KEY=VALUE lines
    python3 scripts/book_config.py --shell       # same, for `eval` / `source`
    python3 scripts/book_config.py --get TRIM_W  # one value (bare or CP_-prefixed)
    python3 scripts/book_config.py --json

Importable as well::

    from book_config import load_config
    cfg = load_config()
    trim_w = float(cfg["CP_TRIM_W"])
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONFIG = ROOT / "book" / "config.env"

# Fallbacks keep the tools usable even if the file is missing or partial. They
# mirror the shipped book's trim, which is where the page caps are tightest.
DEFAULTS: dict[str, str] = {
    "CP_TRIM_W": "8",
    "CP_TRIM_H": "10",
    "CP_BODY_PT": "10",
    "CP_PAPER": "white",
    "CP_MODE": "color",
}


def load_config(path: Path | None = None) -> dict[str, str]:
    """Return the config as a dict, with DEFAULTS filled in for missing keys."""
    path = CONFIG if path is None else path
    values = dict(DEFAULTS)
    if path.exists():
        for raw in path.read_text(encoding="utf-8").splitlines():
            line = raw.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, _, value = line.partition("=")
            key = key.strip()
            value = value.strip().strip('"').strip("'")
            if key:
                values[key] = value
    return values


def as_float(values: dict[str, str], key: str) -> float:
    try:
        return float(values[key])
    except (KeyError, ValueError):
        return float(DEFAULTS[key])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--shell", action="store_true",
                        help="print KEY=VALUE lines suitable for `eval`")
    parser.add_argument("--get", metavar="KEY",
                        help="print a single value ('TRIM_W' or 'CP_TRIM_W')")
    parser.add_argument("--json", action="store_true", help="print JSON")
    args = parser.parse_args()

    values = load_config()

    if args.get:
        key = args.get if args.get in values else f"CP_{args.get}"
        if key not in values:
            print(f"error: unknown config key '{args.get}'", file=sys.stderr)
            return 1
        print(values[key])
        return 0

    if args.json:
        print(json.dumps(values, indent=2))
        return 0

    for key, value in values.items():
        print(f"{key}={value}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
