/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_msdc.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   SD boot device (descriptor type 9) on the memory card controller at
 *   0xA0270000.  The descriptor functions read the boot area of the card
 *   from 512 KB x boot level on: a 20-byte header "MSDC_BOOT" whose word 4
 *   is the step to the boot layout "BRLYT", one more sector at 3 x step when
 *   the layout reaches past it, then per image its first 56 bytes and the
 *   image itself.  A CRC error (status 4 or 18) makes the boot start again
 *   with the "retry" flag set, which halves the data clock.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_timer.h"
#include "br_hwcfg.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_header_block.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_msdc_export_v1.h"

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* This object's .bss: the retry flag and the read request (0x70004094 .. 0x700040A7). */
kal_uint8  g_msdc_retry;                     /* 0x70004094: 1: retry slowly */
msdc_req_t g_msdc_req;                       /* 0x70004098 */

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define MSDC_CTX                 (&g_msdc_ctx)

#define MSDC_INIT_MS             (2000)

#define MSDC_HDR_LEN             (20)

#define MSDC_HDR_STEP_WORD       (4)

#define MSDC_IMG_LEN             (56)

#define MSDC_TS_INIT             (0x25)     /* time-stamp ids */

#define MSDC_TS_HEADER           (0x26)

#define MSDC_TS_LOAD             (0x27)

#define MSDC_TS_DEINIT           (0x28)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Descriptor init: clear the context and the request, power
              the slot and initialise the card.
Input       : None
Output      : 0, MSDC_ERR_INIT, or MSDC_RETRY after a CRC error
Assumptions : The card status goes to
              g_brom_bdev_detail.
***********************************************************/
kal_uint32 msdc_init(void)
{
   kal_uint32  ret = 0;
   kal_uint32  st;

   memset(&g_msdc_ctx, 0, sizeof(msdc_ctx_t));
   memset(&g_msdc_req, 0, sizeof(msdc_req_t));
   g_msdc_ctx.buf     = (kal_uint8 *)MSDC_BUF_ADDR;
   g_msdc_ctx.buf_len = BROM_BDEV_SECTOR;
   if (1 == g_msdc_retry)
   {
      g_msdc_req.retry = 1;
   }
   bl_timeStampMark(MSDC_TS_INIT, 0);
   msdc_pinsOn(&g_msdc_ctx);
   st = msdc_cardInit(&g_msdc_ctx, bl_delayMs, MSDC_INIT_MS, &g_msdc_req);
   bl_timeStampMark(MSDC_TS_INIT, 1);
   if (0 < st)
   {
      msdc_pinsOff(&g_msdc_ctx);
      ret = MSDC_ERR_INIT;
   }
   g_brom_bdev_detail = st;
   if ((MSDC_ERR_CMD_CRC == st) || (MSDC_ERR_DAT_CRC == st))
   {
      g_msdc_retry = 1;
      ret = MSDC_RETRY;
   }
   return ret;
}
/**********************************************************
Description : Descriptor deinit: switch the card off and restore the pins.
Input       : None
Output      : 0 or MSDC_ERR_INIT
***********************************************************/
kal_uint32 msdc_deinit(void)
{
   kal_uint32  ret = 0;
   kal_uint32  st;

   bl_timeStampMark(MSDC_TS_DEINIT, 0);
   st = msdc_cardOff(&g_msdc_ctx, bl_delayMs, MSDC_INIT_MS);
   msdc_pinsOff(&g_msdc_ctx);
   if (0 < st)
   {
      ret = MSDC_ERR_INIT;
   }
   bl_timeStampMark(MSDC_TS_DEINIT, 1);
   g_brom_bdev_detail = st;
   return ret;
}
/**********************************************************
Description : Descriptor header read: "MSDC_BOOT" header, boot layout,
              and the sector at 3 x step when the layout reaches past it.
Input       : blk (header block, br_header_block.h), cb (progress, may be 0)
Output      : 0, MSDC_ERR_HDR_READ .. MSDC_ERR_EXT_READ, or MSDC_RETRY
Assumptions : Word 0 of the block gets the
              card address of the boot area.
***********************************************************/
kal_uint32 msdc_readHeader(kal_uint32 *blk, brom_bdev_cb_t cb)
{
   kal_uint32  ret   = 0;
   kal_uint8  *hdr   = (kal_uint8 *)blk + BROM_BDEV_HDR_OFS;
   kal_uint8  *brlyt = (kal_uint8 *)blk + BROM_BDEV_BRLYT_OFS;
   kal_uint8  *ext   = (kal_uint8 *)blk + BROM_BDEV_EXT_OFS;
   kal_uint32  st;
   kal_uint32  step;
   kal_uint32  addr;

   bl_timeStampMark(MSDC_TS_HEADER, 0);
   blk[0] = g_msdc_level << MSDC_LEVEL_SHIFT;
   g_msdc_req.addr = blk[0];
   g_msdc_req.buf  = hdr;
   g_msdc_req.len  = MSDC_HDR_LEN;
   if (1 == g_msdc_retry)
   {
      g_msdc_req.retry = 1;
   }
   st = msdc_read(&g_msdc_ctx, &g_msdc_req, bl_delayMs, MSDC_INIT_MS);
   if (cb)
   {
      cb(0, st, hdr, MSDC_HDR_LEN);
   }
   if (0 < st)
   {
      ret = MSDC_ERR_HDR_READ;
   }
   else if (strcmp((const kal_char *)hdr, "MSDC_BOOT"))
   {
      ret = MSDC_ERR_HDR;
   }
   else
   {
      step = ((kal_uint32 *)hdr)[MSDC_HDR_STEP_WORD];
      if ((0 == step) || (step < BROM_BDEV_SECTOR) || (step & (BROM_BDEV_SECTOR - 1)))
      {
         ret = MSDC_ERR_HDR_STEP;
      }
      else
      {
         g_msdc_req.addr = (g_msdc_level << MSDC_LEVEL_SHIFT) + step;
         g_msdc_req.buf  = brlyt;
         g_msdc_req.len  = BROM_BDEV_BRLYT_LEN;
         if (1 == g_msdc_retry)
         {
            g_msdc_req.retry = 1;
         }
         st = msdc_read(&g_msdc_ctx, &g_msdc_req, bl_delayMs, MSDC_INIT_MS);
         if (cb)
         {
            cb(1, st, brlyt, BROM_BDEV_BRLYT_LEN);
         }
         if (0 < st)
         {
            ret = MSDC_ERR_BRLYT_READ;
         }
         else if (strcmp((const kal_char *)brlyt, "BRLYT"))
         {
            ret = MSDC_ERR_BRLYT;
         }
         else
         {
            addr = (g_msdc_level << MSDC_LEVEL_SHIFT) + 3 * step;
            if (((kal_uint32 *)brlyt)[BROM_BRLYT_END_WORD] > addr)
            {
               g_msdc_req.addr = addr;
               g_msdc_req.buf  = ext;
               g_msdc_req.len  = BROM_BDEV_SECTOR;
               if (1 == g_msdc_retry)
               {
                  g_msdc_req.retry = 1;
               }
               st = msdc_read(&g_msdc_ctx, &g_msdc_req, bl_delayMs, MSDC_INIT_MS);
               if (cb)
               {
                  cb(3, st, ext, BROM_BDEV_SECTOR);
               }
               if (0 < st)
               {
                  ret = MSDC_ERR_EXT_READ;
                  goto out;
               }
            }
            brom_bdevSelect(9);
         }
      }
   }
out:
   g_brom_bdev_detail = st;
   bl_timeStampMark(MSDC_TS_HEADER, 1);
   if ((MSDC_ERR_CMD_CRC == st) || (MSDC_ERR_DAT_CRC == st))
   {
      g_msdc_retry = 1;
      ret = MSDC_RETRY;
   }
   return ret;
}
/**********************************************************
Description : Descriptor image lookup: read the first 56 bytes of the
              partition and take the load address and length from the
              image header.
Input       : idx (unused), rec (image record)
Output      : 0, an image-header status (>= 0xFF), MSDC_ERR_IMG_READ or
              MSDC_RETRY
***********************************************************/
kal_uint32 msdc_findImage(kal_uint32 idx, brom_bdev_rec_t *rec)
{
   kal_uint32       st;
   const kal_uint8 *hdr;
   kal_uint32       ret;
   kal_uint8        buf[MSDC_IMG_LEN];

   (void)idx;
   g_msdc_req.addr = (g_msdc_level << MSDC_LEVEL_SHIFT) + rec->part->start;
   g_msdc_req.buf  = buf;
   g_msdc_req.len  = MSDC_IMG_LEN;
   if (1 == g_msdc_retry)
   {
      g_msdc_req.retry = 1;
   }
   st = msdc_read(&g_msdc_ctx, &g_msdc_req, bl_delayMs, MSDC_INIT_MS);
   if (st)
   {
      ret = MSDC_ERR_IMG_READ;
   }
   else
   {
      ret = brom_imgFindFirst(buf, 0, &hdr);
      if (ret < 0xFF)
      {
         ret = brom_imgCheckLayout(hdr);
         if (ret < 0xFF)
         {
            rec->load_addr = BROM_GFH_FI(hdr)->m_load_addr;
            rec->load_len  = BROM_GFH_FI(hdr)->m_file_len;
         }
      }
   }
   g_brom_bdev_detail = st;
   if ((MSDC_ERR_CMD_CRC == st) || (MSDC_ERR_DAT_CRC == st))
   {
      g_msdc_retry = 1;
      ret = MSDC_RETRY;
   }
   return ret;
}
/**********************************************************
Description : Descriptor load: read the image to its load address.
Input       : idx (passed to cb), rec (image record), cb (may be 0)
Output      : 0, MSDC_ERR_LOAD or MSDC_RETRY
***********************************************************/
kal_uint32 msdc_load(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb)
{
   kal_uint32  ret = 0;
   kal_uint32  start;
   kal_uint32  dst;
   kal_uint32  len;
   kal_uint32  st;

   bl_timeStampMark(MSDC_TS_LOAD, 0);
   start = rec->part->start;
   dst   = rec->load_addr;
   len   = rec->load_len;
   g_msdc_req.addr = (g_msdc_level << MSDC_LEVEL_SHIFT) + start;
   g_msdc_req.buf  = (kal_uint8 *)dst;
   g_msdc_req.len  = len;
   if (1 == g_msdc_retry)
   {
      g_msdc_req.retry = 1;
   }
   st = msdc_read(&g_msdc_ctx, &g_msdc_req, bl_delayMs, MSDC_INIT_MS);
   if (cb)
   {
      cb(idx, st, (void *)dst, len);
   }
   if (0 < st)
   {
      ret = MSDC_ERR_LOAD;
   }
   g_brom_bdev_detail = st;
   bl_timeStampMark(MSDC_TS_LOAD, 1);
   if ((MSDC_ERR_CMD_CRC == st) || (MSDC_ERR_DAT_CRC == st))
   {
      g_msdc_retry = 1;
      ret = MSDC_RETRY;
   }
   return ret;
}
