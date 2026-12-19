/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_patch.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Patch image: apply, sections and check.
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

#define BROM_SF_HANDLE           ((brom_sec_handle_t *)BROM_SEC_CTX_A)

#define BROM_TS_PATCH            (2)

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern kal_uint32 BROM_PATCH_FTAB[];           /* 0x70004060: the function table */

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Install the patches: for each entry i marked 'P' in the
              mark list, ask the image's getter for a function address
              and put it into entry i of the function table.  The getter
              and every address must lie in the image's code (load
              address + list offset .. load address + length - signature
              length).  Each entry is logged (tag 'R', 25) unless the
              descriptor's flag 0x1 hides warnings.
Input       : fi -- FILE_INFO; desc; marks
Output      : 0, 0x7050 (getter outside the image), or the last failure
              (0x7051 no address, 0x7052 address outside, or the
              getter's own status); a mark past entry 7 only warns (0xF2)
Assumptions : The function table is the
              one at 0x70004060 (entries 0..7). that the kind-9
              image is a ROM patch.
***********************************************************/
kal_uint32 brom_patchApply(const kal_uint8 *fi, const brom_patch_desc_t *desc, const kal_uint8 *marks)
{
   brom_patch_get_t get;
   kal_uint32       fn;
   kal_uint32       hi;
   kal_uint32       n;
   kal_uint32       lo;
   kal_uint32       len;
   kal_uint32       r;
   kal_uint8        i;
   const kal_uint8 *mark;
   kal_uint32       result = 0;

   len = BROM_GFH_FI(fi)->m_file_len - BROM_GFH_FI(fi)->m_content_off - BROM_GFH_FI(fi)->m_sig_len;
   lo  = BROM_GFH_FI(fi)->m_load_addr + BROM_GFH_FI(fi)->m_content_off;
   hi  = lo + len;
   get = desc->get;

   if ((lo > (kal_uint32)get) || (hi <= (kal_uint32)get))
   {
      result = BROM_PATCH_ERR_GET_RANGE;
   }
   else
   {
      n = desc->count;

      for (i = 0; i < n; i++)
      {
         mark = &marks[8 + i];
         if ('P' != *mark)
         {
            continue;
         }

         if (i >= BROM_PATCH_ENTRIES)
         {
            r = BROM_PATCH_WARN_ENTRY;
         }
         else
         {
            fn = 0;
            r = get(i, &fn);

            if (0 == r)
            {
               if (0 == fn)
               {
                  r = BROM_PATCH_ERR_NO_FN;
               }
               else if ((lo > fn) || (hi <= fn))
               {
                  r = BROM_PATCH_ERR_FN_RANGE;
               }
               else
               {
                  BROM_PATCH_FTAB[i] = fn;
               }
            }
         }

         if ((0 == r) || (r >= 0xFF) || (0 == (desc->flags & 1)))
         {
            brom_logTagged((kal_uint16)r, i, 25, 'R');
         }

         if (r >= 0xFF)
         {
            result = r;
         }
      }
   }

   if ((0 != result) && (result < 0xFF))
   {
      result = 0;
   }

   return result;
}
/**********************************************************
Description : Sections of a patch image: FILE_INFO (type 0, layout
              checked), type 14 (optional), the descriptor (type 10) and
              the mark list (type 15).
Input       : img; fi, s14, desc, marks -- outputs, cleared first
Output      : 0, the FILE_INFO lookup / layout status, 0x8114 (no type
              10), 0x8117 (no type 15) or brom_patchCheckSecs's status
***********************************************************/
kal_uint32 brom_patchSections(const kal_uint8 *img, const kal_uint8 **fi, const kal_uint8 **s14,
                              const brom_patch_desc_t **desc, const kal_uint8 **marks)
{
   kal_uint32 r = 0;
   kal_uint32 st;

   *fi    = 0;
   *s14   = 0;
   *desc  = 0;
   *marks = 0;

   st = brom_imgFindFirst(img, 0, fi);

   if (st >= 0xFF)
   {
      r = st;
      goto done;
   }

   st = brom_imgCheckLayout(*fi);

   if (st >= 0xFF)
   {
      r = st;
      goto done;
   }

   (void)brom_imgFindFirst(img, 14, s14);

   if (brom_imgFindFirst(img, 10, (const kal_uint8 **)desc) >= 0xFF)
   {
      r = BROM_PATCH_ERR_DESC;
      goto done;
   }

   if (brom_imgFindFirst(img, 15, marks) >= 0xFF)
   {
      r = BROM_PATCH_ERR_MARKS;
      goto done;
   }

   st = brom_patchCheckSecs(*desc, *marks);

   if (st >= 0xFF)
   {
      r = st;
   }

done:
   return r;
}
/**********************************************************
Description : Check a patch image (kind 9): sections, kind 9, signature
              type 2, list and signature inside the image, the signature
              with the key of ROM table B (flag 8), then install the
              patches.  The four section pointers are kept at 0x70006584
              (cleared on failure).
Input       : img
Output      : 0 or 0x704B .. 0x7053; the status of the failing step goes
              to the detail word
Assumptions : Time stamp 2.
***********************************************************/
kal_uint32 brom_patchCheck(const kal_uint8 *img)
{
   kal_uint32               result = 0;
   kal_uint32               status;
   brom_imgv_req_t          req;
   const kal_uint8         *fi;
   const kal_uint8         *s14;
   const brom_patch_desc_t *desc;
   const kal_uint8         *marks;

   brom_clearStatus(2);
   status = brom_patchSections(img, &fi, &s14, &desc, &marks);

   if (!BROM_SF_OK(status))
   {
      result = BROM_PATCH_ERR_SECTIONS;
   }
   else if (BROM_PART_KIND9 != BROM_GFH_FI(fi)->m_file_kind)
   {
      result = BROM_PATCH_ERR_KIND;
   }
   else if (BROM_IMG_SIG_RSA != BROM_GFH_FI(fi)->m_sig_type)
   {
      result = BROM_PATCH_ERR_TYPE;
   }
   else if ((BROM_GFH_FI(fi)->m_content_off + BROM_GFH_FI(fi)->m_sig_len) >= BROM_GFH_FI(fi)->m_file_len)
   {
      result = BROM_PATCH_ERR_LAYOUT;
   }
   else
   {
      brom_imgvReqInit1(&req, img);
      req.flags |= BROM_IMGV_MODE81;
      req.key = brom_secKeyTabB();
      bl_timeStampMark(BROM_TS_PATCH, 0);
      status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, 0);
      bl_timeStampMark(BROM_TS_PATCH, 1);
      bl_timeStampSetInfo(BROM_TS_PATCH, 0, BROM_GFH_FI(fi)->m_file_len, (kal_uint32)img);

      if (!BROM_SF_OK(status))
      {
         result = BROM_PATCH_ERR_VERIFY;
      }
      else
      {
         status = brom_patchApply(fi, desc, marks);

         if (!BROM_SF_OK(status))
         {
            result = BROM_PATCH_ERR_APPLY;
         }
         else
         {
            g_brom_bdev_state.patch_fi    = fi;
            g_brom_bdev_state.patch_s14   = s14;
            g_brom_bdev_state.patch_desc  = desc;
            g_brom_bdev_state.patch_marks = marks;
         }
      }
   }

   g_brom_bdev_detail = status;

   if (!BROM_SF_OK(result))
   {
      g_brom_bdev_state.patch_fi    = 0;
      g_brom_bdev_state.patch_s14   = 0;
      g_brom_bdev_state.patch_desc  = 0;
      g_brom_bdev_state.patch_marks = 0;
   }

   return result;
}
