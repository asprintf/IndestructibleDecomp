# File plan

Original MediaTek file names are used as hints only. Evidence levels:
`[dump]` = behaviour confirmed against brom.bin (and differentially tested),
`[guess]` = name inferred, not yet supported by the dump.

| File | Contents | Name evidence | Behaviour evidence |
|---|---|---|---|
| src/bl_UART.c, inc/bl_UART_SW.h | `bl_uartPutChar` | [guess] | [dump] tested |
| src/bl_time_stamp_util.c, inc/bl_time_stamp_util.h | `bl_getTick`, `bl_isTimeout`, `bl_msToTicks` | [guess] | [dump] tested |
| src/usbdl_usb.c, inc/usbdl_usb.h | `usbdl_log_print`, `usbdl_hostWait`, state struct | [guess] | [dump] tested |
| src/usbdl_usb.c (more) | `usbdl_readBytes`, `usbdl_writeBytes` | [guess] | [dump] tested |
| src/bl_time_stamp_util.c (more) | `bl_getTimeStamp`, `bl_timeStampMark`, `bl_timeStampSetInfo` | [guess] (a `bl_time_stamp_id.h` exists in the original tree) | [dump] tested |
| src/drv_comm_bl.c | `bl_watchdogKick` | [guess] | [dump] tested |
| src/brom_io.c, inc/brom_io.h | `brom_sendWord32`, I/O pointer block at 0x70004558 | ours | [dump] tested |
| src/bl_BOOTARM.S | vectors, SRAM bank table, reset code (`brom_reset`) | [guess] | [dump] byte-identical (320 bytes) |
| src/brom_timer.c, inc/brom_timer.h | `bl_timerInit`, `bl_timerStart`, `bl_timerStop` | ours | [dump] tested |
| src/bl_regioninit.S, inc/bl_regioninit.h | `bl_regionInit`, `bl_copyWords`, `bl_zeroWords` (assembly, as in the original tree's `bl_regioninit.s`) | [guess] | [dump] byte-identical (116 bytes) and differentially tested |
| src/brom_mpu.c, inc/brom_mpu.h | protection-controller routines (11 functions) and wrappers (15: `brom_mpuStart`, `brom_mpuProgramRegions`, ...) | ours (`MPU` is a [guess]) | [dump] tested; live read in docs/live_reads.md |
| src/brom_main.c, inc/brom_main.h | `brom_main`, `brom_haltIfMpuEnabled`, `brom_mpuCheck`, `brom_mpuIsEnabled` | ours | [dump] tested (incl. hang/return) |
| src/bl_time_stamp_util.c (more) | `bl_timeStampInit`, `bl_timeStampClear` ("TIME"/"STMP" hand-over block at 0x70004764) | [guess] | [dump] tested |
| src/brom_hwcfg.c, inc/brom_hwcfg.h | `brom_hwCfgBit7`, `brom_hwCfgBit8`, `brom_getBootCfg` (0xA01C0120, 0xA0110000) | ours | [dump] tested; bit meanings [guess] |
| inc/brom_types.h, inc/brom_regs.h | types, 0xA0xxxxxx registers | ours | [dump] |

## Testing
`tests/difftest.py` runs the original ROM functions in Unicorn next to the
reconstructed code (timer/UART mocked) and compares result, SRAM and UART
bytes. Needs your own `brom.bin`. See README.
