/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_reboot.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   The reboot wait and small control-word helpers next to it.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_seccfg.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define BROM_REBOOT_WAIT_TICKS   (0x32DD)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Set control bit 8, then wait about 0x32DD timer ticks.
Input       : unused -- brom_reboot passes its own argument on (r0 kept)
Output      : None
Assumptions : the hardware resets
              the chip during the wait.
***********************************************************/
void brom_rebootWait(kal_uint32 unused)
{
   kal_uint32 start;

   (void)unused;

   brom_secCtlBit8(1);
   start = bl_getTick();

   while (!bl_isTimeout(start, BROM_REBOOT_WAIT_TICKS))
   {
   }
}
/**********************************************************
Description : Clear bit 8 of BROM_SECCTL.
Input       : None
Output      : None
Assumptions : ARM code in the ROM.
***********************************************************/
void brom_secCtlBit8Off(void)
{
   brom_secCtlBit8(0);
}
/**********************************************************
Description : Set bit 9 of BROM_SECCTL through brom_secCtlBit9.
Input       : None
Output      : None
Assumptions : ARM code in the ROM (a branch).
***********************************************************/
void brom_secCtlBit9b(void)
{
   brom_secCtlBit9();
}
/**********************************************************
Description : Empty function, called from the reset code right after
              bl_regionInit (ARM in the ROM).
Input       : None
Output      : None
Assumptions : a hook left
              empty in this ROM.
***********************************************************/
void brom_earlyInitHook(void)
{
}
