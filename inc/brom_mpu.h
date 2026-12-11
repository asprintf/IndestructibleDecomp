/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_mpu.h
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
 *   ROM 0xFFF0026E .. 0xFFF0047C
 *   File name: ours
 *   Layout: [dump]; live read in docs/live_reads.md
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_MPU_H__
#define __BROM_MPU_H__

#include "brom_types.h"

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

#define BROM_MPU_TABLE_A_ADDR   (0x70003F60)
#define BROM_MPU_TABLE_B_ADDR   (0x70003FC0)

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

#endif /* __BROM_MPU_H__ */
