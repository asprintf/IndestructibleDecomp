/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_clib.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   The C library routines of the ROM, written from their behaviour for the
 *   gcc build.  The ROM itself contains the ARM ADS 1.2 C library (mostly
 *   hand-written ARM assembly); tools/match_lib.py checks those bytes against
 *   an ADS 1.2 installation, so nothing of that library is copied here.
 *
 *   Behaviour kept from the ROM:
 *   - the memory routines return the END of the destination (dst + n), not
 *     dst; the _w variants expect word-aligned pointers (the compiler only
 *     uses them for word-aligned objects);
 *   - the divides take the divisor first and return quotient and remainder
 *     together (brom_divres_t); division by zero goes to the library's
 *     __rt_div0 (signal handling, then a semihosting exit);
 *   - strcmp's word loop (both strings word aligned) returns
 *     (borrow-free << 31) | (difference << 23): the sign is right, the
 *     magnitude is not a byte difference;
 *   - rand is the additive generator x[k] += x[j] over a 55-word table.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AC94 .. 0xFFF0B1B7
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"

#ifdef __GNUC__
/* keep gcc from turning the copy and fill loops into calls to memcpy/memset */
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

#define BROM_RAND        ((brom_rand_state_t *)BROM_RAND_STATE_ADDR)
#define BROM_RAND_MUL    (69069u)
#define BROM_RAND_ADD    (0x66D619E1u)

/**********************************************************
Description : Compare n bytes.
Input       : a, b, n
Output      : difference of the first differing bytes (unsigned), or 0
Assumptions : was brom_memcmp (0xFFF0AC94).  The ROM compares words first
              when both pointers are aligned; the result is the same.
***********************************************************/
kal_int32 memcmp(const void *a, const void *b, kal_uint32 n)
{
   const kal_uint8 *p = (const kal_uint8 *)a;
   const kal_uint8 *q = (const kal_uint8 *)b;

   while (0 != n)
   {
      if (*p != *q)
      {
         return (kal_int32)*p - (kal_int32)*q;
      }

      p++;
      q++;
      n--;
   }

   return 0;
}

/**********************************************************
Description : Seed the generator: j = 23, k = 54, table filled from a
              linear congruential sequence.
Input       : seed
Output      : None
Assumptions : was brom_srand (0xFFF0ACEC).
***********************************************************/
void srand(kal_uint32 seed)
{
   brom_rand_state_t *st = BROM_RAND;
   kal_int32 i;

   st->j = 23;
   st->k = 54;

   for (i = 0; i < BROM_RAND_TAB_LEN; i++)
   {
      st->tab[i] = (seed >> 16) + seed;
      seed = seed * BROM_RAND_MUL + BROM_RAND_ADD;
   }
}

/**********************************************************
Description : Start-up seeding (seed 1).
Input       : None
Output      : None
Assumptions : was _rand_init (0xFFF0AD18).  Not called in the ROM; it
              comes with the library object.
***********************************************************/
void _rand_init(void)
{
   srand(1);
}

/**********************************************************
Description : Next random number: x[k] += x[j], then both indices move down
              (j wraps to 54 first, k independently).
Input       : None
Output      : 0 .. 0x7FFFFFFF
Assumptions : was brom_rand (0xFFF0AD48).  The indices are used as they
              are (no range check), and k is read again after the stores,
              as in the ROM.
***********************************************************/
kal_int32 rand(void)
{
   brom_rand_state_t *st = BROM_RAND;
   kal_int32 j = st->j;
   kal_uint32 *xk = (kal_uint32 *)((kal_uint32)st->tab + ((kal_uint32)st->k << 2));
   kal_uint32 *xj = (kal_uint32 *)((kal_uint32)st->tab + ((kal_uint32)j << 2));
   kal_uint32 v;
   kal_int32 k;

   v = *xk + *xj;
   *xk = v;
   j--;
   st->j = j;
   k = st->k - 1;

   if (j < 0)
   {
      st->k = k;
      st->j = BROM_RAND_TAB_LEN - 1;
   }
   else
   {
      st->k = k;

      if (k < 0)
      {
         st->k = BROM_RAND_TAB_LEN - 1;
      }
   }

   return (kal_int32)(v & 0x7FFFFFFF);
}

/**********************************************************
Description : Fill n bytes with a word pattern, any alignment.
Input       : dst, n, fill (the byte replicated four times)
Output      : dst + n
Assumptions : _memset (0xFFF0AD9C), entry of __rt_memset; inside the
              function 0xFFF0AD98.  Aligns dst with byte stores, then
              continues in _memset_w.
***********************************************************/
void *_memset(void *dst, kal_uint32 n, kal_uint32 fill)
{
   kal_uint8 *d = (kal_uint8 *)dst;
   kal_uint32 k;

   if (n < 4)
   {
      if (0 != (n & 2))
      {
         d[0] = (kal_uint8)fill;
         d[1] = (kal_uint8)fill;
         d += 2;
      }

      if (0 != (n & 1))
      {
         *d++ = (kal_uint8)fill;
      }

      return d;
   }

   k = (kal_uint32)d & 3;

   if (0 != k)
   {
      k = 4 - k;
      n -= k;

      while (0 != k)
      {
         *d++ = (kal_uint8)fill;
         k--;
      }
   }

   return _memset_w(d, n, fill);
}

/**********************************************************
Description : Clear n bytes, any alignment.
Input       : dst, n
Output      : dst + n
Assumptions : was __rt_memclr (0xFFF0AD98).
***********************************************************/
void *__rt_memclr(void *dst, kal_uint32 n)
{
   return _memset(dst, n, 0);
}

/**********************************************************
Description : Fill n bytes from a word-aligned dst: words, then the last
              one to three bytes.
Input       : dst (word aligned), n, fill
Output      : dst + n
Assumptions : _memset_w (0xFFF0ADE4), inside the function 0xFFF0ADE0.  The
              ROM stores 32, 16, 8 and 4 bytes at a time; same stores in
              the same order.
***********************************************************/
void *_memset_w(void *dst, kal_uint32 n, kal_uint32 fill)
{
   kal_uint32 *w = (kal_uint32 *)dst;
   kal_uint8 *d;

   while (n >= 4)
   {
      *w++ = fill;
      n -= 4;
   }

   d = (kal_uint8 *)w;

   if (0 != (n & 2))
   {
      d[0] = (kal_uint8)fill;
      d[1] = (kal_uint8)fill;
      d += 2;
   }

   if (0 != (n & 1))
   {
      *d++ = (kal_uint8)fill;
   }

   return d;
}

/**********************************************************
Description : Clear n bytes from a word-aligned dst.
Input       : dst (word aligned), n
Output      : dst + n
Assumptions : was __rt_memclr (0xFFF0ADE0), really __rt_memclr_w.
***********************************************************/
void *__rt_memclr_w(void *dst, kal_uint32 n)
{
   return _memset_w(dst, n, 0);
}

/* the last n & 3 bytes: one byte for bit 0, then two for bit 1 */
static kal_uint8 *brom_copyTail(kal_uint8 *d, const kal_uint8 *s, kal_uint32 n)
{
   if (0 != (n & 1))
   {
      *d++ = *s++;
   }

   if (0 != (n & 2))
   {
      d[0] = s[0];
      d[1] = s[1];
      d += 2;
   }

   return d;
}

/**********************************************************
Description : Copy n bytes, any alignment.
Input       : dst, src, n
Output      : dst + n
Assumptions : was __rt_memcpy (0xFFF0AE3C).  Aligns dst with byte copies;
              an aligned src goes on in __rt_memcpy_w, an unaligned one is
              read as aligned words and shifted (so up to 3 bytes around
              src are read but not used).  Regions must not overlap.
***********************************************************/
void *__rt_memcpy(void *dst, const void *src, kal_uint32 n)
{
   kal_uint8 *d = (kal_uint8 *)dst;
   const kal_uint8 *s = (const kal_uint8 *)src;
   const kal_uint32 *p;
   kal_uint32 k, sh, w, out;

   if (n <= 3)
   {
      return brom_copyTail(d, s, n);
   }

   k = (kal_uint32)d & 3;

   if (0 != k)
   {
      k = 4 - k;
      n -= k;

      while (0 != k)
      {
         *d++ = *s++;
         k--;
      }
   }

   k = (kal_uint32)s & 3;

   if (0 == k)
   {
      return __rt_memcpy_w(d, s, n);
   }

   if (n < 4)
   {
      return brom_copyTail(d, s, n);
   }

   sh = 8 * k;
   p = (const kal_uint32 *)(s - k);
   w = *p;

   while (n >= 4)
   {
      out = w >> sh;
      w = *++p;
      out |= w << (32 - sh);
      *(kal_uint32 *)d = out;
      d += 4;
      n -= 4;
   }

   return brom_copyTail(d, (const kal_uint8 *)p + k, n);
}

/**********************************************************
Description : Copy n bytes between word-aligned buffers.
Input       : dst, src (both word aligned), n
Output      : dst + n
Assumptions : was memcpy (0xFFF0AEF4), really __rt_memcpy_w.  The ROM moves
              32, 16, 8 and 4 bytes at a time, then the last bytes.
***********************************************************/
void *__rt_memcpy_w(void *dst, const void *src, kal_uint32 n)
{
   kal_uint32 *d = (kal_uint32 *)dst;
   const kal_uint32 *s = (const kal_uint32 *)src;

   while (n >= 4)
   {
      *d++ = *s++;
      n -= 4;
   }

   return brom_copyTail((kal_uint8 *)d, (const kal_uint8 *)s, n);
}

/**********************************************************
Description : memset as the compiler calls it (result not used).
Input       : dst, c, n
Output      : dst + n
Assumptions : was brom_memset (0xFFF0AF64), really __rt_memset.
***********************************************************/
void *__rt_memset(void *dst, kal_int32 c, kal_uint32 n)
{
   return _memset(dst, n, ((kal_uint32)c & 0xFF) * 0x01010101u);
}

/**********************************************************
Description : Signed divide, rounding toward zero.
Input       : divisor, dividend
Output      : quotient (low word) and remainder (high word, sign of the
              dividend)
Assumptions : was brom_sdiv (0xFFF0AF7C), really __rt_sdiv.  Works on the
              magnitudes, so INT_MIN / -1 gives 0x80000000.
***********************************************************/
brom_divres_t __rt_sdiv(kal_int32 divisor, kal_int32 dividend)
{
   kal_uint32 d = (divisor < 0) ? 0u - (kal_uint32)divisor : (kal_uint32)divisor;
   kal_uint32 n = (dividend < 0) ? 0u - (kal_uint32)dividend : (kal_uint32)dividend;
   kal_uint32 q, r;

   if (0 == d)
   {
      __rt_div0();
   }

   q = n / d;
   r = n % d;

   if ((divisor ^ dividend) < 0)
   {
      q = 0u - q;
   }

   if (dividend < 0)
   {
      r = 0u - r;
   }

   return (brom_divres_t)q | ((brom_divres_t)r << 32);
}

/**********************************************************
Description : Unsigned divide.
Input       : divisor, dividend
Output      : quotient (low word) and remainder (high word)
Assumptions : was brom_udiv (0xFFF0B054), really __rt_udiv.
***********************************************************/
brom_divres_t __rt_udiv(kal_uint32 divisor, kal_uint32 dividend)
{
   if (0 == divisor)
   {
      __rt_div0();
   }

   return (brom_divres_t)(dividend / divisor) | ((brom_divres_t)(dividend % divisor) << 32);
}

/**********************************************************
Description : Compare two strings.
Input       : a, b
Output      : < 0, 0, > 0 (see the file header for the word-loop values)
Assumptions : was brom_findString (0xFFF0B11C), really strcmp.  When both
              are word aligned the ROM compares words and finds a zero byte
              with (w - 0x01010101) & ~w & 0x80808080.
***********************************************************/
kal_int32 strcmp(const kal_char *a, const kal_char *b)
{
   const kal_uint8 *p = (const kal_uint8 *)a;
   const kal_uint8 *q = (const kal_uint8 *)b;
   kal_uint32 w1, w2, z, x, y;
   kal_uint32 sh;

   if (0 == (((kal_uint32)p | (kal_uint32)q) & 3))
   {
      for (;;)
      {
         w1 = *(const kal_uint32 *)p;
         w2 = *(const kal_uint32 *)q;
         p += 4;
         q += 4;
         z = (w1 - 0x01010101u) & ~w1 & 0x80808080u;

         if ((0 != z) || (w1 != w2))
         {
            break;
         }
      }

      /* bytes 0..3 in string order; a zero byte ends the compare */
      for (sh = 24; ; sh -= 8)
      {
         x = w2 << sh;
         y = w1 << sh;

         if (x != y)
         {
            return (kal_int32)(((kal_uint32)(x >= y) << 31) | ((x - y) >> 1));
         }

         if ((0 == sh) || (0 != (z & (0x80u << (24 - sh)))))
         {
            return 0;
         }
      }
   }

   do
   {
      w1 = *p++;
      w2 = *q++;
   } while ((0 != w1) && (w1 == w2));

   return (kal_int32)(w1 - w2);
}
