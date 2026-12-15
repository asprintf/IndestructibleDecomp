/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_ftab_clock.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Function-table entries for the clock switch (entries 4 and 5).
 *
 * Source:
 * -------
 *   ROM 0xFFF004E0 .. 0xFFF00577, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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
   kal_uint32 ret = 0;
   kal_uint16 v;

   if (0 != on)
   {
      DRV_WriteReg16(BROM_CLK_A0170140, DRV_Reg16(BROM_CLK_A0170140) | 2);
      bl_delayUs(5);
      DRV_WriteReg16(BROM_CLK_A0170140, DRV_Reg16(BROM_CLK_A0170140) | 3);
      bl_delayUs(25);
      DRV_WriteReg16(BROM_CLK_A0170140, DRV_Reg16(BROM_CLK_A0170140) & ~2);
      bl_delayUs(150);
      v = DRV_Reg16(BROM_CLK_A0010108);
      v &= ~0x8000;
      v |= 0x8000;
      DRV_WriteReg16(BROM_CLK_A0010108, v);
      v = DRV_Reg16(BROM_CLK_A0010108);
      v &= ~0x11F8;
      v |= 0x1110;
      DRV_WriteReg16(BROM_CLK_A0010108, v);
   }
   else
   {
      v = DRV_Reg16(BROM_CLK_A0010108);
      v &= ~0x11F8;
      v |= 0x48;
      DRV_WriteReg16(BROM_CLK_A0010108, v);
      DRV_WriteReg16(BROM_CLK_A0010108, DRV_Reg16(BROM_CLK_A0010108) & ~0x8000);
      DRV_WriteReg16(BROM_CLK_A0170140, (DRV_Reg16(BROM_CLK_A0170140) >> 1) << 1);
      bl_delayUs(50);
   }

   return ret;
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
   if (0 != (DRV_Reg16(BROM_CLK_A0010108) & 0x1000))
   {
      return 1;
   }

   return 0;
}
