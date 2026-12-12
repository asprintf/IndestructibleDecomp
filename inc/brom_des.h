/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_des.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Block cipher engine at 0xA01100BC behind the descriptor at 0xFFF0BC44
 *   ({8, start, cleanup, encrypt, decrypt}); 8-byte blocks and three keys
 *   made of 7-byte parts, so (triple) DES [guess] (src/brom_des.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_DES_H__
#define __BROM_DES_H__

#include "brom_types.h"

#define BROM_DES_MODE            (0xA01100BC)   /* 4 or 6; bit 0: direction */
#define BROM_DES_CTRL            (0xA01100C0)   /* bit 15: block done; write 2: load IV [guess] */
#define BROM_DES_CFG             (0xA01100C4)   /* bit 8: chained with the key words; 16: keys from hardware [guess] */
#define BROM_DES_IN_LO           (0xA01100C8)
#define BROM_DES_IN_HI           (0xA01100CC)
#define BROM_DES_IV              (0xA01100D0)   /* 2 words */
#define BROM_DES_KEY             (0xA01100D8)   /* 3 x 2 words */
#define BROM_DES_OUT_LO          (0xA01100F0)
#define BROM_DES_OUT_HI          (0xA01100F4)

#define BROM_DES_ERR_NO_KEY      (0x6001)       /* [dump] */
#define BROM_DES_ERR_NO_IV       (0x6002)
#define BROM_DES_ERR_KEY_LEN     (0x6003)
#define BROM_DES_ERR_ALIGN       (0x6007)
#define BROM_DES_ERR_ZERO_LEN    (0x600A)
#define BROM_DES_ERR_LEN_DIFF    (0x6000)
#define BROM_DES_ERR_LEN_8       (0x6032)

/* Key description.  [dump] */
typedef struct
{
   const kal_uint8 *key;       /* 0x00 7, 14 or 21 bytes */
   const kal_uint32 *iv;       /* 0x04 2 words */
   kal_uint32       key_len;   /* 0x08 */
   kal_uint8        chained;   /* 0x0C 1: needs the IV (mode 6) */
} brom_des_key_t;

/* Job description (the same layout as brom_sec_arg_t, plus flags and key).  [dump] */
typedef struct
{
   const kal_uint32 *in;       /* 0x00 word aligned */
   kal_uint32        len;      /* 0x04 bytes, multiple of 8 */
   kal_uint32       *out;      /* 0x08 word aligned */
   kal_uint32        out_len;  /* 0x0C must equal len */
   kal_uint32        flags;    /* 0x10 bit 0 load keys, 1 load IV, 2 engine already on, 3 chain keys */
   const brom_des_key_t *key;  /* 0x14 */
} brom_des_arg_t;

extern void       brom_desKeyPart(const kal_uint8 *part, kal_uint8 *out);          /* sub_FFF07E4C */
extern void       brom_desSetKeys(const kal_uint8 *keys);                          /* sub_FFF07E7E */
extern kal_uint32 brom_desRun(kal_uint32 unused, kal_uint8 *ctx, const brom_des_arg_t *arg,
                              kal_uint32 encrypt, kal_uint32 opts);                 /* sub_FFF07EBA */
extern kal_uint32 brom_desStart(kal_uint32 unused, kal_uint8 *ctx, const brom_des_arg_t *arg,
                                const kal_uint32 *opts);                            /* sub_FFF07F58 */

#endif /* __BROM_DES_H__ */
