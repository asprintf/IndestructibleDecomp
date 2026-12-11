/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_mpu.c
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
 *   ROM 0xFFF0026E, 0xFFF00340, 0xFFF00348, 0xFFF00350, 0xFFF00366,
 *       0xFFF0039E, 0xFFF003CC, 0xFFF003FA, 0xFFF00422, 0xFFF00432, 0xFFF0044C;
 *   wrappers 0xFFF0014E .. 0xFFF00264, 0xFFF002C4 .. 0xFFF00334
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "brom_hwcfg.h"
#include "brom_main.h"
#include "brom_mpu.h"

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
   kal_uint32 i;

   for (i = 0; i < 8; i++)
   {
      DRV_WriteReg32(BROM_MPU_STATUS(i), 0);
   }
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

   reg = DRV_Reg32(BROM_MPU_REGION_END(index));
   DRV_WriteReg32(BROM_MPU_REGION_END(index), (reg & 0xFFF) | (((start + size) >> 12) << 12));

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
Description : Turn the controller on when at least one region is enabled.
Input       : None
Output      : the new control value, or 0 when no region is enabled
Assumptions : was sub_FFF00432 (0xFFF00432).
***********************************************************/
kal_uint32 brom_mpuEnable(void)
{
   kal_uint32 ctrl;

   if (0 == DRV_Reg32(BROM_MPU_MASK))
   {
      return 0;
   }

   ctrl = DRV_Reg32(BROM_MPU_CTRL) | BROM_MPU_CTRL_ENABLE;
   DRV_WriteReg32(BROM_MPU_CTRL, ctrl);

   return ctrl;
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

/**********************************************************
Description : Enable the regions listed in the two SRAM tables, then
              switch the controller on.
Input       : None
Output      : result of brom_mpuEnable()
Assumptions : was sub_FFF0026E (0xFFF0026E).  Table A feeds regions 0-7, table B
              regions 8-15; a table ends at the first start == 0xFFFFFFFF or
              after 8 entries.  Only the enable byte is read here; the
              start/end registers are programmed by brom_mpuProgramRegions.
***********************************************************/
kal_uint32 brom_mpuSetupRegions(void)
{
   const brom_region_t *entry;
   kal_uint32 i;

   brom_mpuInit(BROM_MPU_REGION_ON);

   entry = (const brom_region_t *)BROM_MPU_TABLE_A_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i, 1);
      }
      entry++;
   }

   entry = (const brom_region_t *)BROM_MPU_TABLE_B_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i + 8, 1);
      }
      entry++;
   }

   return brom_mpuEnable();
}

/*****************************************************************************
 * Higher-level wrappers (ROM 0xFFF0014E .. 0xFFF00334).  Each one does nothing
 * when bit 7 of the configuration register 0xA01C0120 is set
 * (brom_hwCfgBit7), so that bit acts as a "protection off" switch. [dump]
 ****************************************************************************/

/**********************************************************
Description : Empty hook called before the regions are enabled.
Input       : None
Output      : None
Assumptions : was nullsub_1 (0xFFF00242).
***********************************************************/
void brom_mpuHookBefore(void)
{
}

/**********************************************************
Description : Empty hook called after the regions are disabled.
Input       : None
Output      : None
Assumptions : was nullsub_2 (0xFFF00244).
***********************************************************/
void brom_mpuHookAfter(void)
{
}

/**********************************************************
Description : Program start/end of every region listed in the two SRAM
              tables: table A gives regions 0-7, table B regions 8-15.
Input       : None
Output      : None
Assumptions : was sub_FFF00200 (0xFFF00200).  This is the only caller of
              brom_mpuSetRegion.  All regions are cleared first.
***********************************************************/
void brom_mpuProgramRegions(void)
{
   const brom_region_t *entry;
   kal_int32 i;

   brom_mpuClearRegions();

   entry = (const brom_region_t *)BROM_MPU_TABLE_A_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      brom_mpuSetRegion(i, entry->start, entry->size);
      entry++;
   }

   entry = (const brom_region_t *)BROM_MPU_TABLE_B_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      brom_mpuSetRegion(i + 8, entry->start, entry->size);
      entry++;
   }
}

/**********************************************************
Description : Turn the protection on: program the regions (first call
              only), then enable them.
Input       : None
Output      : None
Assumptions : was sub_FFF0014E (0xFFF0014E).  Last step of the boot prelude.
              The "programmed" flag is the first byte of .bss (0x70004090).
***********************************************************/
void brom_mpuStart(void)
{
   if (0 != brom_hwCfgBit7())
   {
      return;
   }

   if (0 == g_brom_mpu_programmed)
   {
      brom_mpuProgramRegions();
      g_brom_mpu_programmed = 1;
   }

   brom_mpuHookBefore();
   brom_mpuSetupRegions();
}

/**********************************************************
Description : Disable every region that its table marks as enabled and
              switch the controller off.
Input       : None
Output      : None
Assumptions : was sub_FFF002C4 (0xFFF002C4).
***********************************************************/
void brom_mpuDisableRegions(void)
{
   const brom_region_t *entry;
   kal_int32 i;

   brom_mpuReset(1);

   entry = (const brom_region_t *)BROM_MPU_TABLE_A_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i, 0);
      }
      entry++;
   }

   entry = (const brom_region_t *)BROM_MPU_TABLE_B_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i + 8, 0);
      }
      entry++;
   }

   brom_mpuInit(0);
}

/**********************************************************
Description : Turn the protection off.
Input       : None
Output      : None
Assumptions : was sub_FFF00172 (0xFFF00172).
***********************************************************/
void brom_mpuStop(void)
{
   if (0 != brom_hwCfgBit7())
   {
      return;
   }

   brom_mpuDisableRegions();
   brom_mpuHookAfter();
}

/**********************************************************
Description : Is the protection active?
Input       : None
Output      : KAL_FALSE when switched off by configuration, else
              brom_mpuCheck()
Assumptions : was sub_FFF00186 (0xFFF00186).
***********************************************************/
kal_bool brom_mpuIsActive(void)
{
   if (0 != brom_hwCfgBit7())
   {
      return KAL_FALSE;
   }

   return brom_mpuCheck();
}

/**********************************************************
Description : In table B, clear the enable byte of the first entry whose
              start is 0 (by default the 4 MB region at address 0).
Input       : None
Output      : None
Assumptions : was sub_FFF00246 (0xFFF00246).  Stops at the end marker or
              after 8 entries.  Table A is not searched.
***********************************************************/
void brom_mpuUnprotectAddr0(void)
{
   brom_region_t *entry;
   kal_int32 i;

   entry = (brom_region_t *)BROM_MPU_TABLE_B_ADDR;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++)
   {
      if (0 == entry->start)
      {
         entry->enable = 0;
         return;
      }
      entry++;
   }
}

/**********************************************************
Description : Restart the protection without the region at address 0.
Input       : None
Output      : None
Assumptions : was sub_FFF0019A (0xFFF0019A).  Called from the command loop
              area (0xFFF096CA).
***********************************************************/
void brom_mpuRestartOpenAddr0(void)
{
   if (0 != brom_hwCfgBit7())
   {
      return;
   }

   brom_mpuStop();
   brom_mpuUnprotectAddr0();
   brom_mpuStart();
}

/**********************************************************
Description : Write mode 0x13 (first of two identical copies).
Input       : None
Output      : None
Assumptions : was sub_FFF0031A (0xFFF0031A).
***********************************************************/
void brom_mpuModeB_31A(void)
{
   brom_mpuSetMode13();
}

/**********************************************************
Description : Write mode 0x13, then mode 3.
Input       : None
Output      : None
Assumptions : was sub_FFF00322 (0xFFF00322).
***********************************************************/
void brom_mpuModeBA(void)
{
   brom_mpuSetMode13();
   brom_mpuSetMode3();
}

/**********************************************************
Description : Write mode 0x13 (second of two identical copies).
Input       : None
Output      : None
Assumptions : was sub_FFF0032E (0xFFF0032E).
***********************************************************/
void brom_mpuModeB_32E(void)
{
   brom_mpuSetMode13();
}

/**********************************************************
Description : Mode 0x13 when the protection is on.
Input       : None
Output      : None
Assumptions : was sub_FFF001B2 (0xFFF001B2).
***********************************************************/
void brom_mpuModeBIfOn_1B2(void)
{
   if ((0 == brom_hwCfgBit7()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_mpuModeB_31A();
   }
}

/**********************************************************
Description : Mode 0x13 then 3 when the protection is on.
Input       : None
Output      : None
Assumptions : was sub_FFF001CA (0xFFF001CA).
***********************************************************/
void brom_mpuModeBAIfOn(void)
{
   if ((0 == brom_hwCfgBit7()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_mpuModeBA();
   }
}

/**********************************************************
Description : Mode 0x13 when the protection is on (second copy).
Input       : None
Output      : None
Assumptions : was sub_FFF001E2 (0xFFF001E2).
***********************************************************/
void brom_mpuModeBIfOn_1E2(void)
{
   if ((0 == brom_hwCfgBit7()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_mpuModeB_32E();
   }
}
