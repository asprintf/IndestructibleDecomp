/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_time_stamp_conv.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Time-stamp readout: the free-running counter and its conversion to us and ms.
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_timer.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Current time stamp.
Input       : None
Output      : counter value
Assumptions : plain wrapper of bl_getTick.
***********************************************************/
kal_uint32 bl_getTimeStamp(void)
{
   return bl_getTick();
}
/**********************************************************
Description : Counter ticks to microseconds (wrapper).
Input       : ticks
Output      : bl_ticksToUs(ticks)
***********************************************************/
kal_uint32 bl_timeStampToUs(kal_uint32 ticks)
{
   return bl_ticksToUs(ticks);
}
/**********************************************************
Description : Counter ticks to milliseconds (wrapper).
Input       : ticks
Output      : bl_ticksToMs(ticks)
***********************************************************/
kal_uint32 bl_timeStampToMs(kal_uint32 ticks)
{
   return bl_ticksToMs(ticks);
}
