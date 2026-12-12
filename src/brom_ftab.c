/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_ftab.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Wrappers that call through the function table in .data (0x70004060,
 *   reached via the ROM word 0xFFF0B4E8).
 *
 * Source:
 * -------
 *   ROM 0xFFF0047C .. 0xFFF004C3
 *   File name: ours
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_types.h"
#include "brom_boot.h"
#include "brom_io.h"
#include "bl_UART_SW.h"
#include "usb_hw.h"
#include "usbdl_usb.h"

typedef kal_uint32 (*brom_ftab_fn0)(void);
typedef kal_uint32 (*brom_ftab_fn1)(kal_uint32 arg);

#define BROM_FTAB(n)             (g_brom_func_table->fn2_7[(n) - 2])

/**********************************************************
Description : UART input clock (entry 2 of the function table).
Input       : None
Output      : clock in Hz
Assumptions : was sub_FFF0047C (0xFFF0047C).
***********************************************************/
kal_uint32 brom_uartClock(void)
{
   return ((brom_ftab_fn0)BROM_FTAB(2))();
}

/**********************************************************
Description : Wait for the UART to drain, call entry 4 with `arg`, then
              program 115200 baud for the (new) UART clock.
Input       : arg -- passed to entry 4 (1 when USB comes up, 0 after)
Output      : the result of entry 4
Assumptions : was sub_FFF00488 (0xFFF00488).
***********************************************************/
kal_uint32 brom_uartReinit(kal_uint32 arg)
{
   kal_uint32 r;

   bl_uartWaitTxEmpty();
   r = ((brom_ftab_fn1)BROM_FTAB(4))(arg);
   bl_uartSetBaud(brom_uartClock(), 115200);
   return r;
}

/**********************************************************
Description : Call entry 3 of the function table.
Input       : None
Output      : its result
Assumptions : was sub_FFF004AC (0xFFF004AC).
***********************************************************/
kal_uint32 brom_ftabCall3(void)
{
   return ((brom_ftab_fn0)BROM_FTAB(3))();
}

/**********************************************************
Description : Call entry 5 of the function table.
Input       : arg
Output      : None
Assumptions : was sub_FFF004B8 (0xFFF004B8).  usbhw_power calls it with
              1 before and 0 after the USB block is used.
***********************************************************/
void brom_ftabCall5(kal_uint32 arg)
{
   ((brom_ftab_fn1)BROM_FTAB(5))(arg);
}
