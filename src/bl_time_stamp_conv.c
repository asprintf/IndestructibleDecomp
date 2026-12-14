/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_time_stamp_conv.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Time-stamp readout: the free-running counter and its conversion to us and ms.
 *
 * Source:
 * -------
 *   ROM 0xFFF006BC .. 0xFFF006D3, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_timer.h"

/**********************************************************
Description : Current time stamp.
Input       : None
Output      : counter value
Assumptions : was sub_FFF006BC (0xFFF006BC); plain wrapper of bl_getTick.
***********************************************************/
kal_uint32 bl_getTimeStamp(void)
{
   return bl_getTick();
}
/**********************************************************
Description : Counter ticks to microseconds (wrapper).
Input       : ticks
Output      : bl_ticksToUs(ticks)
Assumptions : was sub_FFF006C4 (0xFFF006C4).
***********************************************************/
kal_uint32 bl_timeStampToUs(kal_uint32 ticks)
{
   return bl_ticksToUs(ticks);
}
/**********************************************************
Description : Counter ticks to milliseconds (wrapper).
Input       : ticks
Output      : bl_ticksToMs(ticks)
Assumptions : was sub_FFF006CC (0xFFF006CC).
***********************************************************/
kal_uint32 bl_timeStampToMs(kal_uint32 ticks)
{
   return bl_ticksToMs(ticks);
}
