/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sc.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Read-only security configuration bits (BROM_SECCFG_A, BROM_SECCFG_B).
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

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Constant 0.
Input       : None
Output      : 0
***********************************************************/
kal_uint32 brom_secZero(void)
{
   return 0;
}
/**********************************************************
Description : Read security configuration bits from BROM_SECCFG_A /
              BROM_SECCFG_B (and BROM_HWCFG_130 bit 10 for bad bootcfg).
Input       : None
Output      : the bit, 0 or 1 (brom_scKeyIdxA: 0..3)
***********************************************************/
kal_uint32 brom_scImgEnc(void)   { return (DRV_Reg32(BROM_SECCFG_A) >> 5) & 1; }
kal_uint32 brom_scSbc(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 1) & 1; }
kal_uint32 brom_scDaa(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 2) & 1; }
kal_uint32 brom_scSla(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 3) & 1; }
kal_uint32 brom_scBromCmdDis(void) { return (DRV_Reg32(BROM_SECCFG_A) >> 8) & 1; }
kal_uint32 brom_efuseAllowBadBootCfg(void) { return (DRV_Reg32(BROM_HWCFG_130) >> 10) & 1; }
kal_uint32 brom_scKeyIdxA(void)  { return DRV_Reg32(BROM_SECCFG_B) & 3; }
kal_uint32 brom_scKeyIdxB(void)  { return (DRV_Reg32(BROM_SECCFG_B) >> 7) & 1; }
/**********************************************************
Description : Constant 1.
Input       : None
Output      : 1
***********************************************************/
kal_uint32 brom_scOne(void)
{
   return 1;
}
/**********************************************************
Description : 1 when brom_scOne says so (always), else bit 6 of
              BROM_SECCFG_A (gates root-cert checking).
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_scRootCert(void)
{
   if (0 != brom_scOne())
   {
      return 1;
   }

   return (DRV_Reg32(BROM_SECCFG_A) >> 6) & 1;
}
/**********************************************************
Description : More configuration bits: field 9..13 and bit 0 (JTAG disable)
              of BROM_SECCFG_A, bit 5 of BROM_SECCFG_B, "bit 6 of
              BROM_SECCFG_B is clear", and bit 9 of BROM_SECCFG_B.
Input       : None
Output      : the bit, 0 or 1 (brom_scField9: 0..31);
              brom_scJtagDis sets BROM_HANDOFF_F_JTAG_DIS;
              brom_scClockBoostDis keeps brom_clockUp / brom_clockDown
              from touching the clock; brom_scEppVerify enforces EPP RSA
              verification.
***********************************************************/
kal_uint32 brom_scField9(void)   { return (DRV_Reg32(BROM_SECCFG_A) >> 9) & 0x1F; }
kal_uint32 brom_scJtagDis(void)  { return DRV_Reg32(BROM_SECCFG_A) & 1; }
kal_uint32 brom_scB5(void)       { return (DRV_Reg32(BROM_SECCFG_B) >> 5) & 1; }

kal_uint32 brom_scClockBoostDis(void)
{
   kal_uint32 bit = (DRV_Reg32(BROM_SECCFG_B) >> 6) & 1;
   kal_uint32 r = 1;

   if (0 != bit)
   {
      r = 0;
   }

   return r;
}

kal_uint32 brom_scEppVerify(void) { return (DRV_Reg32(BROM_SECCFG_B) >> 9) & 1; }
