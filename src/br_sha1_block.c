/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sha1_block.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   The SHA-1 compression function (80 rounds over one 64-byte block).
 *
 * Source:
 * -------
 *   ROM 0xFFF07C4C .. 0xFFF07E4B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_sha1.h"

#define SHA1_ROL(x, n)   (((x) << (n)) | ((x) >> (32 - (n))))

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
