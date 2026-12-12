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
 *   reached via the ROM word 0xFFF0B4E8), and the table entries themselves:
 *   0 brom_ftNull, 1 brom_jump, 2 brom_ftUartClock, 3 brom_ftClockBit12,
 *   4 brom_ftClockSwitch, 5 brom_ftZero, 6 usbhw_power, 7 (crypto, ROM).
 *
 * Source:
 * -------
 *   ROM 0xFFF0047C .. 0xFFF00567, 0xFFF0A60E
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
#include "brom_regs.h"
#include "brom_timer.h"
#include "brom_ftab.h"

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

/**********************************************************
Description : Function table entry 0 (empty).
Input       : None
Output      : None
Assumptions : was nullsub_21 (0xFFF0A60E).
***********************************************************/
void brom_ftNull(void)
{
}

/**********************************************************
Description : Function table entry 2: UART input clock.
Input       : None
Output      : 26000000
Assumptions : was sub_FFF004C4 (0xFFF004C4).  Calls entry 3 first and
              returns 26 MHz whatever it says (both branches load the
              same constant).
***********************************************************/
kal_uint32 brom_ftUartClock(void)
{
   (void)brom_ftabCall3();
   return 26000000;
}

/**********************************************************
Description : Function table entry 4: switch the clock set-up for USB
              (on) or back (off).
Input       : on
Output      : 0
Assumptions : was sub_FFF004E0 (0xFFF004E0).  Half-word accesses to
              0xA0170140 and 0xA0010108; the meaning of the bits is
              unknown [guess: PLL / clock source].
***********************************************************/
kal_uint32 brom_ftClockSwitch(kal_uint32 on)
{
   if (0 != on)
   {
      DRV_WriteReg16(BROM_CLK_A0170140, DRV_Reg16(BROM_CLK_A0170140) | 2);
      bl_delayUs(5);
      DRV_WriteReg16(BROM_CLK_A0170140, DRV_Reg16(BROM_CLK_A0170140) | 3);
      bl_delayUs(25);
      DRV_WriteReg16(BROM_CLK_A0170140, DRV_Reg16(BROM_CLK_A0170140) & ~2);
      bl_delayUs(150);
      DRV_WriteReg16(BROM_CLK_A0010108, (DRV_Reg16(BROM_CLK_A0010108) & ~0x8000) | 0x8000);
      DRV_WriteReg16(BROM_CLK_A0010108, (DRV_Reg16(BROM_CLK_A0010108) & 0xEE07) | 0x1110);
   }
   else
   {
      DRV_WriteReg16(BROM_CLK_A0010108, (DRV_Reg16(BROM_CLK_A0010108) & 0xEE07) | 0x48);
      DRV_WriteReg16(BROM_CLK_A0010108, DRV_Reg16(BROM_CLK_A0010108) & ~0x8000);
      DRV_WriteReg16(BROM_CLK_A0170140, (DRV_Reg16(BROM_CLK_A0170140) >> 1) << 1);
      bl_delayUs(50);
   }

   return 0;
}

/**********************************************************
Description : Function table entry 5 (returns 0).
Input       : arg -- ignored
Output      : 0
Assumptions : was sub_FFF00554 (0xFFF00554).
***********************************************************/
kal_uint32 brom_ftZero(kal_uint32 arg)
{
   (void)arg;
   return 0;
}

/**********************************************************
Description : Function table entry 3: bit 12 of the half-word at
              0xA0010108.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF00558 (0xFFF00558).
***********************************************************/
kal_uint32 brom_ftClockBit12(void)
{
   return (0 != (DRV_Reg16(BROM_CLK_A0010108) & 0x1000)) ? 1 : 0;
}
