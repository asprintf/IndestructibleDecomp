/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_msdc_drv.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   MSDC controller driver (0xA0270000): commands, data transfer, card
 *   registers, clock and bus set-up.
 *
 * Source:
 * -------
 *   ROM 0xFFF01CD8 .. 0xFFF02F43, one object of the ROM (its literal pool, ARM/Thumb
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
#include "br_hwcfg.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_header_block.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_msdc_export_v1.h"

/* Pins and power of the card slot.  [dump] addresses, names [guess] */
#define MSDC_PDN_SET             (0xA001010C)   /* bit 4: controller clock off */

#define MSDC_GPIO_PULL           (0xA0010234)   /* bit 0 */

#define MSDC_GPIO_DOUT_SET       (0xA0010318)

#define MSDC_GPIO_DOUT_CLR       (0xA0010328)

#define MSDC_GPIO_MODE_A         (0xA0020C80)

#define MSDC_GPIO_MODE_B         (0xA0020C90)

#define MSDC_POWER_PIN           (0x400)

#define MSDC_IOCON_DEFAULT       (0x01280009)

#define MSDC_IOCON1_KEEP         (0xFFFBFBBB)

#define MSDC_IOCON1_PULL         (0x00020222)

#define MSDC_IOCON_EDGE          (0x400)

#define MSDC_SDC_CFG_INIT        (0x50018200)

#define MSDC_SDC_CLK_EN          (0x10000)

#define MSDC_SDC_4BIT            (0x20000)

#define MSDC_CMD_WAIT            (0x226)    /* 1 ms steps */

#define MSDC_DATA_WAIT           (0x672)

#define MSDC_STOP_WAIT           (400)

#define MSDC_READY_WAIT          (0x898)

#define MSDC_OCR_WAIT            (0x44C)

#define MSDC_OCR_DELAY           (28)

#define MSDC_HS_SWITCH_CHECK     (0x00FFFFF1)

#define MSDC_HS_SWITCH_SET       (0x80FFFFF1)

#define MSDC_IF_COND             (0x1AA)

#define MSDC_OCR_HCS             (0x40000000)

#define MSDC_OCR_SD1             (0x00FF8000)

#define MSDC_OCR_SD2             (0x40FF8000)

#define MSDC_R1_APP_CMD          (0x20)

#define MSDC_R1_READY            (0x100)

#define MSDC_R1_STATE_TRAN       (4)

/* gcc: the value the ROM's register holds where the ROM reads a variable it
 * never set (ADS 1.2 builds the same code as the ROM and needs nothing). */
#ifdef __GNUC__
#define MSDC_AS_ROM(v, x)        ((v) = (x))
#else
#define MSDC_AS_ROM(v, x)
#endif

/* Local Function */
kal_uint32 msdc_checkR1(msdc_ctx_t *ctx);                                              /* sub_FFF01CD8 */

kal_uint32 msdc_isPresent(msdc_ctx_t *ctx);                                            /* 0xFFF01CF0 */

kal_uint32 msdc_waitData(msdc_ctx_t *ctx);                                             /* sub_FFF01CF4 */

kal_uint32 msdc_waitCmd(msdc_ctx_t *ctx);                                              /* sub_FFF01D5E */

kal_uint32 msdc_sendCmd(msdc_ctx_t *ctx, kal_uint32 cmd, kal_uint32 arg);              /* sub_FFF01DC6 */

void       msdc_setField(volatile kal_uint32 *reg, kal_uint32 val, kal_uint32 mask);   /* sub_FFF01E72 */

kal_uint32 msdc_switchFunc(msdc_ctx_t *ctx, kal_uint32 arg, kal_uint8 *buf);           /* sub_FFF01E96 */

kal_uint32 msdc_sdHighSpeed(msdc_ctx_t *ctx);                                          /* sub_FFF01F3A */

kal_uint32 msdc_clockOk(msdc_ctx_t *ctx, kal_uint32 clk);                              /* sub_FFF01FAE */

kal_uint32 msdc_getStatus(msdc_ctx_t *ctx, kal_uint32 rca, kal_uint32 *st);            /* sub_FFF01FF6 */

kal_uint32 msdc_waitDataBusy(msdc_ctx_t *ctx);                                         /* sub_FFF02018 */

kal_uint32 msdc_stopTrans(msdc_ctx_t *ctx, kal_uint32 wait);                           /* sub_FFF0209C */

void       msdc_resetFifo(msdc_ctx_t *ctx);                                            /* sub_FFF0215C */

kal_uint32 msdc_readBlocks(msdc_ctx_t *ctx, kal_uint32 addr, kal_uint8 *buf, kal_uint32 nblk); /* sub_FFF02186 */

kal_uint32 msdc_setBlkLen(msdc_ctx_t *ctx, kal_uint32 len);                            /* sub_FFF022A4 */

void       msdc_parseScr(msdc_ctx_t *ctx, const kal_uint8 *scr);                       /* sub_FFF022F4 */

kal_uint32 msdc_appCmd(msdc_ctx_t *ctx, kal_uint32 rca);                               /* sub_FFF02326 */

kal_uint32 msdc_readScr(msdc_ctx_t *ctx, kal_uint32 *scr);                             /* sub_FFF02354 */

kal_uint32 msdc_testRead(msdc_ctx_t *ctx);                                             /* sub_FFF023FE */

kal_uint32 msdc_checkStatus(msdc_ctx_t *ctx);                                          /* sub_FFF02478 */

kal_uint32 msdc_verifyClock(msdc_ctx_t *ctx);                                          /* sub_FFF0248A */

void       msdc_powerPin(kal_uint32 off);                                              /* sub_FFF024CC */

void       msdc_pinmux(void);                                                          /* sub_FFF024E8 */

void       msdc_nullsub(void);                                                         /* 0xFFF02532 */

void       msdc_ioDefault(void);                                                       /* sub_FFF02534 */

void       msdc_hwInit(msdc_ctx_t *ctx);                                               /* sub_FFF0253E */

kal_uint32 msdc_setClock(msdc_ctx_t *ctx, kal_uint32 khz);                             /* sub_FFF025D0 */

kal_uint32 msdc_setCardDetect(msdc_ctx_t *ctx, kal_uint32 arg);                        /* sub_FFF0268C */

kal_uint32 msdc_setBusWidth(msdc_ctx_t *ctx, kal_uint32 width);                        /* sub_FFF026BC */

kal_uint32 msdc_select(msdc_ctx_t *ctx, kal_uint32 rca);                               /* sub_FFF02724 */

void       msdc_getBits(void *dst, const kal_uint8 *src, kal_int32 start, kal_int32 len); /* sub_FFF0274C */

void       msdc_parseCsd(msdc_ctx_t *ctx, const kal_uint8 *csd);                       /* sub_FFF027B2 */

kal_uint32 msdc_readCsd(msdc_ctx_t *ctx, kal_uint32 rca, kal_uint32 *csd);             /* sub_FFF0297E */

kal_uint32 msdc_readRca(msdc_ctx_t *ctx, kal_uint16 *rca);                             /* sub_FFF029B0 */

void       msdc_parseCid(msdc_ctx_t *ctx, const kal_uint8 *cid);                       /* sub_FFF029DE */

kal_uint32 msdc_readCid(msdc_ctx_t *ctx, kal_uint32 *cid);                             /* sub_FFF02A3A */

kal_uint32 msdc_opCondHcs(msdc_ctx_t *ctx);                                            /* sub_FFF02A70 */

kal_uint32 msdc_opCondFixed(msdc_ctx_t *ctx);                                          /* sub_FFF02BDA */

kal_uint32 msdc_opCond(msdc_ctx_t *ctx);                                               /* sub_FFF02D48 */

kal_uint32 msdc_goIdle(msdc_ctx_t *ctx);                                               /* sub_FFF02D64 */

kal_uint32 msdc_ifCond(msdc_ctx_t *ctx);                                               /* sub_FFF02D7A */

kal_uint32 msdc_identify(msdc_ctx_t *ctx);                                             /* sub_FFF02DB6 */

kal_uint32 msdc_cardSetup(msdc_ctx_t *ctx, msdc_req_t *req);                           /* sub_FFF02DD4 */

/**********************************************************
Description : Error bits of the R1 response.
Input       : ctx (unused)
Output      : 0 none, MSDC_ERR_R1_ERROR (bit 25), MSDC_ERR_R1 (others)
Assumptions : was sub_FFF01CD8 (0xFFF01CD8).
***********************************************************/
kal_uint32 msdc_checkR1(msdc_ctx_t *ctx)
{
   kal_uint32 r = DRV_Reg32(SDC_RESP0);

   (void)ctx;
   if (0 == (r >> 16))
   {
      return 0;
   }
   if (r & 0x2000000)
   {
      return MSDC_ERR_R1_ERROR;
   }
   return MSDC_ERR_R1;
}
/**********************************************************
Description : Card still there?
Input       : ctx (unused)
Output      : 1
Assumptions : was sub_FFF01CF0 (0xFFF01CF0).
***********************************************************/
kal_uint32 msdc_isPresent(msdc_ctx_t *ctx)
{
   (void)ctx;
   return 1;
}
/**********************************************************
Description : Wait for the end of a data transfer.
Input       : ctx
Output      : 0, MSDC_ERR_DAT_TIMEOUT, MSDC_ERR_DAT_CRC, MSDC_ERR_DAT_WAIT
Assumptions : was sub_FFF01CF4 (0xFFF01CF4).
***********************************************************/
kal_uint32 msdc_waitData(msdc_ctx_t *ctx)
{
   kal_uint32 n = 0;
   kal_uint32 sta;

   ctx->timeout = 0;
   do
   {
      if (n <= MSDC_DATA_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
      sta = DRV_Reg16(SDC_DATSTA);
   } while ((0 == sta) && msdc_isPresent(ctx) && (0 == ctx->timeout));
   ctx->dat_sta = sta;
   if (sta & 2)
   {
      return MSDC_ERR_DAT_TIMEOUT;
   }
   if ((sta >> 2) & 0xFF)
   {
      return MSDC_ERR_DAT_CRC;
   }
   if (sta & 1)
   {
      return 0;
   }
   if (ctx->timeout)
   {
      return MSDC_ERR_DAT_WAIT;
   }
   return 0;
}
/**********************************************************
Description : Wait for the end of a command.
Input       : ctx
Output      : 0, MSDC_ERR_CMD_TIMEOUT, MSDC_ERR_CMD_CRC, MSDC_ERR_CMD_WAIT
Assumptions : was sub_FFF01D5E (0xFFF01D5E).
***********************************************************/
kal_uint32 msdc_waitCmd(msdc_ctx_t *ctx)
{
   kal_uint32 n = 0;
   kal_uint32 sta;

   ctx->timeout = 0;
   do
   {
      if (n <= MSDC_CMD_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
      sta = DRV_Reg16(SDC_CMDSTA);
   } while ((0 == sta) && msdc_isPresent(ctx) && (0 == ctx->timeout));
   ctx->cmd_sta = sta;
   if (sta & 2)
   {
      return MSDC_ERR_CMD_TIMEOUT;
   }
   if (sta & 4)
   {
      return MSDC_ERR_CMD_CRC;
   }
   if (sta & 1)
   {
      return 0;
   }
   if (ctx->timeout)
   {
      return MSDC_ERR_CMD_WAIT;
   }
   return 0;
}
/**********************************************************
Description : Send a command and wait for its response.
Input       : ctx, cmd (SDC_CMD word), arg
Output      : 0, MSDC_ERR_CMD_BUSY, or a msdc_waitCmd status
Assumptions : was sub_FFF01DC6 (0xFFF01DC6).  CMD12 waits for SDC_STA
              bit 1, every other command for bit 0.
***********************************************************/
kal_uint32 msdc_sendCmd(msdc_ctx_t *ctx, kal_uint32 cmd, kal_uint32 arg)
{
   kal_uint32 n = 0;
   kal_uint32 ret;

   ctx->timeout = 0;
   if (MSDC_CMD12 != cmd)
   {
      while ((DRV_Reg16(SDC_STA) & 1) && msdc_isPresent(ctx) && (0 == ctx->timeout))
      {
         if (n <= MSDC_CMD_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ctx->timeout = 1;
         }
      }
   }
   else
   {
      while ((DRV_Reg16(SDC_STA) & 2) && msdc_isPresent(ctx) && (0 == ctx->timeout))
      {
         if (n <= MSDC_CMD_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ctx->timeout = 1;
         }
      }
   }
   if (ctx->timeout)
   {
      return MSDC_ERR_CMD_BUSY;
   }
   ctx->cmd_sta = DRV_Reg16(SDC_CMDSTA);
   ctx->dat_sta = DRV_Reg16(SDC_DATSTA);
   DRV_WriteReg32(SDC_ARG, arg);
   DRV_WriteReg32(SDC_CMD, cmd);
   ret = msdc_waitCmd(ctx);
   if (ret)
   {
      return ret;
   }
   return 0;
}
/**********************************************************
Description : Write val into the field `mask` of a register.
Input       : reg, val, mask (must not be 0: the ROM loops forever)
Output      : None
Assumptions : was sub_FFF01E72 (0xFFF01E72).
***********************************************************/
void msdc_setField(volatile kal_uint32 *reg, kal_uint32 val, kal_uint32 mask)
{
   kal_uint8  i = 0;
   kal_uint32 v = *reg;

   while (!((mask >> i++) & 1))
   {
   }
   v &= ~mask;
   *reg = (val << (i - 1)) | v;
}
/**********************************************************
Description : CMD6 (switch function) and its 64-byte status.
Input       : ctx, arg, buf (64 bytes)
Output      : 0, MSDC_ERR_FIFO_GONE, MSDC_ERR_FIFO_WAIT, or a command /
              data / R1 status
Assumptions : was sub_FFF01E96 (0xFFF01E96).  The ROM writes the block
              length 64 into MSDC_CFG, not SDC_CFG, and never clears the
              counter of its FIFO wait (it starts at whatever its register
              held; 0 in the tests).
***********************************************************/
kal_uint32 msdc_switchFunc(msdc_ctx_t *ctx, kal_uint32 arg, kal_uint8 *buf)
{
   kal_uint32 n;
   kal_uint32 i;
   kal_uint32 w;
   kal_uint32 ret;

   MSDC_AS_ROM(n, 0);
   msdc_setField((volatile kal_uint32 *)MSDC_CFG, 64, 0xFFF);
   ret = msdc_sendCmd(ctx, MSDC_CMD6, arg);
   if (ret)
   {
      return ret;
   }
   ret = msdc_checkR1(ctx);
   if (ret)
   {
      return ret;
   }
   ctx->timeout = 0;
   i = 0;
   do
   {
      if (n <= MSDC_DATA_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
      if (!msdc_isPresent(ctx))
      {
         return MSDC_ERR_FIFO_GONE;
      }
      if (ctx->timeout)
      {
         return MSDC_ERR_FIFO_WAIT;
      }
      if (DRV_Reg16(MSDC_STA) & 4)
      {
         w = DRV_Reg32(MSDC_DAT);
         buf[4 * i]     = (kal_uint8)w;
         buf[4 * i + 1] = (kal_uint8)(w >> 8 & 0xFF);
         buf[4 * i + 2] = (kal_uint8)(w >> 16 & 0xFF);
         buf[4 * i + 3] = (kal_uint8)(w >> 24);
         i++;
      }
   } while (i < 16);
   ret = msdc_waitData(ctx);
   if (ret)
   {
      return ret;
   }
   return msdc_checkR1(ctx);
}
/**********************************************************
Description : Switch an SD card to high speed: query with CMD6 mode 0,
              then set with mode 1 when function 1 of group 1 is offered.
Input       : ctx
Output      : 0, MSDC_ERR_SWITCH, or a msdc_switchFunc status
Assumptions : was sub_FFF01F3A (0xFFF01F3A).  Sets MSDC_F_HS_SUPPORT.
***********************************************************/
kal_uint32 msdc_sdHighSpeed(msdc_ctx_t *ctx)
{
   kal_uint8  *st;
   kal_uint32 ret;
   kal_uint32 max_cur;
   kal_uint32 support;
   kal_uint32 group1;

   ret = msdc_switchFunc(ctx, MSDC_HS_SWITCH_CHECK, ctx->data);
   if (ret)
   {
      return ret;
   }
   st = ctx->data;
   max_cur = (st[0] << 8) | st[1];
   support = (st[12] << 8) | st[13];
   group1  = st[16] & 0xF;
   if (0 == max_cur)
   {
      return MSDC_ERR_SWITCH;
   }
   if ((support & 2) && (1 == group1))
   {
      ret = msdc_switchFunc(ctx, MSDC_HS_SWITCH_SET, st);
      if (ret)
      {
         return ret;
      }
      max_cur = (st[0] << 8) | st[1];
      group1  = st[16] & 0xF;
      if (0 == max_cur)
      {
         return MSDC_ERR_SWITCH;
      }
      if (1 == group1)
      {
         ctx->flags |= MSDC_F_HS_SUPPORT;
      }
      return 0;
   }
   return MSDC_ERR_SWITCH;
}
/**********************************************************
Description : Is `clk` within what the card and the board allow?
Input       : ctx, clk (kHz)
Output      : 1 yes, 0 no
Assumptions : was sub_FFF01FAE (0xFFF01FAE).  Without MSDC_F_SD the limit
              comes from the EXT_CSD device type (never set here).
***********************************************************/
kal_uint32 msdc_clockOk(msdc_ctx_t *ctx, kal_uint32 clk)
{
   kal_uint32 max = 25000;
   kal_uint32 f   = ctx->flags;
   kal_uint32 m26 = 26000;
   kal_uint8  t;

   if (f & MSDC_F_SD)
   {
      if (f & MSDC_F_HS_SUPPORT)
      {
         max = 50000;
      }
      else if (f & MSDC_F_26M)
      {
         max = m26;
      }
   }
   else
   {
      t = ctx->ext_csd[196];
      if (t & 2)
      {
         max = 52000;
      }
      else if (t & 1)
      {
         max = m26;
      }
   }
   if (ctx->max_clk < max)
   {
      max = ctx->max_clk;
   }
   if (clk <= max)
   {
      return 1;
   }
   return 0;
}
/**********************************************************
Description : CMD13 (card status).
Input       : ctx, rca, st (R1 response)
Output      : 0, MSDC_ERR_STATUS (error bits), or a command status
Assumptions : was sub_FFF01FF6 (0xFFF01FF6).
***********************************************************/
kal_uint32 msdc_getStatus(msdc_ctx_t *ctx, kal_uint32 rca, kal_uint32 *st)
{
   kal_uint32 ret;
   kal_uint32 r;

   ret = msdc_sendCmd(ctx, MSDC_CMD13, rca << 16);
   if (ret)
   {
      return ret;
   }
   r = DRV_Reg32(SDC_RESP0);
   *st = r;
   if (r >> 16)
   {
      return MSDC_ERR_STATUS;
   }
   return 0;
}
/**********************************************************
Description : Wait while the data line is busy.
Input       : ctx
Output      : 0 or MSDC_ERR_DATA_BUSY
Assumptions : was sub_FFF02018 (0xFFF02018).
***********************************************************/
kal_uint32 msdc_waitDataBusy(msdc_ctx_t *ctx)
{
   kal_uint32 n = 0;

   ctx->timeout = 0;
   while ((DRV_Reg16(SDC_STA) & 0x10) && msdc_isPresent(ctx) && (0 == ctx->timeout))
   {
      if (n <= MSDC_DATA_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
   }
   if ((0 == (DRV_Reg16(SDC_STA) & 0x10)) && (0 == ctx->timeout))
   {
      return 0;
   }
   return MSDC_ERR_DATA_BUSY;
}
/**********************************************************
Description : CMD12 (stop a multiple block read), up to 30 tries, then wait
              until the card is ready for data again.
Input       : ctx, wait (also wait for the data line first)
Output      : 0, MSDC_ERR_STOP_BUSY, MSDC_ERR_STOP_WAIT, or a command /
              status
Assumptions : was sub_FFF0209C (0xFFF0209C).
***********************************************************/
kal_uint32 msdc_stopTrans(msdc_ctx_t *ctx, kal_uint32 wait)
{
   kal_uint32 st;
   kal_uint32 i;
   kal_uint32 n;
   kal_uint32 ret;

   i = 0;
   while (i < 30)
   {
      ret = msdc_sendCmd(ctx, MSDC_CMD12, 0);
      if (0 == ret)
      {
         break;
      }
      i++;
   }
   if (i >= 30)
   {
      return ret;
   }
   if (wait)
   {
      msdc_waitDataBusy(ctx);
   }
   n = 0;
   ctx->timeout = 0;
   while ((DRV_Reg16(SDC_STA) & 0x10) && msdc_isPresent(ctx) && (0 == ctx->timeout))
   {
      if (n <= MSDC_STOP_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
   }
   if (ctx->timeout)
   {
      return MSDC_ERR_STOP_BUSY;
   }
   n = 0;
   while (msdc_isPresent(ctx) && (0 == ctx->timeout))
   {
      ret = msdc_getStatus(ctx, ctx->rca, &st);
      if (ret)
      {
         return ret;
      }
      if (st & MSDC_R1_READY)
      {
         break;
      }
      if (n <= MSDC_READY_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
   }
   if (ctx->timeout)
   {
      return MSDC_ERR_STOP_WAIT;
   }
   return 0;
}
/**********************************************************
Description : Reset the controller FIFO; wait up to 2 ms for it.
Input       : ctx
Output      : None
Assumptions : was sub_FFF0215C (0xFFF0215C).
***********************************************************/
void msdc_resetFifo(msdc_ctx_t *ctx)
{
   kal_uint32 n = 2;

   DRV_SetBits32(MSDC_CFG, 2);
   while ((DRV_Reg32(MSDC_CFG) & 2) && n)
   {
      ctx->delay(1);
      n--;
   }
}
/**********************************************************
Description : Read nblk 512-byte blocks (CMD17 / CMD18) into buf.
Input       : ctx, addr (block or byte address), buf, nblk
Output      : 0, MSDC_ERR_NO_BUF, MSDC_ERR_READ_WAIT, or a command / data /
              status; also kept in ctx->err
Assumptions : was sub_FFF02186 (0xFFF02186).  After one block the card
              status is polled (twice at most) for the transfer state;
              after more, CMD12 stops the read.
***********************************************************/
kal_uint32 msdc_readBlocks(msdc_ctx_t *ctx, kal_uint32 addr, kal_uint8 *buf, kal_uint32 nblk)
{
   kal_uint32 ret;
   kal_uint32 words;
   kal_uint32 n;
   kal_uint32 i;
   kal_uint32 w;
   kal_uint32 st;
   kal_uint32 retry;

   if (0 == buf)
   {
      return MSDC_ERR_NO_BUF;
   }
   n = 0;
   words = nblk << 7;
   msdc_resetFifo(ctx);
   ret = msdc_sendCmd(ctx, (1 == nblk) ? MSDC_CMD17 : MSDC_CMD18, addr);
   if (ret)
   {
      goto fail;
   }
   i = 0;
   for (;;)
   {
      if (DRV_Reg16(MSDC_STA) & 4)
      {
         w = DRV_Reg32(MSDC_DAT);
         buf[4 * i]     = (kal_uint8)w;
         buf[4 * i + 1] = (kal_uint8)(w >> 8 & 0xFF);
         buf[4 * i + 2] = (kal_uint8)(w >> 16 & 0xFF);
         buf[4 * i + 3] = (kal_uint8)(w >> 24);
         i++;
         if (i >= words)
         {
            break;
         }
         n = 0;
      }
      else
      {
         if (n <= MSDC_DATA_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ret = MSDC_ERR_READ_WAIT;
            goto fail;
         }
      }
   }
   ret = msdc_waitData(ctx);
   if (ret)
   {
      goto fail;
   }
   msdc_resetFifo(ctx);
   if (1 == nblk)
   {
      for (retry = 10; (DRV_Reg16(SDC_STA) & 0x10) && retry; retry--)
      {
         ctx->delay(1);
      }
      retry = 2;
      do
      {
         ret = msdc_getStatus(ctx, ctx->rca, &st);
         if (ret)
         {
            goto fail;
         }
         ctx->delay(1);
         retry--;
      } while ((MSDC_R1_STATE_TRAN != ((st >> 9) & 0xF)) && retry);
   }
   else
   {
      ret = msdc_stopTrans(ctx, 0);
      if (0 < ret)
      {
         goto fail;
      }
   }
   msdc_resetFifo(ctx);
   ctx->err = (kal_uint8)ret;
   return ret;

fail:
   ctx->err = (kal_uint8)ret;
   msdc_resetFifo(ctx);
   if (nblk > 1)
   {
      msdc_stopTrans(ctx, 0);
   }
   msdc_getStatus(ctx, ctx->rca, &st);
   st = DRV_Reg16(SDC_DATSTA);
   return ret;
}
/**********************************************************
Description : CMD16 (block length).
Input       : ctx, len
Output      : 0, MSDC_ERR_BLKLEN (> 2048), MSDC_ERR_PARTIAL (shorter than
              the card allows), or a command status
Assumptions : was sub_FFF022A4 (0xFFF022A4).  The R1 check result is
              ignored.
***********************************************************/
kal_uint32 msdc_setBlkLen(msdc_ctx_t *ctx, kal_uint32 len)
{
   kal_uint32 v_;
   kal_uint32 ret;

   if (len > 0x800)
   {
      return MSDC_ERR_BLKLEN;
   }
   if (!ctx->read_bl_partial && (ctx->max_blklen > len))
   {
      return MSDC_ERR_PARTIAL;
   }
   ret = msdc_sendCmd(ctx, MSDC_CMD16, len);
   if (ret)
   {
      return ret;
   }
   msdc_checkR1(ctx);
   ctx->blklen = len;
   v_ = DRV_Reg32(SDC_CFG);
   DRV_WriteReg32(SDC_CFG, (v_ >> 12) << 12);
   DRV_SetBits32(SDC_CFG, len);
   return 0;
}
/**********************************************************
Description : Take the SCR fields.
Input       : ctx, scr (8 bytes as read)
Output      : None
Assumptions : was sub_FFF022F4 (0xFFF022F4).
***********************************************************/
void msdc_parseScr(msdc_ctx_t *ctx, const kal_uint8 *scr)
{
   kal_uint8 v = scr[0] & 0xF;

   ctx->scr_spec = v;
   if (v)
   {
      ctx->flags |= MSDC_F_SCR_SPEC;
   }
   ctx->scr_erase_state = scr[1] >> 7;
   ctx->scr_security    = (scr[1] >> 4) & 7;
   ctx->scr_bus_widths  = scr[1] & 0xF;
}
/**********************************************************
Description : CMD55 (the next command is an application command).
Input       : ctx, rca
Output      : 0, MSDC_ERR_APP_CMD, or a command / R1 status
Assumptions : was sub_FFF02326 (0xFFF02326).
***********************************************************/
kal_uint32 msdc_appCmd(msdc_ctx_t *ctx, kal_uint32 rca)
{
   kal_uint32 ret;

   ret = msdc_sendCmd(ctx, MSDC_CMD55, rca << 16);
   if (ret)
   {
      return ret;
   }
   ret = msdc_checkR1(ctx);
   if (ret)
   {
      return ret;
   }
   if (!(DRV_Reg32(SDC_RESP0) & MSDC_R1_APP_CMD))
   {
      return MSDC_ERR_APP_CMD;
   }
   return 0;
}
/**********************************************************
Description : ACMD51 (SCR, 8 bytes).
Input       : ctx, scr (2 words)
Output      : 0, MSDC_ERR_FIFO_GONE, MSDC_ERR_FIFO_WAIT, or a status
Assumptions : was sub_FFF02354 (0xFFF02354).
***********************************************************/
kal_uint32 msdc_readScr(msdc_ctx_t *ctx, kal_uint32 *scr)
{
   kal_uint32 n;
   kal_uint32 i;
   kal_uint32 ret;

   ret = msdc_setBlkLen(ctx, 8);
   if (ret)
   {
      return ret;
   }
   ret = msdc_appCmd(ctx, ctx->rca);
   if (ret)
   {
      return ret;
   }
   ret = msdc_sendCmd(ctx, MSDC_ACMD51, 0);
   if (ret)
   {
      return ret;
   }
   ret = msdc_checkR1(ctx);
   if (ret)
   {
      return ret;
   }
   n = 0;
   ctx->timeout = 0;
   i = 0;
   do
   {
      if (n <= MSDC_DATA_WAIT)
      {
         ctx->delay(1);
         n++;
      }
      else
      {
         ctx->timeout = 1;
      }
      if (!msdc_isPresent(ctx))
      {
         return MSDC_ERR_FIFO_GONE;
      }
      if (ctx->timeout)
      {
         return MSDC_ERR_FIFO_WAIT;
      }
      if (DRV_Reg16(MSDC_STA) & 4)
      {
         scr[i] = DRV_Reg32(MSDC_DAT);
         i++;
      }
   } while (i < 2);
   ret = msdc_waitData(ctx);
   if (ret)
   {
      return ret;
   }
   msdc_parseScr(ctx, (const kal_uint8 *)scr);
   msdc_resetFifo(ctx);
   return 0;
}
/**********************************************************
Description : Test the clock: SCR, block length 512, read blocks 6 .. 1.
Input       : ctx
Output      : MSDC_TEST_READ_OK (1) or MSDC_ERR_TEST_READ
Assumptions : was sub_FFF023FE (0xFFF023FE).  Never 0, so msdc_verifyClock
              always tries twice.  Without MSDC_F_SD the ROM tests its
              context pointer (never 0) as the SCR status: always
              MSDC_ERR_TEST_READ.
***********************************************************/
kal_uint32 msdc_testRead(msdc_ctx_t *ctx)
{
   kal_uint32 scr[2];
   kal_uint32 ret;
   kal_uint32 i;

   MSDC_AS_ROM(ret, (kal_uint32)ctx);
   if (ctx->flags & MSDC_F_SD)
   {
      ret = msdc_readScr(ctx, scr);
   }
   if (ret)
   {
      goto fail;
   }
   ret = msdc_setBlkLen(ctx, BROM_BDEV_SECTOR);
   if (ret)
   {
      goto fail;
   }
   for (i = 6; (0 == ret) && (0 < i); i--)
   {
      if (ctx->flags & MSDC_F_BLOCK_ADDR)
      {
         ret = msdc_readBlocks(ctx, i, ctx->data, 1);
      }
      else
      {
         ret = msdc_readBlocks(ctx, i << 9, ctx->data, 1);
      }
   }
   if (ret)
   {
      goto fail;
   }
   return MSDC_TEST_READ_OK;

fail:
   return MSDC_ERR_TEST_READ;
}
/**********************************************************
Description : Card status check, as an error code.
Input       : ctx
Output      : 0 or MSDC_ERR_CHECK
Assumptions : was sub_FFF02478 (0xFFF02478).
***********************************************************/
kal_uint32 msdc_checkStatus(msdc_ctx_t *ctx)
{
   kal_uint32 st[2];
   kal_uint32 ret;

   ret = msdc_getStatus(ctx, ctx->rca, st);
   if (ret)
   {
      ret = MSDC_ERR_CHECK;
   }
   return ret;
}
/**********************************************************
Description : Check the card at the new clock, twice.
Input       : ctx
Output      : 0 or the last failure
Assumptions : was sub_FFF0248A (0xFFF0248A).  Both passes clear the same
              bit.
***********************************************************/
kal_uint32 msdc_verifyClock(msdc_ctx_t *ctx)
{
   kal_int32  i = 0;
   kal_uint32 ret;

   DRV_ClearBits32(MSDC_CLKCTL, 0x40);
   do
   {
      if (0 == i)
      {
         DRV_ClearBits32(MSDC_CLKCTL, 0x80);
      }
      else
      {
         DRV_ClearBits32(MSDC_CLKCTL, 0x80);
      }
      ret = msdc_checkStatus(ctx);
      if (0 == ret)
      {
         ret = msdc_testRead(ctx);
         if (0 == ret)
         {
            return 0;
         }
      }
      i++;
   } while (i < 2);
   return ret;
}
/**********************************************************
Description : Card power pin.
Input       : off (0: power on)
Output      : None
Assumptions : was sub_FFF024CC (0xFFF024CC).
***********************************************************/
void msdc_powerPin(kal_uint32 off)
{
   kal_uint32 v;

   if (off)
   {
      v = DRV_Reg32(MSDC_GPIO_DOUT_SET);
      DRV_WriteReg32(MSDC_GPIO_DOUT_SET, v | MSDC_POWER_PIN);
   }
   else
   {
      v = DRV_Reg32(MSDC_GPIO_DOUT_CLR);
      DRV_WriteReg32(MSDC_GPIO_DOUT_CLR, v | MSDC_POWER_PIN);
   }
}
/**********************************************************
Description : Switch the card pins to the controller.
Input       : None
Output      : None
Assumptions : was sub_FFF024E8 (0xFFF024E8).
***********************************************************/
void msdc_pinmux(void)
{
   kal_uint32 v;

   DRV_SetBits32(MSDC_IOCON1, 0x6000);
   v = DRV_Reg32(MSDC_GPIO_MODE_A);
   v = (v << 12) >> 12;
   v |= 0x22200000;
   DRV_WriteReg32(MSDC_GPIO_MODE_A, v);
   v = DRV_Reg32(MSDC_GPIO_MODE_A);
   v &= ~0xF0000;
   v |= 0x20000;
   DRV_WriteReg32(MSDC_GPIO_MODE_A, v);
   DRV_WriteReg32(MSDC_GPIO_MODE_B, ((DRV_Reg32(MSDC_GPIO_MODE_B) >> 4) << 4) | 2);
   v = DRV_Reg32(MSDC_GPIO_MODE_A);
   v &= ~0xF000;
   v |= 0x2000;
   DRV_WriteReg32(MSDC_GPIO_MODE_A, v);
}
/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : was nullsub_5 (0xFFF02532).
***********************************************************/
void msdc_nullsub(void)
{
}
/**********************************************************
Description : Default pad set-up of the controller.
Input       : None
Output      : None
Assumptions : was sub_FFF02534 (0xFFF02534).
***********************************************************/
void msdc_ioDefault(void)
{
   DRV_WriteReg32(MSDC_IOCON, MSDC_IOCON_DEFAULT);
}
/**********************************************************
Description : Controller on (once): clock, pull-ups, card detect.
Input       : ctx
Output      : None
Assumptions : was sub_FFF0253E (0xFFF0253E).  With card-detect level 2 a
              low detect pin means "card present".
***********************************************************/
void msdc_hwInit(msdc_ctx_t *ctx)
{
   kal_uint32 ps;
   kal_uint32 v;

   if (1 == ctx->hw_on)
   {
      return;
   }
   ctx->flags = 0;
   v = (DRV_Reg32(MSDC_GPIO_PULL) >> 1) << 1;
   DRV_WriteReg32(MSDC_GPIO_PULL, v);
   v = DRV_Reg32(MSDC_PDN_SET) & ~0x10;
   DRV_WriteReg32(MSDC_PDN_SET, v);
   DRV_WriteReg32(MSDC_CFG, DRV_Reg32(MSDC_CFG) |(1));
   DRV_WriteReg32(MSDC_IOCON1, DRV_Reg32(MSDC_IOCON1) & MSDC_IOCON1_KEEP);
   DRV_WriteReg32(MSDC_IOCON1, DRV_Reg32(MSDC_IOCON1) | MSDC_IOCON1_PULL);
   DRV_WriteReg32(MSDC_CFG, DRV_Reg32(MSDC_CFG) |(0x200000));
   DRV_WriteReg32(MSDC_CFG, DRV_Reg32(MSDC_CFG) & ~(0x0F000000));
   DRV_WriteReg32(MSDC_CFG, DRV_Reg32(MSDC_CFG) |(0x01000000));
   ctx->cd_level = 2;
   DRV_WriteReg32(MSDC_PS, DRV_Reg32(MSDC_PS) |(7));
   ps = DRV_Reg32(MSDC_PS);
   ctx->ps = ps;
   if (ps & 8)
   {
      if (2 == ctx->cd_level)
      {
         ctx->present = 0;
      }
      else
      {
         ctx->present = 1;
      }
   }
   else
   {
      if (2 == ctx->cd_level)
      {
         ctx->present = 1;
      }
      else
      {
         ctx->present = 0;
      }
   }
   ctx->hw_on = 1;
}
/**********************************************************
Description : Set the card clock: the divider that comes closest to `khz`
              from below.
Input       : ctx, khz
Output      : 0 or MSDC_ERR_CLOCK (no divider gives a clock)
Assumptions : was sub_FFF025D0 (0xFFF025D0).  The ROM keeps the locals on
              the stack (volatile); the clock source stays 0.
***********************************************************/
kal_uint32 msdc_setClock(msdc_ctx_t *ctx, kal_uint32 khz)
{
   kal_int32  best = 0xFFFFFFF;
   kal_int32  diff;
   kal_uint32 div0;                     /* divider field 0 divides by 2 */
   kal_uint32 d;
   kal_uint32 cur;
   kal_uint32 n;
   volatile struct
   {
      kal_uint32 use_src;
      kal_uint32 use_div;
      kal_uint32 clk;
      kal_uint32 src;
      kal_uint32 i;
      kal_uint32 c;
   } v;

   v.clk = 0;
   v.src = 0;
   v.i   = 0;
   div0  = 2;

   for (; v.i < 0xFF; v.i++)
   {
      n = ctx->src_clk;
      cur = v.i;
      d = div0;
      if (0 != cur)
      {
         d = v.i << 2;
      }
      v.c = BROM_UDIV(d, n);
      if (v.c <= khz)
      {
         diff = khz - v.c;
         if (diff <= best)
         {
            best    = diff;
            v.clk     = v.c;
            v.use_src = v.src;
            v.use_div = v.i;
            if (0 == diff)
            {
               break;
            }
         }
      }
   }
   if (0 != v.clk)
   {
      DRV_ClearBits32(SDC_CFG, MSDC_SDC_CLK_EN);
      DRV_ClearBits32(MSDC_CFG, 0x18);
      DRV_SetBits32(MSDC_CFG, v.use_src << 3);
      DRV_ClearBits32(MSDC_CFG, 0xFF00);
      DRV_SetBits32(MSDC_CFG, v.use_div << 8);
      DRV_WriteReg32(SDC_CFG, DRV_Reg32(SDC_CFG) |(MSDC_SDC_CLK_EN));
      ctx->clk = v.clk;
      if (ctx->clk >= 25000)
      {
         DRV_SetBits32(MSDC_IOCON, MSDC_IOCON_EDGE);
      }
      else
      {
         DRV_ClearBits32(MSDC_IOCON, MSDC_IOCON_EDGE);
      }
      return 0;
   }
   return MSDC_ERR_CLOCK;
}
/**********************************************************
Description : ACMD42 (card-detect pull-up).
Input       : ctx, arg (0: off)
Output      : 0 or a status
Assumptions : was sub_FFF0268C (0xFFF0268C).
***********************************************************/
kal_uint32 msdc_setCardDetect(msdc_ctx_t *ctx, kal_uint32 arg)
{
   kal_uint32 ret;

   ret = msdc_appCmd(ctx, ctx->rca);
   if (ret)
   {
      return ret;
   }
   ret = msdc_sendCmd(ctx, MSDC_ACMD42, arg);
   if (ret)
   {
      return ret;
   }
   ret = msdc_checkR1(ctx);
   if (ret)
   {
      return ret;
   }
   ctx->cd_pullup = 0;
   return ret;
}
/**********************************************************
Description : ACMD6 (bus width).
Input       : ctx, width (0: 1 bit, 2: 4 bits)
Output      : 0, MSDC_ERR_WIDTH (4 bits not offered), or a status
Assumptions : was sub_FFF026BC (0xFFF026BC).
***********************************************************/
kal_uint32 msdc_setBusWidth(msdc_ctx_t *ctx, kal_uint32 width)
{
   kal_uint32 ret;

   if ((2 == width) && !(ctx->scr_bus_widths & 4))
   {
      return MSDC_ERR_WIDTH;
   }
   ret = msdc_appCmd(ctx, ctx->rca);
   if (ret)
   {
      return ret;
   }
   ret = msdc_sendCmd(ctx, MSDC_ACMD6, width);
   if (ret)
   {
      return ret;
   }
   ret = msdc_checkR1(ctx);
   if (ret)
   {
      return ret;
   }
   if (2 == width)
   {
      DRV_SetBits32(SDC_CFG, MSDC_SDC_4BIT);
      ctx->bus_width = 4;
   }
   else if (0 == width)
   {
      DRV_ClearBits32(SDC_CFG, MSDC_SDC_4BIT);
      ctx->bus_width = 1;
   }
   return 0;
}
/**********************************************************
Description : CMD7 (select the card).
Input       : ctx, rca
Output      : 0 or a status
Assumptions : was sub_FFF02724 (0xFFF02724).
***********************************************************/
kal_uint32 msdc_select(msdc_ctx_t *ctx, kal_uint32 rca)
{
   kal_uint32 ret;

   ret = msdc_sendCmd(ctx, MSDC_CMD7, rca << 16);
   if (ret)
   {
      return ret;
   }
   ret = msdc_waitDataBusy(ctx);
   if (ret)
   {
      return ret;
   }
   ret = msdc_checkR1(ctx);
   if (ret)
   {
      return ret;
   }
   return 0;
}
/**********************************************************
Description : Copy `len` bits from bit `start` of a little-endian bit
              string to bit 0 of dst.
Input       : dst, src, start, len
Output      : None
Assumptions : was sub_FFF0274C (0xFFF0274C).  Only ceil(len / 8) bytes of
              dst are cleared first; callers then read whole words.
***********************************************************/
void msdc_getBits(void *dst, const kal_uint8 *src, kal_int32 start, kal_int32 len)
{
   kal_int32  i;
   kal_uint16 byte;
   kal_uint16 bit;

   __rt_memclr(((kal_uint8 *)dst), ((kal_uint32)len >> 3) + ((len & 7) ? 1 : 0));
   for (i = 0; i < len; i++)
   {
      byte = (kal_uint16)((start + i) / 8);
      bit  = (kal_uint16)((start + i) % 8);
      ((kal_uint8 *)dst)[i / 8] |= ((src[byte] >> bit) & 1) << (i % 8);
   }
}
/**********************************************************
Description : Take the CSD fields and the capacity.
Input       : ctx, csd (16 bytes, RESP0 first)
Output      : None
Assumptions : was sub_FFF027B2 (0xFFF027B2).  The block-length fields
              become byte counts (1 << field); CSD 2.0 cards of type SDHC
              count 512 KB per C_SIZE step.
***********************************************************/
void msdc_parseCsd(msdc_ctx_t *ctx, const kal_uint8 *csd)
{
   msdc_ctx_t *c = ctx;
   const kal_uint8 *p = csd;
   kal_uint32 mult;
   kal_uint32 c_size;

   c_size = 0;
   mult   = 0;
   msdc_getBits(&c->csd_struct, p, 126, 2);
   msdc_getBits(&c->taac, p, 112, 8);
   msdc_getBits(&c->nsac, p, 104, 8);
   msdc_getBits(&c->tran_speed, p, 96, 8);
   msdc_getBits(&c->ccc, p, 84, 12);
   msdc_getBits(&c->read_bl_len, p, 80, 4);
   c->read_bl_len = 1 << c->read_bl_len;
   msdc_getBits(&c->read_bl_partial, p, 79, 1);
   msdc_getBits(&c->write_blk_misalign, p, 78, 1);
   msdc_getBits(&c->read_blk_misalign, p, 77, 1);
   msdc_getBits(&c->dsr_imp, p, 76, 1);
   msdc_getBits(&c->write_bl_partial, p, 21, 1);
   msdc_getBits(&c->write_bl_len, p, 22, 4);
   c->write_bl_len = 1 << c->write_bl_len;
   msdc_getBits(&c->wp_grp_enable, p, 31, 1);
   msdc_getBits(&c->sector_size, p, 39, 7);
   c->sector_size++;
   msdc_getBits(&c->wp_grp_size, p, 32, 7);
   c->wp_grp_size = (c->wp_grp_size + 1) * c->sector_size;
   msdc_getBits(&c->erase_blk_en, p, 46, 1);
   if ((MSDC_TYPE_SDHC == c->type) && (c->csd_struct >= 1))
   {
      msdc_getBits(&c_size, p, 48, 22);
      c->blocks = c_size + 1;
      c->capacity = ((kal_uint64)c->blocks << 9) << 10;
   }
   else
   {
      msdc_getBits(&mult, p, 47, 3);
      mult = 1 << (mult + 2);
      msdc_getBits(&c_size, p, 62, 12);
      c->blocks = (c_size + 1) * mult;
      c->capacity = ((kal_uint64)(c_size + 1) * mult) * c->read_bl_len;
   }
}
/**********************************************************
Description : CMD9 (CSD).
Input       : ctx, rca, csd (4 words)
Output      : 0 or a command status
Assumptions : was sub_FFF0297E (0xFFF0297E).
***********************************************************/
kal_uint32 msdc_readCsd(msdc_ctx_t *ctx, kal_uint32 rca, kal_uint32 *csd)
{
   kal_uint32 ret;
   kal_uint32 i;

   ret = msdc_sendCmd(ctx, MSDC_CMD9, rca << 16);
   if (ret)
   {
      return ret;
   }
   for (i = 0; i < 4; i++)
   {
      csd[i] = DRV_Reg32(SDC_RESP0 + 4 * i);
   }
   msdc_parseCsd(ctx, (const kal_uint8 *)csd);
   return 0;
}
/**********************************************************
Description : CMD3 (relative card address), SD cards only.
Input       : ctx, rca (out)
Output      : 0 or a command status
Assumptions : was sub_FFF029B0 (0xFFF029B0).  Without MSDC_F_SD only the
              state changes.
***********************************************************/
kal_uint32 msdc_readRca(msdc_ctx_t *ctx, kal_uint16 *rca)
{
   kal_uint32 ret;
   kal_uint32 v;

   if (ctx->flags & MSDC_F_SD)
   {
      ret = msdc_sendCmd(ctx, MSDC_CMD3, 0);
      if (ret)
      {
         return ret;
      }
      v = DRV_Reg32(SDC_RESP0) >> 16;
      *rca = (kal_uint16)v;
      ctx->rca = (kal_uint16)v;
   }
   ctx->state = 3;
   return 0;
}
/**********************************************************
Description : Take the CID fields.
Input       : ctx, cid (16 bytes, word aligned, RESP0 first)
Output      : None
Assumptions : was sub_FFF029DE (0xFFF029DE).
***********************************************************/
void msdc_parseCid(msdc_ctx_t *ctx, const kal_uint8 *cid)
{
   kal_uint8 i;

   ctx->cid_mid = cid[15];
   ctx->cid_oid = cid[13] + (cid[14] << 8);
   for (i = 0; i < 5; i++)
   {
      ctx->cid_pnm[i] = cid[8 + i];
   }
   ctx->cid_prv   = cid[7];
   ctx->cid_psn   = (((const kal_uint32 *)cid)[1] << 8) | cid[3];
   ctx->cid_month = cid[1] & 0xF;
   ctx->cid_year  = (cid[1] >> 4) + ((cid[2] & 0xF) << 4) + 2000;
}
/**********************************************************
Description : CMD2 (CID).
Input       : ctx, cid (4 words)
Output      : 0 or a command status
Assumptions : was sub_FFF02A3A (0xFFF02A3A).
***********************************************************/
kal_uint32 msdc_readCid(msdc_ctx_t *ctx, kal_uint32 *cid)
{
   kal_uint32 ret;
   kal_int32  i;

   ret = msdc_sendCmd(ctx, MSDC_CMD2, 0);
   if (ret)
   {
      return ret;
   }
   for (i = 0; i < 4; i++)
   {
      cid[i] = DRV_Reg32(SDC_RESP0 + 4 * i);
   }
   msdc_parseCid(ctx, (const kal_uint8 *)cid);
   ctx->state = 2;
   return 0;
}
/**********************************************************
Description : ACMD41 loop that sends the card's last answer back, with HCS
              from the second round on (for CMD8 cards).
Input       : ctx
Output      : 0, MSDC_ERR_VERSION .. MSDC_ERR_NOT_READY, or a status
Assumptions : was sub_FFF02A70 (0xFFF02A70).  Sets the OCR, MSDC_F_SD,
              MSDC_F_BLOCK_ADDR and the card type.
***********************************************************/
kal_uint32 msdc_opCondHcs(msdc_ctx_t *ctx)
{
   kal_uint32 total;
   kal_uint32 ocr = 0;
   kal_uint32 cnt = 0;
   kal_uint32 n;
   kal_uint32 ret;

   if (1 == ctx->sd_ver)
   {
      return MSDC_ERR_VERSION;
   }
   ctx->init_timeout = 0;
   ctx->timeout = 0;
   total = 0;
   for (;;)
   {
      n = 0;
      while ((DRV_Reg16(MSDC_STA) & 0x8000) && msdc_isPresent(ctx) && (0 == ctx->timeout))
      {
         if (n <= MSDC_CMD_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ctx->timeout = 1;
         }
      }
      if (ctx->timeout)
      {
         return MSDC_ERR_BUSY1;
      }
      ret = msdc_appCmd(ctx, 0);
      if (ret)
      {
         return ret;
      }
      total += n;
      n = 0;
      while ((DRV_Reg16(MSDC_STA) & 0x8000) && msdc_isPresent(ctx) && (0 == ctx->timeout))
      {
         if (n <= MSDC_CMD_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ctx->timeout = 1;
         }
      }
      if (ctx->timeout)
      {
         return MSDC_ERR_BUSY2;
      }
      if ((2 == ctx->sd_ver) && cnt)
      {
         ocr |= MSDC_OCR_HCS;
      }
      DRV_WriteReg32(SDC_ARG, ocr);
      DRV_WriteReg32(SDC_CMD, MSDC_ACMD41);
      ret = msdc_waitCmd(ctx);
      if (ret)
      {
         return ret;
      }
      ocr = DRV_Reg32(SDC_RESP0);
      cnt++;
      if (0 == ((ocr << 8) >> 23))
      {
         return MSDC_ERR_VOLTAGE;
      }
      if (!msdc_isPresent(ctx))
      {
         return MSDC_ERR_GONE;
      }
      total += n;
      if (1 == cnt)
      {
         continue;
      }
      if ((kal_int32)ocr < 0)
      {
         break;
      }
      if (total > MSDC_OCR_WAIT)
      {
         ctx->init_timeout = 1;
         break;
      }
      ctx->delay(MSDC_OCR_DELAY);
   }
   if (ctx->init_timeout)
   {
      return MSDC_ERR_NOT_READY;
   }
   ctx->unk_03f = 0;
   ctx->ocr = ocr;
   ctx->flags |= MSDC_F_SD;
   if (ocr & MSDC_OCR_HCS)
   {
      ctx->flags |= MSDC_F_BLOCK_ADDR;
      ctx->type = MSDC_TYPE_SDHC;
   }
   else if (2 == ctx->sd_ver)
   {
      ctx->type = MSDC_TYPE_SD2;
   }
   else
   {
      ctx->type = MSDC_TYPE_SD1;
   }
   ctx->state = 1;
   return 0;
}
/**********************************************************
Description : ACMD41 loop with a fixed argument (voltage window, HCS for
              CMD8 cards).
Input       : ctx
Output      : 0, MSDC_ERR_VERSION .. MSDC_ERR_NOT_READY, or a status
Assumptions : was sub_FFF02BDA (0xFFF02BDA).  An unknown sd_ver sends 0.
***********************************************************/
kal_uint32 msdc_opCondFixed(msdc_ctx_t *ctx)
{
   kal_uint32 arg = 0;
   kal_uint32 total;
   kal_uint32 n;
   kal_uint32 ocr;
   kal_uint32 ret;

   if (0 == ctx->sd_ver)
   {
      arg = MSDC_OCR_SD1;
   }
   else if (2 == ctx->sd_ver)
   {
      arg = MSDC_OCR_SD2;
   }
   else if (1 == ctx->sd_ver)
   {
      return MSDC_ERR_VERSION;
   }
   ctx->init_timeout = 0;
   ctx->timeout = 0;
   total = 0;
   for (;;)
   {
      n = 0;
      while ((DRV_Reg16(MSDC_STA) & 0x8000) && msdc_isPresent(ctx) && (0 == ctx->timeout))
      {
         if (n <= MSDC_CMD_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ctx->timeout = 1;
         }
      }
      if (ctx->timeout)
      {
         return MSDC_ERR_BUSY1;
      }
      ret = msdc_appCmd(ctx, 0);
      if (ret)
      {
         return ret;
      }
      total += n;
      n = 0;
      while ((DRV_Reg16(MSDC_STA) & 0x8000) && msdc_isPresent(ctx) && (0 == ctx->timeout))
      {
         if (n <= MSDC_CMD_WAIT)
         {
            ctx->delay(1);
            n++;
         }
         else
         {
            ctx->timeout = 1;
         }
      }
      if (ctx->timeout)
      {
         return MSDC_ERR_BUSY2;
      }
      DRV_WriteReg32(SDC_ARG, arg);
      DRV_WriteReg32(SDC_CMD, MSDC_ACMD41);
      ret = msdc_waitCmd(ctx);
      if (ret)
      {
         return ret;
      }
      ocr = DRV_Reg32(SDC_RESP0);
      if (0 == ((ocr << 8) >> 23))
      {
         return MSDC_ERR_VOLTAGE;
      }
      if (!msdc_isPresent(ctx))
      {
         return MSDC_ERR_GONE;
      }
      total += n;
      if ((kal_int32)ocr < 0)
      {
         break;
      }
      if (total > MSDC_OCR_WAIT)
      {
         ctx->init_timeout = 1;
         break;
      }
      ctx->delay(MSDC_OCR_DELAY);
   }
   if (ctx->init_timeout)
   {
      return MSDC_ERR_NOT_READY;
   }
   ctx->unk_03f = 0;
   ctx->ocr = ocr;
   ctx->flags |= MSDC_F_SD;
   if (ocr & MSDC_OCR_HCS)
   {
      ctx->flags |= MSDC_F_BLOCK_ADDR;
      ctx->type = MSDC_TYPE_SDHC;
   }
   else if (2 == ctx->sd_ver)
   {
      ctx->type = MSDC_TYPE_SD2;
   }
   else
   {
      ctx->type = MSDC_TYPE_SD1;
   }
   ctx->state = 1;
   return 0;
}
/**********************************************************
Description : ACMD41 until the card is ready; bit 9 of 0xA01C0020 picks
              the loop.
Input       : ctx
Output      : as msdc_opCondHcs / msdc_opCondFixed
Assumptions : was sub_FFF02D48 (0xFFF02D48).
***********************************************************/
kal_uint32 msdc_opCond(msdc_ctx_t *ctx)
{
   if (0 == brom_hwCfgBit9())
   {
      return msdc_opCondFixed(ctx);
   }
   return msdc_opCondHcs(ctx);
}
/**********************************************************
Description : CMD0 (go idle).
Input       : ctx
Output      : 0 or a command status
Assumptions : was sub_FFF02D64 (0xFFF02D64).
***********************************************************/
kal_uint32 msdc_goIdle(msdc_ctx_t *ctx)
{
   kal_uint32 ret;

   ret = msdc_sendCmd(ctx, MSDC_CMD0, 0);
   ctx->state = 0;
   return ret;
}
/**********************************************************
Description : CMD8 (interface condition, 2.7-3.6 V, pattern 0xAA).
Input       : ctx
Output      : sd_ver: 0 no answer (card back to idle), 1 wrong echo, 2 ok
Assumptions : was sub_FFF02D7A (0xFFF02D7A).  Reads RESP0 once first.
***********************************************************/
kal_uint32 msdc_ifCond(msdc_ctx_t *ctx)
{
   (void)DRV_Reg32(SDC_RESP0);
   if (msdc_sendCmd(ctx, MSDC_CMD8, MSDC_IF_COND))
   {
      msdc_goIdle(ctx);
      ctx->sd_ver = 0;
      return 0;
   }
   if (MSDC_IF_COND == DRV_Reg32(SDC_RESP0))
   {
      ctx->sd_ver = 2;
      return 2;
   }
   ctx->sd_ver = 1;
   return 1;
}
/**********************************************************
Description : CMD8, then ACMD41 until ready.
Input       : ctx
Output      : the card type, or MSDC_IDENT_FAIL
Assumptions : was sub_FFF02DB6 (0xFFF02DB6).
***********************************************************/
kal_uint32 msdc_identify(msdc_ctx_t *ctx)
{
   msdc_ifCond(ctx);
   if (0 == msdc_opCond(ctx))
   {
      return ctx->type;
   }
   return MSDC_IDENT_FAIL;
}
/**********************************************************
Description : Bring the card up (once) and set the data clock.
Input       : ctx, req (its retry flag halves the clock)
Output      : 0 or a status; also in ctx->err
Assumptions : was sub_FFF02DD4 (0xFFF02DD4).  The results of the clock
              settings are ignored.
***********************************************************/
kal_uint32 msdc_cardSetup(msdc_ctx_t *ctx, msdc_req_t *req)
{
   kal_uint32 ret;
   kal_uint32 cid[4];
   kal_uint32 csd[4];
   kal_uint32 scr[4];
   kal_uint16 rca;

   if (1 == ctx->ready)
   {
      return 0;
   }
   msdc_nullsub();
   msdc_resetFifo(ctx);
   DRV_WriteReg32(MSDC_CLKCTL, DRV_Reg32(MSDC_CLKCTL) & ~(0x80));
   DRV_WriteReg32(SDC_CFG, MSDC_SDC_CFG_INIT);
   ctx->clk_tab[0] = 97000;
   ctx->clk_tab[1] = 91000;
   ctx->clk_tab[2] = 73000;
   ctx->clk_tab[3] = 60600;
   ctx->src_clk = 26000;
   msdc_setClock(ctx, 240);
   DRV_WriteReg32(SDC_CFG, DRV_Reg32(SDC_CFG) & ~(MSDC_SDC_4BIT));
   ctx->blklen    = BROM_BDEV_SECTOR;
   ctx->rca       = 0;
   ctx->unk_03f   = 0;
   ctx->state     = 0;
   ctx->bus_width = 1;
   ctx->cd_pullup = 1;
   DRV_WriteReg32(MSDC_CFG, DRV_Reg32(MSDC_CFG) |(0x80));
   ctx->delay(1);
   DRV_WriteReg32(MSDC_CFG, DRV_Reg32(MSDC_CFG) & ~(0x80));
   ret = msdc_goIdle(ctx);
   if (ret)
   {
      goto end;
   }
   if (MSDC_IDENT_FAIL == msdc_identify(ctx))
   {
      ret = MSDC_ERR_NOT_READY;
      goto end;
   }
   ret = msdc_readCid(ctx, cid);
   if (ret)
   {
      goto end;
   }
   ret = msdc_readRca(ctx, &rca);
   if (ret)
   {
      goto end;
   }
   ret = msdc_readCsd(ctx, ctx->rca, csd);
   if (ret)
   {
      goto end;
   }
   ret = msdc_select(ctx, ctx->rca);
   if (ret)
   {
      goto end;
   }
   if (ctx->flags & MSDC_F_SD)
   {
      ret = msdc_readScr(ctx, scr);
      if (ret)
      {
         goto end;
      }
      if (!ctx->one_bit)
      {
         ret = msdc_setBusWidth(ctx, 2);
         if (ret)
         {
            goto end;
         }
      }
      ret = msdc_setCardDetect(ctx, 0);
      if (ret)
      {
         goto end;
      }
   }
   ret = msdc_setBlkLen(ctx, BROM_BDEV_SECTOR);
   if (0 < ret)
   {
      goto end;
   }
   ctx->err = (kal_uint8)ret;
   if (0 == req->retry)
   {
      msdc_setClock(ctx, 15000);
   }
   else
   {
      msdc_setClock(ctx, 7500);
   }
end:
   ctx->err = (kal_uint8)ret;
   if (ret)
   {
      ctx->ready = 0;
   }
   else
   {
      ctx->ready = 1;
   }
   msdc_resetFifo(ctx);
   return ret;
}
