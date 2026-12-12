#!/bin/sh
# Optional byte-exact check with the ARM RVCT toolchain (armasm/armlink/fromelf).
# For every file in tests/asm_match.txt that has an armasm copy in src/armasm/
# (same base name, lowercase .s), assemble and link that copy at its original
# address against the ROM's symbols and compare it with the ROM bytes.
# Skips cleanly (exit 0) when RVCT is not installed: gcc stays the primary
# toolchain and tests/match_asm.sh the required check.
# usage: tests/match_asm_rvct.sh path/to/brom.bin
set -e
ROM="${1:?usage: tests/match_asm_rvct.sh path/to/brom.bin}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
for T in armasm armlink fromelf; do
  command -v "$T" >/dev/null 2>&1 || { echo "RVCT ($T) not found: skipping the armasm match check"; exit 0; }
done
OUT="${TMPDIR:-/tmp}/brom_match_rvct.$$"; mkdir -p "$OUT"; trap 'rm -rf "$OUT"' EXIT
grep -v -e '^#' -e '^$' "$HERE/tests/asm_match.txt" | while read -r FILE BASE FIRST LAST; do
  SRC="src/armasm/$(basename "$FILE" .S).s"
  [ -f "$HERE/$SRC" ] || { echo "$SRC: no armasm copy, skipped"; continue; }
  (cd "$HERE" && python3 tools/gen_rom_syms.py "$OUT/syms.txt" --all --symdefs --except "$SRC")
  armasm --cpu=ARM926EJ-S -o "$OUT/a.o" "$HERE/$SRC"
  armlink --ro-base "$BASE" --entry "$BASE" --no_remove --symbols -o "$OUT/a.axf" "$OUT/a.o" "$OUT/syms.txt" > "$OUT/map.txt"
  fromelf --bin -o "$OUT/a.bin" "$OUT/a.axf"
  START=$(awk -v s="$FIRST" '$1==s{print $2; exit}' "$OUT/map.txt")
  END=$(awk -v s="$LAST" '$1==s{print $2; exit}' "$OUT/map.txt")
  [ -n "$START" ] && [ -n "$END" ] || { echo "$SRC: symbols $FIRST/$LAST not found in the link map"; exit 1; }
  N=$(( END - START ))
  OFF=$(( START - 0xFFF00000 ))
  head -c "$N" "$OUT/a.bin" > "$OUT/mine.bin"
  tail -c +$(( OFF + 1 )) "$ROM" | head -c "$N" > "$OUT/rom.bin"
  if [ "$N" -gt 0 ] && cmp -s "$OUT/mine.bin" "$OUT/rom.bin"; then echo "$SRC: $N bytes identical to the ROM at $BASE (RVCT)"
  else echo "$SRC: MISMATCH"; cmp -l "$OUT/mine.bin" "$OUT/rom.bin" | head -5; exit 1; fi
done
