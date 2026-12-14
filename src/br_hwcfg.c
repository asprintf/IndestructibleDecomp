/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Configuration register readers.  Bit 7 of 0xA01C0120 switches the
 *   memory protection wrappers off (see br_mpu.c); the boot configuration
 *   field at 0xA0110000 is checked by the boot prelude.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A940 .. 0xFFF0A9EB, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Set the request bit (bit 2) of 0xA01C0000.
Input       : None
Output      : None
Assumptions : was sub_FFF0A940 (0xFFF0A940).
***********************************************************/
void brom_hwCfgRequest(void)
{
   DRV_WriteReg32(BROM_HWCFG_BASE, DRV_Reg32(BROM_HWCFG_BASE) | 4);
}
/**********************************************************
Description : Ready bit (bit 0) of 0xA01C0000.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A94C (0xFFF0A94C).
***********************************************************/
kal_uint32 brom_hwCfgReady(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE) & 1;
}
/**********************************************************
Description : Bit 5 of 0xA01C0020.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A956 (0xFFF0A956).
***********************************************************/
kal_uint32 brom_hwCfgBit5(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 5) & 1;
}
/**********************************************************
Description : Bit 8 of 0xA01C0020: when set, the SD card is not tried as a
              boot device (brom_bdevMask).
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A960 (0xFFF0A960).
***********************************************************/
kal_uint32 brom_hwCfg20Bit8(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 8) & 1;
}
/**********************************************************
Description : Bit 9 of 0xA01C0020.  The SD boot device picks its ACMD41
              loop with it (src/br_sd_flash_msdc.c, msdc_opCond).
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A96A (0xFFF0A96A).
***********************************************************/
kal_uint32 brom_hwCfgBit9(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 9) & 1;
}
/**********************************************************
Description : Bit 6 of 0xA01C0020: when set, the SPI-NAND is not tried as
              a boot device (brom_bdevMask).
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A974 (0xFFF0A974).
***********************************************************/
kal_uint32 brom_hwCfg20Bit6(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 6) & 1;
}
/**********************************************************
Description : Bit 0 of 0xA01C0120.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A97E (0xFFF0A97E).  No caller in the ROM (not
              in IDA's function list either; found between its neighbours).
***********************************************************/
kal_uint32 brom_hwCfg120Bit0(void)
{
   return DRV_Reg32(BROM_HWCFG_120) & 1;
}
/**********************************************************
Description : 1 when bit 2 of 0xA01C0020 is clear.
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF0A988 (0xFFF0A988).  When it returns 1,
              usbdl_initState drops the "cable" detection source.
***********************************************************/
kal_uint32 brom_hwCfg20Bit2Clear(void)
{
   kal_uint32 bit = (DRV_Reg32(BROM_HWCFG_020) >> 2) & 1;

   return (0 == bit) ? 1 : 0;
}
/**********************************************************
Description : Bit 3 of 0xA01C0020.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A99A (0xFFF0A99A).
***********************************************************/
kal_uint32 brom_hwCfg20Bit3(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 3) & 1;
}
/**********************************************************
Description : Low half-word of 0xA01C0030.
Input       : None
Output      : 0 .. 0xFFFF
Assumptions : was sub_FFF0A9A4 (0xFFF0A9A4).
***********************************************************/
kal_uint32 brom_hwCfg30Lo16(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE + 0x30) & 0xFFFF;
}
/**********************************************************
Description : Low half-word of 0xA01C0038.
Input       : None
Output      : 0 .. 0xFFFF
Assumptions : was sub_FFF0A9AE (0xFFF0A9AE).
***********************************************************/
kal_uint32 brom_hwCfg38Lo16(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE + 0x38) & 0xFFFF;
}
/**********************************************************
Description : Copy the two words at 0xA01C0140 into out[0..1].
Input       : out
Output      : None
Assumptions : was sub_FFF0A9B8 (0xFFF0A9B8).  No direct caller in the ROM.
***********************************************************/
void brom_hwCfgRead140(kal_uint32 *out)
{
   kal_uint32 i;

   for (i = 0; i < 2; i++)
   {
      out[i] = DRV_Reg32(BROM_HWCFG_BASE + 0x140 + 4 * i);
   }
}
/**********************************************************
Description : Bit 7 of the configuration register 0xA01C0120.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A9D0 (0xFFF0A9D0).  When 1, every protection
              wrapper in br_mpu.c returns without doing anything.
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
