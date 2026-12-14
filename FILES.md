# File plan

Original MediaTek file names are used as hints only. Evidence levels:
`[dump]` = behaviour confirmed against brom.bin (and differentially tested),
`[guess]` = name inferred, not yet supported by the dump, `[hint]` = file name taken from a list of MediaTek
file names the user provided (names only; the contents are ours).

| File | Contents | Name evidence | Behaviour evidence |
|---|---|---|---|
| src/bl_UART.c, inc/bl_UART_SW.h | `bl_uartPutChar`, `bl_uartGetChar`, UART host check `bl_uartWaitHost`, UART transport (`bl_uartReadBytes`, `bl_uartWriteBytes`, `bl_uartWaitTxEmpty`) | [guess] | [dump] tested |
| src/bl_time_stamp_util.c, inc/bl_time_stamp_util.h | `bl_getTick`, `bl_isTimeout`, `bl_msToTicks` | [guess] | [dump] tested |
| src/usbdl_usb.c, inc/usbdl_usb.h | `usbdl_log_print`, `usbdl_hostWait`, state struct | [guess] | [dump] tested |
| src/usbdl_usb.c (more) | `usbdl_readBytes`, `usbdl_writeBytes`; detection `usbdl_detect`, start handshake `usbdl_waitStartCmd`, event log, ACM registration, byte layer (`usbdl_sendByte`, `usbdl_flush`, `usbdl_recvByte*`) (35 in all) | [guess] | [dump] tested |
| src/usbdl_usb_drv.c, inc/usbdl_usb_drv.h | USB controller access: power, endpoints, FIFOs, EP0 control, `usbhw_isr` (33) | ours | [dump] tested |
| src/usbdl_usb_resource.c, inc/usbdl_usb_resource.h | USB device core: EP0 standard requests, descriptor building, interface/endpoint allocation (32) | ours | [dump] tested |
| src/usbdl_usbacm_drv.c | CDC-ACM function: class requests, communication/data/vendor interfaces (20) | ours | [dump] tested |
| src/br_ftab.c, inc/br_ftab.h | function table at 0x70004060: wrappers and entries 0, 2..5 (clock set-up) (9) | ours | [dump] tested |
| src/br_dacmd.c, inc/br_dacmd.h | download-agent and security commands: SEND_DA, JUMP_DA, JUMP_BL, SEND_CERT, SEND_AUTH, SEND_EPP, 0x88, 0xDA, 0xE3..0xE6, DA block list (15) | ours | [dump] tested |
| src/br_GFH_parser.c, inc/br_GFH.h | GFH section list ("MMM", FILE_INFO first, "EEEE" end): section search (3) | [hint] | [dump] tested |
| src/br_GFH_file_info.c | FILE_INFO, layout, area, block, certificate and AGBD section checks (6) | [hint] | [dump] tested |
| src/br_GFH_epp_param.c | EPP_PARAM section test and probe (2) | [hint] | [dump] tested |
| src/br_imgrange.c, inc/br_imgrange.h | image range list for the memory commands, scrub before a DA runs (3) | ours | [dump] tested |
| src/br_seccfg.c, inc/br_seccfg.h | security configuration bits (0xA01C0060/0130), key registers and control word (0xA0110000), reboot path (function table entry 7), crypto size checks, more configuration/control bits (45) | ours | [dump] tested |
| inc/br_sec.h (code in src/br_secflow.c) | security helpers: SBC/SLA/DAA flags, 0xA0710 lock, key tables, crypto call wrappers, boot set-up and ME ID derivation (26) | ours | [dump] tested |
| src/br_secsvc.c, inc/br_secsvc.h | signature service (table 0xFFF0BBCC): signature verify, cipher jobs and key ladder, hash job, image verify, hardware-key cipher (16) | ours | [dump] tested |
| src/br_secflow.c, inc/br_secflow.h | check flows of the security commands: certificate, auth record, challenge/response, DA blocks, 0x88 and EPP images, counter block 0xA0710200, RC record, hand-off set-up, kind-9 patch image, RC record and section-2 decryption checks (41) | ours | [dump] tested |
| inc/br_shared_flash_drv.h | boot-device descriptor (table 0xFFF0BDA4), progress callback, hand-over slot `g_brom_bdev_slot` | [hint] | [dump] |
| inc/br_header_block.h | header block (0x804 bytes), layout "BRLYT" entry, image record | [hint] | [dump] |
| inc/br_sd_flash_spi_nand.h | SPI-NAND types handed to the next stage: "NFIINFO" record, device context, ops table 0xFFF0B440 | [hint] | [dump] |
| src/br_sd_flash_spi_nand.c, inc/br_sd_flash_spi_nand.h | SPI-NAND boot device (type 8, controller 0xA0240000, ops table 0xFFF0B440): probe and record vote, bad blocks, page reads, header/image/load (41) | ours | [dump] tested (chip model) |
| src/br_sd_flash_msdc.c, inc/br_sd_flash_msdc_export_v1.h | SD boot device (type 9, controller 0xA0270000, ops table 0xFFF0B460): card set-up, block reads, clock tuning, header/image/load (54) | ours | [dump] tested (card model) |
| src/br_bootdev.c, inc/br_bootdev.h | boot from a device: device mask and list (0xFFF0BE24), device search and header read, layout scan, image records and their load, select (19) | ours | [dump] tested (drivers stubbed) |
| src/br_imgverify.c | checks of the loaded images (sections, signature type, key, signature), RC/certificate/AGBD hooks, boot levels, load loop, clock up/down, boot mode from the image (12) | ours | [dump] tested (security callees stubbed) |
| inc/br_bl_param.h | hand-over block at 0x70002040 as a structure (header block, 8 image records, flags) | [hint] | [dump] |
| src/sfnor.c, inc/sfnor.h | serial NOR boot device (type 1, controller 0xA0140000, flash window at 0): header/image/load, READ ID, pins (25); `brom_flashMapOn/Off` in src/br_main.c | ours | [dump] tested (chip model) |
| src/br_sha1.c, inc/br_sha1.h | SHA-1 (hash descriptor 0xFFF0BC34): start/run ops, init, update, pad, final, compression (ARM in ROM) (9) | ours | [dump] tested; matches hashlib |
| src/br_rsa.c, inc/br_rsa.h | RSA engine (descriptor 0xFFF0BC1C): 16-bit-limb big numbers, long division, Montgomery multiplication, modexp, block runner, start/run ops (22) | ours | [dump] tested; matches Python pow for 1024/2048 bits |
| src/br_clib.c, inc/br_clib.h | C library routines of the ROM (ADS 1.2 library names): `memcmp`, `srand`, `_rand_init`, `rand`, `__rt_memclr(_w)`, `__rt_memcpy(_w)`, `__rt_memset`, `__rt_sdiv`, `__rt_udiv`, `strcmp`, 64-bit helpers `_ll_*`, the signal path (`__rt_div0` .. `_sys_exit`, semihosting), `__call_via_r2` (25) | [dump] ADS 1.2 library object names (tools/match_lib.py) | [dump] tested; the ROM bytes match the ADS 1.2 library |
| tools/match_lib.py | optional byte match of the ROM library area against an ADS 1.2 installation (skips without it) | n/a | [dump] 1892 bytes identical |
| tools/build.py | build the reconstruction: ADS 1.2 when installed (armcc/tcc -O1, armlink, ADS library), else gcc | n/a | n/a |
| Makefile | shortcuts: build, test, test-gcc, match, match-asm, match-lib, progress, clean | n/a | n/a |
| COPYING | license of the reconstruction: WTFPL version 2 | n/a | n/a |
| tools/match_c.py | per-function byte match of the C with ADS 1.2 against the ROM; `--write` records docs/progress/match.json | n/a | n/a |
| src/br_des.c, inc/br_des.h | block cipher engine at 0xA01100BC (descriptor 0xFFF0BC44): start op, key loading, block loop (4); triple DES is a [guess] | ours | [dump] tested |
| src/bl_time_stamp_util.c (more) | `bl_getTimeStamp`, `bl_timeStampMark`, `bl_timeStampSetInfo` | [guess] (a `bl_time_stamp_id.h` exists in the original tree) | [dump] tested |
| src/drv_comm_bl.c | `bl_watchdogKick` | [guess] | [dump] tested |
| src/br_io.c, inc/br_io.h | transport layer: `brom_selectTransport`, byte/16/32-bit send and receive (big-endian), `brom_ioReadBuf` (XOR-16 checksum), `brom_ioWriteBuf`, I/O pointer block at 0x70004558 (11) | ours | [dump] tested |
| src/br_cmd.c, inc/br_cmd.h | download command loop `brom_commandLoop` and handlers: READ16/32, LEGACY_READ, WRITE16/32, GET_TARGET_CONFIG, GET_ME_ID, UART1_LOG_EN, SET_BAUD, 0xDD log; access checks; status codes 0x1D00..0x1D1D (11) | ours; command names from the public-domain host tool | [dump] tested (handlers stubbed in the loop test) |
| src/bl_BOOTARM.S | vectors, SRAM bank table, reset code (`brom_reset`) | [guess] | [dump] byte-identical (320 bytes) |
| src/br_timer.c, inc/br_timer.h | `bl_timerInit`, `bl_timerStart`, `bl_timerStop`; time conversions `bl_ticksToUs`, `bl_usToTicks`, `bl_ticksToMs`, busy waits `bl_delayUs`, `bl_delayMs` | ours | [dump] tested |
| src/bl_regioninit.S, inc/bl_regioninit.h | `bl_regionInit`, `bl_copyWords`, `bl_zeroWords` (assembly, as in the original tree's `bl_regioninit.s`) | [guess] | [dump] byte-identical (116 bytes) and differentially tested |
| src/armasm/bl_BOOTARM.s, src/armasm/bl_regioninit.s | armasm (RVCT) syntax copies of the two assembly files, for the optional `tests/match_asm_rvct.sh` | n/a | [dump] byte-identical with RVCT 3.1 armasm/armlink |
| src/br_mpu.c, inc/br_mpu.h | protection-controller routines (11 functions) and wrappers (15: `brom_mpuStart`, `brom_mpuProgramRegions`, ...) | ours (`MPU` is a [guess]) | [dump] tested; live read in docs/live_reads.md |
| src/br_main.c, inc/br_main.h | `brom_main`, `brom_haltIfMpuEnabled`, `brom_mpuCheck`, `brom_mpuIsEnabled` | ours | [dump] tested (incl. hang/return) |
| src/bl_time_stamp_util.c (more) | `bl_timeStampInit`, `bl_timeStampClear` ("TIME"/"STMP" hand-over block at 0x70004764) | [guess] | [dump] tested |
| src/br_hwcfg.c, inc/br_hwcfg.h | configuration bits (0xA01C0000/0020/0030/0038/0120/0130/0140, 0xA0700A00), boot configuration 0xA0110000, ready wait (21) | ours | [dump] tested; bit meanings [guess] |
| src/br_log.c, inc/br_log.h | boot log buffer and records, status words (12 functions) | ours | [dump] tested |
| src/br_boot.c, inc/br_boot.h | `brom_bootMain`, prelude, image check, failure path, hand-over, jump, device context slot (16) | ours | [dump] tested (callees stubbed) |
| src/br_retry.c, inc/br_retry.h | boot retry through a watchdog reset (8) | ours | [dump] tested |
| src/br_range.c, inc/br_range.h | memory range overlap checks (5) | ours | [dump] tested |
| src/br_bootimg.c, inc/br_bootimg.h | boot image information accessors (5) | ours | [dump] tested; record meaning [guess] |
| inc/drv_comm_bl.h | watchdog prototypes (`src/drv_comm_bl.c` now 5 functions) | [guess] | [dump] tested |
| inc/br_sw_types.h | types | [hint] | - |
| inc/br_regs.h | 0xA0xxxxxx registers | ours | [dump] |

## Testing
`tests/difftest.py` runs the original ROM functions in Unicorn next to the
reconstructed code (timer/UART mocked) and compares result, SRAM and UART
bytes. Needs your own `brom.bin`. See README.
