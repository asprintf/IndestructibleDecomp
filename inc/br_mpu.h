/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Memory-region protection controller (0xA0530000 / 0xA0540000).
 *   The name "MPU" is a [guess]; what the regions protect is not known.
 *
 * Source:
 * -------
 *   ROM 0xFFF0014E .. 0xFFF0047C
 *   File name: [guess]
 *   Layout: [dump]; live read in docs/live_reads.md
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
 * first entry whose start is 0xFFFFFFFF.  [dump] */
typedef struct
{
   kal_uint32 start;
   kal_uint32 size;
   kal_uint8  enable;
   kal_uint8  pad[3];
} brom_region_t;

/* Initialised data: bl_regionInit copies the tables from ROM 0xFFF0BF88 at
 * reset.  [dump] */
extern brom_region_t g_brom_mpu_table_a[BROM_MPU_TABLE_ENTRIES];   /* 0x70003F60 */
extern brom_region_t g_brom_mpu_table_b[BROM_MPU_TABLE_ENTRIES];   /* 0x70003FC0 */

/* Set once the region start/end registers have been programmed (first byte
 * of .bss).  [dump] sub_FFF0014E */
#define BROM_MPU_PROGRAMMED_ADDR (0x70004090)
extern kal_uint8 g_brom_mpu_programmed;        /* BROM_MPU_PROGRAMMED_ADDR */

extern kal_bool   brom_mpuIsEnabled(void);                                              /* sub_FFF00422 */
extern void       brom_mpuSetMode3(void);                                               /* sub_FFF00340 */
extern void       brom_mpuSetMode13(void);                                              /* sub_FFF00348 */
extern void       brom_mpuClearStatus(void);                                            /* sub_FFF00350 */
extern kal_int32  brom_mpuSetRegion(kal_uint32 index, kal_uint32 start, kal_uint32 size);/* sub_FFF00366 */
extern void       brom_mpuEnableRegion(kal_uint32 index, kal_int32 on);                 /* sub_FFF0039E */
extern void       brom_mpuClearRegions(void);                                           /* sub_FFF003CC */
extern void       brom_mpuInit(kal_uint32 flags);                                       /* sub_FFF003FA */
extern kal_uint32 brom_mpuEnable(void);                                                 /* sub_FFF00432 */
extern void       brom_mpuReset(kal_int32 mode);                                        /* sub_FFF0044C */
extern kal_uint32 brom_mpuSetupRegions(void);                                           /* sub_FFF0026E */

/* Wrappers; all except the mode helpers are skipped when brom_hwCfgBit7() != 0. */
extern void       brom_mpuStart(void);                 /* sub_FFF0014E */
extern void       brom_mpuStop(void);                  /* sub_FFF00172 */
extern kal_bool   brom_mpuIsActive(void);              /* sub_FFF00186 */
extern void       brom_mpuRestartOpenAddr0(void);      /* sub_FFF0019A */
extern void       brom_mpuModeBIfOn_1B2(void);         /* sub_FFF001B2 */
extern void       brom_mpuModeBAIfOn(void);            /* sub_FFF001CA */
extern void       brom_mpuModeBIfOn_1E2(void);         /* sub_FFF001E2 */
extern void       brom_mpuProgramRegions(void);        /* sub_FFF00200 */
extern void       brom_mpuHookBefore(void);            /* nullsub_1, 0xFFF00242 */
extern void       brom_mpuHookAfter(void);             /* nullsub_2, 0xFFF00244 */
extern void       brom_mpuUnprotectAddr0(void);        /* sub_FFF00246 */
extern void       brom_mpuDisableRegions(void);        /* sub_FFF002C4 */
extern void       brom_mpuModeB_31A(void);             /* sub_FFF0031A */
extern void       brom_mpuModeBA(void);                /* sub_FFF00322 */
extern void       brom_mpuModeB_32E(void);             /* sub_FFF0032E */

#endif /* __BR_MPU_H__ */
