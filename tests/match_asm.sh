#!/bin/sh
# Byte-exact check for every assembly file listed in tests/asm_match.txt: the file,
# linked at its original address against the ROM's own symbols, must equal the
# ROM bytes between its first and end symbol.
# usage: tests/match_asm.sh path/to/brom.bin
set -e
ROM="${1:?usage: tests/match_asm.sh path/to/brom.bin}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/brom_match.$$"; mkdir -p "$OUT"; trap 'rm -rf "$OUT"' EXIT
grep -v -e '^#' -e '^$' "$HERE/tests/asm_match.txt" | while read -r FILE BASE FIRST LAST; do
  (cd "$HERE" && python3 tools/gen_rom_syms.py "$OUT/syms.S" --all --except "$FILE")
  arm-none-eabi-gcc -march=armv5te -mthumb-interwork -nostdlib -nostartfiles -Wl,-Ttext="$BASE" \
    -Wl,-e,0 -Wl,--no-warn-rwx-segments -Wl,--use-blx -o "$OUT/a.elf" "$HERE/$FILE" "$OUT/syms.S"
  arm-none-eabi-objcopy -O binary -j .text "$OUT/a.elf" "$OUT/a.bin"
  START=$(arm-none-eabi-nm "$OUT/a.elf" | awk -v s="$FIRST" '$3==s{print $1}')
  END=$(arm-none-eabi-nm "$OUT/a.elf" | awk -v s="$LAST" '$3==s{print $1}')
  N=$(( 0x$END - 0x$START ))
  OFF=$(( 0x$START - 0xFFF00000 ))
  head -c "$N" "$OUT/a.bin" > "$OUT/mine.bin"
  tail -c +$(( OFF + 1 )) "$ROM" | head -c "$N" > "$OUT/rom.bin"
  if cmp -s "$OUT/mine.bin" "$OUT/rom.bin"; then echo "$FILE: $N bytes identical to the ROM at $BASE"
  else echo "$FILE: MISMATCH"; cmp -l "$OUT/mine.bin" "$OUT/rom.bin" | head -5; exit 1; fi
done
