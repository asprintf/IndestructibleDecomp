/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_timer.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Control of the free-running counter read by bl_getTick(), time
 *   conversions and busy waits built on it.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AA98, 0xFFF0AABC, 0xFFF0AACC, 0xFFF0AB40 .. 0xFFF0AC2F (ARM)
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "brom_timer.h"
#include "bl_time_stamp_util.h"
#include "brom_clib.h"

/**********************************************************
Description : Start the counter.
Input       : mode -- 0 writes 1, anything else writes 3
Output      : None
Assumptions : was sub_FFF0AA98 (0xFFF0AA98).  Meaning of the bits unknown.
***********************************************************/
void bl_timerStart(kal_int32 mode)
{
   if (0 == mode)
   {
      DRV_WriteReg32(BROM_TIMER_CTRL, 1);
   }
   else
   {
      DRV_WriteReg32(BROM_TIMER_CTRL, 3);
   }
}

/**********************************************************
Description : Stop the counter.
Input       : None
Output      : None
Assumptions : was sub_FFF0AABC (0xFFF0AABC).
***********************************************************/
void bl_timerStop(void)
{
   DRV_WriteReg32(BROM_TIMER_CTRL, 0);
}

/**********************************************************
Description : Empty function (ARM in the ROM); bl_timerInit calls it with 1.
Input       : arg -- ignored
Output      : None
Assumptions : was brom_nullsub_AA94 (0xFFF0AA94).
***********************************************************/
void brom_nullsub_AA94(kal_int32 arg)
{
   (void)arg;
}

/**********************************************************
Description : Reset the counter and restart it when `enable` is set.
Input       : enable -- reset code calls this with 1
Output      : None
Assumptions : was sub_FFF0AACC (0xFFF0AACC).  The original first calls the
              empty brom_nullsub_AA94 with r0 = 1; kept here.
***********************************************************/
void bl_timerInit(kal_int32 enable)
{
   brom_nullsub_AA94(1);
   bl_timerStop();

   if (0 != enable)
   {
      bl_timerStart(0);
   }
}

/**********************************************************
Description : Counter ticks to microseconds, rounded up.
Input       : ticks
Output      : (ticks + 25) / 26
Assumptions : was sub_FFF0AB40 (0xFFF0AB40).  ARM code in the ROM.
***********************************************************/
kal_uint32 bl_ticksToUs(kal_uint32 ticks)
{
   return BROM_UDIV(26, ticks + 25);
}

/**********************************************************
Description : Microseconds to counter ticks (~26.042 per us), rounded up.
Input       : us
Output      : 26 * us + (42 * us + 999) / 1000, or 0x9D49518 when
              us >= 0x9D49518
Assumptions : was sub_FFF0AB4C (0xFFF0AB4C).  ARM code.  Like
              bl_msToTicks, large inputs return the limit itself (the
              original returns the register holding the comparison).
***********************************************************/
kal_uint32 bl_usToTicks(kal_uint32 us)
{
   if (us >= 0x9D49518)
   {
      return 0x9D49518;
   }

   return BROM_UDIV(1000, 2 * (21 * us) + 999) + 2 * (13 * us);
}

/**********************************************************
Description : Counter ticks to milliseconds, rounded up.
Input       : ticks
Output      : (ticks + 26040) / 26041
Assumptions : was sub_FFF0AB88 (0xFFF0AB88).  ARM code.
***********************************************************/
kal_uint32 bl_ticksToMs(kal_uint32 ticks)
{
   return BROM_UDIV(26041, ticks + 26040);
}

/**********************************************************
Description : Busy-wait for a number of microseconds.
Input       : us
Output      : None
Assumptions : was sub_FFF0ABD8 (0xFFF0ABD8).  ARM code.
***********************************************************/
void bl_delayUs(kal_uint32 us)
{
   kal_uint32 ticks = bl_usToTicks(us);
   kal_uint32 start = bl_getTick();

   while (KAL_FALSE == bl_isTimeout(start, ticks))
   {
   }
}

/**********************************************************
Description : Busy-wait for a number of milliseconds.
Input       : ms
Output      : None
Assumptions : was sub_FFF0AC04 (0xFFF0AC04).  ARM code.
***********************************************************/
void bl_delayMs(kal_uint32 ms)
{
   kal_uint32 ticks = bl_msToTicks(ms);
   kal_uint32 start = bl_getTick();

   while (KAL_FALSE == bl_isTimeout(start, ticks))
   {
   }
}
