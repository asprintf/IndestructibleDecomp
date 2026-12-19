/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sha1_block.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   The SHA-1 compression function (80 rounds over one 64-byte block).
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_sha1.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define SHA1_ROL(x, n)   (((x) << (n)) | ((x) >> (32 - (n))))

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Compress one block: expand block[] into the 80-word
              schedule (clearing block[]), run the 80 rounds, add into h[].
Input       : ctx
Output      : None
Assumptions : ARM code in the ROM.
              Both indices end as 0.
***********************************************************/
void brom_sha1Block(brom_sha1_ctx_t *ctx)
{
   kal_uint32 a = ctx->h[0];
   kal_uint32 b = ctx->h[1];
   kal_uint32 c = ctx->h[2];
   kal_uint32 d = ctx->h[3];
   kal_uint32 e = ctx->h[4];
   kal_uint32 t;
   kal_int32  i;

   for (i = 0; i < 16; i++)
   {
      g_brom_sha1_w[i] = ctx->block[i];
      ctx->block[i] = 0;
   }
   for (i = 16; i < 80; i++)
   {
      t = g_brom_sha1_w[i - 3] ^ g_brom_sha1_w[i - 8] ^ g_brom_sha1_w[i - 14] ^ g_brom_sha1_w[i - 16];
      g_brom_sha1_w[i] = t;
      if (0 != ctx->sha1)
      {
         g_brom_sha1_w[i] = SHA1_ROL(t, 1);
      }
   }
   for (i = 0; i < 20; i++)
   {
      t = g_brom_sha1_w[i] + SHA1_ROL(a, 5) + e + ((b & c) | (d & ~b)) + 0x5A827999;
      e = d;
      d = c;
      c = SHA1_ROL(b, 30);
      b = a;
      a = t;
   }
   for (i = 20; i < 40; i++)
   {
      t = g_brom_sha1_w[i] + SHA1_ROL(a, 5) + e + (b ^ c ^ d) + 0x6ED9EBA1;
      e = d;
      d = c;
      c = SHA1_ROL(b, 30);
      b = a;
      a = t;
   }
   for (i = 40; i < 60; i++)
   {
      t = g_brom_sha1_w[i] + SHA1_ROL(a, 5) + e + (((c | d) & b) | (c & d)) + 0x8F1BBCDC;
      e = d;
      d = c;
      c = SHA1_ROL(b, 30);
      b = a;
      a = t;
   }
   for (i = 60; i < 80; i++)
   {
      t = g_brom_sha1_w[i] + SHA1_ROL(a, 5) + e + (b ^ c ^ d) + 0xCA62C1D6;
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
