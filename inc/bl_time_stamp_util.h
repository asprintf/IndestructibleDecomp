/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_time_stamp_util.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Prototypes and the time-stamp table layout.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AAF8 .. 0xFFF0061C (see bl_time_stamp_util.c)
 *   File name: [guess]
 *   Layout: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BL_TIME_STAMP_UTIL_H__
#define __BL_TIME_STAMP_UTIL_H__

#include "brom_types.h"

extern kal_uint32 bl_getTick(void);                                   /* sub_FFF0AAF8 */
extern kal_bool   bl_isTimeout(kal_uint32 start, kal_uint32 duration);/* sub_FFF0AB04 */
extern kal_uint32 bl_msToTicks(kal_uint32 ms);                        /* sub_FFF0AB98 */


#define TS_MAX_ID          (45)
#define TS_MAGIC           (0x83B0CDF4)

typedef struct
{
   kal_uint8  id;                   /* +0x00, 0xFF = unused entry     [dump] */
   kal_uint8  pad[3];
   kal_uint32 info[3];              /* +0x04 free-form data           [dump] */
   kal_uint32 start;                /* +0x10 tick at begin            [dump] */
   kal_uint32 end;                  /* +0x14 tick at end              [dump] */
} ts_entry_t;

typedef struct
{
   kal_uint32 header;               /* table[0] is skipped            [dump] */
   ts_entry_t entry[TS_MAX_ID];
} ts_table_t;

/* Control block fixed at 0x70004764.  [dump] */
typedef struct
{
   kal_uint32  unk_00[4];
   ts_table_t *table;               /* 0x70004774 */
   kal_uint32  magic;               /* 0x70004778, TS_MAGIC when set up */
} ts_ctrl_t;

#define TS_CTRL_ADDR       (0x70004764)
#define g_ts_ctrl          (*(volatile ts_ctrl_t *)TS_CTRL_ADDR)

extern kal_uint32 bl_getTimeStamp(void);                              /* sub_FFF006BC */
extern void       bl_timeStampMark(kal_uint32 id, kal_int32 isEnd);   /* sub_FFF005EC */
extern void       bl_timeStampSetInfo(kal_uint32 id, kal_uint32 a, kal_uint32 b, kal_uint32 c); /* sub_FFF0061C */

#endif /* __BL_TIME_STAMP_UTIL_H__ */
