/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_msdc_ops.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SD/eMMC operations table entries (g_msdc_ops): card init, read, power off,
 *   tuning and pin set-up.
 *
 * Source:
 * -------
 *   ROM 0xFFF01A18 .. 0xFFF01CD7, one object of the ROM (its literal pool, ARM/Thumb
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

#define MSDC_GPIO_DOUT           (0xA0010308)   /* bit 10: card power off      */

#define MSDC_GPIO_DOUT_SET       (0xA0010318)

#define MSDC_GPIO_DOUT_CLR       (0xA0010328)

#define MSDC_GPIO_MODE_A         (0xA0020C80)

#define MSDC_GPIO_MODE_B         (0xA0020C90)

#define MSDC_POWER_PIN           (0x400)

#define MSDC_IOCON1_KEEP         (0xFFFBFBBB)

#define MSDC_IOCON1_PULL         (0x00020222)

#define MSDC_IOCON_EDGE          (0x400)

#define MSDC_SDC_CLK_EN          (0x10000)

/* gcc: the value the ROM's register holds where the ROM reads a variable it
 * never set (ADS 1.2 builds the same code as the ROM and needs nothing). */
#ifdef __GNUC__
#define MSDC_AS_ROM(v, x)        ((v) = (x))
#else
#define MSDC_AS_ROM(v, x)
#endif

kal_uint32 msdc_sdHighSpeed(msdc_ctx_t *ctx);                                          /* sub_FFF01F3A */

kal_uint32 msdc_clockOk(msdc_ctx_t *ctx, kal_uint32 clk);                              /* sub_FFF01FAE */

void       msdc_resetFifo(msdc_ctx_t *ctx);                                            /* sub_FFF0215C */

kal_uint32 msdc_readBlocks(msdc_ctx_t *ctx, kal_uint32 addr, kal_uint8 *buf, kal_uint32 nblk); /* sub_FFF02186 */

kal_uint32 msdc_verifyClock(msdc_ctx_t *ctx);                                          /* sub_FFF0248A */

void       msdc_powerPin(kal_uint32 off);                                              /* sub_FFF024CC */

void       msdc_pinmux(void);                                                          /* sub_FFF024E8 */

void       msdc_ioDefault(void);                                                       /* sub_FFF02534 */

void       msdc_hwInit(msdc_ctx_t *ctx);                                               /* sub_FFF0253E */

kal_uint32 msdc_cardSetup(msdc_ctx_t *ctx, msdc_req_t *req);                           /* sub_FFF02DD4 */

/**********************************************************
Description : Initialise the controller and the card (ops table entry 0).
Input       : ctx, delay (ms wait), ms (stored), req (its retry flag)
Output      : 0, a card status, or MSDC_ERR_RETRY_CRC for a CRC error
              during a retry
Assumptions : was sub_FFF01A18 (0xFFF01A18).
***********************************************************/
kal_uint32 msdc_cardInit(msdc_ctx_t *ctx, msdc_delay_t delay, kal_uint32 ms, msdc_req_t *req)
{
   kal_uint32 ret;

   ctx->delay   = delay;
   ctx->init_ms = ms;
   msdc_hwInit(ctx);
   ret = msdc_cardSetup(ctx, req);
   if (((MSDC_ERR_CMD_CRC == ret) || (MSDC_ERR_DAT_CRC == ret)) && (1 == req->retry))
   {
      ret = MSDC_ERR_RETRY_CRC;
   }
   return ret;
}
/**********************************************************
Description : Read req->len bytes from card address req->addr (ops table
              entry 1).  Whole sectors go straight to the buffer; anything
              else is read sector by sector through ctx->buf.
Input       : ctx, req, delay (ms wait), ms (stored for aligned reads)
Output      : 0, a card status, MSDC_ERR_SHORT, or MSDC_ERR_RETRY_CRC
Assumptions : was sub_FFF01A46 (0xFFF01A46).
***********************************************************/
kal_uint32 msdc_read(msdc_ctx_t *ctx, msdc_req_t *req, msdc_delay_t delay, kal_uint32 ms)
{
   msdc_req_t *req_ = req;
   kal_uint32 blk;
   kal_uint32 left;
   kal_uint32 pos;
   kal_uint32 out;
   kal_uint32 off;
   kal_uint32 i;
   kal_uint32 ret;
   kal_uint32 n;
   kal_uint32 a;

   ctx->delay = delay;
   blk  = req_->addr >> 9;
   left = req_->len;
   if ((0 == (req_->addr & (BROM_BDEV_SECTOR - 1))) && (0 == (req_->len & (BROM_BDEV_SECTOR - 1))))
   {
      if (!(ctx->flags & MSDC_F_BLOCK_ADDR))
      {
         blk = req_->addr;
      }
      n = left >> 9;
      ctx->read_ms = ms;
      ret = msdc_readBlocks(ctx, blk, req_->buf, n);
   }
   else
   {
      pos = req_->addr;
      out = 0;
      while (left)
      {
         if (ctx->flags & MSDC_F_BLOCK_ADDR)
         {
            a = blk;
         }
         else
         {
            a = blk << 9;
         }
         ret = msdc_readBlocks(ctx, a, ctx->buf, 1);
         if (ret)
         {
            goto end;
         }
         off = pos - (blk << 9);
         for (i = off; (i < BROM_BDEV_SECTOR) && (off + left > i); i++)
         {
            req_->buf[out++] = ctx->buf[i];
         }
         i -= off;
         left -= i;
         pos = i + pos;
         blk++;
      }
      ret = (req_->addr + req_->len == pos) ? 0 : MSDC_ERR_SHORT;
   }
end:
   if (((MSDC_ERR_CMD_CRC == ret) || (MSDC_ERR_DAT_CRC == ret)) && (1 == req_->retry))
   {
      ret = MSDC_ERR_RETRY_CRC;
   }
   return ret;
}
/**********************************************************
Description : Switch the card off (ops table entry 2): only the context
              flags change.
Input       : ctx, delay (ms wait), ms (unused; the ops-table shape of
              msdc_cardInit, the caller passes 2000)
Output      : 0
Assumptions : was sub_FFF01B08 (0xFFF01B08).
***********************************************************/
kal_uint32 msdc_cardOff(msdc_ctx_t *ctx, msdc_delay_t delay, kal_uint32 ms)
{
   (void)ms;
   ctx->delay = delay;
   msdc_resetFifo(ctx);
   ctx->hw_on = 0;
   ctx->ready = 0;
   return 0;
}
/**********************************************************
Description : Clock tuning (ops table entry 3): switch an SD 1.10 card to
              high speed, then try the clock sources and dividers from the
              fastest on until a status check and test reads pass.
Input       : ctx
Output      : 0, MSDC_ERR_CLOCK, or the last failure
Assumptions : was sub_FFF01B20 (0xFFF01B20).  The loop variables live in
              the context.  When the card has no SCR spec bit and no clock
              passes, the ROM returns a register it never set.
***********************************************************/
kal_uint32 msdc_tune(msdc_ctx_t *ctx)
{
   kal_uint32 ret;
   kal_uint32 cfg;

   MSDC_AS_ROM(ret, 0);
   ctx->max_clk = 49150;
   DRV_WriteReg32(MSDC_CFG, (DRV_Reg32(MSDC_CFG) >> 1) << 1);
   DRV_SetBits32(MSDC_PDN_SET, 0x10);
   ctx->src_clk = 98300;
   if (ctx->flags & MSDC_F_SCR_SPEC)
   {
      ret = msdc_sdHighSpeed(ctx);
      if (0 == ret)
      {
         ctx->flags |= MSDC_F_HS;
      }
   }
   for (ctx->tune_div = 0; ctx->tune_div < 4; ctx->tune_div++)
   {
      for (ctx->tune_src = 0; ctx->tune_src < 4; ctx->tune_src++)
      {
         ctx->tune_clk = BROM_UDIV(ctx->tune_div ? (ctx->tune_div << 2) : 2, ctx->clk_tab[ctx->tune_src]);
         if (msdc_clockOk(ctx, ctx->tune_clk) && ctx->present)
         {
            if (0 != ctx->tune_clk)
            {
               DRV_ClearBits32(SDC_CFG, MSDC_SDC_CLK_EN);
               cfg = DRV_Reg32(MSDC_CFG) & ~0x18;
               DRV_WriteReg32(MSDC_CFG, cfg | ((ctx->tune_src << 3) & 0x18));
               cfg = DRV_Reg32(MSDC_CFG) & ~0xFF00;
               DRV_WriteReg32(MSDC_CFG, cfg | ((ctx->tune_div << 8) & 0xFF00));
               DRV_SetBits32(SDC_CFG, MSDC_SDC_CLK_EN);
               ctx->clk = ctx->tune_clk;
               if (ctx->clk >= 25000)
               {
                  DRV_SetBits32(MSDC_IOCON, MSDC_IOCON_EDGE);
               }
               else
               {
                  DRV_ClearBits32(MSDC_IOCON, MSDC_IOCON_EDGE);
               }
               ret = msdc_verifyClock(ctx);
               if (0 == ret)
               {
                  return ret;
               }
            }
            else
            {
               return MSDC_ERR_CLOCK;
            }
         }
      }
   }
   return ret;
}
/**********************************************************
Description : Pins on (ops table entry 4): pad defaults, save the pin
              set-up, switch the pins to the card and power the slot.
Input       : ctx
Output      : None
Assumptions : was sub_FFF01C18 (0xFFF01C18).
***********************************************************/
void msdc_pinsOn(msdc_ctx_t *ctx)
{
   msdc_ioDefault();
   DRV_WriteReg32(MSDC_IOCON1, DRV_Reg32(MSDC_IOCON1) & MSDC_IOCON1_KEEP);
   DRV_WriteReg32(MSDC_IOCON1, DRV_Reg32(MSDC_IOCON1) | MSDC_IOCON1_PULL);
   ctx->saved_mode_a = DRV_Reg32(MSDC_GPIO_MODE_A);
   ctx->saved_mode_b = DRV_Reg32(MSDC_GPIO_MODE_B);
   ctx->saved_pull   = DRV_Reg32(MSDC_GPIO_PULL);
   ctx->saved_power  = DRV_Reg32(MSDC_GPIO_DOUT) & MSDC_POWER_PIN;
   msdc_pinmux();
   msdc_powerPin(0);
}
/**********************************************************
Description : Pins off (ops table entry 5): power the slot down and restore
              what msdc_pinsOn saved.
Input       : ctx
Output      : None
Assumptions : was sub_FFF01C66 (0xFFF01C66).
***********************************************************/
void msdc_pinsOff(msdc_ctx_t *ctx)
{
   msdc_powerPin(1);
   DRV_WriteReg32(MSDC_GPIO_MODE_A, (ctx->saved_mode_a & ~0xF00000) + 0x200000);
   DRV_WriteReg32(MSDC_GPIO_MODE_A, ctx->saved_mode_a);
   DRV_WriteReg32(MSDC_GPIO_MODE_B, ctx->saved_mode_b);
   DRV_WriteReg32(MSDC_GPIO_PULL, ctx->saved_pull);
   if (ctx->saved_power)
   {
      DRV_WriteReg32(MSDC_GPIO_DOUT_SET, MSDC_POWER_PIN);
   }
   else
   {
      DRV_WriteReg32(MSDC_GPIO_DOUT_CLR, MSDC_POWER_PIN);
   }
}
