# Working notes: MT6260A BROM reconstruction

Last updated after `79817dc` (work tree): 55 of 643 functions reconstructed and tested (8.6%).
See `CHECKLIST.md` (per function), `FILES.md` (file index and evidence), `decomp/STYLE.md`.

## Target
- 64 KiB boot ROM of the MT6260A (Nokia 3310 2G, 2017 hardware), ARMv5TEJ, mixed ARM/Thumb.
- **ROM base is `0xFFF00000`.** Evidence: 99% of the `0xFFF0xxxx` Thumb pointers in the dump hit
  function starts found independently. Reset vector code starts at ROM offset `0x3C`.
- Chip report over the BROM link: `BROM version 0x05, HW = 6260:8000, SW = CB00:0000`.

## Memory map seen in the code
| Range | What |
|---|---|
| `0xFFF00000` | the ROM (vectors, code, tables, initialised data image at `0xFFF0BF88`) |
| `0x70000000..` | SRAM. Banks at `0x70000000/2000/4000/6000/8000/B000` are read once at reset |
| `0x70003F60` | `.data` (0x130 bytes copied from ROM; also the two MPU region tables, and the stack top - 8) |
| `0x70004090..0x70004764` | `.bss`, zeroed at reset (USBDL state at `0x700040B4`, I/O block at `0x70004558`) |
| `0x70004764` | time-stamp hand-over block, just past `.bss`, so **not** cleared at reset |
| `0xA0030000` | watchdog (restart key `0x1971` at `+0x08`) |
| `0xA0080000` | UART1 (THR `+0x00`, LSR `+0x14`) |
| `0xA00C0000` | GPTimer; `+0x28` control, `+0x2C` free-running counter (~26.04 ticks per microsecond) |
| `0xA0530000`, `0xA0540000` | memory-region protection controller ("MPU", name is a guess), see `inc/brom_regs.h` |
| `0xA01C0120` | configuration bits (bit 7: protection off; bit 8: unknown) |
| `0xA0110000` | 4-bit boot configuration field (bits 0-3) |

## Boot flow (confirmed in the dump)
1. `0x00` reset vector jumps to `0x3C` (`src/bl_BOOTARM.S`, byte-exact). Masks IRQ/FIQ, clears registers,
   touches each SRAM bank, `sp = *(0xFFF0BC58) - 8` = `0x70003F58`.
2. `bl_timerInit(1)`, then `bl_regionInit` (`src/bl_regioninit.S`, byte-exact): copy `.data`, zero `.bss`.
3. `brom_main` (`0xFFF08148`): `brom_haltIfMpuEnabled`, `bl_timeStampInit`, `brom_selectTransport(0)` (UART),
   `brom_bootMain` (`0xFFF085A0`).
4. `brom_bootMain` never returns in practice. It ends in loops, in the command loop at `0xFFF096D8`
   (switch on command bytes such as `0xDA`), or in an indirect call via `0xFFF082C0`.
   The code after `blx brom_main` in the reset block is probably dead.
5. Start-command handshake `A0 0A 50 05` (table at `0xFFF0B478`): reply is `~byte` on a match, `byte+1`
   otherwise; matches the host side in `mtk_dump`. Function `usbdl_waitStartCmd` (`0xFFF033D2`), not reconstructed yet.

## Findings worth remembering
- `sub_FFF03382` (`usbdl_log_print`) appends `\n\r` itself, so log strings carry no newline.
- `bl_msToTicks` returns `0x2843E` (the ms cap, not a tick count) when `ms >= 0x2843E`: original quirk, kept.
- `bl_timeStampInit` adopts a table only if the block holds the ASCII signature "TIME" "STMP"
  (`0x454D4954`, `0x504D5453`); the table has 45 entries of 24 bytes.
- The word table at `0xFFF0F800` (about 2 KB) is not code: it repeats a pointer to `brom_sendWord32`
  (`0xFFF08B33`). IDA had wrongly made it a function; it is removed from `decomp/funcs_rebased.txt`.
- MPU: two 8-entry tables of 12-byte entries (`start, size, enable byte`, ends at start `0xFFFFFFFF`) at
  `0x70003F60` / `0x70003FC0`; table A = BROM ROM (`0xFFF00000`, 0x10000), table B = `0x0`, 0x400000.
  `brom_mpuSetupRegions` only enables regions. Start/end are programmed by `brom_mpuProgramRegions` (`0xFFF00200`,
  the only caller of `brom_mpuSetRegion`), run once (flag byte `0x70004090`) from `brom_mpuStart` (`0xFFF0014E`),
  which is the last call of the boot prelude `0xFFF08528`.
- Every protection wrapper (`0xFFF0014E..0xFFF001F8`) does nothing when bit 7 of `0xA01C0120` is set
  (`brom_hwCfgBit7`), so that bit is a "protection off" switch; what drives it (fuse, pin) is unknown.
- `brom_mpuRestartOpenAddr0` (`0xFFF0019A`, called near the command loop at `0xFFF096CA`) restarts the protection
  without the table-B region that starts at address 0.
- `brom_getBootCfg` (`0xFFF0A9EC`): 4-bit field at `0xA0110000`; 1/2/3 -> 1/2/3, 7 -> 4, else 0xFF.
  A live read at `0xA0530000` gave `0x10D` (see `docs/live_reads.md`); bit 0 is set by the BROM itself later.

## Workflow
- Analysis: IDA Pro 9.4 database `decomp/brom_rebased.i64` (ARM, ARMv5TEJ, VFP none, Thumb not Thumb-2,
  NEON no; the default "Any" architecture breaks Hex-Rays) plus Ghidra 12.1.3 as a second opinion.
  Both are local only (gitignored). Scripts in `decomp/` (`apply_names.py`, `decompile_all.py`, ...).
- Names and prototypes live in `decomp/names.tsv`; `apply_names.py` loads them into IDA, then
  `decompile_all.py` rewrites `decomp/brom_ida_rebased.c` (ROM-derived, gitignored).
- **Do not trust Hex-Rays argument detection for small ARM helpers.** Read the raw code:
  `arm-none-eabi-objdump -D -b binary -marm [-Mforce-thumb] --adjust-vma=0xfff00000 --start-address=... brom.bin`
- Write C in `src/` + `inc/` (3-space indent, Allman, C89, KAL types, header template in `STYLE.md`).
  Put `was <name> (0xFFFxxxxx)` in each function comment (the progress tool reads it); assembly files carry an
  `Original IDA functions covered: 0x... 0x...` line and are listed in `tests/asm_match.txt`.
- Verify every batch:
  - `PYTHON=<venv with unicorn> tests/run.sh brom.bin` (differential tests vs the ROM in Unicorn)
  - `tests/match_asm.sh brom.bin` (assembly must be byte-identical)
  - then a negative control: inject bugs into a scratch copy and confirm the tests catch them.
    (This has found real gaps: rounding at 4 KB boundaries, hang vs return, loop-back targets.)
- Refresh progress: `python3 tools/progress.py --checklist CHECKLIST.md && python3 tools/progress_history.py --worktree`.
- Harness details (`tests/difftest.py`): hooked callees are replaced by a tiny Thumb stub that reports
  r0-r2 through a trapped write; use `only(n, fn)` so unused registers are not compared. Compared state: SRAM
  `0x70003000..0x70005000`, `0xA0530000`/`0xA0540000` (0x100 each), UART bytes, MMIO writes in
  `0xA0030000..0xA00CFFFF`, callee log, and whether the function returned or hung. Extend `Box` when new
  peripherals are touched.
- Reconstructed code may call not-yet-reconstructed functions: `tools/gen_rom_syms.py` links them to their real
  ROM addresses (`tests/run.sh` does this).

## Open questions / next steps
1. `brom_bootMain` (`0xFFF085A0`) and its prelude/helpers (`0xFFF08528`, `0xFFF0A5C8`, `0xFFF0A878`, `0xFFF09880`,
   `0xFFF0357A`, `0xFFF0887A`, `0xFFF084A8`, `0xFFF082C0`). (Caller of `brom_mpuSetRegion`: found, see above.)
2. Command loop `0xFFF096D8` and its handlers; compare command bytes with the public host tool.
3. USB driver: `0xFFF047F4` send byte, `0xFFF048BA` blocking receive, `0xFFF048E6` poll receive, `0xFFF04844` flush,
   `0xFFF047C2` rx reset, `0xFFF04314` poll; transport selector `brom_selectTransport` (`0xFFF08A16`); UART variants
   (`0xFFF0990E`, `0xFFF09928`, `0xFFF09942`, baud `0xFFF0996A`).
4. `usbdl_waitStartCmd` (`0xFFF033D2`) once its helpers are named.
5. Live values at `0xA0530008` (`0x11E6B`) and `0xA0530010` (`0x122DB`): meaning unknown.
6. Look for other data-as-code false functions in the function list (large sizes are suspicious).
