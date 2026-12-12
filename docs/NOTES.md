# Working notes: MT6260A BROM reconstruction

Last updated after `0fa4747` (work tree): 111 of 643 functions reconstructed and tested (17.3%).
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
| `0x70002000` | "RESV" area (0x30 bytes, cleared unless signed); `0x70002040` hand-over block for the next stage (0x8F4 bytes) |
| `0x70004060` | function table in `.data` (8 entries; entry 1 = `brom_jump`); ROM word `0xFFF0B4E8` points to it |
| `0x70004514` | log state (`inc/brom_log.h`); log buffer `0x700061CC` (0x300 bytes); boot status words `0x7000453C/40` |
| `0x700061B8` | boot-retry block ("BOOT""RETY", "RETY""DELY"), outside `.bss`, survives a reset |
| `0x70006554` | boot image information (`inc/brom_bootimg.h`) |
| `0x700040E0..0x70004214` | USB download: event log state, ISR callbacks `0x700040EC`, interface list `0x70004130`, ACM state `0x700041BC` |
| `0x70004F40..0x700051C8` | USB event log signature block, USB device block `0x70004F4C` (`inc/usb_core.h`) |
| `0xA0900000` | USB controller (8-bit registers in the style of a Mentor USB core; `inc/usb_hw.h`), clock gate `0xA0010314/0324` bit 2 |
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
4. `brom_bootMain` (`src/brom_boot.c`, tested) never returns:
   - `brom_bootPrelude`: log "\n\r", boot configuration (`brom_getBootCfgChecked`: waits up to 1000 us for bit 0 of
     `0xA01C0000`; value 7, or invalid while bit 10 of `0xA01C0130` is clear, halts via `brom_bootFail`),
     `sub_FFF04E44`, `sub_FFF05080`, `brom_sramInit` (RESV area, memory range table), `sub_FFF09CCA`, `brom_mpuStart`.
   - `sub_FFF0A5C8` loads the image (status into `0x7000453C`), between time stamps 9/0 and 9/1.
   - Unless `sub_FFF0A878() != 0`: UART host check `sub_FFF09880` (skipped by bit 0 of the half-word `0x7000467C`),
     then USB: `sub_FFF0357A` == 1 and `usbdl_waitStartCmd` succeeds -> command loop `0xFFF096D8`
     (hand-over flag bit 1); start command missing or USB state 2 -> flag bit 4 + error record 0x1029.
   - Otherwise `brom_bootCheck` (image status, entry = type-0 record +0x1C plus +0x30; on failure arm the retry and
     `brom_bootFail`), "Jump to BL" unless the image asks for quiet, then `brom_jumpViaTable(entry, 1)` ->
     `brom_jump`: protection off, hand-over block, transport drain, `brom_reset_tail(entry, block, size)`, so the
     next stage starts with r4 = `0x70002040`, r5 = `0x8F4`.
   - `brom_bootFail`: "Boot failed, reset ..." (retry armed) or "System halt!", wait for the retry delay
     (1000 ms default) while serving USB, then watchdog software reset (`0x1209` at `0xA003001C`) or halt.
   The code after `blx brom_main` in the reset block is probably dead.
5. Start-command handshake `A0 0A 50 05` (table at `0xFFF0B478`): reply is `~byte` on a match, `byte+1`
   otherwise; matches the host side in `mtk_dump`. Function `usbdl_waitStartCmd` (`0xFFF033D2`), not reconstructed yet.
6. Command loop `brom_commandLoop` (`src/brom_cmd.c`, tested): `brom_cmdInit` (clears 0x70004574..+0xF4, restarts
   protection, `sub_FFF050E6`, retry off), then forever: read a byte; `0xFF` (GET_VERSION) is answered with `0x05`,
   every other byte is echoed and dispatched (table in `inc/brom_cmd.h`); unknown bytes (also `0xFD`/`0xFE`) are
   only echoed, which is why the host tool sees no HW code/BL version answer. After 0x88, 0xDA, 0xDB, 0xE0, 0xE5
   the protection is re-armed (`brom_mpuModeBIfOn_1B2`). Command bytes match the public-domain `mtk_cmd.h`.
   - Transport (`src/brom_io.c`): `{u8 kind; read; write; flush; drain}` at 0x70004558. UART: no flush, drain =
     wait for TX idle (3 ms max), 115200 baud. USB: flush = drain = `usbdl_flush`. All values big-endian.
   - READ (D0/D1/A2): addr, count echoed; status u16; values; drain; status u16 (legacy A2: no status words).
     WRITE (D2/D3/D4): addr, count echoed; status u16; values (echoed unless D3); status u16. Checks: count 0,
     alignment, overflow, `brom_rangeCheckAll(..., 0x19F)` must report no overlap, `sub_FFF09D2E`, and for writes
     a run-time block list (0x70004574/0x70004618, max 10). Writes into ranges of mask 0x60 keep only the low byte
     of each halfword. Status codes 0x1D00..0x1D1D in `inc/brom_cmd.h`.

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
- Log records: `brom_logError(code, arg)` writes "NN: cccc aaaa\n\r" (NN = running number); tagged records
  "T0: hhhh llll" (ms since start), "G0: ..." (image record 7), "U0: ..." (boot configuration). The BROM log goes
  to a buffer and is sent with `brom_logFlush`, unlike `usbdl_log_print` which prints directly.
- Memory range checks (`src/brom_range.c`): groups of [start, end) ranges from the ROM table `0xFFF0BC60`
  (7 groups, mask bits 1..0x100) plus one run-time range (mask 0x80); used by command handlers.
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
  - optional: `tests/match_asm_rvct.sh brom.bin` does the same with ARM RVCT (armasm/armlink/fromelf) on the
    armasm-syntax copies in `src/armasm/`; it skips (exit 0) when RVCT is not on PATH. gcc stays primary:
    edit `src/*.S` first and keep the `src/armasm/*.s` copy in step. Known equivalent mutant: `BL` to a Thumb
    symbol is turned into `BLX` by armlink, so that source change cannot show up in the bytes.
  - then a negative control: inject bugs into a scratch copy and confirm the tests catch them.
    (This has found real gaps: rounding at 4 KB boundaries, hang vs return, loop-back targets.)
- Refresh progress: `python3 tools/progress.py --checklist CHECKLIST.md && python3 tools/progress_history.py --worktree`.
- Harness details (`tests/difftest.py`): hooked callees are replaced by a tiny stub (Thumb, or ARM for ARM
  functions) that reports r0-r2 through a trapped write; use `only(n, fn)` so unused registers are not compared.
  If the hooked callee is already reconstructed, the same stub is also patched over the reconstructed copy, so
  composite functions can be tested with any callee stubbed. Stubs need 16-28 bytes: smaller callees are refused
  (test them for real or hook what they call). A hook may call `box.uc.emu_stop()` to end endless loops at the
  same point on both sides. Compared state: SRAM `0x70000000..0x70008000`, `0xA0530000`/`0xA0540000` (0x100 each),
  UART bytes, all writes to `0xA0000000..0xA0FFFFFF`, callee log, and the outcome (returned / hung / fault).
  Arguments past r3 go on the stack; `tick=` advances the timer per read, `budget=` raises the instruction limit.
  The summary shows how many cases end in a fault: equal faults on both sides prove little, so check them.
  `ONLY=label1,label2` runs a subset; `post=fn(box)` edits the reconstructed side's state before the compare
  (used to map stored code pointers back to ROM addresses). Two traps found in batch 3: a stub must only return
  values the real callee can return when gcc can see that callee (same file: gcc folds impossible results away),
  and a stub must log only the callee's real parameters (other registers hold leftovers that differ by build).
- Reconstructed code may call not-yet-reconstructed functions: `tools/gen_rom_syms.py` links them to their real
  ROM addresses (`tests/run.sh` does this).

## USB download driver (`0xFFF03340..0xFFF04E00`, batch 4)
Four layers, named by prefix: `usbhw_` controller access (`src/usb_hw.c`), `usbd_` device core and EP0
requests (`src/usb_core.c`), `usbacm_` the CDC-ACM function (`src/usb_acm.c`), `usbdl_` detection, start
handshake and the byte layer the transport uses (`src/usbdl_usb.c`).
- Detection (`usbdl_detect`): three sources, bits of `mode` (default 7, or param block +0x52 | 2):
  bit 0 boot configuration 3, bit 1 `0xA0030800` bit 2 set and bit 1 clear, bit 2 `0xA0700A00` bit 5.
  Each picks a time-out (default 40000 ms; `0xA0030814` low byte in seconds for source 1, 0xFF = forever).
- Enumeration is polled: `usbhw_isr` is called from every wait loop, nothing runs from an interrupt.
- ROM data tables are referenced by ROM address in the C (`USBDL_START_CMD` 0xFFF0B478, `USBDL_INFO_FNS`
  0xFFF0B47C, `USBDL_DEV_INFO` 0xFFF0B484), like the range table; the tests map reconstructed code and
  string pointers stored in SRAM back to ROM addresses before comparing.
- COM mode 1 registers three interfaces (communication, data, vendor bulk "VIRTUALCOM"), mode 0 two.
  The device descriptor ids come from `usbdl_getDeviceIds` when configured, else from the ROM device data.
- Quirks kept: FIFO counts are cut to 16 bits only after the first byte (0x10000 moves 65536 bytes);
  `usbd_ep0Send` compares wLength as signed; every CSR enable/disable write is done twice; `bl_usToTicks`
  returns its limit `0x9D49518` for large inputs (like `bl_msToTicks`); `usbacm_vcomInit` sets the reset
  callbacks on the data endpoints, not its own; `usbdl_getStrTable` and `usbdl_addr20` overlap.
- Not code: `0xFFF04914..0xFFF04950` are the interface name strings; IDA's function at `0xFFF04D90` starts
  inside a literal pool.
- `tools/usb_scope.py brom.bin [--todo]` measures the USB download path: call graph from the roots (BL/BLX,
  code pointers in literal pools, pointer tables in ROM data and `.data`, the function table via `0xFFF0B4E8`).

## Download-agent and security commands (batch 5)

- All command handlers are now C (`src/brom_dacmd.c`). The crypto checks they call (`sub_FFF05xxx`) are still ROM; tests stub them.
- One-shot flags after `g_brom_cmd_wrote` (0x7000456C): +1 SEND_CERT, +2 SEND_AUTH, +3 0x88, +4 0xE3, +5 0xE5, +6 SEND_EPP. A repeat gets 0x1D0C.
- DA blocks: count at 0x70004574, then 10 × {addr, len, addr+len-sig, sig} at 0x70004578; their ranges also go to 0x70004618 (the list the memory commands check). JUMP_DA must land in [addr, code_end).
- SEND_DA / SEND_EPP first run `brom_imgScrub` (0xFFF0A6B0): loaded images of type 9/10 go to the range list at 0x700064E4, every other loaded image is filled with 0x42; the result (always 0x1016) goes to the boot status word.
- 0x88 starts with the magic c4 08 11 a9, each byte echoed. 0xE3 is a challenge/response with a 128- or 256-byte signature; success sets 0x70004545 (authenticated), which lifts the SLA refusal (0x1D0D).
- JUMP_BL, JUMP_DA, SEND_DA and 0x88 return nothing meaningful (r0 is whatever the last callee left), so they are void in C.
- Harness: stubs clobber r3, so `Box` keeps the caller's r3 (`box.r3`) for 4-argument callees; mismatch output names the first differing call.

## Security configuration (batch 6)

- 0xA01C0060: bit 1 SBC, bit 2 DAA, bit 3 SLA (what GET_TARGET_CONFIG reports, unless the parameter block at *0x70004214 clears it), plus bits 5, 6 and 9..13 with unknown meaning. 0xA01C0130 bits 0-1 / 7 pick the entry of the two 272-byte key tables. All read-only here.
- 0xA0110000: bits 0-3 boot configuration field; bit 4, bit 8 (set before the reboot wait) and bit 9 are set by the security code. Eight key words at 0xA0110060 are loaded around the 0xFFF06DC6 engine call and cleared after it.
- Function table entry 7 (0xFFF063C2) decides after a boot attempt whether to reboot: flag 0x700043B8 = 1, control bit 8, then a ~0x32DD-tick wait (the reset presumably hits during it). It stops and restarts the protection unit around that.
- 0xFFF0671C XORs words with a repeating key; it takes the remainder from the ARM library divide (r1 of `brom_udiv`), so the C reads that routine's result as 64 bits.
- Harness: `check(..., ticks=True)` also compares the number of timer reads, for wait loops whose only effect is how long they wait.

## Crypto engines (batch 7)

Three algorithm descriptors in ROM data, each `{word, op1, op2, op3[, op4]}`:
- `0xFFF0BC34` SHA-1 `{1, 20, start, nop, run}` (`src/brom_sha1.c`). Standard SHA-1 (checked against hashlib), state 0x6C bytes, message schedule in shared SRAM at 0x700043BC (80 words). The state keeps a SHA-0 switch (+0x5C = 0 drops the rotate); init always picks SHA-1. Start refuses an unaligned buffer (0x6007) and length 0 (0x600A).
- `0xFFF0BC1C` RSA `{0x100, start, nop, unsupported (0x6004), run}` (`src/brom_rsa.c`). 16-bit limbs, most significant first; `x^e mod N` right to left with Montgomery multiplication (R = 2^(16 n), `n0inv` = -N^-1 mod 2^16 comes with the key); x R mod N by long division with quotient digits found by bisection. Only 1024- and 2048-bit moduli (64/128 limbs, block length 63/127). Run (mode 0) keeps the low n-1 limbs of each result (checked against Python `pow` for both key sizes). Engine work area 0xE34 bytes after a 0x2C-byte job header = the 0xE60 of `brom_secNeedWorkA`.
- `0xFFF0BC44` block cipher `{8, start, cleanup, encrypt, decrypt}` (`src/brom_des.c`, the last three in `src/brom_sec.c`). Hardware engine at 0xA01100BC..0xA01100F7: mode register (4, or 6 with an IV), two input and two output words per 8-byte block, done bit 15 of 0xA01100C0, three keys of two words built from 7-byte parts (key lengths 7/14/21): triple DES is a [guess].

ROM quirks reproduced: the quotient-digit search reads table entry 0 (never written) for digit 0, and loops forever when that entry is not zero or when a digit above 0xFFFF would be needed; the Montgomery multiplication loops forever when one subtraction does not reduce the result; `brom_rsaExp` with an input length of 0 walks backwards through memory; `brom_rsaExp` always decrements `busy`, also when it refused because the engine was busy.

Harness: `check(..., canon=[addr])` for words the ROM fills with a pointer to a caller's local structure (`brom_rsaSetMod` keeps a pointer to `brom_rsaExp`'s local modulus): on both sides such a stack pointer is replaced by the words it points to before the memory comparison.

## ARM C library left as ROM calls

Not counted in the USB download scope (`tools/usb_scope.py`, `LIB`): `__rt_memclr` 0xFFF0ADE0, `__rt_memcpy` 0xFFF0AE3C, `memcpy` 0xFFF0AEF4, `strcmp` 0xFFF0B11C, `brom_udiv` 0xFFF0B054 (r0 quotient, r1 remainder), and since batch 6 also `memcmp` 0xFFF0AC94, `srand` 0xFFF0ACEC / `rand` 0xFFF0AD48 (the additive generator: 55-word table, indices 23 and 54, result >> 1), `memset` 0xFFF0AF64 (copies the byte into a word, then the fill loop at 0xFFF0AD9C) and the signed divide 0xFFF0AF7C (r0 quotient, r1 remainder).

## Open questions / next steps
0. Remaining crypto drivers (batch 8): signature-scheme code `0xFFF067E8..0xFFF06E57` (descriptor table at
   `0xFFF0BBCC`, incl. `0xFFF06DC6`, which `usb_scope.py` misses because it is only reached by tail branches)
   and the check flows `0xFFF0505C..0xFFF05FDC`. They pass stack-allocated argument blocks to function
   pointers, so their tests need hooks that read the pointed-to blocks instead of logging stack addresses.
1. Callees of the boot logic still in ROM: image load `0xFFF0A5C8` (and `0xFFF0A078`, `0xFFF0A3B2`, `0xFFF0A57E`),
   `0xFFF0A878`, UART host check `0xFFF09880`, `0xFFF04E44`, `0xFFF05080`, `0xFFF09CCA`,
   `0xFFF050FC`, `0xFFF0AA30` (rest of the hand-over block), `0xFFF00646`; function-table entries
   `0xFFF004C4`, `0xFFF004E0`, `0xFFF00554`, `0xFFF00558`, `0xFFF0A60E`, `0xFFF063C2`.
2. Command handlers still in ROM: JUMP_DA `0xFFF08FEE`, JUMP_BL `0xFFF08F02`, SEND_DA `0xFFF090C8`, SEND_EPP
   `0xFFF09570`, SEND_CERT `0xFFF091A8`, SEND_AUTH `0xFFF0920A`, and the unnamed commands 0x88 (`0xFFF0926C`),
   0xDA (`0xFFF08E54`), 0xE3-0xE6 (`0xFFF093B6`, `0xFFF0948A`, `0xFFF094CA`, `0xFFF0952C`). Access check
   `0xFFF09D2E`; target-config sources `0xFFF04ED4/04EEC/04F12/05E34/05E08/0A7CC`; UART baud `0xFFF0996A`
   (divider via `brom_udiv`); UART clock = entry 2 of the function table at 0x70004060.
   The run-time block list (0x70004574 count, ranges at 0x70004618) is filled by one of these handlers: find which.
3. USB driver: done except what the meaning of the detection registers (`0xA0030800`, `0xA0700A00`,
   `0xA0010224` bit 6) is.
4. Live values at `0xA0530008` (`0x11E6B`) and `0xA0530010` (`0x122DB`): meaning unknown.
5. Look for other data-as-code false functions in the function list (large sizes are suspicious).
