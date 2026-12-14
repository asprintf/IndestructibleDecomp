/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Programming of the memory-region protection controller.
 *
 * Source:
 * -------
 *   ROM 0xFFF00340 .. 0xFFF0047B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "br_hwcfg.h"
#include "br_main.h"
#include "br_mpu.h"

/**********************************************************
Description : Write mode 3 to the mode register.
Input       : None
Output      : None
Assumptions : was sub_FFF00340 (0xFFF00340).
***********************************************************/
void brom_mpuSetMode3(void)
{
   DRV_WriteReg32(BROM_MPU_MODE, BROM_MPU_MODE_A);
}
/**********************************************************
Description : Write mode 0x13 to the mode register.
Input       : None
Output      : None
Assumptions : was sub_FFF00348 (0xFFF00348).
***********************************************************/
void brom_mpuSetMode13(void)
{
   DRV_WriteReg32(BROM_MPU_MODE, BROM_MPU_MODE_B);
}
/**********************************************************
Description : Zero the eight status words at +0x08..+0x24.
Input       : None
Output      : None
Assumptions : was sub_FFF00350 (0xFFF00350).
***********************************************************/
void brom_mpuClearStatus(void)
{
   DRV_WriteReg32(BROM_MPU_STATUS(0), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(1), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(2), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(3), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(4), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(5), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(6), 0);
   DRV_WriteReg32(BROM_MPU_STATUS(7), 0);
}
/**********************************************************
Description : Set start and end of a region (4 KB granularity).
Input       : index (< 16), start, size
Output      : 1 on success, 0 when index is out of range
Assumptions : was sub_FFF00366 (0xFFF00366).  The low 12 bits of each
              register are preserved; the end is (start + size) rounded
              down to 4 KB.
***********************************************************/
kal_int32 brom_mpuSetRegion(kal_uint32 index, kal_uint32 start, kal_uint32 size)
{
   kal_uint32 reg;

   if (index >= BROM_MPU_REGIONS)
   {
      return 0;
   }

   reg = DRV_Reg32(BROM_MPU_REGION_START(index));
   DRV_WriteReg32(BROM_MPU_REGION_START(index), (reg & 0xFFF) | ((start >> 12) << 12));

   reg = DRV_Reg32(BROM_MPU_REGION_END(index)) & 0xFFF;
   DRV_WriteReg32(BROM_MPU_REGION_END(index), reg | (((start + size) >> 12) << 12));

   return 1;
}
/**********************************************************
Description : Enable or disable a region (bit 8 of its start register and
              bit `index` of the mask register).
Input       : index (< 16, ignored otherwise), on
Output      : None
Assumptions : was sub_FFF0039E (0xFFF0039E).  The original returns 1 << index
              in r0 (or index when out of range); no caller uses it.
***********************************************************/
void brom_mpuEnableRegion(kal_uint32 index, kal_int32 on)
{
   kal_uint32 start_reg;
   kal_uint32 mask;

   if (index < BROM_MPU_REGIONS)
   {
      start_reg = DRV_Reg32(BROM_MPU_REGION_START(index)) & ~BROM_MPU_REGION_ON;
      mask = DRV_Reg32(BROM_MPU_MASK) & ~(1UL << index);

      if (0 != on)
      {
         start_reg |= BROM_MPU_REGION_ON;
         mask |= (1UL << index);
      }

      DRV_WriteReg32(BROM_MPU_REGION_START(index), start_reg);
      DRV_WriteReg32(BROM_MPU_MASK, mask);
   }
}
/**********************************************************
Description : Clear the mask and all 16 regions.
Input       : None
Output      : None
Assumptions : was sub_FFF003CC (0xFFF003CC).  Keeps only the low 8 bits of
              each start register and the low 12 bits of each end register.
***********************************************************/
void brom_mpuClearRegions(void)
{
   kal_uint32 i;

   DRV_WriteReg32(BROM_MPU_MASK, 0);

   for (i = 0; i < BROM_MPU_REGIONS; i++)
   {
      DRV_WriteReg32(BROM_MPU_REGION_START(i), DRV_Reg32(BROM_MPU_REGION_START(i)) & 0xFF);
      DRV_WriteReg32(BROM_MPU_REGION_END(i), DRV_Reg32(BROM_MPU_REGION_END(i)) & 0xFFF);
   }
}
/**********************************************************
Description : Disable, clear the status words and load control bits 8-9.
Input       : flags -- OR-ed into the control register after bits 8-9 are
              cleared; mode 3 is written when flags != 0
Output      : None
Assumptions : was sub_FFF003FA (0xFFF003FA).  Caller (sub_FFF0026E) passes 0x100.
***********************************************************/
void brom_mpuInit(kal_uint32 flags)
{
   kal_uint32 ctrl;

   DRV_WriteReg32(BROM_MPU_CTRL, DRV_Reg32(BROM_MPU_CTRL) & ~BROM_MPU_CTRL_ENABLE);
   brom_mpuClearStatus();

   ctrl = DRV_Reg32(BROM_MPU_CTRL);
   DRV_WriteReg32(BROM_MPU_CTRL, (ctrl & ~BROM_MPU_CTRL_FIELD) | flags);

   if (0 != flags)
   {
      brom_mpuSetMode3();
   }
}
/**********************************************************
Description : Is the controller enabled (bit 0 of the control register)?
Input       : None
Output      : KAL_TRUE when enabled
Assumptions : was sub_FFF00422 (0xFFF00422).
***********************************************************/
kal_bool brom_mpuIsEnabled(void)
{
   if (0 != (DRV_Reg32(BROM_MPU_CTRL) & 1))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}
/**********************************************************
Description : Turn the controller on when at least one region is enabled.
Input       : None
Output      : the new control value, or 0 when no region is enabled
Assumptions : was sub_FFF00432 (0xFFF00432).
***********************************************************/
kal_uint32 brom_mpuEnable(void)
{
   kal_uint32 r = 0;

   if (0 != DRV_Reg32(BROM_MPU_MASK))
   {
      r = 1;
   }

   if (0 != r)
   {
      r = DRV_Reg32(BROM_MPU_CTRL) | BROM_MPU_CTRL_ENABLE;
      DRV_WriteReg32(BROM_MPU_CTRL, r);
   }

   return r;
}
/**********************************************************
Description : Disable the controller and clear its status words.
Input       : mode -- 1 writes mode 0x13 first; 0 or 1 write mode 3 last
Output      : None
Assumptions : was sub_FFF0044C (0xFFF0044C).  Purpose [guess].
***********************************************************/
void brom_mpuReset(kal_int32 mode)
{
   if (1 == mode)
   {
      brom_mpuSetMode13();
   }

   DRV_WriteReg32(BROM_MPU_CTRL, DRV_Reg32(BROM_MPU_CTRL) & ~BROM_MPU_CTRL_ENABLE);
   brom_mpuClearStatus();

   if ((0 == mode) || (1 == mode))
   {
      brom_mpuSetMode3();
   }
}
