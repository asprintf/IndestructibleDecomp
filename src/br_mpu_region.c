/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu_region.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Programming and clearing of the protected regions from the region tables
 *   (g_brom_mpu_table_a / g_brom_mpu_table_b), and the protection check of an address.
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

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Program start/end of every region listed in the two SRAM
              tables: table A gives regions 0-7, table B regions 8-15.
Input       : None
Output      : None
Assumptions : This is the only caller of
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
***********************************************************/
void brom_mpuHookBefore(void)
{
}
/**********************************************************
Description : Empty hook called after the regions are disabled.
Input       : None
Output      : None
***********************************************************/
void brom_mpuHookAfter(void)
{
}
/**********************************************************
Description : In table B, clear the enable byte of the first entry whose
              start is 0 (by default the 4 MB region at address 0).
Input       : None
Output      : None
Assumptions : Stops at the end marker or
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
Assumptions : Table A feeds regions 0-7, table B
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
Description : Clean all L1 cache lines (first of two identical copies).
Input       : None
Output      : None
***********************************************************/
void brom_cacheCleanAllOpA(void)
{
   brom_cacheCleanAll();
}
/**********************************************************
Description : Clean and invalidate all L1 cache lines.
Input       : None
Output      : None
***********************************************************/
void brom_cacheCleanInvAll(void)
{
   brom_cacheCleanAll();
   brom_cacheInvAll();
}
/**********************************************************
Description : Clean all L1 cache lines (second of two identical copies).
Input       : None
Output      : None
***********************************************************/
void brom_cacheCleanAllOpB(void)
{
   brom_cacheCleanAll();
}
