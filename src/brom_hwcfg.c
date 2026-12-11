/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_hwcfg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Configuration register readers.  Bit 7 of 0xA01C0120 switches the
 *   memory protection wrappers off (see brom_mpu.c); the boot configuration
 *   field at 0xA0110000 is checked by the boot prelude.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A9D0, 0xFFF0A9DA, 0xFFF0A9EC
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "brom_hwcfg.h"

/**********************************************************
Description : Bit 7 of the configuration register 0xA01C0120.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A9D0 (0xFFF0A9D0).  When 1, every protection
              wrapper in brom_mpu.c returns without doing anything.
***********************************************************/
kal_uint32 brom_hwCfgBit7(void)
{
   return (DRV_Reg32(BROM_HWCFG_120) >> 7) & 1;
}

/**********************************************************
Description : Bit 8 of the configuration register 0xA01C0120.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A9DA (0xFFF0A9DA).  Callers at 0xFFF09F6C and
              0xFFF0A580, not analysed yet.
***********************************************************/
kal_uint32 brom_hwCfgBit8(void)
{
   return (DRV_Reg32(BROM_HWCFG_120) >> 8) & 1;
}

/**********************************************************
Description : Read the 4-bit boot configuration field.
Input       : raw_ptr -- receives the raw field (0..15)
Output      : 1, 2 or 3 for raw 1, 2, 3; BROM_BOOTCFG_7 (4) for raw 7;
              BROM_BOOTCFG_INVALID (0xFF) otherwise
Assumptions : was sub_FFF0A9EC (0xFFF0A9EC).
***********************************************************/
kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr)
{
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
         return BROM_BOOTCFG_7;
      default:
         return BROM_BOOTCFG_INVALID;
   }
}
