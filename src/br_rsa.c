/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rsa.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   RSA engine behind the descriptor at 0xFFF0BC1C ({0x100, start, nop,
 *   unsupported, run}).  Numbers are arrays of 16-bit limbs, most
 *   significant first.  x^e mod N is computed right to left with
 *   Montgomery multiplication (R = 2^(16 n)); x is brought into Montgomery
 *   form by long division (quotient digits found by bisection between two
 *   estimates).  Key sizes 1024 and 2048 bits.
 *
 * Source:
 * -------
 *   ROM 0xFFF06E64 .. 0xFFF06FB7, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include <stddef.h>
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_timer.h"
#include "br_rsa.h"

/**********************************************************
Description : Descriptor op 1: check the key and the buffers, fill the
              job description and reset the engine.
Input       : ctx, arg
Output      : 0 or a BROM_RSA_ERR_* code
Assumptions : was sub_FFF06E64 (0xFFF06E64).  The first argument is not
              used.  The job part (0x2C bytes) is cleared first.
***********************************************************/
kal_uint32 brom_rsaStart(kal_uint32 unused, brom_rsa_ctx_t *ctx, const brom_rsa_arg_t *arg)
{
   const brom_rsa_key_t *key = arg->key;
   brom_rsa_ctx_t *c   = ctx;                 /* copied after key, as in desStart */
   kal_uint32  flags;
   kal_int32   exp_len;
   kal_int32   mod_len;
   kal_uint16  n0inv;
   kal_uint16  blk_len;
   kal_uint16 *exp;
   kal_uint16 *mod;

   (void)unused;
   __rt_memclr_w(c, 0x24);
   memset(&c->out, 0, sizeof(c->out));
   if (0 == arg->key)
   {
      return BROM_RSA_ERR_NO_KEY;
   }
   flags = arg->flags;
   if (0 != (flags & 0x80))
   {
      exp_len = key->exp_len;
      mod_len = key->mod_len;
      n0inv   = key->n0inv;
      blk_len = key->blk_len;
      exp     = (kal_uint16 *)key->exp;
      mod     = (kal_uint16 *)((kal_uint8 *)key + 0x10);
   }
   else
   {
      exp_len = key->exp_len;
      mod_len = key->mod_len;
      n0inv   = key->n0inv;
      blk_len = key->blk_len;
      exp     = (kal_uint16 *)key->exp;
      mod     = (kal_uint16 *)((kal_uint8 *)key + 0x10C);
   }
   if (64 == mod_len)
   {
      if (63 != blk_len)
      {
         return BROM_RSA_ERR_BLK_1024;
      }
   }
   else if (128 == mod_len)
   {
      if (127 != blk_len)
      {
         return BROM_RSA_ERR_BLK_2048;
      }
   }
   else
   {
      return BROM_RSA_ERR_MOD_LEN;
   }
   if ((0 != (arg->in & 3)) || (0 != (arg->out & 3)))
   {
      return BROM_RSA_ERR_ALIGN;
   }
   if ((0 == arg->in_len) || (0 == arg->out_len))
   {
      return BROM_RSA_ERR_ZERO_LEN;
   }
   if ((0 != (arg->in_len & 1)) || (0 != (arg->out_len & 1)))
   {
      return BROM_RSA_ERR_ODD_LEN;
   }
   if (0 != (arg->flags & 0x8))
   {
      return BROM_RSA_ERR_FLAG3;
   }
   c->blk_len = blk_len;
   c->in_len  = (kal_int32)(arg->in_len >> 1);
   c->n0inv   = n0inv;
   c->in      = (kal_uint16 *)arg->in;
   c->mod.len = mod_len;
   c->mod.d   = mod;
   c->exp.len = exp_len;
   c->exp.d   = exp;
   c->out.len = (kal_int32)(arg->out_len >> 1);
   c->out.d   = (kal_uint16 *)arg->out;
   if (arg && arg)   /* FAKE MATCH: these uses keep arg in r5 (ctx r4, key r6), as in the ROM */
   {
   }
   if (arg && arg)
   {
   }
   brom_rsaEngInit(&c->eng);
   return 0;
}
/**********************************************************
Description : Descriptor op 2: nothing to do.
Input       : None
Output      : 0
Assumptions : was sub_FFF06F4A (0xFFF06F4A).
***********************************************************/
kal_uint32 brom_rsaNop(void)
{
   return 0;
}
/**********************************************************
Description : Descriptor op 3: not supported by this engine.
Input       : None
Output      : BROM_RSA_ERR_UNSUPPORTED
Assumptions : was sub_FFF06F4E (0xFFF06F4E).
***********************************************************/
kal_uint32 brom_rsaUnsupported(void)
{
   return BROM_RSA_ERR_UNSUPPORTED;
}
/**********************************************************
Description : Descriptor op 4: check the sizes and run the engine in
              mode 0 (one result block per modulus-sized input block).
Input       : ctx (started)
Output      : 0 or a BROM_RSA_ERR_* code
Assumptions : was sub_FFF06F54 (0xFFF06F54).  An input longer than the
              modulus is cut to the modulus length; a shorter one is
              refused for the two known key sizes and kept otherwise.
***********************************************************/
kal_uint32 brom_rsaRun(kal_uint32 unused, brom_rsa_ctx_t *ctx)
{
   kal_uint32 mod_len = (kal_uint32)ctx->mod.len;
   kal_uint32 blk     = (kal_uint32)ctx->blk_len;
   kal_uint32 in_len  = (kal_uint32)ctx->in_len;
   kal_uint32 out_len = (kal_uint32)ctx->out.len;

   (void)unused;
   if (mod_len != in_len)
   {
      if (mod_len < in_len)
      {
         in_len = mod_len;
      }
      else if (64 == mod_len)
      {
         return BROM_RSA_ERR_IN_1024;
      }
      else if (128 == mod_len)
      {
         return BROM_RSA_ERR_IN_2048;
      }
   }
   if (BROM_UDIV(mod_len, in_len) * blk > out_len)
   {
      return BROM_RSA_ERR_OUT_SMALL;
   }
   ctx->in_len = (kal_int32)in_len;
   ctx->mode = 0;
   if (0 != brom_rsaExp(&ctx->eng, ctx, &ctx->out))
   {
      return BROM_RSA_ERR_ENGINE;
   }
   return 0;
}
