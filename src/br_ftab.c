/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_ftab.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Wrappers that call through the function table in .data (0x70004060,
 *   reached via the ROM word 0xFFF0B4E8), and the table entries themselves:
 *   0 brom_ftNull, 1 brom_jump, 2 brom_ftUartClock, 3 brom_ftClockBit12,
 *   4 brom_ftClockSwitch, 5 brom_ftZero, 6 usbhw_power, 7 (crypto, ROM).
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_boot.h"
#include "br_io.h"
#include "bl_UART_SW.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb.h"
#include "br_regs.h"
#include "br_timer.h"
#include "br_ftab.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define BROM_FTAB(n)             (g_brom_func_table->fn2_7[(n) - 2])

/*****************************************************************************
 * Structure definitions
 *****************************************************************************/

typedef kal_uint32 (*brom_ftab_fn0)(void);

typedef kal_uint32 (*brom_ftab_fn1)(kal_uint32 arg);

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : UART input clock (entry 2 of the function table).
Input       : None
Output      : clock in Hz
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
***********************************************************/
kal_uint32 brom_ftabCall3(void)
{
   return ((brom_ftab_fn0)BROM_FTAB(3))();
}
/**********************************************************
Description : Call entry 5 of the function table.
Input       : arg
Output      : None
Assumptions : usbhw_power calls it with
              1 before and 0 after the USB block is used.
***********************************************************/
void brom_ftabCall5(kal_uint32 arg)
{
   ((brom_ftab_fn1)BROM_FTAB(5))(arg);
}
/**********************************************************
Description : Function table entry 2: UART input clock.
Input       : None
Output      : 26000000
Assumptions : Calls entry 3 first and
              returns 26 MHz whatever it says (both branches load the
              same constant).
***********************************************************/
kal_uint32 brom_ftUartClock(void)
{
   if (0 != brom_ftabCall3())
   {
      return 26000000;
   }

   return 26000000;
}
