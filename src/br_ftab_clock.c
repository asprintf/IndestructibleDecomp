/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_ftab_clock.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Function-table entries for the clock switch (entries 4 and 5).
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
 * Code
 *****************************************************************************/

/**********************************************************
Description : Function table entry 4: switch the clock set-up for USB
              (on) or back (off).
Input       : on
Output      : 0
***********************************************************/
kal_uint32 brom_ftClockSwitch(kal_uint32 on)
{
   kal_uint32 ret = 0;
   kal_uint16 v;

   if (0 != on)
   {
      DRV_WriteReg16(PLL_CLK_CON, DRV_Reg16(PLL_CLK_CON) | 2);
      bl_delayUs(5);
      DRV_WriteReg16(PLL_CLK_CON, DRV_Reg16(PLL_CLK_CON) | 3);
      bl_delayUs(25);
      DRV_WriteReg16(PLL_CLK_CON, DRV_Reg16(PLL_CLK_CON) & ~2);
      bl_delayUs(150);
      v = DRV_Reg16(CONFIG_CLK_CON);
      v &= ~0x8000;
      v |= 0x8000;
      DRV_WriteReg16(CONFIG_CLK_CON, v);
      v = DRV_Reg16(CONFIG_CLK_CON);
      v &= ~0x11F8;
      v |= 0x1110;
      DRV_WriteReg16(CONFIG_CLK_CON, v);
   }
   else
   {
      v = DRV_Reg16(CONFIG_CLK_CON);
      v &= ~0x11F8;
      v |= 0x48;
      DRV_WriteReg16(CONFIG_CLK_CON, v);
      DRV_WriteReg16(CONFIG_CLK_CON, DRV_Reg16(CONFIG_CLK_CON) & ~0x8000);
      DRV_WriteReg16(PLL_CLK_CON, (DRV_Reg16(PLL_CLK_CON) >> 1) << 1);
      bl_delayUs(50);
   }

   return ret;
}
/**********************************************************
Description : Function table entry 5 (returns 0).
Input       : arg -- ignored
Output      : 0
***********************************************************/
kal_uint32 brom_ftZero(kal_uint32 arg)
{
   (void)arg;
   return 0;
}
/**********************************************************
Description : Function table entry 3: test whether the high-speed clock
              switch (bit 12 of CONFIG_CLK_CON) is active.
Input       : None
Output      : 1 when high-speed clock is active, else 0
***********************************************************/
kal_uint32 brom_ftClockIsHigh(void)
{
   if (0 != (DRV_Reg16(CONFIG_CLK_CON) & 0x1000))
   {
      return 1;
   }

   return 0;
}
