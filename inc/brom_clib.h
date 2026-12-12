/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_clib.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   C library routines the ROM calls.  The ROM was linked with the ARM ADS
 *   1.2 C library; the names are that library's.  src/brom_clib.c gives the
 *   same behaviour in plain C for the gcc build.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AC94 .. 0xFFF0B1B7
 *   File name: ours (the library objects are memcmp.o, rand.o, rt_memclr.o,
 *              rt_memclr_w.o, rt_memcpy.o, rt_memcpy_w.o, rt_memset.o,
 *              rt_sdiv.o, rt_udiv.o, strcmp.o; tools/match_lib.py)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_CLIB_H__
#define __BROM_CLIB_H__

#include "brom_types.h"

/* The library divides take the DIVISOR first and return the quotient in r0
 * and the remainder in r1: a 64-bit result (low word = quotient). */
typedef unsigned long long brom_divres_t;

#define BROM_DIV_QUOT(r)          ((kal_uint32)(r))
#define BROM_DIV_REM(r)           ((kal_uint32)((r) >> 32))
#define BROM_UDIV(divisor, n)     BROM_DIV_QUOT(__rt_udiv((divisor), (n)))
#define BROM_SDIV(divisor, n)     ((kal_int32)BROM_DIV_QUOT(__rt_sdiv((divisor), (n))))

/* State of rand()/srand() (the library object's .bss, placed at 0x70004680). */
#define BROM_RAND_STATE_ADDR      (0x70004680)
#define BROM_RAND_TAB_LEN         (55)

typedef struct
{
   kal_int32  j;                         /* +0x00: second index, starts at 23 */
   kal_int32  k;                         /* +0x04: first index (updated slot), starts at 54 */
   kal_uint32 tab[BROM_RAND_TAB_LEN];    /* +0x08 */
} brom_rand_state_t;

extern kal_int32     memcmp(const void *a, const void *b, kal_uint32 n);      /* 0xFFF0AC94 */
extern void          srand(kal_uint32 seed);                                 /* 0xFFF0ACEC */
extern void          _rand_init(void);                                      /* 0xFFF0AD18 */
extern kal_int32     rand(void);                                            /* 0xFFF0AD48 */
extern void         *__rt_memclr(void *dst, kal_uint32 n);                   /* 0xFFF0AD98 */
extern void         *_memset(void *dst, kal_uint32 n, kal_uint32 fill);      /* 0xFFF0AD9C */
extern void         *__rt_memclr_w(void *dst, kal_uint32 n);                 /* 0xFFF0ADE0 */
extern void         *_memset_w(void *dst, kal_uint32 n, kal_uint32 fill);    /* 0xFFF0ADE4 */
extern void         *__rt_memcpy(void *dst, const void *src, kal_uint32 n);  /* 0xFFF0AE3C */
extern void         *__rt_memcpy_w(void *dst, const void *src, kal_uint32 n); /* 0xFFF0AEF4 */
extern void         *__rt_memset(void *dst, kal_int32 c, kal_uint32 n);      /* 0xFFF0AF64 */
extern brom_divres_t __rt_sdiv(kal_int32 divisor, kal_int32 dividend);        /* 0xFFF0AF7C */
extern brom_divres_t __rt_udiv(kal_uint32 divisor, kal_uint32 dividend);      /* 0xFFF0B054 */
extern kal_int32     strcmp(const kal_char *a, const kal_char *b);            /* 0xFFF0B11C */
extern void          __rt_div0(void);                                       /* 0xFFF0B1DC, ROM */

#endif /* __BROM_CLIB_H__ */
