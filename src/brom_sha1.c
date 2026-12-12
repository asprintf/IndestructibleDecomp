/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_sha1.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SHA-1 behind the hash descriptor at 0xFFF0BC34 ({1, 20, start, nop,
 *   run}).  The state keeps a SHA-0 switch (sha1 = 0 drops the one-bit
 *   rotate of the message schedule); init always selects SHA-1.  The
 *   message schedule lives in a shared SRAM scratch of 80 words.
 *
 * Source:
 * -------
 *   ROM 0xFFF07A68 .. 0xFFF07E4B
 *   File name: ours
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_types.h"
#include "brom_clib.h"
#include "brom_boot.h"
#include "brom_seccfg.h"
#include "brom_sha1.h"

#define SHA1_ROL(x, n)   (((x) << (n)) | ((x) >> (32 - (n))))

/**********************************************************
Description : Descriptor op 1: clear the state, check the input and
              start a new hash.
Input       : ctx, in (buffer and length)
Output      : 0, BROM_SHA1_ERR_ALIGN or BROM_SHA1_ERR_EMPTY
Assumptions : was sub_FFF07A68 (0xFFF07A68).  The first argument is not
              used.  The state is cleared even when the check fails.
***********************************************************/
kal_uint32 brom_sha1Start(kal_uint32 unused, brom_sha1_ctx_t *ctx, const brom_sec_arg_t *in)
{
   (void)unused;
   __rt_memclr_w(ctx, sizeof(brom_sha1_ctx_t));
   if (0 != (in->buf & 3))
   {
      return BROM_SHA1_ERR_ALIGN;
   }
   if (0 == in->len)
   {
      return BROM_SHA1_ERR_EMPTY;
   }
   brom_sha1Init(ctx);
   return 0;
}

/**********************************************************
Description : Descriptor op 2: nothing to do.
Input       : None
Output      : 0
Assumptions : was sub_FFF07A96 (0xFFF07A96).
***********************************************************/
kal_uint32 brom_sha1Nop(void)
{
   return 0;
}

/**********************************************************
Description : Descriptor op 3: hash the whole buffer and write the digest.
Input       : ctx (started), in (buffer and length), digest (20 bytes)
Output      : 0
Assumptions : was sub_FFF07A9A (0xFFF07A9A).
***********************************************************/
kal_uint32 brom_sha1Run(kal_uint32 unused, brom_sha1_ctx_t *ctx, const brom_sec_arg_t *in, kal_uint8 *digest)
{
   (void)unused;
   brom_sha1Update(ctx, (const kal_uint8 *)in->buf, (kal_int32)in->len);
   brom_sha1Final(ctx, digest);
   return 0;
}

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
   kal_uint32 lo;
   kal_uint32 count = (kal_uint32)len;
   kal_int32  idx;
   kal_uint32 w;

   ctx->len_hi += (kal_uint32)(len >> 29);
   lo = ctx->len_lo + ((kal_uint32)len & 0x1FFFFFFF);
   ctx->len_hi += lo >> 29;
   ctx->len_lo = lo & 0x1FFFFFFF;

   idx = ctx->word_idx;
   w = ctx->block[idx];
   while (0 != count--)
   {
      w = (w << 8) | *data++;
      if (++ctx->byte_idx >= 4)
      {
         ctx->block[idx++] = w;
         w = 0;
         if (idx >= 16)
         {
            brom_sha1Block(ctx);
            idx = 0;
         }
         ctx->byte_idx = 0;
      }
   }
   ctx->block[idx] = w;
   ctx->word_idx = idx;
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

/**********************************************************
Description : Compress one block: expand block[] into the 80-word
              schedule (clearing block[]), run the 80 rounds, add into h[].
Input       : ctx
Output      : None
Assumptions : was sub_FFF07C4C (0xFFF07C4C), ARM code in the ROM.
              Both indices end as 0.
***********************************************************/
void brom_sha1Block(brom_sha1_ctx_t *ctx)
{
   kal_uint32 *w = g_brom_sha1_w;
   kal_uint32 a = ctx->h[0];
   kal_uint32 b = ctx->h[1];
   kal_uint32 c = ctx->h[2];
   kal_uint32 d = ctx->h[3];
   kal_uint32 e = ctx->h[4];
   kal_uint32 t;
   kal_int32  i;

   for (i = 0; i < 16; i++)
   {
      w[i] = ctx->block[i];
      ctx->block[i] = 0;
   }
   for (i = 16; i < 80; i++)
   {
      t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
      w[i] = t;
      if (0 != ctx->sha1)
      {
         w[i] = SHA1_ROL(t, 1);
      }
   }
   for (i = 0; i < 80; i++)
   {
      t = w[i] + SHA1_ROL(a, 5) + e;
      if (i < 20)
      {
         t += ((b & c) | (d & ~b)) + 0x5A827999;
      }
      else if (i < 40)
      {
         t += (b ^ c ^ d) + 0x6ED9EBA1;
      }
      else if (i < 60)
      {
         t += (((c | d) & b) | (c & d)) + 0x8F1BBCDC;
      }
      else
      {
         t += (b ^ c ^ d) + 0xCA62C1D6;
      }
      e = d;
      d = c;
      c = SHA1_ROL(b, 30);
      b = a;
      a = t;
   }
   ctx->h[0] += a;
   ctx->h[1] += b;
   ctx->h[2] += c;
   ctx->h[3] += d;
   ctx->h[4] += e;
   ctx->word_idx = 0;
   ctx->byte_idx = 0;
}
