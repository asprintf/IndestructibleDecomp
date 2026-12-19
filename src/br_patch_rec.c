/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_patch_rec.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Patch image: record check.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_log.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_range.h"
#include "br_bootimg.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_cmd.h"
#include "br_dacmd.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_secflow.h"
#include "br_des.h"
#include "br_boot.h"
#include "br_bootdev.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define BROM_SF_OK(s)            ((s) < 0xFF)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Check the loaded kind-9 record (the patch image), if
              there is one: raise the clock when its partition asks
              (flag 0x2), brom_patchCheck, add the image to the extra
              range on success.  The record ends in state 4.
Input       : None
Output      : 0, 0x1020 (record not loaded) or brom_patchCheck's result
Assumptions : Time stamp 0x16 + 2 *
              record number.  Called first by brom_imgVerifyAll.
***********************************************************/
kal_uint32 brom_patchRecCheck(void)
{
   kal_uint32       r = 0;
   kal_uint8        ts;
   brom_bdev_rec_t *rec;

   brom_clearStatus(2);
   rec = g_brom_bdev_state.rec_kind9;

   if (0 != rec)
   {
      if ((rec->state < BROM_REC_LOADED) || (rec->status >= 0xFF))
      {
         r = BROM_PATCH_ERR_NOT_LOADED;
      }
      else
      {
         if (0 != (rec->part->flags & 2))
         {
            brom_clockUp();
         }

         ts = BROM_TS_IMG_VERIFY(rec->index);
         bl_timeStampMark(ts, 0);
         r = brom_patchCheck((const kal_uint8 *)rec->load_addr);
         bl_timeStampMark(ts, 1);
         bl_timeStampSetInfo(ts, 0, rec->load_len, rec->load_addr);

         if (BROM_SF_OK(r))
         {
            brom_rangeAddExtra(rec->load_addr, rec->load_len);
         }

         rec->state  = BROM_REC_CHECKED;
         rec->status = (kal_uint16)r;

         if (0 == rec->detail)
         {
            rec->detail = (kal_uint16)g_brom_bdev_detail;
         }
      }
   }

   return r;
}
