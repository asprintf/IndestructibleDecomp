/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg_a0700.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Bit 5 of 0xA0700A00 and a constant.
 *
 * Source:
 * -------
 *   ROM 0xFFF064F8 .. 0xFFF0650F, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_hwcfg.h"

/**********************************************************
Description : Bit 5 of the half-word at 0xA0700A00.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF064F8 (0xFFF064F8).  Block unknown; used as
              the "cable" detection source of USB download [guess].
***********************************************************/
kal_uint32 brom_a0700Bit5(void)
{
   if (0 != (DRV_Reg16(0xA0700A00) & 0x20))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Constant 1.
Input       : None
Output      : 1
Assumptions : was sub_FFF06508 (0xFFF06508).
***********************************************************/
kal_uint32 brom_one(void)
{
   return 1;
}
