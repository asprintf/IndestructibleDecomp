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
 *   - rand is the additive generator x[k] += x[j] over a 55-word table;
 *   - the signal path (division by zero) prints the library's message with
 *     semihosting calls and ends in a semihosting exit (SVC instructions,
 *     written as inline assembly).
 *
 * Source:
 * -------
 *   ROM 0xFFF0AC4C .. 0xFFF0AC93, 0xFFF0AC94 .. 0xFFF0B1B7,
 *       0xFFF0B1BC .. 0xFFF0B3AB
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

/* ARM shift by a register: the count's low byte, 0 from 32 on */
static kal_uint32 brom_armLsl(kal_uint32 v, kal_uint32 n)
{
   n &= 0xFF;
   return (n >= 32) ? 0 : (v << n);
}

static kal_uint32 brom_armLsr(kal_uint32 v, kal_uint32 n)
{
   n &= 0xFF;
   return (n >= 32) ? 0 : (v >> n);
}

/**********************************************************
Description : 64-bit helpers of the compiler: products and a left shift.
              The products keep the low 64 bits.
Input       : _ll_mul: a, b; _ll_mullu: a (64 bit), b (32 bit);
              _ll_muluu: a, b (32 bit); _ll_shift_l: a, n
Output      : the 64-bit result (r0 low, r1 high)
Assumptions : was _ll_mul (0xFFF0B1BC), was _ll_mullu (0xFFF0AC4C), was
              _ll_muluu (0xFFF0AC58), was _ll_shift_l (0xFFF0AC6C).  The
              ROM's _ll_mullu / _ll_muluu just widen their arguments and
              branch to _ll_mul.  _ll_shift_l shifts with ARM register
              shifts: only the low byte of a count is used and 32 or more
              gives 0; a count whose n - 32 is negative as a signed word
              (below 32, or 0x80000020 and up) takes the "small" path.
***********************************************************/
kal_uint64 _ll_mul(kal_uint64 a, kal_uint64 b)
{
   return a * b;
}

kal_uint64 _ll_mullu(kal_uint64 a, kal_uint32 b)
{
   return _ll_mul(a, (kal_uint64)b);
}

kal_uint64 _ll_muluu(kal_uint32 a, kal_uint32 b)
{
   return _ll_mul((kal_uint64)a, (kal_uint64)b);
}

kal_uint64 _ll_shift_l(kal_uint64 a, kal_uint32 n)
{
   kal_uint32 lo = (kal_uint32)a;
   kal_uint32 hi = (kal_uint32)(a >> 32);

   if ((kal_int32)(n - 32) >= 0)
   {
      hi = brom_armLsl(lo, n - 32);
      lo = 0;
   }
   else
   {
      hi = brom_armLsl(hi, n) | brom_armLsr(lo, 32 - n);
      lo = brom_armLsl(lo, n);
   }

   return ((kal_uint64)hi << 32) | lo;
}

/**********************************************************
Description : Semihosting: write one character (SYS_WRITEC, Thumb
              SVC 0xAB).
Input       : ch
Output      : None
Assumptions : was _ttywrch (0xFFF0B398).  No debugger is attached on the
              phone: the SVC goes to the exception vector.
***********************************************************/
void _ttywrch(kal_int32 ch)
{
   kal_uint8 c = (kal_uint8)ch;
#ifdef __GNUC__
   register kal_uint32 op __asm__("r0") = BROM_SH_WRITEC;
   register kal_uint8 *arg __asm__("r1") = &c;

   __asm__ volatile ("svc 0xAB" : "+r" (op) : "r" (arg) : "memory");
#endif
   (void)c;
}

/**********************************************************
Description : Semihosting: report the end of the program (SYS_EXIT with
              ADP_Stopped_ApplicationExit, ARM SVC 0x123456).
Input       : code -- ignored, the ROM always reports 0x20026
Output      : None (_sys_exit returns only when the debugger resumes)
Assumptions : was _sys_exit (0xFFF0B250).  No debugger is attached on the
              phone: the SVC goes to the exception vector.
***********************************************************/
#ifdef __GNUC__
__attribute__((target("arm")))
#endif
void _sys_exit(kal_int32 code)
{
#ifdef __GNUC__
   register kal_uint32 op __asm__("r0") = BROM_SH_EXIT;
   register kal_uint32 arg __asm__("r1") = BROM_SH_APP_EXIT;

   __asm__ volatile ("svc 0x123456" : "+r" (op) : "r" (arg) : "memory");
#endif
   (void)code;
}

/* write a string with _ttywrch */
static void brom_ttyPuts(const kal_char *s)
{
   while (0 != *s)
   {
      _ttywrch(*s++);
   }
}

/**********************************************************
Description : Default signal handler: prints a new line, the message for
              the signal, a detail, and a new line with _ttywrch.
Input       : sig -- 1..13 (else "Unknown signal"); type -- detail:
              SIGFPE (2): the exception bits (bit 26 invalid operation,
              bits 27 / 1 divide by zero, 28 overflow, 29 underflow, 30
              inexact); signal 8: a string; signal 9 with type 1: the
              text becomes ": Heap memory corrupted"
Output      : 1
Assumptions : was __default_signal_handler (0xFFF0B278).  The texts are the
              library's, read from the ROM (table of 23-byte entries at
              0xFFF0BE5C, details at 0xFFF0B318 ..).
***********************************************************/
kal_int32 __default_signal_handler(kal_int32 sig, kal_uint32 type)
{
   const kal_char *msg;
   const kal_char *detail = BROM_SIG_EMPTY;

   if ((kal_uint32)(sig - 1) >= BROM_SIG_COUNT)
   {
      msg = BROM_SIG_UNKNOWN;
   }
   else
   {
      msg = BROM_SIG_MSG + BROM_SIG_MSG_LEN * (sig - 1);

      if (2 == sig)
      {
         if (0 != (type & 0x04000000))
         {
            detail = BROM_SIG_FPE_INVALID;
         }
         else if (0 != (type & 0x08000002))
         {
            detail = BROM_SIG_FPE_DIV0;
         }
         else if (0 != (type & 0x10000000))
         {
            detail = BROM_SIG_FPE_OVERFLOW;
         }
         else if (0 != (type & 0x20000000))
         {
            detail = BROM_SIG_FPE_UNDERFLOW;
         }
         else if (0 != (type & 0x40000000))
         {
            detail = BROM_SIG_FPE_INEXACT;
         }
      }
      else if (8 == sig)
      {
         detail = (const kal_char *)type;
      }
      else if ((9 == sig) && (1 == type))
      {
         msg = BROM_SIG_HEAP_BAD;
      }
   }

   _ttywrch('\n');
   brom_ttyPuts(msg);
   brom_ttyPuts(detail);
   _ttywrch('\n');
   return 1;
}

/**********************************************************
Description : Raise a signal: run its handler.
Input       : sig, type
Output      : the default handler's result (1)
Assumptions : was __raise (0xFFF0B208).  The ROM asks for the installed
              handler through a call the linker resolved to the next
              instruction (no signal() in the image), so the "handler" is
              always the default marker and __default_signal_handler
              runs; the branches for an ignored signal (returns 0) and a
              user handler (via __call_via_r2) are never taken.
***********************************************************/
kal_int32 __raise(kal_int32 sig, kal_uint32 type)
{
   return __default_signal_handler(sig, type);
}

/**********************************************************
Description : Raise a run-time error; stop the program when the handler
              returns non-zero.
Input       : sig, type
Output      : None (returns when the handler returned 0)
Assumptions : was __32__rt_raise (0xFFF0B1EC), the ARM entry of
              __rt_raise, and was __rt_div0 (0xFFF0B1DC), which raises
              SIGFPE with type 2 (divide by zero).
***********************************************************/
void __32__rt_raise(kal_int32 sig, kal_uint32 type)
{
   if (0 != __raise(sig, type))
   {
      _sys_exit(1);
   }
}

void __rt_div0(void)
{
   __32__rt_raise(2, 2);
}

/**********************************************************
Description : Call the function in r2, the first two arguments passed on
              (an interworking helper of the compiler: bx r2).
Input       : a, b; fn; d
Output      : fn's result
Assumptions : was __call_via_r2 (0xFFF0B26C).  The callee also sees its
              own address in r2, as with bx r2.  gcc makes this a real call
              (blx r2) rather than the ROM's jump: a callee with stack
              arguments would see them moved; the ROM never calls it (only
              a branch of __raise that cannot be taken).
***********************************************************/
kal_uint64 __call_via_r2(kal_uint32 a, kal_uint32 b, brom_via_fn_t fn, kal_uint32 d)
{
   return fn(a, b, fn, d);
}
