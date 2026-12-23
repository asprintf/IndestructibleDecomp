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
| `0x70004514` | log state (`inc/br_log.h`); log buffer `0x700061CC` (0x300 bytes); boot status words `0x7000453C/40` |
| `0x700061B8` | boot-retry block ("BOOT""RETY", "RETY""DELY"), outside `.bss`, survives a reset |
| `0x70006554` | boot image information (`inc/br_bootimg.h`) |
| `0x700040E0..0x70004214` | USB download: event log state, ISR callbacks `0x700040EC`, interface list `0x70004130`, ACM state `0x700041BC` |
| `0x70004F40..0x700051C8` | USB event log signature block, USB device block `0x70004F4C` (`inc/usbdl_usb_resource.h`) |
| `0xA0900000` | USB controller (8-bit registers in the style of a Mentor USB core; `inc/usbdl_usb_drv.h`), clock gate `0xA0010314/0324` bit 2 |
| `0xA0030000` | watchdog (restart key `0x1971` at `+0x08`) |
| `0xA0080000` | UART1 (THR `+0x00`, LSR `+0x14`) |
| `0xA00C0000` | GPTimer; `+0x28` control, `+0x2C` free-running counter (~26.04 ticks per microsecond) |
| `0xA0530000`, `0xA0540000` | memory-region protection controller ("MPU", name is a guess), see `inc/br_regs.h` |
| `0xA01C0120` | configuration bits (bit 7: protection off; bit 8: unknown) |
| `0xA0110000` | 4-bit boot configuration field (bits 0-3) |

## Boot flow (confirmed in the dump)
1. `0x00` reset vector jumps to `0x3C` (`src/bl_BOOTARM.S`, byte-exact). Masks IRQ/FIQ, clears registers,
   touches each SRAM bank, `sp = *(0xFFF0BC58) - 8` = `0x70003F58`.
2. `bl_timerInit(1)`, then `bl_regionInit` (`src/bl_regioninit.S`, byte-exact): copy `.data`, zero `.bss`.
3. `brom_main` (`0xFFF08148`): `brom_haltIfMpuEnabled`, `bl_timeStampInit`, `brom_selectTransport(0)` (UART),
   `brom_bootMain` (`0xFFF085A0`).
4. `brom_bootMain` (`src/br_boot.c`, tested) never returns:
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
   otherwise; matches the host side in `mtk_dump`. Implemented in `usbdl_waitStartCmd` (`0xFFF033D2`).
6. Command loop `brom_commandLoop` (`src/br_cmd.c`, tested): `brom_cmdInit` (clears 0x70004574..+0xF4, restarts
   protection, `sub_FFF050E6`, retry off), then forever: read a byte; `0xFF` (GET_VERSION) is answered with `0x05`,
   every other byte is echoed and dispatched (table in `inc/br_cmd.h`); unknown bytes (also `0xFD`/`0xFE`) are
   only echoed, which is why the host tool sees no HW code/BL version answer. After 0x88, 0xDA, 0xDB, 0xE0, 0xE5
   the protection is re-armed (`brom_mpuModeBIfOn_1B2`). Command bytes match the public-domain `mtk_cmd.h`.
   - Transport (`src/br_io.c`): `{u8 kind; read; write; flush; drain}` at 0x70004558. UART: no flush, drain =
     wait for TX idle (3 ms max), 115200 baud. USB: flush = drain = `usbdl_flush`. All values big-endian.
   - READ (D0/D1/A2): addr, count echoed; status u16; values; drain; status u16 (legacy A2: no status words).
     WRITE (D2/D3/D4): addr, count echoed; status u16; values (echoed unless D3); status u16. Checks: count 0,
     alignment, overflow, `brom_rangeCheckAll(..., 0x19F)` must report no overlap, `sub_FFF09D2E`, and for writes
     a run-time block list (0x70004574/0x70004618, max 10). Writes into ranges of mask 0x60 keep only the low byte
     of each halfword. Status codes 0x1D00..0x1D1D in `inc/br_cmd.h`.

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
- Memory range checks (`src/br_range.c`): groups of [start, end) ranges from the ROM table `0xFFF0BC60`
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
- Write the C so that ADS 1.2 compiles it to the ROM's bytes (see "Compiler"): check each function with
  `tools/match_c.py brom.bin NAME` (instruction diff against the ROM) and prefer the source shape that matches.
- Verify every batch:
  - `PYTHON=<venv with unicorn> tests/run.sh brom.bin` (differential tests vs the ROM in Unicorn; builds with
    ADS 1.2 when it is installed, else gcc; `BROM_CC=gcc` / `BROM_CC=ads` forces one: run both before a commit)
  - `tools/match_c.py brom.bin --write` (per-function byte match with ADS, recorded for the progress chart)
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
  values the real callee can return when gcc can see that callee (same file: gcc folds impossible results away;
  the ADS build does not, which exposed a wrong `(kal_uint8)r` test in `usbdl_detect`),
  and a stub must log only the callee's real parameters (other registers hold leftovers that differ by build).
- Reconstructed code may call not-yet-reconstructed functions: `tools/gen_rom_syms.py` links them to their real
  ROM addresses (`tests/run.sh` does this).

## USB download driver (`0xFFF03340..0xFFF04E00`, batch 4)
Four layers, named by prefix: `usbhw_` controller access (`src/usbdl_usb_drv.c`), `usbd_` device core and EP0
requests (`src/usbdl_usb_resource.c`), `usbacm_` the CDC-ACM function (`src/usbdl_usbacm_drv.c`), `usbdl_` detection, start
handshake and the byte layer the transport uses (`src/usbdl_usb.c`).
- Detection (`usbdl_detect`): three sources, bits of `mode` (default 7, or param block +0x52 | 2):
  bit 0 boot configuration 3, bit 1 `0xA0030800` bit 2 set and bit 1 clear, bit 2 `0xA0700A00` bit 5.
  Each picks a time-out (default 40000 ms; `0xA0030814` low byte in seconds for source 1, 0xFF = forever).
- Enumeration is polled: `usbhw_isr` is called from every wait loop, nothing runs from an interrupt.
- ROM data tables are named symbols placed by decomp/data_syms.tsv (`USBDL_START_CMD` 0xFFF0B478,
  `g_usbdl_dev_info` 0xFFF0B484, with the two getters just before it), like the range table
  (`g_brom_range_groups`); the C holds no fixed RAM/ROM addresses. The tests map reconstructed code and
  string pointers stored in SRAM back to ROM addresses before comparing.
- COM mode 1 registers three interfaces (communication, data, vendor bulk "VIRTUALCOM"), mode 0 two.
  The device descriptor ids come from `usbdl_getDeviceIds` when configured, else from the ROM device data.
- Quirks kept: FIFO counts are cut to 16 bits only after the first byte (0x10000 moves 65536 bytes);
  `usbd_ep0Send` compares wLength as signed; every CSR enable/disable write is done twice; `bl_usToTicks`
  returns its limit `0x9D49518` for large inputs (like `bl_msToTicks`); `usbacm_vcomInit` sets the reset
  callbacks on the data endpoints, not its own; IDA's extra function at `0xFFF03802` is only the tail of `usbdl_getStrTable` (dropped).
- Not code: `0xFFF04914..0xFFF04950` are the interface name strings; IDA's function at `0xFFF04D90` starts
  inside a literal pool.
- `tools/usb_scope.py brom.bin [--todo]` measures the USB download path: call graph from the roots (BL/BLX,
  code pointers in literal pools, pointer tables in ROM data and `.data`, the function table via `0xFFF0B4E8`).

## Download-agent and security commands (batch 5)

- All command handlers are now C (`src/br_dacmd.c`). The checks they call are in `src/br_secflow.c` (batch 8).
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
- `0xFFF0BC34` SHA-1 `{1, 20, start, nop, run}` (`src/br_sha1.c`). Standard SHA-1 (checked against hashlib), state 0x6C bytes, message schedule in shared SRAM at 0x700043BC (80 words). The state keeps a SHA-0 switch (+0x5C = 0 drops the rotate); init always picks SHA-1. Start refuses an unaligned buffer (0x6007) and length 0 (0x600A).
- `0xFFF0BC1C` RSA `{0x100, start, nop, unsupported (0x6004), run}` (`src/br_rsa.c`). 16-bit limbs, most significant first; `x^e mod N` right to left with Montgomery multiplication (R = 2^(16 n), `n0inv` = -N^-1 mod 2^16 comes with the key); x R mod N by long division with quotient digits found by bisection. Only 1024- and 2048-bit moduli (64/128 limbs, block length 63/127). Run (mode 0) keeps the low n-1 limbs of each result (checked against Python `pow` for both key sizes). Engine work area 0xE34 bytes after a 0x2C-byte job header = the 0xE60 of `brom_secNeedWorkA`.
- `0xFFF0BC44` block cipher `{8, start, cleanup, encrypt, decrypt}` (`src/br_des.c`). Hardware engine at 0xA01100BC..0xA01100F7: mode register (4, or 6 with an IV), two input and two output words per 8-byte block, done bit 15 of 0xA01100C0, three keys of two words built from 7-byte parts (key lengths 7/14/21): triple DES is a [guess].

ROM quirks reproduced: the quotient-digit search reads table entry 0 (never written) for digit 0, and loops forever when that entry is not zero or when a digit above 0xFFFF would be needed; the Montgomery multiplication loops forever when one subtraction does not reduce the result; `brom_rsaExp` with an input length of 0 walks backwards through memory; `brom_rsaExp` always decrements `busy`, also when it refused because the engine was busy.

Harness: `check(..., canon=[addr])` for words the ROM fills with a pointer to a caller's local structure (`brom_rsaSetMod` keeps a pointer to `brom_rsaExp`'s local modulus): on both sides such a stack pointer is replaced by the words it points to before the memory comparison.

## Signature service and check flows (batch 8)

Service table at `0xFFF0BBCC` (hand-over block +0x8DC), 20 entries: work-size checks, request set-up, image verify, hardware
decrypt/encrypt, signature verify, cipher jobs, hash job, the three algorithm tables and the engine kick. Handle
`*0xFFF0BBC0` = 0x70005248 `{out, out_len, progress, release}`, work areas `*0xFFF0BBC4` / `*0xFFF0BBC8` (both 0x70005258).
Every op takes `(handle, work, argument block, opt)`; a status below 0xFF is success.

- `src/br_secsvc.c` (`0xFFF067E8..0xFFF06E63`): `brom_sigVerifyEx` hashes the data, runs the public-key op on the
  signature and compares; `progress(7/8)` and `release(7/8, ...)` are called on every exit. `brom_imgVerify` takes the
  header (section 0): type byte +27 (0 none, 1 hash only, 2 RSA block of at least 256 bytes, 3/4), length +0x20,
  signature length +0x2C. `brom_cipherJob` runs a three-step key ladder (flags 0x5B, then a restart) before the main pass;
  the ladder calls the decrypt op even for an encrypt job.
- `src/br_secflow.c` (`0xFFF0505C..0xFFF05A8F`, `0xFFF05DBC..0xFFF061A7`), one flow per command:
  - SEND_CERT: header, signature type 2, section 4 (key +0x44, ME ID +0x30), optional counter section 12. Success sets
    0x700051C8 = {0x3B6C243C, 0x0F843E0A} and 0x70004214/18/1C (section, image, length); failure clears them.
  - SEND_AUTH: section 5 (block list, keys at +0x174 image, +0x380 challenge, +0x58C DA blocks; digests at +0x34) to
    0x70004220/24/28.
  - 0xE3: seed = three 16-bit registers at 0xA0710014..1C, slot = seed & 3 (0x7000422C), 16 bytes at 0x700042A0 + 16 slot
    through `brom_secWrapC`; the response is an RSA public op whose last 16 bytes must equal the slot.
  - SEND_DA blocks: SHA-1 + RSA with the DA key, and with auth flags bit 0 the digest must also equal list entry `index`.
  - 0x88 (kind 6, section 6, key table B, ME ID +0x10) and SEND_EPP (kind 7, signature only when 0xA01C0130 bit 9) call
    the image's code at image + header +0x30; EPP gets `(arg, arg_len, EPP parameter block, 0xFFF0BD94)` and both areas
    are filled with 0x45 afterwards.
  - Counter block at 0xA0710200 (16-bit registers: +0 control, +4 seed, +0x10/+0x14 id, +0x18 value), written between
    `brom_a0710Unlock`/`Lock` and read back. 0xE4 makes a new id from `rand` seeded by the seed register (or a random
    pool at 0x70004330) and `brom_secWrapC`; a certificate's section 12 must carry the id and counts the value down.
  - "RC" record at 0x700051DC (magic "RC_INIT", 0x6C bytes): 0xE5 loads an image of kind 10 (sections 3 and 11, 1..4
    digests after header +0x28), whose root must not change and whose version must not go down; `brom_rcCheck` (via
    `brom_secWrapB`) accepts only listed digests at or above the kept index.
- Harness: hooks read stack argument blocks by content (`ptee`); a stubbed callee from the same file returns only values
  the real one can return, because gcc folds the callee's range into the caller (`brom_rcSections` gives 0 or >= 0xFF);
  r0 is not compared when both sides end in the same fault. A hook must not draw from `R` at run time (the two sides
  and the shards would see different numbers).

## Boot devices: SPI-NAND, serial NOR (batch 9) and SD (batch 10)

Descriptor table at `0xFFF0BDA4` (32 bytes each: type, init, deinit, map switch or 0, header read, image lookup, load,
minimum level; ended by type 10), see `inc/br_shared_flash_drv.h` and `inc/br_header_block.h`: type 1 serial NOR (`src/sfnor.c`), type 8 SPI-NAND
(`src/br_sd_flash_spi_nand.c`), type 9 SD on the controller at 0xA0270000 (`src/br_sd_flash_msdc.c`). The header read
fills a 0x804-byte block (word 0 = first page; +4 device header; +0x204 "BRLYT" layout, 180 bytes, 8 entries of 20 bytes
from +20: "BBBB", device type byte, kind +6, start +8, end +12, flags +16 bit 0; +0x404 "BRTTBL"; +0x604 one more
sector). The active device context is reached through the hand-over slot 0x70002914, whose address the ROM keeps as a
constant at `0xFFF0BE58` (`g_brom_bdev_slot`, defined next to `brom_handoffTables`). `brom_handoffTables` hands the
next stage the operations table of the boot device: type 8 -> `0xFFF0B440` (SPI-NAND: init, power on, set record, power
off, bad-block check, read, set/clear remap), type 9 -> `0xFFF0B460` (SD: card init, read, card off, clock tuning,
pins on, pins off).

- SPI-NAND (`0xFFF006D4..0xFFF016CF`): controller at 0xA0240000 with a MAC interface (+0x500 control: bits 2-3 start,
  bit 1 done, bit 0 busy, bits 3-4 mode; +0x504/+0x508 bytes out/in; GPRAM +0x800: command bytes first, the answer
  behind them). Commands 0x13 page read, 0x03 read cache (column << 8), 0x0F/0x1F get/set feature (0xC0 status: bit 0
  busy, bits 4-5 ECC, 2 = uncorrectable -> 0x31; 0xB0 bit 4 ECC enable), 0x06, 0x9F (dummy byte 0x00/0xFF first),
  0xFF. Probe: geometries {2048, 3} and {512, 3} (table `0xFFF0B434`); page 0 holds 4 copies of a 128-byte record
  ("BOOTLOADER!" at +0, "NFIINFO" at +16, page size +26, address cycles +28, spare +30, pages per block +32, blocks
  +34, page/block shift +36/+38); a copy scores 1 per differing tag byte and 1 or 23 per field mismatch; two equal copies
  (xor of the first 64 bytes) win. Bad block = fewer than 7 bits set in the first spare byte of page 0, 1 (and, for
  pages >= 2 KB, pages n-3 and n-1). The layout is on the next page, the remap table "BRTTBL" (count +12, at most 0x7C,
  block numbers from +16) on the page after for layouts of device type 10, then one more sector. Reads skip bad blocks
  between a partition's start and end. Status codes 0x3800..0x380C, 0x30 = bad block, 0xA0..0xA8 probe.
- Serial NOR (`0xFFF02F44..0xFFF03337`, plus `brom_flashMapOn/Off` 0xFFF0812C/0xFFF08138 in `src/br_main.c`): the
  flash is read through a window at address 0 (0xA0510000 bit 1, opened by descriptor slot 3 with 0 before the header
  read). Header at 0: "SF_BOOT", step at +16 (at least 0x200); layout at `step`, one more sector at `3 * step` if the
  layout's word 3 reaches past it. Controller at 0xA0140000 (+8 bit 8 idle, +0x10/+0x14 bytes out/in, GPRAM +0x800)
  only sends READ ID (first byte neither 0x00 nor 0xFF = present). Codes 0x5000..0x5004, 0x5101.
- SD (`0xFFF016D0..0xFFF02F43`, batch 10): context at 0x70004C38 (0x308 bytes, `msdc_ctx_t`), request block
  0x70004098 {card address, buffer, length, retry}; the boot area starts at (word 0x70004668 = boot level) << 19.
  Header "MSDC_BOOT" at +4 of the first sector, step at +0x14 (at least 0x200 and a multiple of 512), "BRLYT" at
  `step`, one more sector at `3 * step` when the layout reaches past it. Codes 0x4800..0x4808; a CRC error (4 or 18)
  sets the byte 0x70004094 and returns 0x1006, and the retry halves the data clock. Controller: +0 MSDC_CFG (bit 1
  FIFO reset), +4 STA (bit 2 FIFO data, bit 15 busy), +0x10 DAT (FIFO), +0x20 SDC_CFG, +0x24 command word (index |
  response type << 7 | data << 11 ...), +0x28 argument, +0x2C SDC_STA (bits 0/1 command/data busy, bit 4), +0x30
  responses, +0x40/+0x44 command/data status, +0x80 clock control. Card set-up: CMD0, CMD8 (0x1AA), CMD55 + ACMD41
  (two loops picked by bit 9 of 0xA01C0020, `brom_hwCfgBit9`), CMD2, CMD3, CMD9 (CSD bit fields via `msdc_getBits`),
  CMD7, ACMD51 (SCR), CMD6 high speed when the SCR allows it, ACMD6 4-bit, ACMD42, CMD16. Error codes 2..38 per step
  (see `inc/br_sd_flash_msdc_export_v1.h`). ROM quirks kept: `msdc_switchFunc` counts from a register it never
  clears, `msdc_testRead` returns its context pointer as status for a non-SD card (always 37), `msdc_tune` can
  return an uninitialised register; the gcc build sets those to the values the tests see (`MSDC_AS_ROM`).
  Tests: an SD card model in `tests/difftest.py` (`sd_model`: responses, FIFO, busy bits, fault injection per command).
- Pins: both save 0xA0010308 and 0xA0010230 and switch the modes at 0xA0020C80/0C90 to 1 for the flash pins
  (names [guess]). The NOR save path sets bit 11 of 0xA0010328 in both branches of a bit-11 test.
- 5 functions were missing from IDA's list (nothing references them): `0xFFF00EBA` (returns 1), `0xFFF00ED4`
  (`bl_delayUs` wrapper), `0xFFF032EE` (tail call of the NOR command-list sender), `0xFFF0330A`, `0xFFF0331A` (NOR status
  bits); added to `decomp/funcs_rebased.txt` (651 functions).
- Harness: `check(..., mmio_cb={register: fn(box, value)})` runs a device model on register writes; the SPI-NAND and NOR
  models (`nand_model`, `nor_model` in tests/difftest.py) answer READ ID, the status/feature reads, page reads and
  column reads from a dictionary of pages, so the real controller code runs end to end on both sides. A mem entry below
  0x10000 maps the low 64 KB (the NOR window). `run()` drops both engines (`box.uc = None`) when a case ends: the hook
  closures keep a box -> engine -> closure -> box cycle that the collector frees late, and with the long chip-model
  cases a worker grew past 3 GB and was killed by the kernel, which leaves `multiprocessing.Pool` waiting forever
  (a hung run with idle workers means a lost worker: check `journalctl -k` for an OOM kill). `main()` now uses
  `ProcessPoolExecutor`, which raises `BrokenProcessPool` instead, and the chip models never build a reply larger
  than the 1 KB GPRAM. The summary prints CPU seconds per label: a case costs ~13 ms, almost all of it creating
  the two engines, so `ONLY=` on the batch's labels (~1 min with the build) is the quick check during a batch.
- `snand_nextBlock` takes the block size from the record copy (`dev->info.block_pages`, +0x274), not from the
  controller geometry (+0x29A); the device-context fixture keeps the two consistent, and its remap-table count and
  pointer are no longer random (a random pointer made most cases end in the same fault on both sides).
- tools/match_c.py: Thumb literal addresses are now computed from the section offset (a function at an offset of
  2 mod 4 read the wrong pool word: +28 matches in older files), unnamed ROM callees compare as `sub_XXXXXXXX`, tail
  branches compare by target name, and `ROM_DATA` names ROM data objects that the C defines elsewhere.
- Mutation run of the SD file (96 mutants, 2 per function): 91 caught, 1 did not build, 4 equivalent survivors:
  `msdc_clockOk` `max_clk < max` vs `<=` (same value either way), `msdc_verifyClock` `0 == i` (both branches clear
  the same bit), `msdc_setClock` `diff <= best` vs `<` (no ties for source clocks 98300 and 26000, the only values
  the code sets) and `msdc_cardSetup` 15000 vs 15001 kHz (no divider of either source clock lands on 15001).

## Boot-device dispatch and image checks (batch 11)

`src/br_bootdev.c`, `src/br_imgverify.c`, `inc/br_bootdev.h`, `inc/br_bl_param.h` (hand-over block layout).
`brom_bootLoadImage` (0xFFF0A5C8, called by `brom_bootMain`) loops: `brom_bdevLoadAll` loads, `brom_imgVerifyAll`
checks; when either fails, `brom_bootNextLevel` raises the boot level (0x70004668, up to the highest `min_level` of
the descriptors, 0x7000466C) and the loop runs again, unless `brom_hwCfgBit8` is set or the kind-9 record and the boot
entry are fine. Success sets hand-over flag 1.

- Devices: the list at `0xFFF0BE24` ({type, -, mask16}, ended by 10: types 1, 8, 9 with mask 0x3FF) and the mask
  0x302 (types 1, 8, 9) minus NOR when `brom_hwCfgBit5`, SD when bit 8 and SPI-NAND when bit 6 of 0xA01C0020 are set
  (0x70004674 mask, 0x70004678 list). A device is tried when its bit is in the mask and its `min_level` (SD: 3) is not
  below the level (or bit 8 of 0xA01C0120 is set). `brom_bdevSelect(type)` (the drivers call it when their header
  is valid) records the type at 0x7000408D and ANDs the mask with the list entry's mask.
- `brom_bdevOpen` (time stamp 10): per list entry, or only the remembered device once one worked: reset records,
  init, map switch 0, header read into the hand-over block +4; every result is logged with `brom_logF`. A failed
  header read is undone (map 1, deinit). 0x1006 from any step repeats the attempt. Callbacks for the header read
  and the load are taken from 0x700064DC/0x700064E0 when the byte 0x700064D8 names the device's type (10: none);
  nothing in the ROM sets them (only `brom_bdevInit` clears them).
- Records: hand-over block 0x70002040 (0x8F4 bytes, version word 4) = header block (+4, 0x804) and 8 records of 20
  bytes (+0x808): load address, length, layout entry, index, state (1 listed, 2 failed, 3 loaded, 4 checked), status
  (0xFF = not done), detail. `brom_bdevScanLayout` lists used entries ("BBBB", flag bit 0) and remembers one partition
  each of kind 1 (boot image: `g_brom_bootimg.desc`), 9 (`desc2`) and 10 (RC data, 0x70006594); kinds 9/10 are not
  counted. `brom_bdevLoadRec` (time stamp 0x15 + 2i): driver lookup, RC data goes to 0x70003640 (refused while the RC
  area is locked), range groups 0x1F (result must be 1) and 0x20 (must be 3), overlap check, range added, driver load.
- Checks (`brom_imgVerifyAll`): `brom_patchRecCheck` (batch 12); RC data from 0x70003640 when the RC area is locked (else
  `brom_rcRecCheck`); a certificate marked valid at 0x700051C8; per loaded record `brom_imgVerifyRec` (time stamp
  0x16 + 2i): GFH sections 0 (FILE_INFO, its type +0x18 = partition kind), 2, 7 (needed for kind 1), 8 and 3 (needed
  under secure boot), `brom_imgDecryptCheck`, signature type +0x1B (kind 3: 2; SBC: 3; else 1 or 3), key = the ROM key when
  the boot configuration is 2 (request flag 8) or section 3 + 8 (`brom_secWrapB`), then `brom_imgVerify` with the
  BROM's handle; then an AGBD image marked at 0x700051D0; `brom_ftabCall7` (function table entry 7) with the boot
  records; hand-over flag 8 when `brom_scBit0` or (`brom_secCtlBit16` and not `brom_rebootFlag`). Log tags: L (load),
  V (verify), R (RC), S (certificate), M (AGBD).
- `brom_clockUp` / `brom_clockDown` call `brom_uartReinit(1/0)` (function table entry 4, as when USB comes up)
  around the checks, unless bit 6 of 0xA01C0130 is clear or entry 3 says it is already done; that this is a clock
  switch is a [guess].
- `brom_bootModeFromImage` (0xFFF0A878): 0x8000 when bit 8 of 0xA01C0060, 0x4000 when record 8 has 0xC975E033 at
  +0x2C (both: skip the host checks), 'R' at +0x53 / 'U' at +0x54 of record 7 skip the UART / USB check; ORed into
  0x7000467C; UART and USB both skipped alone keeps the UART check. Logged as error 7.
- `bl_uartWaitHost` (0xFFF09880, time stamp 0x13): 150 ms window, restarted per matching byte, for A0 0A 50 05 on the
  UART (its own copy at 0xFFF0BDA0), same answers as USB. FCR is set to 0x93 first.
- ROM quirk kept: `brom_imgVerifyRec` reads the key-mode byte even when `brom_imgPickKey` did not set it (a stack
  byte); the gcc build sets it to 0, the value on a fresh stack (`IMGV_AS_ROM`).
- `0xFFF0A97E` (bit 0 of 0xA01C0120) was missing from IDA's list (no caller); added to `decomp/funcs_rebased.txt`
  (652 functions). `0xFFF0A9B8` (copy of 0xA01C0140..0144) and `0xFFF09A6C` have no direct caller either.
- Byte matching: 14 of the 37 functions match. Most of the rest differ because ADS shares one literal for nearby
  fixed addresses (`g_brom_bootlevel` and `g_brom_bdevsel` become base + offset, the ROM tables 0xFFF0BDA4/0xFFF0BE24
  and the function table pointer likewise), where the ROM loads each object's own address: the original code used
  separate objects (extern variables / tables), so the matching pass needs them as linker-placed symbols.
  tools/match_c.py now treats an absolute ROM address in the C like the same word in the ROM's literal pool.

## Compiler (identified 2026-12-13)

The ROM was built with **ARM ADS 1.2 [Build 805]**:

```
tcc   -O1 -cpu ARM926EJ-S -apcs /interwork     Thumb code (most of the ROM)
armcc -O1 -cpu ARM926EJ-S -apcs /interwork     ARM code
C library: ADS 1.2 armlib
```

Since 2026-12-13 ADS 1.2 is the **main compiler**, with gcc as the fallback for anyone without it (ADS is
commercial and cannot be shipped). Nothing needs a ROM dump to build; the dump is only the reference for tests.
- `tools/build.py OUTDIR` builds with ADS when `tcc -vsn` reports ADS1.2 (on PATH, or in `$ADS_BIN`), else with
  gcc; `BROM_CC=ads|gcc` forces one. `tests/run.sh` uses it, so the differential tests run on whichever build.
- ADS build: a file whose functions are all ARM in the ROM goes to `armcc`, any other file to `tcc` (ADS 1.2 has
  no `#pragma arm`); assembly from the armasm copies in `src/armasm/` (they use `CODE32`, which both ADS and RVCT
  accept); linked with `armlink` against the ROM symbols (symdefs) and the ADS library `c_t__un.l`, which also
  replaces `src/br_clib.c` (the library is byte-identical to the ROM's, so the gcc stand-in is left out).
  A scatter file puts the code at 0x20000000 and the library's `rand` state (its only ZI data) at 0x70004680,
  where the ROM keeps it. GNU ld cannot link ADS objects: it refuses the library's old EABI version and
  misreads the Thumb symbols.
- Differences the ADS build exposed (the gcc build passed them): `usbdl_detect` tested `(kal_uint8)r` where the
  ROM tests the whole word (gcc dropped the cast because it could see the callee); and the harness patched a
  Thumb stub over reconstructed callees compiled as ARM (`bl_delayUs`): the stub's mode now comes from the
  reconstructed symbol, not from the ROM function list.
  Old ADS ELF marks Thumb code with `$t` mapping symbols instead of bit 0; `tests/difftest.py` reads both.
- `tools/match_c.py brom.bin [-v] [NAME ...] [--write]` compares every C function with the ROM, instruction by
  instruction (calls by callee name, literals by value or target name, ADR by register), and gives a score
  for those that differ; `--write` stores the result in `docs/progress/match.json` for `tools/progress.py`.
  First run (2026-12-13, before any reshaping): 95 of 401 C functions match (83 compiled, 12 library), 11 are
  ARM in the ROM but sit in mixed files (compiled as Thumb: move them to an ARM-only file to match), the rest
  differ (most score 20-90 %: statement order and types). `br_rsa.c` pulls `_ll_to_l` and `_ll_ushift_r`
  from the ADS library, which the ROM does not contain: its 64-bit code needs a different shape.

Evidence found in the ROM, before any ADS build was tried:
- Old ADS calling convention for the helpers: every compiled division passes the **divisor in r0**
  (`mov r0,#1000; bl __rt_udiv` in `bl_usToTicks` 0xFFF0AB4C; `__rt_sdiv(blk, len + blk - 1)` at 0xFFF07662).
  EABI compilers call `__aeabi_uidivmod(x, 1000)` instead. 64-bit helpers are the `_ll_` kind (0xFFF0AC58,
  0xFFF0AC4C wrap the 64x64 multiply 0xFFF0B1BC and return in r0:r1; 0xFFF0AC6C is a 64-bit shift left).
- No 8-byte stack alignment (not AAPCS): non-leaf Thumb functions with a bare `push {lr}` (0xFFF0044C, 0xFFF082EC;
  34 odd frames spread over every module). An earlier note claiming "8-byte frames, so RVCT 2.x" was wrong.
- Pre-UAL Thumb moves: `ADDS rd, rn, #0` (0x1Cxx) almost everywhere, never `MOVS` encoded as `LSLS #0`.

Ruled out: RVCT 3.1 (builds 569 and 1055) and RVCT 2.2 (build 593), also with its deprecated
`--apcs /adsabi`: they emit `MOVS` = `LSLS #0`, `__aeabi_uidivmod`, and `push {r4,lr}` padding frames.

Confirmed with ADS 1.2 (local test files, not in the repo):
- Library: searching the ADS 1.2 library archives for the ROM's library code (pool words and branches leaving
  a routine masked) finds `memcmp` 0xFFF0AC94, `srand` 0xFFF0ACEC, a second `srand` with seed 1 at 0xFFF0AD18
  (start-up initialisation), `rand` 0xFFF0AD48, `_ll_muluu` 0xFFF0AC58, the 64-bit shift 0xFFF0AC6C, `sys_wrch`
  0xFFF0B398 and `callvia` 0xFFF0B26C identical. `__rt_sdiv`, `__rt_udiv`, `__rt_memclr(_w)`, `__rt_memcpy`,
  `memcpy`, `strcmp`, `__raise` (0xFFF0B208) and the default signal handler (0xFFF0B278) differ only at link-time
  placeholders (branch offsets and pool words that the linker fills in). RVCT 2.2 and 3.1 libraries match only
  partly, and neither contains the classic `__rt_udiv` / `__rt_sdiv`.
- Code: compiled at `-O1`, these match the ROM byte for byte apart from link-time offsets: `brom_mpuStop`
  (its `push {r7, lr}` is plain `tcc` output), `brom_mpuReset` (bare `push {lr}`; `mode` stays in r2 across calls
  to functions defined earlier in the same file), `brom_mpuClearStatus`, `brom_mpuSetMode3`, `brom_mpuSetMode13`,
  `bl_watchdogKick`, `brom_hexFormat`, `brom_hexDigit` and, with `armcc`, `bl_usToTicks`. `-O2` and `-Otime`
  give different code (e.g. `popcs` instead of the ROM's branch to a shared exit).
- Source shape matters: the remaining differences came from statement order, not from the compiler.
  `brom_hexFormat` matches once `i = 0` is set after the clamp (`for (i = 0; digits != 0; ...)`), and
  `brom_hexDigit` once it returns a single local (`c = ...; return (unsigned char)c;`) instead of two returns.

## C library (ADS 1.2)

The ROM's library area `0xFFF0AC48..0xFFF0B3AC` is 22 objects of the ADS 1.2 C library (`c_t__se.l` mostly;
`rand.o` from `c_t__sn.l`; `__raise.o`, `defsig.o`, `sys_wrch.o` from `c_t__ue.l`), placed in this order:
`llmullu llmuluu llshl memcmp rand rt_memclr rt_memclr_w rt_memcpy rt_memcpy_w rt_memset rt_sdiv rt_udiv strcmp
llmul3m rt_div0 rt_raise __raise sys_exit callvia defsig use_semi sys_wrch`. Each Thumb-callable ARM routine starts
with a `bx pc` entry (`__16name`); Thumb routines called from ARM have an ARM entry (`__32name`).
- Byte match (optional): `tools/match_lib.py brom.bin [ADS_LIB_DIR]` (default `$ADS12_LIB`) finds each object at its
  address, applies its relocations and compares every byte: all 1892 bytes are identical. It needs only the
  library archives of an ADS 1.2 installation and skips (exit 0) without them; nothing of the library is copied
  into the repository. Data the objects refer to: `rand`'s state at 0x70004680 (`j`, `k`, 55 words) and `defsig`'s
  message table at 0xFFF0BE5C (13 entries of 23 bytes; an earlier note said 0x00000BD0, but that word is the
  PC-relative offset to the table), details at 0xFFF0B318..0xFFF0B38F.
- gcc build: `src/br_clib.c` gives the same behaviour in C (`memcmp`, `srand`, `_rand_init`, `rand`,
  `__rt_memclr(_w)`, `__rt_memcpy(_w)`, `__rt_memset`, `__rt_sdiv`, `__rt_udiv`, `strcmp`, and since batch 12 the
  64-bit helpers `_ll_mul` / `_ll_mullu` / `_ll_muluu` / `_ll_shift_l` and the signal path `__rt_div0`,
  `__32__rt_raise`, `__raise`, `__default_signal_handler`, `_ttywrch`, `_sys_exit`, `__call_via_r2`), tested against
  the ROM. The memory routines return `dst + n`; the divides take the divisor first and return a 64-bit quotient |
  remainder << 32 (`BROM_UDIV`, `BROM_DIV_REM`, ...); strcmp's word loop returns `(no borrow) << 31 | diff >> 1`.
  `_ll_shift_l` uses ARM register-shift rules (low byte of the count, 0 from 32 on).
- Division by zero: `__rt_div0` -> `__rt_raise(2, 2)` -> `__raise`, whose handler lookup is a call the linker
  resolved to the next instruction (no `signal()` linked), so `__default_signal_handler` always runs: it prints
  "\nArithmetic exception: Divide By Zero\n" with semihosting `SYS_WRITEC` (Thumb SVC 0xAB) and returns 1, then
  `_sys_exit` does `SYS_EXIT` (ARM SVC 0x123456, reason 0x20026). On the phone no debugger answers, so the SVC goes
  to the exception vector. The two SVCs are inline assembly in the gcc build. The difftest harness models
  semihosting (UC_HOOK_INTR): characters and the exit are logged and compared, the run ends with outcome "exit".
- Negative control: 26 mutants, 24 caught; the two survivors are equivalent (an `n <= 2` fast-path bound in
  `__rt_memcpy`, and a misaligned `_memset` start that Unicorn's unaligned word stores fill with the same bytes).

## Security-area leftovers (batch 12)

`src/br_sec.c` (6, since merged into `src/br_secflow.c`), `src/br_secflow.c` (7), `src/br_seccfg.c` (12).
- Boot set-up `brom_secBootInit` (0xFFF05080, from the boot prelude): fills the eight buffers of the `.data` table
  at 0x70004020 ({pointer, byte length}: 0x700042A0/40, 0x700042E0/20, 0x70004300/30, 0x70004230/10,
  0x70004240/10, 0x70004250/20, 0x70004270/30, 0x70004330/80) with `rand()` after `srand(entry number)`, so their
  contents are the same on every chip; then `brom_rcInit`, the public-key argument block at 0x70005248 (buffer
  0x700060B8, 256 bytes, callbacks `bl_timeStampMark` / `bl_timeStampSetInfo`), `brom_secEngineSetup` (seed
  registers 0xA0110080..88 for boot configurations 1 and 3, control bit 6) and `brom_meIdDerive`: the ME ID
  (0x70004548) is the engine's decryption of the 16 bytes at 0x70004230 (`brom_secWrapC`, key 0x70004250, IV
  0x70004240). Since the inputs are fixed, the chip-unique part must come from the engine's own key [guess].
  `brom_secSramSum` (0xFFF0500C) returns 0x70002940 + 0x70002D40 and is passed to `brom_rcInit`, which ignores it.
- Kind-9 image = patch image [guess]: `brom_patchRecCheck` (first step of `brom_imgVerifyAll`) checks the loaded
  kind-9 record with `brom_patchCheck`: sections 0, 14 (optional), 10 (descriptor {hdr, flags, count, getter}) and
  15 (one mark byte per entry), kind 9, signature type 2, signature with ROM key table B (request flag 8), then
  `brom_patchApply`: for each entry i < 8 marked 'P' the image's getter `get(i, &fn)` (which must lie in the
  image's code) returns an address in the image that is written to entry i of the function table at 0x70004060.
  So a signed kind-9 partition can replace any of the eight table entries (UART clock, clock switch, USB power,
  the reboot check of entry 7 ...). Section pointers kept at 0x70006584..0x70006590; the image is added to the
  extra range. Errors 0x704B..0x7053, 0x8114..0x8118, 0x1020.
- `brom_rcRecCheck` (0xFFF061A8): the kind-10 record goes through `brom_rcLoad(addr, 0)`; without one, 0x7055 when
  `brom_secCfgActive`.
- `brom_imgDecryptCheck` (0xFFF06234), per checked record: section 2 bytes +8 / +9 ([guess] "signed" /
  "encrypted"), +12 offset, +16 length. With secure boot off through the parameter block (flag 8) or boot
  configuration 2 both must be 0 (0x7008). Else +8 must equal `brom_secZero()` (always 0) (0x7000), bit 5 of
  0xA01C0060 needs +9 (0x7001), and a kind-1 image without section 2 is refused when either is on (0x8101).
  Encrypted areas (load address + list offset + offset) are decrypted in place by the engine with the ROM key
  0xFFF0B4EC loaded into the key registers (time stamp 15; 0x7002 on failure).
- Not called in this ROM: `brom_rebootCancel` (0xFFF063A6), `brom_secJtagSwConGet` (0xFFF06590), `brom_secNeedAll`
  (0xFFF06754).

## Open questions / next steps
0. The USB download path is complete (400/400 functions tested, `tools/usb_scope.py`). `0xA0710000..0x78` is
   identified as RTC (`RTC_BBPU`, `RTC_PROT`, `RTC_WRTGR`, and `RTC_TC_SEC/MIN/HOU` at `0xA0710014..1C` used as
   the seed). Unknown: the `0xA0710200..0x218` counter block (`BROM_CTR_*`), the EPP table at 0xFFF0BD94, and
   RC sections 3 / 11 words 0-1.
1. Every ROM function now has C (batch 12 finished the security area and the last 11 library pieces).
   Open: what the kind-9 patch images are used for in practice, and the meaning of the section-2 flags.
2. Boot devices: drivers and dispatch are done (batch 11). Open: who sets the header/load callbacks at
   0x700064D8..0x700064E3 (nothing in the ROM does). The run-time block list (0x70004574 count, ranges at
   0x70004618): which code fills it is still open.
3. USB driver: done; `0xA0030800` is `RGU_RETN_FLAG`, `0xA0700A00` bit 5 is `PMU_CHR_CON0` `RGS_CHRDET`, and
   `0xA0010224` bit 6 reads the POR/WDT-latched `CMRST` pin strap (2-COM USBDL, MT6260 Table 15/16; exact MediaTek
   register macro name for `0xA0010224` is still unconfirmed).
4. Live values at `0xA0530008` (`0x11E6B`) and `0xA0530010` (`0x122DB`): resolved as `CACHE_HCNT0L` (cache hit
   counter 0 low word) and `CACHE_CCNT0L` (cache cycle/access counter 0 low word), alongside `CACHE_CON =
   0x0000010D` (`CACHE_8kB | CNTEN0 | MPDEFEN | MCEN`) and `CACHE_WAYPOLICY = 1` (`PLC_LOWER`).
5. Byte matching with ADS 1.2: complete (647/647 C/library functions + `bl_BOOTARM.S` and `bl_regioninit.S`,
   linking a byte-identical 65,536-byte ROM via `make rom`). Remaining unknown vendor bit/register names are
   tracked in `GEMINI_HANDOFF.local.md` (`BROM_SECCTL` bits 4/6/9/12, `EFUSE` `brom_scField9`/`brom_scB5`/
   `brom_efuse120Bit0`, `RW_SFI_RESET_CTL` bit 0 and bits 12..15, `0xA0710200..218`).
