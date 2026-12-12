/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_rsa.c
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
 *   ROM 0xFFF06E64 .. 0xFFF06FB7, 0xFFF06FB8 .. 0xFFF07A67
 *   File name: ours
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include <stddef.h>
#include "brom_types.h"
#include "brom_boot.h"
#include "brom_timer.h"
#include "brom_rsa.h"

/* Struct layout checks (offsets read from the ROM code). */
#define RSA_OFFSET_CHECK(name, type, field, off) \
   typedef char name[(offsetof(type, field) == (off)) ? 1 : -1]
RSA_OFFSET_CHECK(rsa_chk_busy, brom_rsa_eng_t, busy,     0x210);
RSA_OFFSET_CHECK(rsa_chk_red,  brom_rsa_eng_t, red_depth, 0x314);
RSA_OFFSET_CHECK(rsa_chk_rbuf, brom_rsa_eng_t, rem_buf,  0x328);
RSA_OFFSET_CHECK(rsa_chk_qd,   brom_rsa_eng_t, qd_depth, 0x62C);
RSA_OFFSET_CHECK(rsa_chk_quot, brom_rsa_eng_t, quot,     0x834);
RSA_OFFSET_CHECK(rsa_chk_tmp,  brom_rsa_eng_t, tmp,      0xC34);
RSA_OFFSET_CHECK(rsa_chk_eng,  brom_rsa_ctx_t, eng,      0x2C);
typedef char rsa_chk_size[(sizeof(brom_rsa_eng_t) == 0xE34) ? 1 : -1];

/* The ARM library divides take the divisor first and return the quotient
 * in r0 and the remainder in r1.  [dump] */
extern kal_int32 brom_sdiv(kal_int32 divisor, kal_int32 dividend);    /* 0xFFF0AF7C, ARM library */
typedef unsigned long long (*rsa_divmod_fn)(kal_int32 divisor, kal_int32 dividend);

static kal_int32 rsa_srem(kal_int32 divisor, kal_int32 dividend, kal_int32 *rem)
{
   rsa_divmod_fn fn = (rsa_divmod_fn)(void *)brom_sdiv;
   unsigned long long r = fn(divisor, dividend);

   *rem = (kal_int32)(r >> 32);
   return (kal_int32)r;
}

/* Midpoint of two digit bounds as the ROM forms it: bits 1..16 of the sum. */
#define RSA_MID(a, b)    ((kal_uint16)((kal_uint32)((a) + (b)) >> 1))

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
   kal_uint32  flags;
   kal_uint16 *mod;

   (void)unused;
   __rt_memclr(ctx, 0x24);
   ctx->out.len = 0;
   ctx->out.d = 0;
   if (0 == arg->key)
   {
      return BROM_RSA_ERR_NO_KEY;
   }
   flags = arg->flags;
   if (0 != (flags & 0x80))
   {
      mod = (kal_uint16 *)((kal_uint8 *)key + 0x10);
   }
   else
   {
      mod = (kal_uint16 *)((kal_uint8 *)key + 0x10C);
   }
   if (64 == key->mod_len)
   {
      if (63 != key->blk_len)
      {
         return BROM_RSA_ERR_BLK_1024;
      }
   }
   else if (128 == key->mod_len)
   {
      if (127 != key->blk_len)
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
   if (0 != (flags & 0x8))
   {
      return BROM_RSA_ERR_FLAG3;
   }
   ctx->blk_len = key->blk_len;
   ctx->in_len  = (kal_int32)(arg->in_len >> 1);
   ctx->n0inv   = key->n0inv;
   ctx->in      = (kal_uint16 *)arg->in;
   ctx->mod.len = key->mod_len;
   ctx->mod.d   = mod;
   ctx->exp.len = key->exp_len;
   ctx->exp.d   = (kal_uint16 *)key->exp;
   ctx->out.len = (kal_int32)(arg->out_len >> 1);
   ctx->out.d   = (kal_uint16 *)arg->out;
   brom_rsaEngInit(&ctx->eng);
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
   if (brom_udiv(mod_len, in_len) * blk > out_len)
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

/**********************************************************
Description : Copy n limbs.
Input       : dst, src, n
Output      : None
Assumptions : was sub_FFF06FB8 (0xFFF06FB8).
***********************************************************/
void brom_bnCopy(kal_uint16 *dst, const kal_uint16 *src, kal_uint32 n)
{
   while (0 != n--)
   {
      *dst++ = *src++;
   }
}

/**********************************************************
Description : Test one bit, counted from the least significant end.
Input       : a, bit
Output      : non-zero if set (the bit's value within its limb)
Assumptions : was sub_FFF06FC8 (0xFFF06FC8).  bit / 16 rounds toward
              zero; register shifts of 32 or more give 0.
***********************************************************/
kal_uint32 brom_bnBit(const brom_bn_t *a, kal_int32 bit)
{
   kal_int32  limb = bit / 16;
   kal_uint32 sh;

   if (limb >= a->len)
   {
      return 0;
   }
   sh = (kal_uint32)(bit - limb * 16) & 0xFF;
   return a->d[a->len - limb - 1] & ((sh < 32) ? (1u << sh) : 0);
}

/**********************************************************
Description : Number of significant bits.
Input       : a
Output      : bit length, 0 for zero
Assumptions : was sub_FFF06FF4 (0xFFF06FF4).  The top limb's length is
              found by bisection over 1..16.
***********************************************************/
kal_int32 brom_bnBitLen(const brom_bn_t *a)
{
   kal_int32  len = a->len;
   kal_int32  i;
   kal_uint32 top = 0;
   kal_int32  step = 8;
   kal_int32  bits = 8;
   kal_uint32 probe;

   for (i = 0; i < len; i++)
   {
      top = a->d[i];
      if (0 != top)
      {
         break;
      }
   }
   if (i == len)
   {
      return 0;
   }
   probe = (kal_uint32)step << 5;
   do
   {
      step >>= 1;
      if (top > probe)
      {
         bits += step;
         probe = (probe << step) & 0xFFFF;
      }
      else if (top < probe)
      {
         bits -= step;
         probe >>= step;
      }
      else
      {
         break;
      }
   } while (step > 1);
   return (len - i) * 16 + bits - 15;
}

/**********************************************************
Description : Fill n limbs with a value.
Input       : dst, v, n
Output      : None
Assumptions : was sub_FFF07042 (0xFFF07042).
***********************************************************/
void brom_bnFill(kal_uint16 *dst, kal_uint16 v, kal_uint32 n)
{
   while (0 != n--)
   {
      *dst++ = v;
   }
}

/**********************************************************
Description : Compare two n-limb numbers.
Input       : a, b, n
Output      : 1, 0 or -1
Assumptions : was sub_FFF0704E (0xFFF0704E).
***********************************************************/
kal_int32 brom_bnCmpN(const kal_uint16 *a, const kal_uint16 *b, kal_int32 n)
{
   kal_int32 i;

   for (i = 0; i < n; i++)
   {
      if (a[i] > b[i])
      {
         return 1;
      }
      if (a[i] < b[i])
      {
         return -1;
      }
   }
   return 0;
}

/**********************************************************
Description : out = a - b over n limbs (the final borrow is dropped).
Input       : a, n, b, out (may equal a)
Output      : None
Assumptions : was sub_FFF07076 (0xFFF07076).  A borrow into a zero limb
              turns it into 0xFFFF and keeps the borrow.
***********************************************************/
void brom_bnSubN(const kal_uint16 *a, kal_int32 n, const kal_uint16 *b, kal_uint16 *out)
{
   kal_int32  i;
   kal_int32  borrow = 0;
   kal_uint32 v;

   for (i = n - 1; i >= 0; i--)
   {
      v = a[i];
      if (0 != borrow)
      {
         if (0 == v)
         {
            v = 0xFFFF;
         }
         else
         {
            v--;
            borrow = 0;
         }
      }
      if (b[i] <= v)
      {
         out[i] = (kal_uint16)(v - b[i]);
      }
      else
      {
         borrow = 1;
         out[i] = (kal_uint16)(v + 0x10000 - b[i]);
      }
   }
}

/**********************************************************
Description : out (n + 1 limbs) = a (n limbs) * q.
Input       : a, n, q, out
Output      : None
Assumptions : was sub_FFF070B6 (0xFFF070B6).
***********************************************************/
void brom_bnMulLimb(const kal_uint16 *a, kal_int32 n, kal_uint32 q, kal_uint16 *out)
{
   kal_uint32 acc = 0;
   kal_int32  i;

   for (i = n - 1; i >= 0; i--)
   {
      acc = a[i] * q + acc;
      out[i + 1] = (kal_uint16)acc;
      acc >>= 16;
   }
   out[0] = (kal_uint16)acc;
}

/**********************************************************
Description : out = a + b over n limbs (the final carry is dropped).
Input       : a, n, b, out
Output      : None
Assumptions : was sub_FFF070D6 (0xFFF070D6).
***********************************************************/
void brom_bnAddN(const kal_uint16 *a, kal_int32 n, const kal_uint16 *b, kal_uint16 *out)
{
   kal_uint32 acc = 0;
   kal_int32  i;

   for (i = n - 1; i >= 0; i--)
   {
      acc = a[i] + b[i] + acc;
      out[i] = (kal_uint16)acc;
      acc >>= 16;
   }
}

/**********************************************************
Description : One quotient digit of the long division: find q with
              0 <= win - q * N < N (win has n + 1 limbs, N the n
              significant limbs of the modulus), store q and replace win
              by the difference.
Input       : eng, win, q
Output      : None
Assumptions : was sub_FFF070F4 (0xFFF070F4).  q is bisected between
              top2 / (Ntop + 1) and (top2 + 1) / Ntop + 2 (at most
              0x10000).  Returns without storing when no digit fits.
***********************************************************/
void brom_rsaQuotDigit(brom_rsa_eng_t *eng, kal_uint16 *win, kal_uint16 *q)
{
   kal_int32         n    = eng->mod_len;
   const kal_uint16 *ntop = eng->mod->d + eng->mod->len - n;
   kal_uint16       *prod = eng->qd_prod;
   kal_uint16       *diff = eng->qd_diff;
   kal_uint32        top2;
   kal_uint32        hi;
   kal_uint32        lo;
   kal_uint16        cur;
   kal_uint16        prev;
   kal_int32         need_mul;
   kal_int32         c;

   eng->qd_depth++;
   top2 = ((kal_uint32)win[0] << 16) + win[1];
   hi = brom_udiv(ntop[0], top2 + 1) + 2;
   if (hi > 0x10000)
   {
      hi = 0x10000;
   }
   lo = (kal_uint16)brom_udiv(ntop[0] + 1, top2);
   cur = RSA_MID(hi, lo);
   eng->div_iter = 0;
   prev = cur;
   for (;;)
   {
      need_mul = 1;
      if (cur < 1)
      {
         brom_bnCopy(prod, eng->mult[cur], (kal_uint32)(n + 1));
         need_mul = 0;
      }
      else if (prev > cur)
      {
         if ((kal_int32)(prev - cur) < BROM_RSA_MULT_CACHE)
         {
            brom_bnSubN(prod, n + 1, eng->mult[prev - cur], prod);
            need_mul = 0;
         }
      }
      else if (prev < cur)
      {
         if ((kal_int32)(cur - prev) < BROM_RSA_MULT_CACHE)
         {
            brom_bnAddN(prod, n + 1, eng->mult[cur - prev], prod);
            need_mul = 0;
         }
      }
      if (0 != need_mul)
      {
         brom_bnMulLimb(ntop, n, cur, prod);
      }
      prev = cur;
      eng->div_iter++;
      c = brom_bnCmpN(win, prod, n + 1);
      if (c > 0)
      {
         brom_bnSubN(win, n + 1, prod, diff);
         if ((0 == diff[0]) && (brom_bnCmpN(diff + 1, ntop, n) < 0))
         {
            *q = cur;
            brom_bnCopy(win, diff, (kal_uint32)(n + 1));
            break;
         }
         lo = (kal_uint32)cur + 1;
         cur = RSA_MID(cur, hi);
      }
      else if (0 == c)
      {
         brom_bnFill(win, 0, (kal_uint32)(n + 1));
         *q = cur;
         break;
      }
      else
      {
         hi = cur;
         cur = RSA_MID(lo, cur);
      }
   }
   eng->qd_depth--;
   if (eng->div_iter > eng->div_max)
   {
      eng->div_max = eng->div_iter;
   }
}

/**********************************************************
Description : Number of limbs left after dropping leading zero limbs.
Input       : a
Output      : significant length
Assumptions : was sub_FFF07296 (0xFFF07296).
***********************************************************/
kal_int32 brom_bnSigLen(const brom_bn_t *a)
{
   kal_int32         n = a->len;
   const kal_uint16 *p = a->d;

   while (0 != n)
   {
      if (0 != *p++)
      {
         break;
      }
      n--;
   }
   return n;
}

/**********************************************************
Description : Compare two numbers of any length.
Input       : a, b
Output      : 1, 0 or -1
Assumptions : was sub_FFF072AE (0xFFF072AE).
***********************************************************/
kal_int32 brom_bnCmp(const brom_bn_t *a, const brom_bn_t *b)
{
   kal_int32 la = brom_bnSigLen(a);
   kal_int32 lb = brom_bnSigLen(b);
   kal_int32 i;
   kal_int32 j;

   if (la > lb)
   {
      return 1;
   }
   if (la < lb)
   {
      return -1;
   }
   for (i = a->len - la, j = b->len - lb; i < a->len; i++, j++)
   {
      if (a->d[i] > b->d[j])
      {
         return 1;
      }
      if (a->d[i] < b->d[j])
      {
         return -1;
      }
   }
   return 0;
}

/**********************************************************
Description : Long division by the modulus set with brom_rsaSetMod:
              quot = x / N, rem = x mod N, both right-aligned in their
              buffers (cleared first).
Input       : eng, x, quot, rem
Output      : None
Assumptions : was sub_FFF07308 (0xFFF07308).  The dividend is copied
              into rem_buf and the window slides along it one limb per
              digit.
***********************************************************/
void brom_rsaDivMod(brom_rsa_eng_t *eng, const brom_bn_t *x, brom_bn_t *quot, brom_bn_t *rem)
{
   const brom_bn_t *mod   = eng->mod;
   kal_int32        qlen  = quot->len;
   kal_uint16      *qd    = quot->d;
   kal_int32        n;
   kal_uint16      *win   = eng->rem_buf;
   kal_int32        left;
   const kal_uint16 *top;
   kal_int32        c;
   kal_uint16       digit;

   eng->red_depth++;
   n = eng->mod_len;
   brom_bnFill(qd, 0, (kal_uint32)qlen);
   brom_bnFill(rem->d, 0, (kal_uint32)rem->len);
   left = brom_bnSigLen(x);
   top = x->d + x->len - left;
   if (left < n)
   {
      if (left > 0)
      {
         brom_bnCopy(rem->d + (rem->len - left), top, (kal_uint32)left);
      }
   }
   else if (0 != n)
   {
      eng->rem.len = n + 1;
      win[0] = 0;
      brom_bnCopy(win + 1, top, (kal_uint32)left);
      for (left -= n; left >= 0; left--)
      {
         eng->rem.d = win;
         c = brom_bnCmp(&eng->rem, mod);
         if (c > 0)
         {
            brom_rsaQuotDigit(eng, win, &digit);
            qd[qlen - left - 1] = digit;
         }
         else if (0 == c)
         {
            qd[qlen - left - 1] = 1;
            brom_bnFill(win, 0, (kal_uint32)(n + 1));
         }
         else
         {
            qd[qlen - left - 1] = 0;
         }
         if (0 == left)
         {
            break;
         }
         win++;
      }
      brom_bnCopy(rem->d + (rem->len - n), win + 1, (kal_uint32)n);
   }
   eng->red_depth--;
}

/**********************************************************
Description : out = x^e mod N, right-to-left binary method in
              Montgomery form.
Input       : eng (modulus set), x, e, out (len >= N->len)
Output      : None
Assumptions : was sub_FFF07430 (0xFFF07430).  base = x R mod N and
              acc = R mod N are found by long division; the result is
              taken out of Montgomery form by a multiplication with 1.
***********************************************************/
void brom_rsaModExp(brom_rsa_eng_t *eng, const brom_bn_t *x, const brom_bn_t *e, brom_bn_t *out)
{
   kal_int32  n = eng->mod->len;
   kal_uint16 one_limb = *(const kal_uint16 *)0xFFF0BC30;     /* the constant 1 in ROM */
   brom_bn_t  one;
   brom_bn_t  t;
   brom_bn_t  quot;
   brom_bn_t  acc;
   brom_bn_t  sq;
   brom_bn_t  base;
   brom_bn_t  mul;
   kal_int32  bits;
   kal_int32  i;

   one.len  = 1;
   one.d    = &one_limb;
   base.len = n;
   base.d   = eng->base;
   acc.len  = n;
   acc.d    = eng->acc;
   sq.len   = n;
   sq.d     = eng->tmp;
   mul.len  = n;
   mul.d    = eng->tmp;
   quot.d   = eng->quot;

   t.len = x->len + n;
   t.d   = eng->tmp;
   brom_bnCopy(eng->tmp, x->d, (kal_uint32)x->len);
   brom_bnFill(eng->tmp + x->len, 0, (kal_uint32)(t.len - x->len));
   quot.len = n * 2;
   brom_rsaDivMod(eng, &t, &quot, &base);

   t.len = n + 1;
   eng->tmp[0] = 1;
   brom_bnFill(eng->tmp + 1, 0, (kal_uint32)(t.len - 1));
   brom_rsaDivMod(eng, &t, &quot, &acc);

   bits = brom_bnBitLen(e);
   for (i = 0; i < bits; i++)
   {
      if (0 != brom_bnBit(e, i))
      {
         brom_rsaMontMul(eng, &base, &acc, &mul);
         brom_bnCopy(eng->acc, eng->tmp, (kal_uint32)n);
      }
      brom_rsaMontMul(eng, &base, &base, &sq);
      brom_bnCopy(eng->base, eng->tmp, (kal_uint32)n);
   }
   brom_rsaMontMul(eng, &acc, &one, out);
}

/**********************************************************
Description : Set the modulus: remember its significant length and the
              Montgomery constant, and keep 1 * N (with a zero limb in
              front) as the only entry of the multiples table.
Input       : eng, mod, n0inv
Output      : None
Assumptions : was sub_FFF0752E (0xFFF0752E).  Nothing is redone when the
              length and the stored copy match.  The modulus pointer is
              stored in any case.
***********************************************************/
void brom_rsaSetMod(brom_rsa_eng_t *eng, brom_bn_t *mod, kal_uint32 n0inv)
{
   kal_int32         n   = brom_bnSigLen(mod);
   const kal_uint16 *top = mod->d + mod->len - n;
   kal_int32         k;

   eng->mod = mod;
   if ((eng->mod_len == n) && (0 == brom_bnCmpN(&eng->mult[1][1], top, n)))
   {
      return;
   }
   eng->mod_len = n;
   eng->n0inv = (kal_uint16)n0inv;
   eng->mult[1][0] = 0;
   brom_bnCopy(&eng->mult[1][1], top, (kal_uint32)n);
   for (k = 2; k < BROM_RSA_MULT_CACHE; k++)
   {
      brom_bnAddN(eng->mult[1], n + 1, eng->mult[k - 1], eng->mult[k]);
   }
}

/**********************************************************
Description : Run the job: every block of the input through x^e mod N.
              Mode 0: input blocks of N's length, result blocks of
              blk_len limbs (the low limbs of each result).  Mode != 0:
              input blocks of blk_len limbs (the last one padded with
              zero limbs at the end), result blocks of N's length.
              Blocks are done from the last to the first.
Input       : eng, job, out
Output      : BROM_RSA_EXP_* code
Assumptions : was sub_FFF075BE (0xFFF075BE).  busy is decremented on
              every exit, also when the engine was busy.
***********************************************************/
kal_int32 brom_rsaExp(brom_rsa_eng_t *eng, brom_rsa_ctx_t *job, brom_bn_t *out)
{
   kal_int32   ret = BROM_RSA_EXP_OK;
   kal_int32   blk;
   kal_int32   n;
   kal_int32   q;
   kal_int32   r;
   kal_int32   pos;
   kal_int32   last;
   brom_bn_t   mod;
   brom_bn_t   e;
   brom_bn_t   x;
   brom_bn_t   y;
   kal_uint16 *src;

   if (0 != eng->busy)
   {
      ret = BROM_RSA_EXP_BUSY;
   }
   else
   {
      eng->busy = 1;
      blk = job->blk_len;
      mod = job->mod;
      e = job->exp;
      n = brom_bnSigLen(&mod);
      if (mod.len > n)
      {
         mod.d += mod.len - n;
         mod.len = n;
      }
      if ((blk < 1) || (0 == brom_bnBitLen(&e)) || (0 == brom_bnBitLen(&mod)))
      {
         ret = BROM_RSA_EXP_BAD_ARG;
      }
      else if (blk > n)
      {
         ret = BROM_RSA_EXP_TOO_LONG;
      }
      else
      {
         brom_rsaSetMod(eng, &mod, job->n0inv);
         if (0 != job->mode)
         {
            q = brom_sdiv(blk, job->in_len + blk - 1);
            if (n * q > out->len)
            {
               ret = BROM_RSA_EXP_OUT_SMALL;
            }
            else
            {
               pos = (q - 1) * blk;
               last = job->in_len - pos;
               if (last < blk)
               {
                  src = eng->blk;
                  brom_bnFill(src + last, 0, (kal_uint32)(blk - last));
                  brom_bnCopy(src, job->in + pos, (kal_uint32)last);
               }
               else
               {
                  src = job->in + pos;
               }
               x.len = blk;
               y.len = n;
               y.d = out->d + (q - 1) * n;
               for (;;)
               {
                  x.d = src;
                  brom_rsaModExp(eng, &x, &e, &y);
                  if (0 == pos)
                  {
                     break;
                  }
                  pos -= blk;
                  src = job->in + pos;
                  y.d -= n;
               }
            }
         }
         else
         {
            q = rsa_srem(n, job->in_len, &r);
            if (0 != r)
            {
               ret = BROM_RSA_EXP_BAD_ARG;
            }
            else if (blk * q > out->len)
            {
               ret = BROM_RSA_EXP_OUT_SMALL;
            }
            else
            {
               x.len = n;
               y.len = n;
               pos = (q - 1) * blk;
               x.d = job->in + (q - 1) * n;
               y.d = eng->blk;
               for (;;)
               {
                  brom_rsaModExp(eng, &x, &e, &y);
                  brom_bnCopy(out->d + pos, eng->blk + (n - blk), (kal_uint32)blk);
                  if (0 == pos)
                  {
                     break;
                  }
                  pos -= blk;
                  x.d -= n;
               }
            }
         }
      }
   }
   eng->busy--;
   return ret;
}

/**********************************************************
Description : Reset the engine's counters and buffers.
Input       : eng
Output      : None
Assumptions : was sub_FFF07770 (0xFFF07770).
***********************************************************/
void brom_rsaEngInit(brom_rsa_eng_t *eng)
{
   eng->div_max   = 0;
   eng->div_iter  = -1;
   eng->busy      = 0;
   eng->red_depth = 0;
   eng->rem.len   = 0;
   eng->rem.d     = eng->rem_buf;
   eng->mod_len   = 0;
   eng->mod       = 0;
   eng->mul_depth = 0;
   eng->qd_depth  = 0;
}

/**********************************************************
Description : out = a * b, schoolbook, right-aligned in out (cleared
              first; out->len should be a->len + b->len).
Input       : a, b, out
Output      : None
Assumptions : was sub_FFF077B0 (0xFFF077B0), ARM code in the ROM.
              Zero limbs of b are skipped.
***********************************************************/
void brom_bnMul(const brom_bn_t *a, const brom_bn_t *b, brom_bn_t *out)
{
   kal_int32  la = a->len;
   kal_int32  lb = b->len;
   kal_int32  lo = out->len;
   kal_int32  i;
   kal_int32  j;
   kal_int32  k;
   kal_uint32 m;
   kal_uint32 acc;

   brom_bnFill(out->d, 0, (kal_uint32)lo);
   for (i = lb - 1; i >= 0; i--)
   {
      m = b->d[i];
      if (0 == m)
      {
         continue;
      }
      acc = 0;
      k = lo - (lb - i);
      for (j = la - 1; j >= 0; j--)
      {
         acc = out->d[k] + a->d[j] * m + acc;
         out->d[k] = (kal_uint16)acc;
         acc >>= 16;
         k--;
      }
      out->d[k] = (kal_uint16)(out->d[k] + acc);
   }
}

/**********************************************************
Description : Montgomery multiplication: out = a * b / R mod N
              (n = N->len limbs, R = 2^(16 n)).
Input       : eng (modulus set), a, b, out
Output      : None
Assumptions : was sub_FFF0786C (0xFFF0786C), ARM code in the ROM.
              One final subtraction; if the result is still above N the
              ROM stops in an endless loop.
***********************************************************/
void brom_rsaMontMul(brom_rsa_eng_t *eng, const brom_bn_t *a, const brom_bn_t *b, brom_bn_t *out)
{
   kal_uint32        n0inv = eng->n0inv;
   kal_uint16       *t     = eng->prod;
   const brom_bn_t  *mod   = eng->mod;
   kal_int32         n     = mod->len;
   brom_bn_t         p;
   kal_int32         i;
   kal_int32         j;
   kal_int32         k;
   kal_uint32        m;
   kal_uint32        acc;
   kal_int32         len;
   const kal_uint16 *sub;
   kal_uint16       *r;

   eng->mul_depth++;
   p.len = a->len + b->len;
   p.d   = t + (2 * n + 1 - p.len);
   brom_bnFill(t, 0, (kal_uint32)(2 * n + 1 - p.len));
   brom_bnMul(a, b, &p);
   for (i = 2 * n; i > n; i--)
   {
      k = 0;
      acc = 0;
      m = (kal_uint16)(t[i] * n0inv);
      for (j = n - 1; j >= 0; j--)
      {
         k = i + j - n + 1;
         acc = t[k] + mod->d[j] * m + acc;
         t[k] = (kal_uint16)acc;
         acc >>= 16;
      }
      while (0 != acc)
      {
         k--;
         acc = t[k] + acc;
         t[k] = (kal_uint16)acc;
         acc >>= 16;
      }
   }
   r = t;
   if ((0 == t[0]) && (brom_bnCmpN(t + 1, mod->d, n) < 0))
   {
      r = t + 1;
   }
   else
   {
      len = n;
      if (0 != t[0])
      {
         sub = eng->mult[1];
         len = n + 1;
      }
      else
      {
         sub = mod->d;
         r = t + 1;
      }
      brom_bnSubN(r, len, sub, r);
      if (n + 1 == len)
      {
         r++;
      }
   }
   if (1 == brom_bnCmpN(r, mod->d, n))
   {
      for (;;)
      {
      }
   }
   brom_bnCopy(out->d, r, (kal_uint32)n);
   out->len = n;
   eng->mul_depth--;
}
