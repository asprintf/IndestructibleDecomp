/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sha1_core.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SHA-1: init, update, padding and output.
 *
 * Source:
 * -------
 *   ROM 0xFFF07ABC .. 0xFFF07C4B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_seccfg.h"
#include "br_sha1.h"

/**********************************************************
Description : Standard SHA-1 initial value, empty block, SHA-1 mode.
Input       : ctx
Output      : None
Assumptions : was sub_FFF07ABC (0xFFF07ABC).  len, indices and block[]
              are cleared; pad68 is left alone.
***********************************************************/
void brom_sha1Init(brom_sha1_ctx_t *ctx)
{
   kal_int32 i;

   ctx->h[0]     = 0x67452301;
   ctx->h[1]     = 0xEFCDAB89;
   ctx->h[2]     = ~0x67452301;
   ctx->h[3]     = ~0xEFCDAB89;
   ctx->h[4]     = 0xC3D2E1F0;
   ctx->len_lo   = 0;
   ctx->len_hi   = 0;
   ctx->word_idx = 0;
   ctx->byte_idx = 0;
   for (i = 0; i < 16; i++)
   {
      ctx->block[i] = 0;
   }
   ctx->sha1 = 1;
}
/**********************************************************
Description : Add bytes to the hash.
Input       : ctx, data, len (taken as unsigned by the loop; the length
              counters take it as signed)
Output      : None
Assumptions : was sub_FFF07AF0 (0xFFF07AF0).
***********************************************************/
void brom_sha1Update(brom_sha1_ctx_t *ctx, const kal_uint8 *data, kal_int32 len)
{
   brom_sha1_ctx_t *ctx_ = ctx;
   kal_int32 len_ = len;
   kal_uint32 lo;
   kal_uint32 count = (kal_uint32)len_;
   kal_int32  idx;
   kal_uint32 w;

   ctx_->len_hi += (kal_uint32)(len_ >> 29);
   lo = ctx_->len_lo + ((kal_uint32)len_ & 0x1FFFFFFF);
   ctx_->len_hi += lo >> 29;
   ctx_->len_lo = lo & 0x1FFFFFFF;

   idx = ctx_->word_idx;
   w = ctx_->block[idx];
   while (0 != count--)
   {
      w = (w << 8) | *data++;
      if (++ctx_->byte_idx >= 4)
      {
         ctx_->block[idx++] = w;
         w = 0;
         if (idx >= 16)
         {
            brom_sha1Block(ctx_);
            idx = 0;
         }
         ctx_->byte_idx = 0;
      }
   }
   ctx_->block[idx] = w;
   ctx_->word_idx = idx;
}
/**********************************************************
Description : Append the 0x80 byte to the partial word and clear the rest
              of the block.
Input       : ctx
Output      : None
Assumptions : was sub_FFF07B54 (0xFFF07B54).  The rest is not cleared when
              word_idx is 13 or byte_idx is 3 (it is already zero after a
              block, which clears block[]).  Both indices end as 0.
***********************************************************/
void brom_sha1Pad(brom_sha1_ctx_t *ctx)
{
   kal_uint32 w;
   kal_int32  i;

   w = ctx->block[ctx->word_idx] << 8;
   ctx->block[ctx->word_idx] = w;
   w |= 0x80;
   ctx->block[ctx->word_idx] = w;
   switch (ctx->byte_idx)
   {
      case 0:
         ctx->block[ctx->word_idx] = w << 24;
         break;
      case 1:
         ctx->block[ctx->word_idx] = w << 16;
         break;
      case 2:
         ctx->block[ctx->word_idx] = w << 8;
         break;
      default:
         break;
   }
   i = ctx->word_idx;
   if ((13 != i) && (3 != ctx->byte_idx))
   {
      for (i = i + 1; i < 16; i++)
      {
         ctx->block[i] = 0;
      }
   }
   ctx->word_idx = 0;
   ctx->byte_idx = 0;
}
/**********************************************************
Description : Write the chaining value as 20 big-endian bytes.
Input       : ctx, digest
Output      : None
Assumptions : was sub_FFF07BBE (0xFFF07BBE).
***********************************************************/
void brom_sha1Output(const brom_sha1_ctx_t *ctx, kal_uint8 *digest)
{
   kal_int32 i;

   for (i = 0; i < 5; i++)
   {
      *digest++ = (kal_uint8)(ctx->h[i] >> 24);
      *digest++ = (kal_uint8)(ctx->h[i] >> 16);
      *digest++ = (kal_uint8)(ctx->h[i] >> 8);
      *digest++ = (kal_uint8)ctx->h[i];
   }
}
/**********************************************************
Description : Pad, add the bit count, run the last block(s), write the
              digest.
Input       : ctx, digest
Output      : None
Assumptions : was sub_FFF07BF0 (0xFFF07BF0).  The extra block is needed
              when more than 56 bytes (counting the 0x80) are in use.
***********************************************************/
void brom_sha1Final(brom_sha1_ctx_t *ctx, kal_uint8 *digest)
{
   kal_int32 used = ctx->word_idx * 4 + ctx->byte_idx + 1;
   kal_int32 i;

   brom_sha1Pad(ctx);
   if (used > 56)
   {
      brom_sha1Block(ctx);
      for (i = 0; i < 14; i++)
      {
         ctx->block[i] = 0;
      }
      ctx->word_idx = 16;
      ctx->byte_idx = 0;
   }
   ctx->block[14] = ctx->len_hi;
   ctx->block[15] = ctx->len_lo << 3;
   brom_sha1Block(ctx);
   brom_sha1Output(ctx, digest);
}
