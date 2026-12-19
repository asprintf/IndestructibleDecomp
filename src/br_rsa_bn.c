/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rsa_bn.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   RSA engine: big-number helpers, division, modular exponentiation.
 *
 *============================================================================
 ****************************************************************************/
#include <stddef.h>
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_timer.h"
#include "br_rsa.h"

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

static __inline kal_uint16 *brom_rsaMult1(brom_rsa_red_t *rd);

/*****************************************************************************
 * Code
 *****************************************************************************/

static __inline kal_uint16 *brom_rsaMult1(brom_rsa_red_t *rd)
{
   return rd->mult[1];
}

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern const kal_uint16 g_brom_rsa_one;

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

/* Midpoint of two digit bounds as the ROM forms it: bits 1..16 of the sum. */
#define RSA_MID(a, b)    ((kal_uint16)((kal_uint32)((a) + (b)) >> 1))

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Copy n limbs.
Input       : dst, src, n
Output      : None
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
Input       : a, bit -- 0 or more (brom_rsaExp counts up from 0)
Output      : non-zero if set (the bit's value within its limb)
Assumptions : bit / 16 rounds toward
              zero.  A negative bit would shift by 32 or more, which the
              ROM's register shift turns into 0 (not valid C, never
              passed).
***********************************************************/
kal_uint32 brom_bnBit(const brom_bn_t *a, kal_int32 bit)
{
   kal_int32  len  = a->len;
   kal_int32  limb = bit / 16;
   kal_uint32 sh;

   if (limb >= len)
   {
      return 0;
   }
   sh = bit - limb * 16;
   return a->d[len - limb - 1] & (1u << sh);
}
/**********************************************************
Description : Number of significant bits.
Input       : a
Output      : bit length, 0 for zero
Assumptions : The top limb's length is
              found by bisection over 1..16.
***********************************************************/
kal_int32 brom_bnBitLen(const brom_bn_t *a)
{
   kal_uint32 probe;
   kal_int32  i;
   kal_uint32 top = 0;
   kal_int32  step;
   kal_int32  bits;
   kal_int32  len = a->len;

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
   step = 8;
   bits = 8;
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
Assumptions : A borrow into a zero limb
              turns it into 0xFFFF and keeps the borrow.
***********************************************************/
void brom_bnSubN(const kal_uint16 *a, kal_int32 n, const kal_uint16 *b, kal_uint16 *out)
{
   kal_int32  i      = n - 1;
   kal_int32  borrow = 0;
   kal_uint32 v;

   for (; i >= 0; i--)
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
***********************************************************/
void brom_bnAddN(const kal_uint16 *a, kal_int32 n, const kal_uint16 *b, kal_uint16 *out)
{
   kal_int32  i   = n - 1;
   kal_uint32 acc = 0;

   for (; i >= 0; i--)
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
Assumptions : q is bisected between
              top2 / (Ntop + 1) and (top2 + 1) / Ntop + 2 (at most
              0x10000).  Returns without storing when no digit fits.
***********************************************************/
void brom_rsaQuotDigit(brom_rsa_eng_t *eng, kal_uint16 *win, kal_uint16 *q)
{
   kal_uint32        hi;
   kal_uint16       *m;
   kal_uint32        lo;
   kal_uint16       *diff;
   const kal_uint16 *ntop;
   kal_int32         n;
   brom_rsa_red_t   *rd;
   brom_rsa_qd_t    *qp;
   kal_uint16       *prod;
   kal_uint32        top2;
   kal_uint16        cur;
   kal_uint16        prev;
   kal_int32         need_mul;
   kal_int32         c;

   rd   = &eng->red;
   qp   = &eng->qd;
   n    = rd->mod_len;
   ntop = rd->mod->d + rd->mod->len - n;
   qp->depth++;
   prod = qp->prod;
   diff = qp->diff;
   top2 = ((kal_uint32)win[0] << 16) + win[1];
   hi = BROM_UDIV(ntop[0], top2 + 1) + 1;
   hi++;
   if (hi > 0x10000)
   {
      hi = 0x10000;
   }
   lo = (kal_uint16)BROM_UDIV(ntop[0] + 1, top2);
   cur = RSA_MID(hi, lo);
   eng->div_iter = 0;
   prev = cur;
   for (;;)
   {
      need_mul = 1;
      if (cur < 1)
      {
         brom_bnCopy(prod, rd->mult[cur], (kal_uint32)(n + 1));
         need_mul = 0;
      }
      else if (prev > cur)
      {
         if ((kal_int32)(prev - cur) < BROM_RSA_MULT_CACHE)
         {
            m = rd->mult[prev - cur];
            brom_bnSubN(prod, n + 1, m, prod);
            need_mul = 0;
         }
      }
      else if (prev < cur)
      {
         if ((kal_int32)(cur - prev) < BROM_RSA_MULT_CACHE)
         {
            m = rd->mult[cur - prev];
            brom_bnAddN(prod, n + 1, m, prod);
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
         cur = RSA_MID(cur, lo);
      }
   }
   qp->depth--;
   if (eng->div_iter > eng->div_max)
   {
      eng->div_max = eng->div_iter;
   }
}
/**********************************************************
Description : Number of limbs left after dropping leading zero limbs.
Input       : a
Output      : significant length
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
***********************************************************/
kal_int32 brom_bnCmp(const brom_bn_t *a, const brom_bn_t *b)
{
   kal_int32 la = brom_bnSigLen(a);
   kal_int32 lb = brom_bnSigLen(b);
   kal_int32 i;
   kal_int32 j;
   kal_int32 n;

   if (la > lb)
   {
      return 1;
   }
   if (la < lb)
   {
      return -1;
   }
   n = a->len;
   for (i = n - la, j = b->len - lb; i < n; i++, j++)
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
Assumptions : The dividend is copied
              into rem_buf and the window slides along it one limb per
              digit.
***********************************************************/
void brom_rsaDivMod(brom_rsa_eng_t *eng, const brom_bn_t *x, brom_bn_t *quot, brom_bn_t *rem)
{
   brom_rsa_red_t   *rd = &eng->red;
   kal_int32         n;
   kal_int32         n1;
   brom_bn_t        *rb;
   kal_int32         qlen;
   const brom_bn_t  *mod  = rd->mod;
   kal_uint16       *qd;
   kal_uint16       *win;
   kal_int32         left;
   const kal_uint16 *top;
   kal_int32         c;
   kal_uint16        digit;

   qlen = quot->len;
   qd   = quot->d;
   rd->depth++;
   n = rd->mod_len;
   rb = &rd->rem;
   win = rd->rem_buf;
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
      n1 = n + 1;
      rb->len = n1;
      win[0] = 0;
      brom_bnCopy(win + 1, top, (kal_uint32)left);
      for (left -= n; left >= 0; left--)
      {
         rb->d = win;
         c = brom_bnCmp(rb, mod);
         if (c > 0)
         {
            brom_rsaQuotDigit(eng, win, &digit);
            qd[qlen - left - 1] = digit;
         }
         else if (0 == c)
         {
            qd[qlen - left - 1] = 1;
            brom_bnFill(win, 0, (kal_uint32)n1);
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
   rd->depth--;
}
/**********************************************************
Description : out = x^e mod N, right-to-left binary method in
              Montgomery form.
Input       : eng (modulus set), x, e, out (len >= N->len)
Output      : None
Assumptions : base = x R mod N and
              acc = R mod N are found by long division; the result is
              taken out of Montgomery form by a multiplication with 1.
***********************************************************/
void brom_rsaModExp(brom_rsa_eng_t *eng, const brom_bn_t *x, const brom_bn_t *e, brom_bn_t *out)
{
   kal_int32       bits;
   brom_rsa_red_t *rd;
   brom_rsa_mx_t  *mx;
   kal_int32       n;
   brom_bn_t       base;
   brom_bn_t       sq;
   brom_bn_t       quot;
   brom_bn_t       acc;
   brom_bn_t       mul;
   brom_bn_t       t;
   brom_bn_t       one;
   kal_uint16      one_limb;
   kal_int32       i;

   one_limb = g_brom_rsa_one;
   rd       = &eng->red;
   mx       = &eng->mx;
   one.len  = 1;
   one.d    = &one_limb;
   n        = rd->mod->len;
   base.len = n;
   acc.len  = n;
   sq.len   = n;
   mul.len  = n;
   base.d   = mx->base;
   acc.d    = mx->acc;
   sq.d     = mx->tmp;
   mul.d    = mx->tmp;
   t.d      = mx->tmp;
   quot.d   = mx->quot;

   t.len = x->len + n;
   brom_bnCopy(t.d, x->d, (kal_uint32)x->len);
   brom_bnFill(t.d + x->len, 0, (kal_uint32)(t.len - x->len));
   quot.len = n * 2;
   brom_rsaDivMod(eng, &t, &quot, &base);

   t.len = n + 1;
   t.d[0] = 1;
   brom_bnFill(t.d + 1, 0, (kal_uint32)(t.len - 1));
   brom_rsaDivMod(eng, &t, &quot, &acc);

   bits = brom_bnBitLen(e);
   for (i = 0; i < bits; i++)
   {
      if (0 != brom_bnBit(e, i))
      {
         brom_rsaMontMul(eng, &base, &acc, &mul);
         brom_bnCopy(acc.d, mul.d, (kal_uint32)n);
      }
      brom_rsaMontMul(eng, &base, &base, &sq);
      brom_bnCopy(base.d, sq.d, (kal_uint32)n);
   }
   brom_rsaMontMul(eng, &acc, &one, out);
}
/**********************************************************
Description : Set the modulus: remember its significant length and the
              Montgomery constant, and keep 1 * N (with a zero limb in
              front) as the only entry of the multiples table.
Input       : eng, mod, n0inv
Output      : None
Assumptions : Nothing is redone when the
              length and the stored copy match.  The modulus pointer is
              stored in any case.
***********************************************************/
void brom_rsaSetMod(brom_rsa_eng_t *eng, brom_bn_t *mod, kal_uint32 n0inv)
{
   kal_uint16       *m1;
   const kal_uint16 *top;
   brom_rsa_mul_t   *mm;
   brom_rsa_red_t   *rd;
   register kal_int32 n;
   kal_uint16       *prev;
   kal_int32         k;

   mm  = &eng->mul;
   rd  = &eng->red;
   n   = brom_bnSigLen(mod);
   top = mod->d + mod->len - n;
   rd->mod = mod;
   if (rd->mod_len == n)
   {
      kal_int32 len = n;
      if (0 == brom_bnCmpN(brom_rsaMult1(&eng->red) + 1, top, len))
      {
         return;
      }
   }
   rd->mod_len = n;
   mm->n0inv   = (kal_uint16)n0inv;
   m1 = brom_rsaMult1(&eng->red);
   m1[0] = 0;
   brom_bnCopy(m1 + 1, top, (kal_uint32)n);
   prev = m1;
   k = 2;
   n++;
   while (k < BROM_RSA_MULT_CACHE)
   {
      kal_uint16 *a = prev;
      prev = rd->mult[k];
      brom_bnAddN(a, n, m1, prev);
      k++;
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
Assumptions : busy is decremented on
              every exit, also when the engine was busy.
***********************************************************/
kal_int32 brom_rsaExp(brom_rsa_eng_t *eng, brom_rsa_ctx_t *job, brom_bn_t *out)
{
   kal_int32        q;
   kal_int32        ret;
   brom_bn_t        e;
   brom_bn_t        mod;
   brom_bn_t        x;
   brom_bn_t        y;
   brom_rsa_exp_t   *ex;
   kal_int32        last;
   kal_int32        blk;
   kal_int32        n;
   kal_int32        len;
   kal_int32        pos;
   const kal_uint16 *tail;

   ex  = &eng->exp;
   ret = BROM_RSA_EXP_OK;
   if (0 != ex->busy)
   {
      ret = BROM_RSA_EXP_BUSY;
   }
   else
   {
      ex->busy = 1;
      blk = job->blk_len;
      len = job->mod.len;
      e.len = job->exp.len;
      e.d = job->exp.d;
      mod.len = len;
      mod.d = job->mod.d;
      n = brom_bnSigLen(&mod);
      if (mod.len > n)
      {
         mod.d = mod.d + mod.len - n;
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
            q = BROM_SDIV(blk, job->in_len + blk - 1);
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
                  x.d = ex->blk;
                  brom_bnFill(x.d + last, 0, (kal_uint32)(blk - last));
                  brom_bnCopy(x.d, job->in + pos, (kal_uint32)last);
               }
               else
               {
                  x.d = job->in + pos;
               }
               x.len = blk;
               y.len = n;
               y.d = out->d + (q - 1) * n;
               for (;;)
               {
                  brom_rsaModExp(eng, &x, &e, &y);
                  if (0 == pos)
                  {
                     break;
                  }
                  pos -= blk;
                  x.d = job->in + pos;
                  y.d -= n;
               }
            }
         }
         else
         {
            q = BROM_SDIV(n, job->in_len);
            if (0 != (job->in_len % n))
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
               y.d = ex->blk;
               tail = y.d + (n - blk);
               for (;;)
               {
                  brom_rsaModExp(eng, &x, &e, &y);
                  brom_bnCopy(out->d + pos, tail, (kal_uint32)blk);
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
   ex->busy--;
   return ret;
}
/**********************************************************
Description : Reset the engine's counters and buffers.
Input       : eng
Output      : None
***********************************************************/
void brom_rsaEngInit(brom_rsa_eng_t *eng)
{
   brom_rsa_exp_t *ex = &eng->exp;
   brom_rsa_red_t *rd = &eng->red;
   brom_rsa_mul_t *mm = &eng->mul;
   brom_rsa_qd_t  *qd = &eng->qd;

   eng->div_max  = 0;
   eng->div_iter = -1;
   ex->busy      = 0;
   rd->depth     = 0;
   rd->rem.len   = 0;
   rd->rem.d     = rd->rem_buf;
   rd->mod_len   = 0;
   rd->mod       = 0;
   mm->depth     = 0;
   qd->depth     = 0;
}
