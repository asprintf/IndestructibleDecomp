/*****************************************************************************
 *
 * Filename:
 * ---------
 *   sfnor.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Serial NOR boot device (descriptor type 1).  The header read copies
 *   the "SF_BOOT" header from flash offset 0 (through the memory window),
 *   then the boot layout "BRLYT" from the offset the header gives and, if
 *   the layout is long enough, one more sector from three times that
 *   offset.  Images are copied straight from their partition offset.  The
 *   controller at 0xA0140000 sends READ ID and reports idle; a command
 *   list sender and two status readers are linked but not used.
 *
 * Source:
 * -------
 *   ROM 0xFFF02F44 .. 0xFFF030AB, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_shared_flash_drv.h"
#include "sfnor.h"

/**********************************************************
Description : Descriptor init: power on.
Input       : None
Output      : 0
Assumptions : was sub_FFF02F44 (0xFFF02F44).
***********************************************************/
kal_uint32 sfnor_init(void)
{
   sfnor_powerOn();
   return 0;
}
/**********************************************************
Description : Descriptor deinit: wait for idle, restore the pins.
Input       : None
Output      : 0, or SFNOR_ERR_DEINIT (wait status in 0x70004540)
Assumptions : was sub_FFF02F4E (0xFFF02F4E).
***********************************************************/
kal_uint32 sfnor_deinit(void)
{
   kal_uint32 ret = 0;
   kal_uint32 st;

   st = sfnor_powerOff();
   if (st >= SFNOR_ERR_LIMIT)
   {
      ret = SFNOR_ERR_DEINIT;
      g_brom_bdev_detail = st;
   }
   return ret;
}
/**********************************************************
Description : Descriptor map switch: 0 opens the flash window at address
              0, anything else closes it.
Input       : off
Output      : None
Assumptions : was sub_FFF02F68 (0xFFF02F68).
***********************************************************/
void sfnor_map(kal_uint32 off)
{
   if (0 != off)
   {
      sfnor_mapOff();
   }
   else
   {
      sfnor_mapOn();
   }
}
/**********************************************************
Description : Descriptor header read: "SF_BOOT" header, boot layout and
              (if the layout reaches past it) the sector at 3 * step.
Input       : blk (header block, see br_header_block.h), cb (may be 0)
Output      : 0 or SFNOR_ERR_*
Assumptions : was sub_FFF02F7A (0xFFF02F7A).  Reads flash offsets as
              addresses (window at 0).
***********************************************************/
kal_uint32 sfnor_readHeader(kal_uint32 *blk, brom_bdev_cb_t cb)
{
   kal_uint32  ret   = 0;
   kal_uint32 *hdr   = blk + 1;
   kal_uint32 *brlyt = blk + BROM_BDEV_BRLYT_OFS / 4;
   kal_uint8  *ext   = (kal_uint8 *)blk + BROM_BDEV_EXT_OFS;
   kal_uint32  at;
   kal_uint32  base;                    /* the flash is mapped at 0 */

   if (0 == sfnor_detect())
   {
      ret = SFNOR_ERR_NO_DEVICE;
   }
   else
   {
      brom_bdevSelect(1);
      base   = 0;
      blk[0] = (kal_uint32)base;
      __rt_memcpy(hdr, (const void *)base, SFNOR_HDR_LEN);
      if (0 != cb)
      {
         cb(0, 0, hdr, SFNOR_HDR_LEN);
      }
      if (0 != strcmp((const kal_char *)hdr, "SF_BOOT"))
      {
         ret = SFNOR_ERR_TAG;
      }
      else if (((const sfnor_hdr_t *)hdr)->step < SFNOR_MIN_STEP)
      {
         ret = SFNOR_ERR_STEP;
      }
      else
      {
         at = ((const sfnor_hdr_t *)hdr)->step;
         __rt_memcpy(brlyt, (const void *)at, BROM_BDEV_BRLYT_LEN);
         if (0 != cb)
         {
            cb(1, 0, brlyt, BROM_BDEV_BRLYT_LEN);
         }
         if (0 != strcmp((const kal_char *)brlyt, "BRLYT"))
         {
            ret = SFNOR_ERR_BRLYT;
         }
         else
         {
            at = 3 * ((const sfnor_hdr_t *)hdr)->step;
            if (brlyt[BROM_BRLYT_END_WORD] > at)
            {
               __rt_memcpy(ext, (const void *)at, BROM_BDEV_SECTOR);
               if (0 != cb)
               {
                  cb(3, 0, ext, BROM_BDEV_SECTOR);
               }
            }
         }
      }
   }
   return ret;
}
/**********************************************************
Description : Descriptor image lookup: check the image header at the
              partition offset and take the load address and length.
Input       : idx, rec
Output      : status (< 0xFF ok)
Assumptions : was sub_FFF0303C (0xFFF0303C).
***********************************************************/
kal_uint32 sfnor_findImage(kal_uint32 idx, brom_bdev_rec_t *rec)
{
   const kal_uint8 *img = (const kal_uint8 *)rec->part->start;
   const kal_uint8 *hdr;
   kal_uint32       ret;

   (void)idx;
   ret = brom_imgFindFirst(img, 0, &hdr);
   if (ret < 0xFF)
   {
      ret = brom_imgCheckLayout(hdr);
      if (ret < 0xFF)
      {
         rec->load_addr = BROM_IMG_U32(hdr, 28);
         rec->load_len  = BROM_IMG_U32(hdr, 32);
      }
   }
   return ret;
}
/**********************************************************
Description : Descriptor load: copy the image from the partition offset.
Input       : idx, rec, cb (may be 0)
Output      : 0
Assumptions : was sub_FFF03068 (0xFFF03068).
***********************************************************/
kal_uint32 sfnor_load(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb)
{
   kal_uint32 ret = 0;

   __rt_memcpy((void *)rec->load_addr, (const void *)rec->part->start, rec->load_len);
   if (0 != cb)
   {
      cb(idx, 0, (void *)rec->load_addr, rec->load_len);
   }
   return ret;
}
