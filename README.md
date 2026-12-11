# IndestructibleDecomp

Clean-room, behaviour-equivalent C reconstruction of the MT6260A boot ROM
(Nokia 3310 2G, 2017).

- ROM base: `0xFFF00000`, ARMv5TEJ, mixed ARM/Thumb.
- Not byte-matching: no original ARM compiler; built with `arm-none-eabi-gcc`.
- **This repository does not contain the ROM.** Dump your own with a BROM
  dumper (e.g. the `mtk_dump` tool) and keep it out of version control.

## Layout
- `decomp/STYLE.md`   naming/format rules for the reconstructed code
- `decomp/*.py`       IDA headless scripts (rebase, function export)
- `decomp/ghidra_scripts/`  Ghidra headless decompile script

## Status
Early: function discovery and naming in progress.

## Testing
```
arm-none-eabi-gcc -std=gnu89 -Os -march=armv5te -mthumb -mthumb-interwork \
  -ffreestanding -fno-builtin -nostdlib -nostartfiles -Iinc \
  -Wl,-Ttext=0x20000000 -Wl,-e,0 -o recon.elf src/*.c tests/stub.c -lgcc
arm-none-eabi-objcopy -O binary recon.elf recon.elf.bin
python3 tests/difftest.py path/to/your/brom.bin recon.elf   # needs: pip install unicorn
```
Current status: 6 functions, 2044 differential cases, 0 mismatches.
