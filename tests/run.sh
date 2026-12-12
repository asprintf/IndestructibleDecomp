#!/bin/sh
# Build the reconstruction (linked against the original ROM for functions not
# yet reconstructed) and run the differential tests.
# Compiler: ADS 1.2 when installed, otherwise gcc (tools/build.py; BROM_CC=gcc|ads forces one).
# usage: [PYTHON=python-with-unicorn] [BROM_CC=gcc|ads] tests/run.sh path/to/brom.bin   (needs: pip install unicorn)
set -e
ROM="${1:?usage: tests/run.sh path/to/brom.bin}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/brom_difftest.$$"; mkdir -p "$OUT"; trap 'rm -rf "$OUT"' EXIT
python3 "$HERE/tools/build.py" "$OUT"
"${PYTHON:-python3}" "$HERE/tests/difftest.py" "$ROM" "$OUT/recon.elf"
