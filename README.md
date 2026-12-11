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

## Progress

![functions](docs/progress/badge.svg) ![code bytes](docs/progress/badge-bytes.svg) ![last 7 days](docs/progress/badge-week.svg)

![progress](docs/progress/progress.svg)

[Per-function checklist](CHECKLIST.md) | [History](docs/progress/history.md)

![history](docs/progress/history.svg)

Everything above is generated from the repository itself, never edited by hand:
```
python3 tools/progress.py --checklist CHECKLIST.md   # counts, bar, badge, checklist
python3 tools/progress_history.py                    # one point per UTC day, read from git
```
A function counts as *tested* when its address is in `tests/difftest.py` and in a
`src/*.c` header comment, *reconstructed* when only the latter, *named* when it is in
`decomp/names.tsv`. History is rebuilt from `git log --first-parent` (last commit of each
UTC day), so it needs no stored state; add `--worktree` to include uncommitted work.

## Testing
```
arm-none-eabi-gcc -std=gnu89 -Os -march=armv5te -mthumb -mthumb-interwork \
  -ffreestanding -fno-builtin -nostdlib -nostartfiles -Iinc \
  -Wl,-Ttext=0x20000000 -Wl,-e,0 -o recon.elf src/*.c tests/stub.c -lgcc
arm-none-eabi-objcopy -O binary recon.elf recon.elf.bin
python3 tests/difftest.py path/to/your/brom.bin recon.elf   # needs: pip install unicorn
```
Current status: 6 functions, 2044 differential cases, 0 mismatches.
