/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootcfg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot configuration read.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A9EC .. 0xFFF0AA1F, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Read the 4-bit boot configuration field.
Input       : raw_ptr -- receives the raw field (0..15)
Output      : 1, 2 or 3 for raw 1, 2, 3; BROM_BOOTCFG_7 (4) for raw 7;
              BROM_BOOTCFG_INVALID (0xFF) otherwise
Assumptions : was sub_FFF0A9EC (0xFFF0A9EC).
***********************************************************/
kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr)
{
   kal_uint32 result = BROM_BOOTCFG_INVALID;
   kal_uint32 raw;

   raw = DRV_Reg32(BROM_BOOTCFG) & 0xF;
   *raw_ptr = raw;

   switch (raw)
   {
      case 1:
         return 1;
      case 2:
         return 2;
      case 3:
         return 3;
      case 7:
         result = BROM_BOOTCFG_7;
         break;
   }

   return result;
}
