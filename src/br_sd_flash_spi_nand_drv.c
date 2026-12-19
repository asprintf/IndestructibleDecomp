/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_drv.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND controller driver (0xA0240000): commands, page reads, geometry
 *   and bad-block checks.
 *
 * Source:
 * -------
 *   ROM 0xFFF00ED4 .. 0xFFF016CF, one object of the ROM (its literal pool, ARM/Thumb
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
#include "br_sd_flash_spi_nand.h"

#define SNAND_RDY_US             (6000)

#define SNAND_RESET_US           (10000)

#define SNAND_POWER_US           (10000)

#define SNAND_CTRL_US            (10)

#define SNAND_CHUNK              (128)

#define SNAND_SFC_MISC_CLR       (0x10000000)

#define SNAND_SFC_BUSY_MASK      (0x1F0F0000)   /* a 16-bit read never has these bits */

#define SNAND_SPARE_BAD_BITS     (7)

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

#define SNAND_GPRAM8(i)          (*(volatile kal_uint8 *)(SNANDC_GPRAM + (i)))

/**********************************************************
Description : bl_delayUs wrapper.  Not referenced.
Input       : us
Output      : None
Assumptions : was sub_FFF00ED4 (0xFFF00ED4).  Not in IDA's function list.
***********************************************************/
void snand_delayUs(kal_uint32 us)
{
   bl_delayUs(us);
}
/**********************************************************
Description : bl_delayMs wrapper.  Not referenced.
Input       : ms
Output      : None
Assumptions : was sub_FFF00EDC (0xFFF00EDC).
***********************************************************/
void snand_delayMs(kal_uint32 ms)
{
   bl_delayMs(ms);
}
/**********************************************************
Description : Byte swap.
Input       : v
Output      : v with its bytes reversed
Assumptions : was sub_FFF00EE4 (0xFFF00EE4).
***********************************************************/
kal_uint32 snand_swap32(kal_uint32 v)
{
   kal_uint32 r = 0;

   r |= v >> 24;
   r |= (v >> 8) & 0xFF00;
   r |= (v << 8) & 0xFF0000;
   r |= v << 24;
   return r;
}
/**********************************************************
Description : Command word for the GPRAM: command byte, then the three
              low bytes of addr, most significant first.
Input       : cmd, addr
Output      : the word
Assumptions : was sub_FFF00F02 (0xFFF00F02).
***********************************************************/
kal_uint32 snand_cmdAddr(kal_uint32 cmd, kal_uint32 addr)
{
   return ((snand_swap32(addr) >> 8) << 8) | (kal_uint8)cmd;
}
/**********************************************************
Description : Controller transfer mode (1: single line).
Input       : mode
Output      : None
Assumptions : was sub_FFF00F18 (0xFFF00F18).
***********************************************************/
void snandc_setMode(kal_uint32 mode)
{
   kal_uint32 v = DRV_Reg32(SNANDC_MAC_CTL);

   if (1 == mode)
   {
      v = (v & ~0x10) | 0x8;
   }
   else
   {
      v |= 0x18;
   }
   DRV_WriteReg32(SNANDC_MAC_CTL, v);
}
/**********************************************************
Description : Start the transfer and wait for its end (no timeout).
Input       : None
Output      : None
Assumptions : was sub_FFF00F32 (0xFFF00F32).
***********************************************************/
void snandc_run(void)
{
   DRV_SetBits32(SNANDC_MAC_CTL, 0xC);
   while (0 == (DRV_Reg32(SNANDC_MAC_CTL) & 0x2))
   {
   }
   while (0 != (DRV_Reg32(SNANDC_MAC_CTL) & 0x1))
   {
   }
}
/**********************************************************
Description : Leave the transfer mode.
Input       : None
Output      : None
Assumptions : was sub_FFF00F4A (0xFFF00F4A).
***********************************************************/
void snandc_stop(void)
{
   DRV_ClearBits32(SNANDC_MAC_CTL, 0x1C);
}
/**********************************************************
Description : Send a command of up to 4 bytes, nothing received.
Input       : word (command byte in the low byte), len
Output      : None
Assumptions : was sub_FFF00F56 (0xFFF00F56).
***********************************************************/
void snand_cmdWord(kal_uint32 word, kal_uint32 len)
{
   DRV_WriteReg32(SNANDC_GPRAM, word);
   DRV_WriteReg32(SNANDC_MAC_OUTL, len);
   DRV_WriteReg32(SNANDC_MAC_INL, 0);
   snandc_setMode(1);
   snandc_run();
   snandc_stop();
}
/**********************************************************
Description : General transfer: copy out_len bytes into the GPRAM, run,
              copy in_len reply bytes out of it.
Input       : mode, out, in, out_len, in_len
Output      : None
Assumptions : was sub_FFF00F74 (0xFFF00F74).
***********************************************************/
void snand_cmd(kal_uint32 mode, const kal_uint8 *out, kal_uint8 *in, kal_uint32 out_len, kal_uint32 in_len)
{
   volatile kal_uint32 *g;
   volatile kal_uint8  *r;
   kal_uint32           i;
   kal_uint32           k;
   kal_uint32           w;
   kal_uint8           *b;

   b = (kal_uint8 *)&w;
   i = 0;
   g = (volatile kal_uint32 *)SNANDC_GPRAM;

   while (i < out_len)
   {
      k = 0;
      w = 0;
      while ((i < out_len) && (k < 4))
      {
         b[k] = out[i];
         i++;
         k++;
      }
      *g = w;
      g++;
   }
   DRV_WriteReg32(SNANDC_MAC_OUTL, out_len);
   DRV_WriteReg32(SNANDC_MAC_INL, in_len);
   snandc_setMode(mode);
   snandc_run();
   snandc_stop();
   i = 0;
   r = (volatile kal_uint8 *)(SNANDC_GPRAM + out_len);
   for (; i < in_len; i++, r++)
   {
      *in++ = *r;
   }
}
/**********************************************************
Description : Read sectors of one page: load the page into the cache
              (remapped), wait for ready (6 ms), then read the data in
              128-byte pieces from column col and, if spare is given, the
              first fdm_size spare bytes of each sector.
Input       : page, col, nsect, buf, spare (may be 0)
Output      : 0, SNAND_ERR_ECC (uncorrectable) or the remap error
Assumptions : was sub_FFF00FDC (0xFFF00FDC).
***********************************************************/
kal_uint32 snand_readSectors(kal_uint32 page, kal_uint32 col, kal_uint32 nsect, kal_uint8 *buf, kal_uint8 *volatile spare)
{
   kal_uint32   status;
   snand_dev_t *dev  = SNAND_DEV;
   kal_uint32   phys = 0;
   kal_uint32   pos  = col;
   kal_uint32   sta;
   kal_uint32   dur;
   kal_uint32   start;
   kal_uint32   t;
   kal_uint32   n;
   kal_uint32   chunk;
   kal_uint32   j;
   kal_uint32   from;
   volatile kal_uint8 *src;
   kal_uint8   *dst;

   (void)spare;      /* FAKE MATCH: the ROM reads spare (a volatile parameter) once here and drops it */
   status = snand_mapPage(page, &phys);
   if (status >= SNAND_OK_LIMIT)
   {
      return status;
   }
   DRV_WriteReg32(SNANDC_GPRAM, snand_cmdAddr(SNAND_CMD_PAGE_READ, phys));
   DRV_WriteReg32(SNANDC_MAC_OUTL, 4);
   DRV_WriteReg32(SNANDC_MAC_INL, 0);
   snandc_setMode(1);
   snandc_run();
   snandc_stop();

   sta = (SNAND_FEAT_STATUS << 8) | SNAND_CMD_GET_FEATURE;
   DRV_WriteReg32(SNANDC_GPRAM, sta);
   DRV_WriteReg32(SNANDC_MAC_OUTL, 2);
   DRV_WriteReg32(SNANDC_MAC_INL, 1);
   dur   = bl_usToTicks(SNAND_RDY_US);
   start = bl_getTick();
   t = 0;
   while (1 != t)
   {
      snandc_setMode(1);
      snandc_run();
      snandc_stop();
      sta = SNAND_GPRAM8(2);
      if (0 == (sta & SNAND_STA_BUSY))
      {
         break;
      }
      t = bl_isTimeout(start, dur);
   }
   if (2 == ((sta << 26) >> 30))
   {
      status = SNAND_ERR_ECC;
   }

   n = dev->page_size - pos;
   if ((nsect << 9) < n)
   {
      n = nsect << 9;
   }
   dst = buf;
   while (0 != n)
   {
      DRV_WriteReg32(SNANDC_GPRAM, snand_cmdAddr(SNAND_CMD_READ_CACHE, pos << 8));
      DRV_WriteReg32(SNANDC_MAC_OUTL, 4);
      src = (volatile kal_uint8 *)(SNANDC_GPRAM + 4);
      if (n >= SNAND_CHUNK)
      {
         chunk = SNAND_CHUNK;
         n    -= SNAND_CHUNK;
      }
      else
      {
         chunk = n;
         n     = 0;
      }
      DRV_WriteReg32(SNANDC_MAC_INL, chunk);
      snandc_setMode(1);
      snandc_run();
      snandc_stop();
      for (j = 0; j < chunk; j++, src++, dst++)
      {
         *dst = *src;
      }
      pos += chunk;
   }

   if (0 != spare)
   {
      from = (col >> 9) * dev->spare_size + dev->page_size;
      n    = dev->spare_size * dev->sectors + dev->page_size - from;
      DRV_WriteReg32(SNANDC_GPRAM, snand_cmdAddr(SNAND_CMD_READ_CACHE, from << 8));
      DRV_WriteReg32(SNANDC_MAC_OUTL, 4);
      DRV_WriteReg32(SNANDC_MAC_INL, n);
      snandc_setMode(1);
      snandc_run();
      snandc_stop();
      dst = spare;
      src = (volatile kal_uint8 *)(SNANDC_GPRAM + 4);
      for (t = 0; t < nsect; t++)
      {
         for (j = 0; j < dev->fdm_size; j++)
         {
            *(dst + dev->fdm_size * t + j) = *(src + dev->spare_size * t + j);
         }
      }
   }
   return status;
}
/**********************************************************
Description : snand_readSectors with the sector count of the context.
Input       : page, col, buf, spare
Output      : as snand_readSectors
Assumptions : was sub_FFF0115A (0xFFF0115A).
***********************************************************/
kal_uint32 snand_readCur(kal_uint32 page, kal_uint32 col, kal_uint8 *buf, kal_uint8 *spare)
{
   snand_dev_t *dev = SNAND_DEV;

   return snand_readSectors(page, col, dev->nsect, buf, spare);
}
/**********************************************************
Description : Read nsect sectors of a page from raw position pos (data and
              spare interleaved; turned into a data column).
Input       : page, pos, nsect, buf, spare, three arguments not used
Output      : as snand_readSectors
Assumptions : was sub_FFF01178 (0xFFF01178).
***********************************************************/
kal_uint32 snand_readPage(kal_uint32 page, kal_uint32 pos, kal_uint32 nsect, kal_uint8 *buf,
                          kal_uint8 *spare, kal_uint32 unused1, kal_uint32 unused2, kal_uint32 unused3)
{
   snand_dev_t *dev = SNAND_DEV;

   (void)unused1;
   (void)unused2;
   (void)unused3;
   dev->nsect = nsect;
   return snand_readCur(page, BROM_UDIV(dev->spare_size + 512, pos) << 9, buf, spare);
}
/**********************************************************
Description : Set the page geometry and the spare layout.
Input       : geom, spare
Output      : None
Assumptions : was sub_FFF011A8 (0xFFF011A8).  Unknown spare sizes keep the
              previous layout.
***********************************************************/
void snand_setGeometry(const snand_geom_t *geom, const snand_spare_t *spare)
{
   snand_dev_t *dev  = SNAND_DEV;
   kal_uint16   size = geom->page_size;

   dev->page_size = size;
   dev->sectors   = (kal_uint8)(size >> 9);
   switch (spare->spare)
   {
      case 16:
         dev->fdm_size   = 8;
         dev->spare_size = 16;
         break;
      case 26:
      case 27:
         dev->fdm_size   = 8;
         dev->spare_size = 26;
         break;
      case 28:
         dev->fdm_size   = 8;
         dev->spare_size = 28;
         break;
   }
   dev->addr_cycle  = (kal_uint8)geom->addr_cycle;
   dev->block_pages = spare->block_pages;
   dev->sector_bits = (dev->fdm_size + 512) << 3;
}
/**********************************************************
Description : Number of set bits among the low `bits` bits.
Input       : v, bits
Output      : count
Assumptions : was sub_FFF01202 (0xFFF01202).
***********************************************************/
kal_uint32 snand_countOnes(kal_uint32 v, kal_uint32 bits)
{
   kal_uint32 i = 0;
   kal_uint32 n = 0;

   while (i < bits)
   {
      if (0 != ((v >> i) & 1))
      {
         n++;
      }
      i++;
   }
   return n;
}
/**********************************************************
Description : Bad-block check: the first spare byte of pages 0 and 1 (and,
              on pages of 2 KB or more, of the third- and last-but-one
              page) must have at least 7 bits set.  Pages that cannot be
              read are not counted.
Input       : block
Output      : 1 bad, 0 good
Assumptions : was sub_FFF0121E (0xFFF0121E).
***********************************************************/
kal_uint32 snand_isBadBlock(kal_uint32 block)
{
   kal_uint32   p      = 0;
   snand_dev_t *dev    = SNAND_DEV;
   kal_uint32   n;
   kal_uint8   *marker = dev->spare;
   kal_uint32   i;
   kal_uint8    m;

   n = 1;
   for (p = 0; p < 2; p++)
   {
      for (i = 0; i < n; i++)
      {
         if (snand_readPage(dev->block_pages * block + p, (dev->spare_size + 512) * i, 1, dev->page, dev->spare,
                            0, 1, 1) >= SNAND_ERR_BAD_LIMIT)
         {
            break;
         }
         m = *marker;
         if (snand_countOnes(m, 8) < SNAND_SPARE_BAD_BITS)
         {
            return 1;
         }
      }
   }
   if (dev->page_size >= 2048)
   {
      for (p = dev->block_pages - 3; p < dev->block_pages; p += 2)
      {
         for (i = 0; i < n; i++)
         {
            if (snand_readPage(dev->block_pages * block + p, (dev->spare_size + 512) * i, 1, dev->page, dev->spare,
                               0, 1, 1) >= SNAND_ERR_BAD_LIMIT)
            {
               break;
            }
            m = *marker;
            if (snand_countOnes(m, 8) < SNAND_SPARE_BAD_BITS)
            {
               return 1;
            }
         }
      }
   }
   return 0;
}
/**********************************************************
Description : Read len bytes from page on (whole pages, then whole sectors,
              then a partial sector through the context buffer).  Stops
              at a bad block (0x30) or, with SNAND_RD_STOP_AT_BLOCK, at the
              end of a block (2).
Input       : page, buf (word aligned), len, flags, next_page / left (out,
              may be 0)
Output      : status (< 0x30 ok)
Assumptions : was sub_FFF0130C (0xFFF0130C).
***********************************************************/
kal_uint32 snand_read(kal_uint32 page, kal_uint8 *buf, kal_uint32 len, kal_uint32 flags,
                      kal_uint32 *next_page, kal_uint32 *left)
{
   kal_uint32     status = 0;
   kal_uint32     psz;
   kal_uint32     ppb;
   kal_uint32     col;
   kal_uint32     full;
   kal_uint32     sects;
   kal_uint32     tail;
   kal_uint32     cnt;
   snand_dev_t   *dev    = SNAND_DEV;
   kal_uint8     *p;
   kal_uint32     rest;
   kal_uint32     pg;

   if ((0 == buf) || (0 == len))
   {
      return SNAND_ERR_ARG;
   }
   if (0 != ((kal_uint32)buf << 30))
   {
      return SNAND_ERR_ALIGN;
   }
   psz  = dev->page_size;
   ppb  = dev->block_pages;
   p    = buf;
   rest = len;
   pg   = page;
   col  = 0;
   cnt  = 0;
   if (psz > 512)
   {
      full  = rest / psz;
      sects = (rest % psz) >> 9;
      tail  = (rest % psz) & 0x1FF;
   }
   else
   {
      full  = rest / psz;
      sects = 0;
      tail  = rest % psz;
   }
   if ((0 == (flags & SNAND_RD_NO_BAD_CHECK)) && (1 == snand_isBadBlock(BROM_UDIV(ppb, pg))))
   {
      status = SNAND_ERR_BAD_BLOCK;
      goto out;
   }
   while (cnt < full)
   {
      status = snand_readPage(pg, 0, dev->sectors, p, dev->spare, 0, 1, 1);
      if (status >= SNAND_OK_LIMIT)
      {
         goto out;
      }
      p += psz;
      cnt++;
      pg++;
      rest -= psz;
      if ((0 != rest) && (0 == ((ppb - 1) & pg)))
      {
         if (0 != (flags & SNAND_RD_STOP_AT_BLOCK))
         {
            status = SNAND_STOP_AT_BLOCK;
            goto out;
         }
         if (1 == snand_isBadBlock(BROM_UDIV(ppb, pg)))
         {
            status = SNAND_ERR_BAD_BLOCK;
            goto out;
         }
      }
   }
   if (0 < sects)
   {
      status = snand_readPage(pg, 0, sects, p, dev->spare, 0, 1, 1);
      if (status >= SNAND_OK_LIMIT)
      {
         goto out;
      }
      p    += sects << 9;
      if (status && status)   /* FAKE MATCH: more uses of status give it r5, as in the ROM */
      {
      }
      col   = (sects << 9) + dev->spare_size * sects;
      rest -= sects << 9;
   }
   if (0 < tail)
   {
      status = snand_readPage(pg, col, 1, dev->page, dev->spare, 0, 1, 1);
      if (status >= SNAND_OK_LIMIT)
      {
         goto out;
      }
      __rt_memcpy(p, dev->page, tail);
      rest -= tail;
   }
   if ((0 < sects) || (0 < tail))
   {
      pg++;
   }
out:
   if (0 != next_page)
   {
      *next_page = pg;
   }
   if (0 != left)
   {
      *left = rest;
   }
   return status;
}
/**********************************************************
Description : Take a device record (the next stage's entry) and set the
              geometry from it.
Input       : info (64 bytes)
Output      : None
Assumptions : was sub_FFF014AE (0xFFF014AE).
***********************************************************/
void snand_setInfo(const snand_info_t *info)
{
   snand_dev_t   *dev = SNAND_DEV;
   kal_uint32     sect;
   snand_spare_t  spare;

   __rt_memcpy_w(&dev->info, info, SNAND_INFO_LEN);
   sect = dev->info.geom.page_size >> 9;     /* 512-byte sectors per page, at least 1 */
   spare.spare       = (kal_uint16)(dev->info.spare_size / ((0 != sect) ? sect : 1));
   spare.block_pages = dev->info.block_pages;
   snand_setGeometry(&dev->info.geom, &spare);
}
/**********************************************************
Description : READ ID: three bytes (dummy, maker, device).
Input       : id (out, 3 bytes)
Output      : None
Assumptions : was sub_FFF014F4 (0xFFF014F4).
***********************************************************/
void snand_readId(kal_uint8 *id)
{
   kal_uint8 cmd = SNAND_CMD_READ_ID;

   snand_cmd(1, &cmd, id, 1, 3);
}
/**********************************************************
Description : Reset.  Bit 0: controller (wait for its FIFO, reset, clear
              bit 28 of 0xA0240538); bit 1: flash (RESET command, 30 us,
              then poll the status byte for up to 10 ms).
Input       : what
Output      : None
Assumptions : was sub_FFF0150E (0xFFF0150E).  The controller busy wait
              tests 16-bit reads against 0x1F0F0000 and never loops; the
              flash poll re-runs the command in the GPRAM.
***********************************************************/
void snand_reset(kal_uint32 what)
{
   kal_uint8  sta = SNAND_CMD_RESET;
   kal_uint32 dur;
   kal_uint32 start;
   kal_uint32 t;
   kal_uint32 v;

   if (0 != (what & 1))
   {
      dur   = bl_usToTicks(SNAND_CTRL_US);
      start = bl_getTick();
      t = 0;
      while (1 != t)
      {
         if (0 == (DRV_Reg16(SNANDC_FIFO_STA) << 20))
         {
            break;
         }
         t = bl_isTimeout(start, dur);
      }
      DRV_WriteReg16(SNANDC_RESET, 3);
      dur   = bl_usToTicks(SNAND_CTRL_US);
      start = bl_getTick();
      for (;;)
      {
         if (0 == (DRV_Reg16(SNANDC_BUSY) & SNAND_SFC_BUSY_MASK))
         {
            break;
         }
         bl_isTimeout(start, dur);
      }
      v = DRV_Reg32(SNANDC_MISC) | SNAND_SFC_MISC_CLR;
      DRV_WriteReg32(SNANDC_MISC, v);
      DRV_WriteReg32(SNANDC_MISC, v & ~SNAND_SFC_MISC_CLR);
   }
   if (0 != (what & 2))
   {
      snand_cmd(1, &sta, 0, 1, 0);
      bl_delayUs(30);
      dur   = bl_usToTicks(SNAND_RESET_US);
      start = bl_getTick();
      t = 0;
      while (1 != t)
      {
         snandc_setMode(1);
         snandc_run();
         snandc_stop();
         sta = SNAND_GPRAM8(2);
         if (0 == (sta & SNAND_STA_BUSY))
         {
            break;
         }
         t = bl_isTimeout(start, dur);
      }
   }
}
/**********************************************************
Description : Wait for the flash after an operation (snand_reset(2)).
Input       : unused
Output      : None
Assumptions : was sub_FFF015D0 (0xFFF015D0).
***********************************************************/
void snand_waitReady(kal_uint32 unused)
{
   snand_reset(2);

   (void)unused;
}
/**********************************************************
Description : Switch the on-chip ECC (feature 0xB0 bit 4) if needed.
Input       : on (1) / off
Output      : None
Assumptions : was sub_FFF015D4 (0xFFF015D4).
***********************************************************/
void snand_setEcc(kal_uint32 on)
{
   kal_uint32 cfg;
   kal_uint32 v;

   DRV_WriteReg32(SNANDC_GPRAM, (SNAND_FEAT_CONFIG << 8) | SNAND_CMD_GET_FEATURE);
   DRV_WriteReg32(SNANDC_MAC_OUTL, 2);
   DRV_WriteReg32(SNANDC_MAC_INL, 1);
   snandc_setMode(1);
   snandc_run();
   snandc_stop();
   cfg = SNAND_GPRAM8(2);
   if (1 == on)
   {
      v = cfg | SNAND_CFG_ECC_EN;
   }
   else
   {
      v = cfg & ~SNAND_CFG_ECC_EN;
   }
   if (cfg != v)
   {
      snand_cmdWord(SNAND_CMD_WRITE_ENABLE, 1);
      snand_cmdWord((v << 16) | (SNAND_FEAT_CONFIG << 8) | SNAND_CMD_SET_FEATURE, 3);
   }
}
/**********************************************************
Description : Power on: controller reset, pins, 10 ms, ECC on, flash reset.
Input       : a, b (not used)
Output      : None
Assumptions : was sub_FFF01624 (0xFFF01624).
***********************************************************/
void snand_powerOn(kal_uint32 a, kal_uint32 b)
{
   kal_uint32 dur;

   (void)a;
   (void)b;
   snand_reset(1);
   snand_hook();
   snand_clearBmt();
   snand_hookOn(1);
   snand_pinmux(1);
   dur = bl_usToTicks(SNAND_POWER_US);
   while (0 == bl_isTimeout(0, dur))
   {
   }
   snand_setEcc(1);
   snand_reset(2);
}
/**********************************************************
Description : Power off: pins back, controller reset.
Input       : None
Output      : None
Assumptions : was sub_FFF01662 (0xFFF01662).
***********************************************************/
void snand_powerOff(void)
{
   snand_pinmux(0);
   snand_hookOn(0);
   snand_reset(1);
   snand_hook();
}
/**********************************************************
Description : Is a SPI-NAND there?  READ ID gives a dummy byte (0x00 or
              0xFF) and then an ID that differs from it.
Input       : None
Output      : 1 found, 0 not
Assumptions : was sub_FFF0167C (0xFFF0167C).
***********************************************************/
kal_uint32 snand_detect(void)
{
   kal_uint8  id[4];
   kal_uint32 ret = 0;
   kal_uint32 i;

   snand_readId(id);
   if ((0 == id[0]) || (0xFF == id[0]))
   {
      for (i = 1; i < 3; i++)
      {
         if (id[i] != id[0])
         {
            ret = 1;
         }
      }
   }
   return ret;
}
