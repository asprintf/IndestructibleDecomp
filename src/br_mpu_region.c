/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu_region.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Programming and clearing of the protected regions from the region tables
 *   (0x70003F60 / 0x70003FC0), and the protection check of an address.
 *
 * Source:
 * -------
 *   ROM 0xFFF00200 .. 0xFFF0033F, one object of the ROM (its literal pool, ARM/Thumb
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
#include "bl_time_stamp_util.h"
#include "br_boot.h"
#include "sfnor.h"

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

   entry = g_brom_mpu_table_a;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      brom_mpuSetRegion(i, entry->start, entry->size);
   }

   entry = g_brom_mpu_table_b;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      brom_mpuSetRegion(i + 8, entry->start, entry->size);
   }
}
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

   entry = g_brom_mpu_table_b;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      if (0 == entry->start)
      {
         entry->enable = 0;
         return;
      }
   }
}
/**********************************************************
Description : Wrapper of brom_mpuIsEnabled.
Input       : None
Output      : same as brom_mpuIsEnabled
Assumptions : was sub_FFF00266 (0xFFF00266).
***********************************************************/
kal_bool brom_mpuCheck(void)
{
   return brom_mpuIsEnabled();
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
   kal_int32 i;

   brom_mpuInit(BROM_MPU_REGION_ON);

   entry = g_brom_mpu_table_a;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i, 1);
      }
   }

   entry = g_brom_mpu_table_b;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i + 8, 1);
      }
   }

   return brom_mpuEnable();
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

   entry = g_brom_mpu_table_a;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i, 0);
      }
   }

   entry = g_brom_mpu_table_b;
   for (i = 0; (0xFFFFFFFF != entry->start) && (i < BROM_MPU_TABLE_ENTRIES); i++, entry++)
   {
      if (0 != entry->enable)
      {
         brom_mpuEnableRegion(i + 8, 0);
      }
   }

   brom_mpuInit(0);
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
