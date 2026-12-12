/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_imghdr.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Image header ("MMM" + "FILE_INFO") checks, section search, the list of
 *   image ranges the memory commands may touch, and the EPP_PARAM probe.
 *
 * Source:
 * -------
 *   ROM 0xFFF099D0 .. 0xFFF09A6B, 0xFFF09A9C .. 0xFFF09B67, 0xFFF09BC8 ..
 *       0xFFF09CA7, 0xFFF09D04 .. 0xFFF09D4B, 0xFFF0A6B0, 0xFFF0A7CC
 *   File name: ours
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_IMGHDR_H__
#define __BROM_IMGHDR_H__

#include "brom_types.h"

/* Section header: u32 magic ("MMM" in the low 24 bits), u16 length, u16 type. [dump] */
#define BROM_IMG_MAGIC           (0x004D4D4D)
#define BROM_IMG_END             (0x45454545)   /* "EEEE" ends the section list */
#define BROM_IMG_U32(p, off)     (*(volatile const kal_uint32 *)((const kal_uint8 *)(p) + (off)))
#define BROM_IMG_U16(p, off)     (*(volatile const kal_uint16 *)((const kal_uint8 *)(p) + (off)))
#define BROM_IMG_U8(p, off)      (*(volatile const kal_uint8 *)((const kal_uint8 *)(p) + (off)))

/* Status codes.  [dump] values, meaning [guess] */
#define BROM_IMG_ERR_NOT_FOUND   (0x8001)
#define BROM_IMG_ERR_SECTION     (0x8004)
#define BROM_IMG_ERR_HEADER      (0x8005)
#define BROM_IMG_ERR_SIZE        (0x8006)
#define BROM_IMG_ERR_MAXSIZE     (0x8007)
#define BROM_IMG_ERR_LAYOUT      (0x8008)
#define BROM_IMG_ERR_REGION      (0x8009)
#define BROM_IMG_ERR_LIMIT       (0x800A)
#define BROM_IMG_ERR_ALIGN       (0x800C)
#define BROM_IMG_ERR_CERT_NULL   (0x8104)
#define BROM_IMG_ERR_CERT_SIG    (0x8105)
#define BROM_IMG_ERR_BLK_NULL    (0x8107)
#define BROM_IMG_ERR_BLK_COUNT   (0x8108)
#define BROM_IMG_ERR_BLK_RANGE   (0x8109)
#define BROM_IMG_ERR_AGBD_NULL   (0x810B)
#define BROM_IMG_ERR_AGBD_SIG    (0x810C)
#define BROM_IMG_ERR_RANGE       (0x100B)
#define BROM_IMG_ERR_SCRUBBED    (0x1009)
#define BROM_IMG_SCRUB_DONE      (0x1016)

/* Image ranges the memory commands may access (src/brom_cmd.c), in SRAM.  [dump] */
#define BROM_IMG_STATE_ADDR      (0x700064D4)
#define g_brom_img_cfg           (*(const kal_uint8 *volatile *)0x700064D4)   /* first byte: boot device [guess] */
#define BROM_IMG_RANGES          (0x700064E4)                                 /* {start, end} x 8 */
#define BROM_IMG_HASHES          (0x70006524)                                 /* 2 words per range */
#define g_brom_img_count         (*(volatile kal_uint32 *)0x70006564)
#define BROM_IMG_RANGE_AREA      (0x84)                                       /* cleared by brom_imgScrub */

/* Loaded image records (8 x 20 bytes) in the hand-over block.  [dump] */
#define BROM_IMG_RECORDS         (0x70002848)
#define BROM_IMG_REC_SIZE        (20)
#define BROM_IMG_REC_COUNT       (8)
#define g_brom_img_scrubbed      (*(volatile kal_uint8 *)0x70004670)
#define BROM_EPP_PARAM_ADDR      (0x70002648)

extern kal_uint32 brom_imgFindSection(const kal_uint8 *img, kal_uint32 unused, kal_uint32 type,
                                      const kal_uint8 **out, kal_uint32 index);  /* sub_FFF099D0 */
extern kal_uint32 brom_imgFindFirst(const kal_uint8 *img, kal_uint32 type, const kal_uint8 **out); /* sub_FFF09A5A */
extern kal_uint32 brom_imgCheckFileInfo(const kal_uint8 *img);                 /* sub_FFF09A9C */
extern kal_uint32 brom_imgCheckLayout(const kal_uint8 *img);                   /* sub_FFF09AF0 */
extern kal_uint32 brom_imgCheckBlocks(const kal_uint8 *img, const kal_uint8 *auth); /* sub_FFF09BC8 */
extern kal_uint32 brom_imgCheckCert(const kal_uint8 *img, const kal_uint8 *cert);   /* sub_FFF09C0C */
extern kal_uint32 brom_imgCheckAgbd(const kal_uint8 *img, const kal_uint8 *sec);    /* sub_FFF09C48 */
extern kal_uint32 brom_isEppParam(const kal_uint8 *p);                         /* sub_FFF09C84 */
extern void       brom_imgAddRange(const kal_uint32 *rec);                     /* sub_FFF09D04 */
extern kal_uint32 brom_imgCheckRange(kal_uint32 addr, kal_uint32 len);         /* sub_FFF09D2E */
extern kal_uint32 brom_imgScrub(void);                                         /* sub_FFF0A6B0 */
extern kal_uint32 brom_eppParamPresent(const kal_uint8 **out);                 /* sub_FFF0A7CC */

/* ARM C library in ROM */
extern void      *brom_memset(void *dst, kal_int32 c, kal_uint32 n);           /* 0xFFF0AF64 */
extern kal_int32  brom_findString(const void *p, const char *s);               /* 0xFFF0B11C, strcmp */

#endif /* __BROM_IMGHDR_H__ */
