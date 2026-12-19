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
 *   Memory-region protection controller (0xA0530000 / 0xA0540000).
 *   The name "MPU" is a; what the regions protect is not known.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_MPU_H__
#define __BR_MPU_H__

#include "br_sw_types.h"

#define BROM_MPU_REGIONS        (16)
#define BROM_MPU_TABLE_ENTRIES  (8)

#define BROM_MPU_MODE_A         (0x03)
#define BROM_MPU_MODE_B         (0x13)
#define BROM_MPU_CTRL_ENABLE    (0x0D)     /* OR-ed in by brom_mpuEnable          */
#define BROM_MPU_CTRL_FIELD     (0x300)    /* bits 8-9 set by brom_mpuInit        */
#define BROM_MPU_REGION_ON      (0x100)    /* bit 8 of a region start register    */

/* Region description copied from ROM into SRAM at reset: two tables of
 * eight 12-byte entries at 0x70003F60 and 0x70003FC0; a table ends at the
 * first entry whose start is 0xFFFFFFFF. */
typedef struct
{
   kal_uint32 start;
   kal_uint32 size;
   kal_uint8  enable;
   kal_uint8  pad[3];
} brom_region_t;

/* Initialised data: bl_regionInit copies the tables from ROM 0xFFF0BF88 at
 * reset. */
extern brom_region_t g_brom_mpu_table_a[BROM_MPU_TABLE_ENTRIES];   /* 0x70003F60 */
extern brom_region_t g_brom_mpu_table_b[BROM_MPU_TABLE_ENTRIES];   /* 0x70003FC0 */

/* Set once the region start/end registers have been programmed (first byte
 * of .bss). */
#define BROM_MPU_PROGRAMMED_ADDR (0x70004090)
extern kal_uint8 g_brom_mpu_programmed;        /* BROM_MPU_PROGRAMMED_ADDR */

extern kal_bool   brom_mpuIsEnabled(void);
extern void       brom_mpuSetMode3(void);
extern void       brom_mpuSetMode13(void);
extern void       brom_mpuClearStatus(void);
extern kal_int32  brom_mpuSetRegion(kal_uint32 index, kal_uint32 start, kal_uint32 size);
extern void       brom_mpuEnableRegion(kal_uint32 index, kal_int32 on);
extern void       brom_mpuClearRegions(void);
extern void       brom_mpuInit(kal_uint32 flags);
extern kal_uint32 brom_mpuEnable(void);
extern void       brom_mpuReset(kal_int32 mode);
extern kal_uint32 brom_mpuSetupRegions(void);

/* Wrappers; all except the mode helpers are skipped when brom_hwCfgBit7() != 0. */
extern void       brom_mpuStart(void);
extern void       brom_mpuStop(void);
extern kal_bool   brom_mpuIsActive(void);
extern void       brom_mpuRestartOpenAddr0(void);
extern void       brom_mpuModeBIfOn_1B2(void);
extern void       brom_mpuModeBAIfOn(void);
extern void       brom_mpuModeBIfOn_1E2(void);
extern void       brom_mpuProgramRegions(void);
extern void       brom_mpuHookBefore(void);            /* nullsub_1, 0xFFF00242 */
extern void       brom_mpuHookAfter(void);             /* nullsub_2, 0xFFF00244 */
extern void       brom_mpuUnprotectAddr0(void);
extern void       brom_mpuDisableRegions(void);
extern void       brom_mpuModeB_31A(void);
extern void       brom_mpuModeBA(void);
extern void       brom_mpuModeB_32E(void);

#endif /* __BR_MPU_H__ */
