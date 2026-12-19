/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rc_layout.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   RC data: layout check.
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
 * Code
 *****************************************************************************/

/**********************************************************
Description : RC layout check: section 11 lists 1..4 digests, and the
              image leaves room for them after the list offset and the
              signature.
Input       : hdr, sec11
Output      : 0, BROM_IMG_ERR_HEADER, BROM_RC_ERR_NO_SEC11 / _COUNT /
              _SPACE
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

   n = BROM_GFH_RC(sec11)->m_count;
   if ((0 == n) || (n > 4))
   {
      return BROM_RC_ERR_COUNT;
   }

   need = 32 * n;
   if (BROM_GFH_FI(hdr)->m_file_len - BROM_GFH_FI(hdr)->m_content_off - BROM_GFH_FI(hdr)->m_sig_len < need)
   {
      return BROM_RC_ERR_SPACE;
   }

   return r;
}
