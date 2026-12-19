/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_main.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Start of the BROM C code: halt if the memory protection is already on,
 *   time-stamp hand-over, log transport, then the boot logic.  Also the
 *   switch of the serial flash window at address 0 (src/sfnor.c).
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_mpu.h"
#include "br_boot.h"
#include "br_main.h"
#include "br_io.h"
#include "sfnor.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : C entry point called from the reset code.
Input       : None
Output      : None; in practice never returns
Assumptions : Sequence: gate, time-stamp
              hand-over, select the UART as transport (mode 0), run the
              boot logic.
***********************************************************/
void brom_main(void)
{
   brom_haltIfMpuEnabled();
   bl_timeStampInit();
   brom_selectTransport(0);
   brom_bootMain();
}
