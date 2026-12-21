/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   L1 cache controller (CACHE_CON / CACHE_OP) and 16-region memory
 *   protection unit (MPU).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_MPU_H__
#define __BR_MPU_H__

#include "br_sw_types.h"

#define BROM_MPU_REGIONS        (16)
#define BROM_MPU_TABLE_ENTRIES  (8)

#define BROM_CACHE_OP_INV_ALL   (0x03)     /* MTKL1CACHE_InvalidAllCacheLines()   */
#define BROM_CACHE_OP_CLEAN_ALL (0x13)     /* MTKL1CACHE_CleanAllCacheLines()     */
#define BROM_MPU_CTRL_ENABLE    (0x0D)     /* OR-ed in by brom_mpuEnable          */
#define BROM_MPU_CTRL_FIELD     (0x300)    /* bits 8-9 set by brom_mpuInit        */
#define BROM_MPU_REGION_ON      (0x100)    /* bit 8 of a region start register    */

/* Region description copied into SRAM at reset: two tables of
 * eight 12-byte entries (g_brom_mpu_table_a, g_brom_mpu_table_b); a table ends at the
 * first entry whose start is 0xFFFFFFFF. */
typedef struct
{
   kal_uint32 start;
   kal_uint32 size;
   kal_uint8  enable;
   kal_uint8  pad[3];
} brom_region_t;

/* Initialised data: bl_regionInit copies the tables from the initialised data image at
 * reset. */
extern brom_region_t g_brom_mpu_table_a[BROM_MPU_TABLE_ENTRIES];
extern brom_region_t g_brom_mpu_table_b[BROM_MPU_TABLE_ENTRIES];

/* Set once the region start/end registers have been programmed (first byte
 * of .bss). */
extern kal_uint8 g_brom_mpu_programmed;

extern kal_bool   brom_mpuIsEnabled(void);
extern void       brom_cacheInvAll(void);
extern void       brom_cacheCleanAll(void);
extern void       brom_mpuClearStatus(void);
extern kal_int32  brom_mpuSetRegion(kal_uint32 index, kal_uint32 start, kal_uint32 size);
extern void       brom_mpuEnableRegion(kal_uint32 index, kal_int32 on);
extern void       brom_mpuClearRegions(void);
extern void       brom_mpuInit(kal_uint32 flags);
extern kal_uint32 brom_mpuEnable(void);
extern void       brom_mpuReset(kal_int32 mode);
extern kal_uint32 brom_mpuSetupRegions(void);

/* Wrappers; all except the mode helpers are skipped when brom_efuseDisCache() != 0. */
extern void       brom_mpuStart(void);
extern void       brom_mpuStop(void);
extern kal_bool   brom_mpuIsActive(void);
extern void       brom_mpuRestartOpenAddr0(void);
extern void       brom_cacheCleanIfOnA(void);
extern void       brom_cacheCleanInvIfOn(void);
extern void       brom_cacheCleanIfOnB(void);
extern void       brom_mpuProgramRegions(void);
extern void       brom_mpuHookBefore(void);
extern void       brom_mpuHookAfter(void);
extern void       brom_mpuUnprotectAddr0(void);
extern void       brom_mpuDisableRegions(void);
extern void       brom_cacheCleanAllOpA(void);
extern void       brom_cacheCleanInvAll(void);
extern void       brom_cacheCleanAllOpB(void);

#endif /* __BR_MPU_H__ */
