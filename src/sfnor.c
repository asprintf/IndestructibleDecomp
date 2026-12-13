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
 *   ROM 0xFFF02F44 .. 0xFFF03337
 *   File name: ours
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

/* Pin set-up.  [dump] addresses, names [guess] */
#define GPIO_DIR1                (0xA0010230)
#define GPIO_DOUT1               (0xA0010308)
#define GPIO_DOUT1_SET           (0xA0010318)
#define GPIO_DOUT1_CLR           (0xA0010328)
#define GPIO_MODE_A              (0xA0020C80)
#define GPIO_MODE_B              (0xA0020C90)
#define SFNOR_PIN_CS             (0x800)      /* bit 11 */
#define SFNOR_MODE_A_KEEP        (0x77)
#define SFNOR_MODE_A_SET         (0x11111000)
#define SFNOR_MODE_B_KEEP        (0x77777770)
#define SFNOR_MODE_B_SET         (0x1)

#define SFNOR_POWER_US           (10000)
#define SFNOR_IDLE_MS            (1)
#define SFNOR_GPRAM8(i)          (*(volatile kal_uint8 *)(SFNORC_GPRAM + (i)))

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

   if (0 == sfnor_detect())
   {
      ret = SFNOR_ERR_NO_DEVICE;
   }
   else
   {
      brom_bdevSelect(1);
      blk[0] = 0;
      __rt_memcpy(hdr, (const void *)0, SFNOR_HDR_LEN);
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
         __rt_memcpy(brlyt, (const void *)((const sfnor_hdr_t *)hdr)->step, BROM_BDEV_BRLYT_LEN);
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

/**********************************************************
Description : Power on: 10 ms, pins, controller kick.
Input       : None
Output      : None
Assumptions : was sub_FFF030AC (0xFFF030AC).
***********************************************************/
void sfnor_powerOn(void)
{
   kal_uint32 dur = bl_usToTicks(SFNOR_POWER_US);

   while (0 == bl_isTimeout(0, dur))
   {
   }
   sfnor_pinSave();
   sfnorc_kick();
}

/**********************************************************
Description : Wait up to 1 ms for the controller to be idle.
Input       : None
Output      : 0 or SFNOR_ERR_BUSY
Assumptions : was sub_FFF030CC (0xFFF030CC).
***********************************************************/
kal_uint32 sfnor_waitIdle(void)
{
   kal_uint32 st = SFNOR_ERR_BUSY;
   kal_uint32 dur;
   kal_uint32 start;

   dur   = bl_msToTicks(SFNOR_IDLE_MS);
   start = bl_getTick();
   while (0 == bl_isTimeout(start, dur))
   {
      if (0 != sfnorc_isIdle())
      {
         st = 0;
         break;
      }
   }
   return st;
}

/**********************************************************
Description : Power off: wait for idle, restore the pins.
Input       : None
Output      : the wait status
Assumptions : was sub_FFF030FC (0xFFF030FC).
***********************************************************/
kal_uint32 sfnor_powerOff(void)
{
   kal_uint32 st;

   st = sfnor_waitIdle();
   sfnor_pinRestore();
   return st;
}

/**********************************************************
Description : Is a NOR there?  The first READ ID byte is neither 0x00 nor
              0xFF.
Input       : None
Output      : 1 found, 0 not
Assumptions : was sub_FFF0310C (0xFFF0310C).
***********************************************************/
kal_uint32 sfnor_detect(void)
{
   kal_uint8 id[4];

   sfnor_readId(id);
   if ((0 != id[0]) && (0xFF != id[0]))
   {
      return 1;
   }
   return 0;
}

/**********************************************************
Description : Open the flash window.
Input       : None
Output      : None
Assumptions : was sub_FFF03134 (0xFFF03134).
***********************************************************/
void sfnor_mapOn(void)
{
   brom_flashMapOn();
}

/**********************************************************
Description : Close the flash window.
Input       : None
Output      : None
Assumptions : was sub_FFF0313C (0xFFF0313C).
***********************************************************/
void sfnor_mapOff(void)
{
   brom_flashMapOff();
}

/**********************************************************
Description : Save the pin registers and select the flash pins (mode 1),
              set the direction bit 0 and bit 11 of 0xA0010328.
Input       : None
Output      : None
Assumptions : was sub_FFF03144 (0xFFF03144).  Both branches of the bit 11
              test write the same register.
***********************************************************/
void sfnor_pinSave(void)
{
   g_sfnor_pins.dout = DRV_Reg16(GPIO_DOUT1);
   if (0 != (g_sfnor_pins.dout & SFNOR_PIN_CS))
   {
      DRV_WriteReg16(GPIO_DOUT1_CLR, DRV_Reg16(GPIO_DOUT1_CLR) | SFNOR_PIN_CS);
   }
   else
   {
      DRV_WriteReg16(GPIO_DOUT1_CLR, DRV_Reg16(GPIO_DOUT1_CLR) | SFNOR_PIN_CS);
   }
   g_sfnor_pins.dir = DRV_Reg16(GPIO_DIR1);
   DRV_WriteReg16(GPIO_DIR1, g_sfnor_pins.dir | 1);
   g_sfnor_pins.mode0 = DRV_Reg32(GPIO_MODE_A);
   g_sfnor_pins.mode1 = DRV_Reg32(GPIO_MODE_B);
   DRV_WriteReg32(GPIO_MODE_A, (g_sfnor_pins.mode0 & SFNOR_MODE_A_KEEP) + SFNOR_MODE_A_SET);
   DRV_WriteReg32(GPIO_MODE_B, (g_sfnor_pins.mode1 & SFNOR_MODE_B_KEEP) + SFNOR_MODE_B_SET);
}

/**********************************************************
Description : Restore the pin registers; bit 11 goes back through the set
              or clear register.
Input       : None
Output      : None
Assumptions : was sub_FFF03196 (0xFFF03196).
***********************************************************/
void sfnor_pinRestore(void)
{
   DRV_WriteReg32(GPIO_MODE_A, g_sfnor_pins.mode0);
   DRV_WriteReg32(GPIO_MODE_B, g_sfnor_pins.mode1);
   DRV_WriteReg16(GPIO_DIR1, g_sfnor_pins.dir);
   if (0 != (g_sfnor_pins.dout & SFNOR_PIN_CS))
   {
      DRV_WriteReg16(GPIO_DOUT1_SET, DRV_Reg16(GPIO_DOUT1_SET) | SFNOR_PIN_CS);
   }
   else
   {
      DRV_WriteReg16(GPIO_DOUT1_CLR, DRV_Reg16(GPIO_DOUT1_CLR) | SFNOR_PIN_CS);
   }
}

/**********************************************************
Description : Transfer mode (1: single line), set once the controller is
              idle or after 1 ms.
Input       : mode
Output      : None
Assumptions : was sub_FFF031E4 (0xFFF031E4).
***********************************************************/
void sfnorc_setMode(kal_uint32 mode)
{
   kal_uint32 v = DRV_Reg32(SFNORC_MAC_CTL);
   kal_uint32 dur;
   kal_uint32 start;

   if (1 == mode)
   {
      v = (v & ~0x10) | 0x8;
   }
   else
   {
      v |= 0x18;
   }
   dur   = bl_msToTicks(SFNOR_IDLE_MS);
   start = bl_getTick();
   while (0 == bl_isTimeout(start, dur))
   {
      if (0 != (DRV_Reg32(SFNORC_STA) & SFNORC_STA_IDLE))
      {
         break;
      }
   }
   DRV_WriteReg32(SFNORC_MAC_CTL, v);
}

/**********************************************************
Description : Start the transfer and wait for its end (no timeout).
Input       : None
Output      : None
Assumptions : was sub_FFF03226 (0xFFF03226).
***********************************************************/
void sfnorc_run(void)
{
   DRV_SetBits32(SFNORC_MAC_CTL, 0xC);
   while (0 == (DRV_Reg32(SFNORC_MAC_CTL) & 0x2))
   {
   }
   while (0 != (DRV_Reg32(SFNORC_MAC_CTL) & 0x1))
   {
   }
}

/**********************************************************
Description : Leave the transfer mode.
Input       : None
Output      : None
Assumptions : was sub_FFF0323E (0xFFF0323E).
***********************************************************/
void sfnorc_stop(void)
{
   DRV_ClearBits32(SFNORC_MAC_CTL, 0x1C);
}

/**********************************************************
Description : General transfer: copy out_len bytes into the GPRAM, run,
              copy in_len reply bytes out of it.
Input       : mode, out, in, out_len, in_len
Output      : None
Assumptions : was sub_FFF0324A (0xFFF0324A).
***********************************************************/
void sfnor_cmd(kal_uint32 mode, const kal_uint8 *out, kal_uint8 *in, kal_uint32 out_len, kal_uint32 in_len)
{
   volatile kal_uint32 *g = (volatile kal_uint32 *)SFNORC_GPRAM;
   volatile kal_uint8  *r;
   kal_uint32           i = 0;
   kal_uint32           k;
   kal_uint32           w;

   while (i < out_len)
   {
      k = 0;
      w = 0;
      while ((i < out_len) && (k < 4))
      {
         ((kal_uint8 *)&w)[k] = out[i];
         i++;
         k++;
      }
      *g = w;
      g++;
   }
   DRV_WriteReg32(SFNORC_MAC_OUTL, out_len);
   DRV_WriteReg32(SFNORC_MAC_INL, in_len);
   sfnorc_setMode(mode);
   sfnorc_run();
   sfnorc_stop();
   r = (volatile kal_uint8 *)(SFNORC_GPRAM + out_len);
   for (i = 0; i < in_len; i++)
   {
      *in++ = *r++;
   }
}

/**********************************************************
Description : Send a command list: {mode (1 or 3), length, bytes} ... until
              another mode byte.
Input       : list (may be 0)
Output      : None
Assumptions : was sub_FFF032B2 (0xFFF032B2).  Only reached through
              0xFFF032EE, which nothing calls.
***********************************************************/
void sfnor_sendList(const kal_uint8 *list)
{
   kal_uint32 i = 0;

   if (0 != list)
   {
      while ((1 == list[i]) || (3 == list[i]))
      {
         sfnor_cmd(list[i], list + i + 2, 0, list[i + 1], 0);
         i += list[i + 1] + 2;
      }
   }
}

/**********************************************************
Description : Controller idle?
Input       : None
Output      : 1 idle, 0 busy
Assumptions : was sub_FFF032DE (0xFFF032DE).
***********************************************************/
kal_uint32 sfnorc_isIdle(void)
{
   if (0 != (DRV_Reg32(SFNORC_STA) & SFNORC_STA_IDLE))
   {
      return 1;
   }
   return 0;
}

/**********************************************************
Description : sfnor_sendList.  Not referenced.
Input       : list
Output      : None
Assumptions : was sub_FFF032EE (0xFFF032EE).  Not in IDA's function list.
***********************************************************/
void sfnor_sendListAlias(const kal_uint8 *list)
{
   sfnor_sendList(list);
}

/**********************************************************
Description : READ ID: three bytes.
Input       : id (out, 3 bytes)
Output      : None
Assumptions : was sub_FFF032F0 (0xFFF032F0).
***********************************************************/
void sfnor_readId(kal_uint8 *id)
{
   kal_uint8 cmd = SFNOR_CMD_READ_ID;

   sfnor_cmd(1, &cmd, id, 1, 3);
}

/**********************************************************
Description : Bit 0 of 0xA0140018.  Not referenced.
Input       : None
Output      : 0 / 1
Assumptions : was sub_FFF0330A (0xFFF0330A).  Not in IDA's function list.
***********************************************************/
kal_uint32 sfnorc_miscBit0(void)
{
   if (0 != (DRV_Reg32(SFNORC_MISC_STA) & 1))
   {
      return 1;
   }
   return 0;
}

/**********************************************************
Description : Bits 12-15 of 0xA0140018.  Not referenced.
Input       : None
Output      : the field
Assumptions : was sub_FFF0331A (0xFFF0331A).  Not in IDA's function list.
***********************************************************/
kal_uint32 sfnorc_miscField(void)
{
   return (DRV_Reg32(SFNORC_MISC_STA) << 16) >> 28;
}

/**********************************************************
Description : Pulse bit 3 of the controller register.
Input       : None
Output      : None
Assumptions : was sub_FFF03324 (0xFFF03324).
***********************************************************/
void sfnorc_kick(void)
{
   DRV_SetBits32(SFNORC_MAC_CTL, 0x8);
   DRV_ClearBits32(SFNORC_MAC_CTL, 0x8);
}
