/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rc_layout.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   RC data: layout check.
 *
 * Source:
 * -------
 *   ROM 0xFFF05DBC .. 0xFFF05E03, one object of the ROM (its literal pool, ARM/Thumb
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
Description : RC layout check: section 11 lists 1..4 digests, and the
              image leaves room for them after the list offset and the
              signature.
Input       : hdr, sec11
Output      : 0, BROM_IMG_ERR_HEADER, BROM_RC_ERR_NO_SEC11 / _COUNT /
              _SPACE
Assumptions : was sub_FFF05DBC (0xFFF05DBC).
***********************************************************/
kal_uint32 brom_rcCheckLayout(const kal_uint8 *hdr, const kal_uint8 *sec11)
{
   kal_uint32 r = 0;
   kal_uint32 n;
   kal_uint32 need;

   if (0 == hdr)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec11)
   {
      return BROM_RC_ERR_NO_SEC11;
   }

   n = BROM_IMG_U16(sec11, 42);
   if ((0 == n) || (n > 4))
   {
      return BROM_RC_ERR_COUNT;
   }

   need = 32 * n;
   if (BROM_HDR_LEN(hdr) - BROM_HDR_LIST(hdr) - BROM_HDR_SIG_LEN(hdr) < need)
   {
      return BROM_RC_ERR_SPACE;
   }

   return r;
}
