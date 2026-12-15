/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rc_check.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   RC record: check of the kind-10 record found on the boot device.
 *
 * Source:
 * -------
 *   ROM 0xFFF061A8 .. 0xFFF06233, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

/**********************************************************
Description : Check the loaded RC record (kind 10) with brom_rcLoad (not
              locked).  Without one: 0x7055 when the security
              configuration is active (brom_secCfgActive), else 0.
Input       : None
Output      : 0, 0x7055, 0x1024 (record not loaded) or brom_rcLoad's
              result
Assumptions : was sub_FFF061A8 (0xFFF061A8).  The record ends in state 4;
              time stamp 0x16 + 2 * record number.
***********************************************************/
kal_uint32 brom_rcRecCheck(void)
{
   kal_uint32       r = 0;
   kal_uint8        ts;
   brom_bdev_rec_t *rec;

   brom_clearStatus(2);
   rec = g_brom_bdev_state.rec_rc;

   if (0 == rec)
   {
      if (0 != brom_secCfgActive())
      {
         r = BROM_RC_ERR_MISSING;
      }
   }
   else if ((rec->state < BROM_REC_LOADED) || (rec->status >= 0xFF))
   {
      r = BROM_RC_ERR_NOT_LOADED;
   }
   else
   {
      brom_clockUp();
      ts = BROM_TS_IMG_VERIFY(rec->index);
      bl_timeStampMark(ts, 0);
      r = brom_rcLoad(rec->load_addr, 0);
      bl_timeStampMark(ts, 1);
      bl_timeStampSetInfo(ts, 0, rec->load_len, rec->load_addr);
      /* FAKE MATCH: this check jumps to the next statement.  It gives the
         ROM's dead `mov r0, r5` after the call. */
      if (r >= 0xFF)
      {
         goto set_state;
      }
set_state:
      rec->state  = BROM_REC_CHECKED;
      rec->status = (kal_uint16)r;

      if (0 == rec->detail)
      {
         rec->detail = (kal_uint16)g_brom_bdev_detail;
      }
   }

   return r;
}
