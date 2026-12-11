#!/bin/sh
# Build the reconstruction (linked against the original ROM for functions not
# yet reconstructed) and run the differential tests.
# usage: [PYTHON=python-with-unicorn] tests/run.sh path/to/brom.bin   (needs: pip install unicorn)
set -e
ROM="${1:?usage: tests/run.sh path/to/brom.bin}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/brom_difftest.$$"; mkdir -p "$OUT"; trap 'rm -rf "$OUT"' EXIT
ASMS=$(cd "$HERE" && ls src/*.S | grep -v bl_BOOTARM.S | tr "\n" " ")
(cd "$HERE" && python3 tools/gen_rom_syms.py "$OUT/rom_syms.S" --except $ASMS)
arm-none-eabi-gcc -std=gnu89 -Os -Wall -Wextra -march=armv5te -mthumb -mthumb-interwork \
  -ffreestanding -fno-builtin -nostdlib -nostartfiles -I"$HERE/inc" \
  -Wl,-Ttext=0x20000000 -Wl,-e,0 -Wl,--no-warn-rwx-segments \
  -o "$OUT/recon.elf" "$HERE"/src/*.c $(for f in $ASMS; do echo "$HERE/$f"; done) "$HERE/tests/stub.c" "$OUT/rom_syms.S" -lgcc
arm-none-eabi-objcopy -O binary "$OUT/recon.elf" "$OUT/recon.elf.bin"
"${PYTHON:-python3}" "$HERE/tests/difftest.py" "$ROM" "$OUT/recon.elf"
