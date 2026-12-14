/*****************************************************************************
 *
 * Filename:
 * ---------
 *   sfnor_power.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Serial NOR boot device: power on/off, busy wait and detection.
 *
 * Source:
 * -------
 *   ROM 0xFFF030AC .. 0xFFF03133, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_shared_flash_drv.h"
#include "sfnor.h"

#define SFNOR_POWER_US           (10000)

#define SFNOR_IDLE_MS            (1)

/**********************************************************
Description : Power on: 10 ms, pins, controller kick.
Input       : None
Output      : None
Assumptions : was sub_FFF030AC (0xFFF030AC).
***********************************************************/
void sfnor_powerOn(void)
{
   kal_uint32 dur = bl_usToTicks(SFNOR_POWER_US);

   while (0 == bl_isTimeout(0, dur))
   {
   }
   sfnor_pinSave();
   sfnorc_kick();
}
/**********************************************************
Description : Wait up to 1 ms for the controller to be idle.
Input       : None
Output      : 0 or SFNOR_ERR_BUSY
Assumptions : was sub_FFF030CC (0xFFF030CC).
***********************************************************/
kal_uint32 sfnor_waitIdle(void)
{
   kal_uint32 st = SFNOR_ERR_BUSY;
   kal_uint32 dur;
   kal_uint32 start;

   dur   = bl_msToTicks(SFNOR_IDLE_MS);
   start = bl_getTick();
   while (0 == bl_isTimeout(start, dur))
   {
      if (0 != sfnorc_isIdle())
      {
         st = 0;
         break;
      }
   }
   return st;
}
/**********************************************************
Description : Power off: wait for idle, restore the pins.
Input       : None
Output      : the wait status
Assumptions : was sub_FFF030FC (0xFFF030FC).
***********************************************************/
kal_uint32 sfnor_powerOff(void)
{
   kal_uint32 st;

   st = sfnor_waitIdle();
   sfnor_pinRestore();
   return st;
}
/**********************************************************
Description : Is a NOR there?  The first READ ID byte is neither 0x00 nor
              0xFF.
Input       : None
Output      : 1 found, 0 not
Assumptions : was sub_FFF0310C (0xFFF0310C).
***********************************************************/
kal_uint32 sfnor_detect(void)
{
   kal_uint8 id[4];

   sfnor_readId(id);
   if ((0 != id[0]) && (0xFF != id[0]))
   {
      return 1;
   }
   return 0;
}
