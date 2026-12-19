/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_time_stamp_util.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Prototypes and the time-stamp table layout.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BL_TIME_STAMP_UTIL_H__
#define __BL_TIME_STAMP_UTIL_H__

#include "br_sw_types.h"

extern kal_uint32 bl_getTick(void);
extern kal_bool   bl_isTimeout(kal_uint32 start, kal_uint32 duration);
extern kal_uint32 bl_msToTicks(kal_uint32 ms);

#define TS_MAX_ID          (45)
#define TS_MAGIC           (0x83B0CDF4)

typedef struct
{
   kal_uint8  id;                   /* +0x00, 0xFF = unused entry */
   kal_uint8  pad[3];
   kal_uint32 info[3];              /* +0x04 free-form data */
   kal_uint32 start;                /* +0x10 tick at begin */
   kal_uint32 end;                  /* +0x14 tick at end */
} ts_entry_t;

typedef struct
{
   kal_uint32 header;               /* table[0] is skipped */
   ts_entry_t entry[TS_MAX_ID];
} ts_table_t;

#define TS_SIG1            (0x454D4954)   /* "TIME" */
#define TS_SIG2            (0x504D5453)   /* "STMP" */

/* Control block fixed at 0x70004764, just past .bss, so it is NOT cleared at
 * reset: an earlier stage can leave a time-stamp table here. */
typedef struct
{
   kal_uint32  sig1;                /* 0x70004764 TS_SIG1 when handed over       */
   kal_uint32  sig2;                /* 0x70004768 TS_SIG2                        */
   ts_table_t *src_table;           /* 0x7000476C table supplied by the sender   */
   kal_uint8   mode;                /* 0x70004770 0..2, anything else becomes 2  */
   kal_uint8   pad[3];
   ts_table_t *table;               /* 0x70004774 table in use                   */
   kal_uint32  magic;               /* 0x70004778 TS_MAGIC when set up           */
} ts_ctrl_t;

#define TS_CTRL_ADDR       (0x70004764)
extern ts_ctrl_t g_ts_ctrl;                             /* TS_CTRL_ADDR */

extern void       bl_timeStampClear(ts_table_t *table);
extern void       bl_timeStampInit(void);
extern kal_uint32 bl_getTimeStamp(void);
extern void       bl_timeStampMark(kal_uint32 id, kal_int32 isEnd);
extern void       bl_timeStampSetInfo(kal_uint32 id, kal_uint32 a, kal_uint32 b, kal_uint32 c);
extern void       bl_timeStampConvert(void);
extern kal_uint32 bl_timeStampToUs(kal_uint32 ticks);
extern kal_uint32 bl_timeStampToMs(kal_uint32 ticks);

#endif /* __BL_TIME_STAMP_UTIL_H__ */
