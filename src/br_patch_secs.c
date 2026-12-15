/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_patch_secs.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Patch image: check of its section descriptor.
 *
 * Source:
 * -------
 *   ROM 0xFFF05AAC .. 0xFFF05AEF, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Patch image sections: the descriptor (type 10) must give
              1..255 entries and a getter, and the mark list (type 15)
              must hold exactly that many bytes.
Input       : desc, marks
Output      : 0, or BROM_PATCH_ERR_DESC .. BROM_PATCH_ERR_SIZE
Assumptions : was sub_FFF05AAC (0xFFF05AAC).
***********************************************************/
kal_uint32 brom_patchCheckSecs(const brom_patch_desc_t *desc, const kal_uint8 *marks)
{
   kal_uint32 r = 0;
   kal_uint32 n;

   if (0 == desc)
   {
      r = BROM_PATCH_ERR_DESC;
   }
   else
   {
      n = desc->count;

      if ((0 == n) || (n > 0xFF))
      {
         r = BROM_PATCH_ERR_COUNT;
      }
      else if (0 == desc->get)
      {
         r = BROM_PATCH_ERR_GET;
      }
      else if (0 == marks)
      {
         r = BROM_PATCH_ERR_MARKS;
      }
      else
      {
         kal_uint32 len = (kal_uint32)(BROM_IMG_U16(marks, 4) - 8);

         if (n != len)
         {
            r = BROM_PATCH_ERR_SIZE;
         }
      }
   }

   return r;
}
