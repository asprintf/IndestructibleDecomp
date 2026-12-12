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
pip install unicorn
PYTHON=python3 tests/run.sh path/to/your/brom.bin
```
`tests/run.sh` links the reconstruction against the ROM for functions that are not
reconstructed yet (`tools/gen_rom_syms.py`), then runs `tests/difftest.py`: every
reconstructed function is run next to the original ROM code in Unicorn with identical
inputs, mocked timer/UART, and identical stubs for callees, and the result, SRAM,
UART bytes, MMIO writes and callee calls must all match.

Assembly is checked byte-for-byte instead: `tests/match_asm.sh path/to/your/brom.bin`
links each file listed in `tests/asm_match.txt` at its original address against the
ROM's own symbols and requires the bytes to be identical (vectors and reset code, and the
RAM region init). The assembly that is position independent is also run through the
differential tests.

If you have the ARM RVCT toolchain on your PATH, `tests/match_asm_rvct.sh path/to/your/brom.bin`
repeats the byte check with armasm/armlink on the armasm-syntax copies in `src/armasm/`.
It is optional and skips itself when RVCT is not installed; everything else needs only GNU tools.
