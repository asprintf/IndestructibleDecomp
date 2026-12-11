#!/bin/sh
# Byte-exact check: src/bl_BOOTARM.S, linked at 0xFFF00000 against the ROM's own
# symbols, must equal ROM bytes 0x0000..0x013F.
# usage: tests/match_startup.sh path/to/brom.bin
set -e
ROM="${1:?usage: tests/match_startup.sh path/to/brom.bin}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/brom_match.$$"; mkdir -p "$OUT"; trap 'rm -rf "$OUT"' EXIT
python3 "$HERE/tools/gen_rom_syms.py" "$OUT/syms.S" --all
arm-none-eabi-gcc -march=armv5te -mthumb-interwork -nostdlib -nostartfiles -Wl,-Ttext=0xFFF00000 \
  -Wl,-e,0 -Wl,--no-warn-rwx-segments -Wl,--use-blx -o "$OUT/boot.elf" "$HERE/src/bl_BOOTARM.S" "$OUT/syms.S"
arm-none-eabi-objcopy -O binary -j .text "$OUT/boot.elf" "$OUT/boot.bin"
START=$(arm-none-eabi-nm "$OUT/boot.elf" | awk '$3=="brom_vectors"{print $1}')
END=$(arm-none-eabi-nm "$OUT/boot.elf" | awk '$3=="brom_boot_end"{print $1}')
N=$(( 0x$END - 0x$START ))
head -c "$N" "$OUT/boot.bin" > "$OUT/boot_n.bin"
head -c "$N" "$ROM" > "$OUT/rom.bin"
if cmp -s "$OUT/boot_n.bin" "$OUT/rom.bin"; then echo "startup block: $N bytes identical to the ROM"; else echo "MISMATCH"; cmp -l "$OUT/boot_n.bin" "$OUT/rom.bin" | head; exit 1; fi
