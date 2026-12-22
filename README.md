# IndestructibleDecomp

Clean-room, behaviour-equivalent C reconstruction of the MT6260A boot ROM
(Nokia 3310 2G, 2017).

- ROM base: `0xFFF00000`, ARMv5TEJ, mixed ARM/Thumb.
- Compiler: ARM ADS 1.2, the ROM's own (see `docs/NOTES.md`, "Compiler"), with `arm-none-eabi-gcc` as the
  fallback when ADS is not installed. The C behaves like the ROM in both builds, and the ADS 1.2 build links
  byte-identically to the 65,536-byte ROM (`make rom`, `make match`, `make match-asm`).
- **This repository does not contain the ROM.** Dump your own with a BROM
  dumper (e.g. the `mtk_dump` tool) and keep it out of version control.

## Layout
- `decomp/STYLE.md`   naming/format rules for the reconstructed code
- `decomp/*.py`       IDA headless scripts (rebase, function export)
- `decomp/ghidra_scripts/`  Ghidra headless decompile script

## Status
Complete: all 652 functions are reconstructed and byte-match the ROM under ADS 1.2 (`647` C/library functions plus
`bl_BOOTARM.S` and `bl_regioninit.S`), and `make rom` links a byte-identical 65,536-byte image.

## Progress

![functions](docs/progress/badge.svg) ![code bytes](docs/progress/badge-bytes.svg) ![ADS byte match](docs/progress/badge-match.svg) ![last 7 days](docs/progress/badge-week.svg)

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

## Building
Shortcuts: `make` (build), `make test`, `make test-gcc`, `make match`, `make match-asm`, `make match-lib`,
`make progress` (`ROM=path/to/your/brom.bin`, default `brom.bin`). The commands behind them:
```
python3 tools/build.py out/        # writes out/recon.elf and out/recon.elf.bin; no ROM needed
```
It uses ARM ADS 1.2 when `tcc -vsn` reports ADS1.2 (on PATH, or in the folder named by `ADS_BIN`), otherwise
the free `arm-none-eabi-gcc`; `BROM_CC=ads` or `BROM_CC=gcc` forces one. ADS is commercial and not included:
without it everything still builds and tests with GNU tools, only the byte match needs it.

## Testing
```
pip install unicorn
PYTHON=python3 tests/run.sh path/to/your/brom.bin
```
`tests/run.sh` builds (as above) and links the reconstruction against the ROM for functions that are not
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

`tools/match_c.py path/to/your/brom.bin [-v] [NAME ...]` compiles the C with ADS 1.2 and compares every function
with the ROM instruction by instruction (`--write` records the result for the progress chart).
`tools/match_lib.py path/to/your/brom.bin [ADS_LIB_DIR]` checks the ROM's C library area byte for byte against
the library archives of an ARM ADS 1.2 installation (default `$ADS12_LIB`); it skips itself without them.

## License
The reconstruction (C, assembly, tools, tests, documentation) is under the WTFPL, version 2: see
[COPYING](COPYING). The boot ROM itself is MediaTek's and is not part of this repository; bring your own dump.
