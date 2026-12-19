/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_clib.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   C library routines the ROM calls.  The ROM was linked with the ARM ADS
 *   1.2 C library; the names are that library's.  src/br_clib.c gives the
 *   same behaviour in plain C for the gcc build.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_CLIB_H__
#define __BR_CLIB_H__

#include "br_sw_types.h"

/* The library divides take the DIVISOR first and return the quotient in r0
 * and the remainder in r1: a 64-bit result (low word = quotient). */
typedef unsigned long long brom_divres_t;

#define BROM_DIV_QUOT(r)          ((kal_uint32)(r))
#define BROM_DIV_REM(r)           ((kal_uint32)((r) >> 32))
/* A plain quotient: ADS compiles `/` into the same library call (divisor in r0). */
#define BROM_UDIV(divisor, n)     ((kal_uint32)(n) / (kal_uint32)(divisor))
#define BROM_SDIV(divisor, n)     ((kal_int32)(n) / (kal_int32)(divisor))

/* State of rand()/srand() (the library object's .bss, placed at 0x70004680). */
#define BROM_RAND_STATE_ADDR      (0x70004680)
#define BROM_RAND_TAB_LEN         (55)

typedef struct
{
   kal_int32  j;                         /* second index, starts at 23 */
   kal_int32  k;                         /* first index (updated slot), starts at 54 */
   kal_uint32 tab[BROM_RAND_TAB_LEN];
} brom_rand_state_t;

extern kal_int32     memcmp(const void *a, const void *b, kal_uint32 n);
extern void          srand(kal_uint32 seed);
extern void          _rand_init(void);
extern kal_int32     rand(void);
extern void         *__rt_memclr(void *dst, kal_uint32 n);
extern void         *_memset(void *dst, kal_uint32 n, kal_uint32 fill);
extern void         *__rt_memclr_w(void *dst, kal_uint32 n);
extern void         *_memset_w(void *dst, kal_uint32 n, kal_uint32 fill);
extern void         *__rt_memcpy(void *dst, const void *src, kal_uint32 n);
extern void         *__rt_memcpy_w(void *dst, const void *src, kal_uint32 n);
extern void         *__rt_memset(void *dst, kal_int32 c, kal_uint32 n);
extern brom_divres_t __rt_sdiv(kal_int32 divisor, kal_int32 dividend);
extern brom_divres_t __rt_udiv(kal_uint32 divisor, kal_uint32 dividend);
extern kal_int32     strcmp(const kal_char *a, const kal_char *b);
extern void          __rt_div0(void);

/* memset: ADS expands a small constant-size memset into stores (the ROM's stmia pairs) and calls
   the library otherwise; the gcc build (no builtins) calls the library routine. */
#if defined(__GNUC__)
#define memset(d, c, n)           __rt_memset((d), (c), (n))
#define memcpy(d, s, n)           __rt_memcpy((d), (s), (n))
#else
extern void         *memset(void *dst, int c, unsigned int n);
extern void         *memcpy(void *dst, const void *src, unsigned int n);
#endif /* __GNUC__ */

/* Semihosting operations used by the library. */
#define BROM_SH_WRITEC            (0x03)
#define BROM_SH_EXIT              (0x18)
#define BROM_SH_APP_EXIT          (0x20026)  /* ADP_Stopped_ApplicationExit */

/* Texts of the default signal handler, in the ROM. addresses */
#define BROM_SIG_COUNT            (13)
#define BROM_SIG_MSG_LEN          (23)
extern const kal_char BROM_SIG_MSG[];                   /* 0xFFF0BE5C: 13 x 23 bytes, signals 1..13 */
extern const kal_char BROM_SIG_EMPTY[];
extern const kal_char BROM_SIG_FPE_INVALID[];
extern const kal_char BROM_SIG_FPE_DIV0[];
extern const kal_char BROM_SIG_FPE_OVERFLOW[];
extern const kal_char BROM_SIG_FPE_UNDERFLOW[];
extern const kal_char BROM_SIG_FPE_INEXACT[];
extern const kal_char BROM_SIG_HEAP_BAD[];
extern const kal_char BROM_SIG_UNKNOWN[];

typedef kal_uint64 (*brom_via_fn_t)();

extern kal_uint64    _ll_mullu(kal_uint64 a, kal_uint32 b);                  /* 0xFFF0AC4C, ARM */
extern kal_uint64    _ll_muluu(kal_uint32 a, kal_uint32 b);                  /* 0xFFF0AC58, ARM */
extern kal_uint64    _ll_shift_l(kal_uint64 a, kal_uint32 n);                /* 0xFFF0AC6C, ARM */
extern kal_uint64    _ll_mul(kal_uint64 a, kal_uint64 b);                    /* 0xFFF0B1BC, ARM */
extern void          __32__rt_raise(kal_int32 sig, kal_uint32 type);          /* 0xFFF0B1EC, ARM */
extern kal_int32     __raise(kal_int32 sig, kal_uint32 type);
extern void          _sys_exit(kal_int32 code);                              /* 0xFFF0B250, ARM */
extern kal_uint64    __call_via_r2(kal_uint32 a, kal_uint32 b, brom_via_fn_t fn, kal_uint32 d);
extern kal_int32     __default_signal_handler(kal_int32 sig, kal_uint32 type);
extern void          _ttywrch(kal_int32 ch);

#endif /* __BR_CLIB_H__ */
