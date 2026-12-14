/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sc.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Read-only security configuration bits (0xA01C0060, 0xA01C0130).
 *
 * Source:
 * -------
 *   ROM 0xFFF065E0 .. 0xFFF0669B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_boot.h"
#include "br_log.h"
#include "usbdl_usb_drv.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "br_secflow.h"
#include "br_cmd.h"
#include "bl_time_stamp_util.h"
#include "br_mpu.h"
#include "br_timer.h"
#include "br_hwcfg.h"

/**********************************************************
Description : Constant 0.
Input       : None
Output      : 0
Assumptions : was sub_FFF065E0 (0xFFF065E0).
***********************************************************/
kal_uint32 brom_secZero(void)
{
   return 0;
}
/**********************************************************
Description : Configuration bits.  Each returns one bit (or field) of
              BROM_SECCFG_A / BROM_SECCFG_B.
Input       : None
Output      : the bit, 0 or 1 (brom_scKeyIdxA: 0..3, brom_scField9: 0..31)
Assumptions : was sub_FFF065E4 (0xFFF065E4), was sub_FFF065EE (0xFFF065EE),
              was sub_FFF065F8 (0xFFF065F8), was sub_FFF06602 (0xFFF06602),
              was sub_FFF06622 (0xFFF06622), was sub_FFF0662E (0xFFF0662E),
              was sub_FFF06656 (0xFFF06656), was sub_FFF0666A (0xFFF0666A),
              was sub_FFF0668A (0xFFF0668A).
***********************************************************/
kal_uint32 brom_scBit5(void)     { return (DRV_Reg32(BROM_SECCFG_A) >> 5) & 1; }
kal_uint32 brom_scSbc(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 1) & 1; }
kal_uint32 brom_scDaa(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 2) & 1; }
kal_uint32 brom_scSla(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 3) & 1; }
kal_uint32 brom_scKeyIdxA(void)  { return DRV_Reg32(BROM_SECCFG_B) & 3; }
kal_uint32 brom_scKeyIdxB(void)  { return (DRV_Reg32(BROM_SECCFG_B) >> 7) & 1; }
kal_uint32 brom_scField9(void)   { return (DRV_Reg32(BROM_SECCFG_A) >> 9) & 0x1F; }
kal_uint32 brom_scB5(void)       { return (DRV_Reg32(BROM_SECCFG_B) >> 5) & 1; }
kal_uint32 brom_scB9(void)       { return (DRV_Reg32(BROM_SECCFG_B) >> 9) & 1; }
/**********************************************************
Description : More configuration bits: bit 8 and bit 0 of BROM_SECCFG_A,
              and "bit 6 of BROM_SECCFG_B is clear".
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0660C (0xFFF0660C), was sub_FFF06660 (0xFFF06660),
              was sub_FFF06676 (0xFFF06676).  brom_scBit8 makes
              brom_bootModeFromImage skip the host checks; brom_scBit0
              sets hand-over flag 8; brom_scB6Clear keeps brom_clockUp /
              brom_clockDown from touching the clock.  [dump]
***********************************************************/
kal_uint32 brom_scBit8(void)     { return (DRV_Reg32(BROM_SECCFG_A) >> 8) & 1; }
kal_uint32 brom_scBit0(void)     { return DRV_Reg32(BROM_SECCFG_A) & 1; }

kal_uint32 brom_scB6Clear(void)
{
   kal_uint32 bit = (DRV_Reg32(BROM_SECCFG_B) >> 6) & 1;
   kal_uint32 r = 1;

   if (0 != bit)
   {
      r = 0;
   }

   return r;
}
/**********************************************************
Description : Bit 10 of 0xA01C0130.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF06616 (0xFFF06616).  When it is 0, an invalid boot
              configuration halts the boot (brom_bootPrelude).
***********************************************************/
kal_uint32 brom_hwCfg130Bit10(void)
{
   return (DRV_Reg32(BROM_HWCFG_130) >> 10) & 1;
}
/**********************************************************
Description : Constant 1.
Input       : None
Output      : 1
Assumptions : was sub_FFF0663A (0xFFF0663A).  Probably a compile-time
              switch turned into a function.  [guess]
***********************************************************/
kal_uint32 brom_scOne(void)
{
   return 1;
}
/**********************************************************
Description : 1 when brom_scOne says so (always), else bit 6 of
              BROM_SECCFG_A.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0663E (0xFFF0663E).
***********************************************************/
kal_uint32 brom_scBit6(void)
{
   if (0 != brom_scOne())
   {
      return 1;
   }

   return (DRV_Reg32(BROM_SECCFG_A) >> 6) & 1;
}
