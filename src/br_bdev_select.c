/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bdev_select.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot-device selection mask and select.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A81C .. 0xFFF0A877, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_hwcfg.h"
#include "br_range.h"
#include "br_imgrange.h"
#include "br_secflow.h"
#include "br_dacmd.h"
#include "br_clib.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

/**********************************************************
Description : Set the device mask and the device list.
Input       : None
Output      : None
Assumptions : was sub_FFF0A81C (0xFFF0A81C).
***********************************************************/
void brom_bdevSetupMask(void)
{
   g_brom_bdevsel.mask = (kal_uint16)brom_bdevMask();
   g_brom_bdevsel.list = brom_bdevList();
}
/**********************************************************
Description : Whether a device type is in the mask.
Input       : type
Output      : KAL_TRUE / KAL_FALSE
Assumptions : was sub_FFF0A82E (0xFFF0A82E).
***********************************************************/
kal_bool brom_bdevAllowed(kal_uint32 type)
{
   kal_bool ok = KAL_TRUE;

   if (0 == ((ok << type) & g_brom_bdevsel.mask))
   {
      ok = KAL_FALSE;
   }

   return ok;
}
/**********************************************************
Description : A driver reports the device type it found: remember it and
              reduce the mask to that type's list entry.
Input       : type
Output      : None
Assumptions : was sub_FFF0A842 (0xFFF0A842).  Called by the header reads
              of the three drivers.
***********************************************************/
void brom_bdevSelect(kal_uint32 type)
{
   kal_uint32 i;
   const brom_bdev_sel_t *list;

   g_brom_bdev_type = (kal_uint8)type;

   for (i = 0; BROM_BDEV_END != g_brom_bdevsel.list[i].type; i++)
   {
      if (g_brom_bdevsel.list[i].type == type)
      {
         list = g_brom_bdevsel.list;
         g_brom_bdevsel.mask = list[i].mask & g_brom_bdevsel.mask;
         return;
      }
   }
}
/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : was nullsub_15 (0xFFF0A86E).  Called by brom_bdevInit.
***********************************************************/
void brom_nullsub_A86E(void)
{
}
