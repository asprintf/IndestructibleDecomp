/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rsa_mul.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   The inner loops of the RSA engine: big-number and Montgomery multiplication.
 *
 * Source:
 * -------
 *   ROM 0xFFF077B0 .. 0xFFF07A67, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_rsa.h"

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
   kal_uint32 tmp;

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
         tmp = out->d[k] + m * a->d[j] + acc;
         acc = tmp >> 16;
         out->d[k] = (kal_uint16)tmp;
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
   register brom_rsa_mul_t   *mul;
   brom_bn_t                 p;
   kal_uint32                n0inv;
   kal_uint16                *t;
   register const brom_bn_t  *mod;
   register kal_int32        n;
   kal_int32                 i;
   register kal_int32        j;
   brom_rsa_red_t            *rd;
   kal_int32                 k;
   kal_uint32                m;
   register kal_uint32       acc;
   kal_int32                 len;
   const kal_uint16          *sub;

   mul = &eng->mul;
   rd  = &eng->red;
   n0inv = mul->n0inv;
   mul->depth++;
   t   = mul->prod;
   mod = rd->mod;
   n   = mod->len;
   p.len = a->len + b->len;
   p.d   = t + 2 * n + 1 - p.len;
   brom_bnFill(t, 0, (kal_uint32)(2 * n + 1 - p.len));
   brom_bnMul(a, b, &p);
   p.d = t;
   for (i = 2 * n; i > n; i--)
   {
      k = 0;
      acc = 0;
      m = (kal_uint16)(p.d[i] * n0inv);
      for (j = n - 1; j >= 0; j--)
      {
         k = i + j - n + 1;
         acc = p.d[k] + m * mod->d[j] + acc;
         p.d[k] = (kal_uint16)acc;
         acc >>= 16;
      }
      while (0 != acc)
      {
         k--;
         acc = p.d[k] + acc;
         p.d[k] = (kal_uint16)acc;
         acc >>= 16;
      }
   }
   if ((0 != t[0]) || (brom_bnCmpN(t + 1, mod->d, n) >= 0))
   {
      len = n;
      if (0 != t[0])
      {
         sub = rd->mult[1];
         len = n + 1;
      }
      else
      {
         sub = mod->d;
         t++;
      }
      brom_bnSubN(t, len, sub, t);
      if (n + 1 == len)
      {
         t++;
      }
   }
   else
   {
      t++;
   }
   if (1 == brom_bnCmpN(t, mod->d, n))
   {
      for (;;)
      {
      }
   }
   brom_bnCopy(out->d, t, (kal_uint32)n);
   out->len = n;
   mul->depth--;
}
