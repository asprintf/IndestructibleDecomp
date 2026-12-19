/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_log_status.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Clearing of the status words.
 *
 *============================================================================
 ****************************************************************************/
#include "br_io.h"
#include "br_log.h"
#include "br_clib.h"

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* This object's data, at 0x7000453C in SRAM .
 * addresses */
kal_uint32 g_brom_status;                      /* 0x7000453C */
kal_uint32 g_brom_bdev_detail;                 /* 0x70004540 */

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Clear the status words.
Input       : which -- 0: both, 1: status, 2: the detail word, else nothing
Output      : None
***********************************************************/
void brom_clearStatus(kal_uint32 which)
{
   if (0 == which)
   {
      g_brom_status = 0;
      g_brom_bdev_detail = 0;
   }
   else if (1 == which)
   {
      g_brom_status = 0;
   }
   else if (2 == which)
   {
      g_brom_bdev_detail = 0;
   }
}
