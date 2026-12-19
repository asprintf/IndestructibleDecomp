# Style guide for the MT6260A BROM decompilation

Source of rules: the user's description of MediaTek MAUI-era bootloader C
(second hand, from the FOTA bootloader, not the BROM) plus open-source
MediaTek Preloader/LK conventions. Where the dump disagrees, the dump wins.
Marked [dump] = confirmed from brom.bin, [desc] = from the style description,
[guess] = inferred.

## Language
- C89: declarations at the top of each block, initialised where declared,
  no `//` comments, no VLAs, no declarations inside `for`.
- Block comments only: `/* ... */`.
- Build target: ARMv5TEJ, mixed ARM/Thumb (356+ Thumb functions) [dump].
  Our own build uses arm-none-eabi-gcc; it will not match bytes.

## Types
- Use KAL names: kal_uint8/16/32, kal_int32, kal_bool (KAL_TRUE/KAL_FALSE),
  and U8/U16/U32/S16 as short aliases [desc].
- Pointer star attaches to the name: `kal_uint32 *buff_ptr;` [desc].
- Define in `br_sw_types.h`; do not use stdint.h in the decomp sources.

## Naming
- Functions: `subsystem_operation`, lowercase with underscores, acronyms in
  capitals when it reads naturally: `usbdl_waitStartCmd`, `bl_isGoodBlock` [desc].
  Subsystems we expect: `brom_`, `usbdl_`, `uart_`, `msdc_`, `sf_`, `nfi_`.
- Locals: lowercase_with_underscores.
- Globals: `g_` prefix [desc]. Pool/RAM variables we cannot name yet: `g_unk_<addr>`.
- Constants/macros: UPPER_SNAKE_CASE; register bases `<MODULE>_BASE`.
- Feature switches: `__NAME__` (double underscore) [desc].
- Unknown functions keep IDA names until understood: `sub_14E`.
  Once named, record the old name in the header comment: `/* was sub_14E */`.

## Layout
- 3 spaces per indent level [desc]. No tabs.
- Function and control-flow braces both on their own line (Allman) [desc x2].
- `else` on its own line.
- `if (cond)`, with a space after the keyword (crypto file). The FOTA file
  mixes both; we pick the spaced form [desc].
- Initialiser lists: opening brace on its own line, `=` before it.
- Constants on the left in comparisons where natural: `if(INVALID_DWORD == x)`.
- Align initialisers in a declaration block.
- No hard 80-column limit; wrap long parameter lists, one per line.

## Comments
- Function header before every function we name:

      /**********************************************************
      Description : what it does
      Input       : params
      Output      : return value
      Assumptions :
      ***********************************************************/

- Add a `/* 0xADDR */` tag in the header of every decompiled function
  so it can be searched.
- Mark confidence: `[dump]`, `[guess]`, `[verify]` in comments.
- Sections separated by big banners: External function reference,
  Global constant Variable, Global Variable, Local Variable,
  Local Function, Define, Typedef [desc].

## File organisation (older BL code)
- Order: includes, external declarations, prototypes, function-table data,
  implementations, utilities. Prototypes come before the definitions [desc].
- Feature switches wrap whole blocks; close with `#endif /* __NAME__ */`.
  Directives start in column one even inside functions [desc].
- ARM named sections around code/rodata:
  `#pragma arm section code = "NAME"` / `rodata = "NAME"` [desc]. Our gcc
  build cannot use these; keep them in `#if 0`-guarded comments or map to
  `__attribute__((section("NAME")))` when we know the real section names.
- Function tables: a `const` struct of function pointers ending with
  `sizeof(struct)` and an ID word [desc]. Check the dump for such a table
  near the end of the ROM (would explain the "extra" code pointers).
- Dead code: `#if 0` + `/* under construction !*/` [desc]; `//`-commented
  debug defines like `//#define _BL_xxx_DEBUG_` [desc].

## Per-subsystem variation
- Flash/crypto/boot logic: 3 spaces, mixed-case names (`bl_Alg_Hash_Init`).
- USB download driver: tabs and UPPERCASE function names (from the
  description of `usbdl_upll.c`). Use this for the USBDL driver layer [desc].
- So: pick the style per subsystem, not one global style.

## Logging strings
- Keep the original ones byte-exact: `[USBDL] ...` [dump].
- The log strings carry NO newline; the print routine (sub_FFF03382, now
  `usbdl_log_print`) appends `\n\r` itself (0x0A then 0x0D) [dump]. So write
  strings without `\n\r` and let the print function add it.

## Hardware access
- Registers as macros, e.g. `#define DRV_Reg32(addr) (*(volatile kal_uint32 *)(addr))`.
- 0xA0xxxxxx are the peripherals: UART 0xA0080000 (THR +0x00, LSR +0x14),
  free-running counter 0xA00C002C, others to be found [dump].
- 0x7000xxxx is SRAM, not peripherals: BROM globals, USB buffers. The USBDL
  state is a struct at 0x700040B4 (see inc/usbdl_usb.h) [dump].
- The words at ROM offset 0x20-0x37 (0x70000000, 0x70002000, ...) are
  probably SRAM/stack region bases; confirm against the startup code [guess].
- Model SRAM clusters as typed structs, keep the original address in a comment,
  and reconstruct every flag-gated branch (tests exercise them).

## Not copied
- No legal header, PVCS history block, or author fields. This is our own
  clean-room reconstruction of behaviour from the dump.

## Bootloader conventions (second hand, 2026-12-19)
Abstract answers from the user's side of the clean-room split, about the
later bootloader, not the BROM; where the dump disagrees, the dump wins [desc].
- Flash/SPI-NAND driver state: separate non-static globals (sometimes a small
  config struct beside them); USB driver state: mostly one global struct.
  Matches the dump for br_log.c (five globals, not one struct) [dump].
- Hardware registers: one macro per register address (base + offset), no
  struct laid over a register block.
- Register updates: plain read, mask, OR, write expressions; saved register
  values go to global storage and are written straight back on restore.
- Status/return variables are initialised where they are declared.
- Cipher contexts are typed structs holding the key and IV.

## Subsystem conventions (second hand, 2026-12-19)
Abstract rules from a style summary made on the user's side of the clean-room
split (later bootloader, not the BROM). Concrete identifiers from it are not
used; names here are our own [desc].
- Type families differ per subsystem: the image-format (GFH) layer uses the
  short U32/U16/U8 aliases and a named OK status; legacy bl_* and USB code
  keep kal_uint*. Both are typedefs of the same types, so codegen is unchanged.
- Members of interface/format structs (image header, boot-device layout,
  hand-over parameters, flash-driver exports) carry an `m_` prefix; plain
  driver state keeps unprefixed members.
- Global names after `g_` may be mixed case for tables and state structs.
- USB control-transfer code uses type-prefixed locals: `p` pointer, `n` count,
  `b` byte/flag, `w` 16-bit word.
- Every image-format error code has a named macro; no bare status values.
- Feature tests are written `#if defined(__NAME__)` and closed with
  `#endif /* __NAME__ */`.
- Source files are split by banner comments (macros and constants,
  structures, forward declarations, global variables, code), with a block of
  static prototypes at the top.
- Not adopted: `//` comments and `//====` dividers (C89 rule above), named
  section pragmas (they would change the link layout), the original names.
- UART registers may use the standard 16550 register names (RBR/THR/IER/
  IIR/FCR/LCR/LSR); those are an industry standard, not MediaTek names.
