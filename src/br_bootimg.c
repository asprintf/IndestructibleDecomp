/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootimg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Accessors of the boot image information block (0x70006554).
 *
 * Source:
 * -------
 *   ROM 0xFFF0A638 .. 0xFFF0A81B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_bootimg.h"
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_range.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_hwcfg.h"
#include "br_secflow.h"
#include "br_dacmd.h"
#include "br_bl_param.h"
#include "br_bootdev.h"
#include "br_ftab.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"

/**********************************************************
Description : Status of the image descriptor.
Input       : None
Output      : its 16-bit status, or BROM_BOOTIMG_NO_DESC (0x1007) without one
Assumptions : was sub_FFF0A638 (0xFFF0A638).
***********************************************************/
kal_uint32 brom_bootImgStatus(void)
{
   brom_bdev_rec_t *desc = g_brom_bdev_state.rec_boot;

   if (0 == desc)
   {
      return BROM_BOOTIMG_NO_DESC;
   }

   return desc->status;
}
/**********************************************************
Description : Record of a given type, if the image is valid.
Input       : type -- 0, 2, 7 or 8
Output      : the record pointer, or 0 (other type, or status >= 0xFF)
Assumptions : was sub_FFF0A648 (0xFFF0A648).
***********************************************************/
void *brom_bootImgRecord(kal_uint32 type)
{
   if (brom_bootImgStatus() >= 0xFF)
   {
      return 0;
   }

   switch (type)
   {
      case 0:
         return g_brom_bdev_state.rec_type0;
      case 2:
         return g_brom_bdev_state.rec_type2;
      case 7:
         return g_brom_bdev_state.rec_type7;
      case 8:
         return g_brom_bdev_state.rec_type8;
      default:
         return 0;
   }
}
/**********************************************************
Description : Store the four record pointers.
Input       : rec0, rec2, rec7, rec8
Output      : None
Assumptions : was sub_FFF0A67E (0xFFF0A67E).
***********************************************************/
void brom_bootImgSetRecords(void *rec0, void *rec2, void *rec7, void *rec8)
{
   g_brom_bdev_state.rec_type0 = rec0;
   g_brom_bdev_state.rec_type2 = rec2;
   g_brom_bdev_state.rec_type7 = rec7;
   g_brom_bdev_state.rec_type8 = rec8;
}
/**********************************************************
Description : Entry address of the loaded image (type 0 record).
Input       : entry_ptr -- receives load address + entry offset
Output      : 0 on success, otherwise brom_bootImgStatus() (entry_ptr is
              left unchanged)
Assumptions : was sub_FFF0A68C (0xFFF0A68C).
***********************************************************/
kal_uint32 brom_bootImgEntry(kal_uint32 *entry_ptr)
{
   kal_uint32 r = 0;
   void      *rec = brom_bootImgRecord(0);

   if (0 == rec)
   {
      r = brom_bootImgStatus();
   }
   else
   {
      *entry_ptr = BROM_REC_U32(rec, BROM_REC_LOAD_ADDR) + BROM_REC_U32(rec, BROM_REC_ENTRY_OFFSET);
   }

   return r;
}
/**********************************************************
Description : Before a download agent runs, once: rebuild the image
              range list from the loaded images of type 9 or 10 and fill
              every other loaded image with 0x42.
Input       : None
Output      : 0x1016
Assumptions : was sub_FFF0A6B0 (0xFFF0A6B0).  A record counts as loaded
              when its state byte (+13) is 3 or more; a scrubbed record
              gets status 0x1009 (+14).  The boot image records are
              cleared afterwards.
***********************************************************/
kal_uint32 brom_imgScrub(void)
{
   kal_uint32 i;
   brom_bdev_rec_t *rec;
   brom_bdev_rec_t *r;                  /* FAKE MATCH: the ROM reads part, address
                                           and length through a second copy of rec */
   const brom_brlyt_entry_t *part;

   if (0 == g_brom_img_scrubbed)
   {
      __rt_memclr_w(&g_brom_bdev_state.img, sizeof(g_brom_bdev_state.img));

      for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
      {
         rec = &g_brom_bl_param.rec[i];
         r = rec;
         part = r->part;

         if (rec->state >= BROM_REC_LOADED)
         {
            if ((9 == part->kind) || (10 == part->kind))
            {
               brom_imgAddRange(r);
            }
            else
            {
               __rt_memset((void *)r->load_addr, 0x42, r->load_len);
               rec->status = BROM_IMG_ERR_SCRUBBED;
            }
         }
      }

      brom_bootImgSetRecords(0, 0, 0, 0);
      g_brom_img_scrubbed = 1;
   }

   return BROM_IMG_SCRUB_DONE;
}

/* Unreferenced in ROM (0xFFF0A71A..0xFFF0A727).  [dump] */
void brom_bdevSetKeepCb(kal_uint8 cb_type, brom_bdev_cb_t hdr_cb, brom_bdev_cb_t load_cb)
{
   g_brom_bdev_state.keep.cb_type = cb_type;
   g_brom_bdev_state.keep.hdr_cb  = hdr_cb;
   g_brom_bdev_state.keep.load_cb = load_cb;
}
/**********************************************************
Description : Clear the hand-over block and set up the eight records:
              record i points to layout entry i, status 0xFF.
Input       : None
Output      : None
Assumptions : was sub_FFF0A728 (0xFFF0A728).
***********************************************************/
void brom_bdevResetRecords(void)
{
   kal_uint32 i;
   brom_bdev_rec_t *rec;

   __rt_memclr_w(&g_brom_bl_param, sizeof(brom_bl_param_t));
   g_brom_bl_param.version = BROM_BL_PARAM_VERSION;

   for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
   {
      rec = &g_brom_bl_param.rec[i];
      rec->part   = &g_brom_bl_param.hdr.brlyt.entry[i];
      rec->index  = (kal_uint8)i;
      rec->state  = BROM_REC_FREE;
      rec->status = 0xFF;
      rec->detail = 0;
   }
}
/**********************************************************
Description : Clear the boot device state except the kept device and
              callbacks, then reset the records.
Input       : None
Output      : None
Assumptions : was sub_FFF0A762 (0xFFF0A762).
***********************************************************/
void brom_bdevResetState(void)
{
   brom_bdev_keep_t keep = g_brom_bdev_state.keep;

   __rt_memclr_w(&g_brom_bdev_state, sizeof(brom_bdev_state_t));
   g_brom_bdev_state.keep = keep;
   brom_bdevResetRecords();
}
/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : was nullsub_14 (0xFFF0A788).  Called by brom_bdevInit.
***********************************************************/
void brom_nullsub_A788(void)
{
}
/**********************************************************
Description : Raise the clock for the checks: unless brom_scB6Clear or
              entry 3 of the function table says it is up already,
              brom_uartReinit(1) (as when USB comes up); a failure is
              logged.
Input       : None
Output      : None
Assumptions : was sub_FFF0A78A (0xFFF0A78A).  [guess] that entry 4 sets
              the clock.
***********************************************************/
void brom_clockUp(void)
{
   kal_uint32 r;

   if ((0 == brom_scB6Clear()) && (0 == brom_ftabCall3()))
   {
      r = brom_uartReinit(1);

      if (r >= 0xFF)
      {
         brom_logError((kal_uint16)r, 0);
      }
   }
}
/**********************************************************
Description : Undo brom_clockUp: brom_uartReinit(0) when entry 3 says
              the clock is up (and not brom_scB6Clear).
Input       : None
Output      : None
Assumptions : was sub_FFF0A7B2 (0xFFF0A7B2).
***********************************************************/
void brom_clockDown(void)
{
   if ((0 == brom_scB6Clear()) && (0 != brom_ftabCall3()))
   {
      (void)brom_uartReinit(0);
   }
}
/**********************************************************
Description : Is an EPP_PARAM block present in the hand-over block?
Input       : out -- receives its address or NULL (may itself be NULL)
Output      : 1 or 0
Assumptions : was sub_FFF0A7CC (0xFFF0A7CC).  Bit 3 of
              GET_TARGET_CONFIG.
***********************************************************/
kal_uint32 brom_eppParamPresent(const kal_uint8 **out)
{
   kal_uint32 present = 0;
   const kal_uint8 *p = g_brom_bl_param.hdr.ext;   /* BROM_EPP_PARAM_ADDR */

   if (0 == brom_isEppParam(p))
   {
      p = 0;
   }

   if (0 != p)
   {
      present = 1;
   }

   if (0 != out)
   {
      *out = p;
   }

   return present;
}
/**********************************************************
Description : Status of the second descriptor.
Input       : None
Output      : its 16-bit status, or 0 without one
Assumptions : was sub_FFF0A7F6 (0xFFF0A7F6).
***********************************************************/
kal_uint32 brom_bootImgStatus2(void)
{
   brom_bdev_rec_t *desc = g_brom_bdev_state.rec_kind9;

   if (0 != desc)
   {
      return desc->status;
   }

   return 0;
}
