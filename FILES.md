# File plan

Original MediaTek file names are used as hints only. Evidence levels:
`[dump]` = behaviour confirmed against brom.bin (and differentially tested),
`[guess]` = name inferred, not yet supported by the dump.

| File | Contents | Name evidence | Behaviour evidence |
|---|---|---|---|
| src/bl_UART.c, inc/bl_UART_SW.h | `bl_uartPutChar` | [guess] | [dump] tested |
| src/bl_time_stamp_util.c, inc/bl_time_stamp_util.h | `bl_getTick`, `bl_isTimeout`, `bl_msToTicks` | [guess] | [dump] tested |
| src/usbdl_usb.c, inc/usbdl_usb.h | `usbdl_log_print`, `usbdl_hostWait`, state struct | [guess] | [dump] tested |
| inc/brom_types.h, inc/brom_regs.h | types, 0xA0xxxxxx registers | ours | [dump] |

## Testing
`tests/difftest.py` runs the original ROM functions in Unicorn next to the
reconstructed code (timer/UART mocked) and compares result, SRAM and UART
bytes. Needs your own `brom.bin`. See README.
