/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Configuration register readers.  Bit 7 of BROM_HWCFG_120 switches the
 *   memory protection wrappers off (see br_mpu.c); the boot configuration
 *   field in BROM_BOOTCFG is checked by the boot prelude.
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_hwcfg.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Set the request bit (bit 2) of BROM_HWCFG_BASE.
Input       : None
Output      : None
***********************************************************/
void brom_efuseReqLoad(void)
{
   DRV_WriteReg32(BROM_HWCFG_BASE, DRV_Reg32(BROM_HWCFG_BASE) | 4);
}
/**********************************************************
Description : Ready bit (bit 0) of BROM_HWCFG_BASE.
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_efuseIsReady(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE) & 1;
}
/**********************************************************
Description : Bit 5 of BROM_HWCFG_020.
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_efuseDisNorBoot(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 5) & 1;
}
/**********************************************************
Description : Bit 8 of BROM_HWCFG_020: when set, the SD card is not tried as a
              boot device (brom_bdevMask).
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_efuseDisSdBoot(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 8) & 1;
}
/**********************************************************
Description : Bit 9 of BROM_HWCFG_020.  The SD boot device picks its ACMD41
              loop with it (src/br_sd_flash_msdc.c, msdc_opCond).
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_efuseSdOpCondMode(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 9) & 1;
}
/**********************************************************
Description : Bit 6 of BROM_HWCFG_020: when set, the SPI-NAND is not tried as
              a boot device (brom_bdevMask).
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_efuseDisSpiNandBoot(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 6) & 1;
}
/**********************************************************
Description : Bit 0 of BROM_HWCFG_120.
Input       : None
Output      : 0 or 1
Assumptions : No caller.
***********************************************************/
kal_uint32 brom_efuse120Bit0(void)
{
   return DRV_Reg32(BROM_HWCFG_120) & 1;
}
/**********************************************************
Description : 1 when bit 2 of BROM_HWCFG_020 is clear.
Input       : None
Output      : 1 or 0
Assumptions : When it returns 1,
              usbdl_initState drops the "cable" detection source.
***********************************************************/
kal_uint32 brom_efuseNoUsbdlCable(void)
{
   kal_uint32 bit = (DRV_Reg32(BROM_HWCFG_020) >> 2) & 1;

   return (0 == bit) ? 1 : 0;
}
/**********************************************************
Description : Bit 3 of BROM_HWCFG_020.
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_efuseComModeInv(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 3) & 1;
}
/**********************************************************
Description : Low half-word of BROM_HWCFG_BASE + 0x30.
Input       : None
Output      : 0 .. 0xFFFF
***********************************************************/
kal_uint32 brom_efuseGetUsbPid(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE + 0x30) & 0xFFFF;
}
/**********************************************************
Description : Low half-word of BROM_HWCFG_BASE + 0x38.
Input       : None
Output      : 0 .. 0xFFFF
***********************************************************/
kal_uint32 brom_efuseGetUsbVid(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE + 0x38) & 0xFFFF;
}
/**********************************************************
Description : Copy the two words at BROM_HWCFG_BASE + 0x140 into out[0..1].
Input       : out
Output      : None
Assumptions : No direct caller.
***********************************************************/
void brom_efuseRead140(kal_uint32 *out)
{
   kal_uint32 i;

   for (i = 0; i < 2; i++)
   {
      out[i] = DRV_Reg32(BROM_HWCFG_BASE + 0x140 + 4 * i);
   }
}
/**********************************************************
Description : Bit 7 of the configuration register BROM_HWCFG_120.
Input       : None
Output      : 0 or 1
Assumptions : When 1, every protection
              wrapper in br_mpu.c returns without doing anything.
***********************************************************/
kal_uint32 brom_efuseDisCache(void)
{
   return (DRV_Reg32(BROM_HWCFG_120) >> 7) & 1;
}
/**********************************************************
Description : Bit 8 of the configuration register BROM_HWCFG_120.
Input       : None
Output      : 0 or 1
Assumptions : The callers (in brom_bdevOpen and
              brom_bootNextLevel) are not analysed yet.
***********************************************************/
kal_uint32 brom_efuseDisBootLevel(void)
{
   return (DRV_Reg32(BROM_HWCFG_120) >> 8) & 1;
}
