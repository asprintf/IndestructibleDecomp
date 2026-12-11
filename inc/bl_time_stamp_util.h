/*****************************************************************************
 * bl_time_stamp_util.h -- free-running counter helpers.  [guess] file name.
 *****************************************************************************/
#ifndef __BL_TIME_STAMP_UTIL_H__
#define __BL_TIME_STAMP_UTIL_H__

#include "brom_types.h"

extern kal_uint32 bl_getTick(void);                                   /* sub_FFF0AAF8 */
extern kal_bool   bl_isTimeout(kal_uint32 start, kal_uint32 duration);/* sub_FFF0AB04 */
extern kal_uint32 bl_msToTicks(kal_uint32 ms);                        /* sub_FFF0AB98 */

#endif /* __BL_TIME_STAMP_UTIL_H__ */
