/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_imgrange.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Image ranges: the list of loaded image ranges that the memory commands
 *   may access, and the scrub of loaded images before a download agent
 *   runs (src/br_imgrange.c).
 *
 * Source:
 * -------
 *   ROM 0xFFF09D04 .. 0xFFF09D4B, 0xFFF0A6B0
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_IMGRANGE_H__
#define __BR_IMGRANGE_H__

#include "br_sw_types.h"

/* Status codes.  [dump] values, meaning [guess] */
#define BROM_IMG_ERR_RANGE       (0x100B)
#define BROM_IMG_ERR_SCRUBBED    (0x1009)
#define BROM_IMG_SCRUB_DONE      (0x1016)

/* Image ranges the memory commands may access (src/br_cmd.c), in SRAM.  [dump] */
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

extern void       brom_imgAddRange(const kal_uint32 *rec);                     /* sub_FFF09D04 */
extern kal_uint32 brom_imgCheckRange(kal_uint32 addr, kal_uint32 len);         /* sub_FFF09D2E */
extern kal_uint32 brom_imgScrub(void);                                         /* sub_FFF0A6B0 */

#endif /* __BR_IMGRANGE_H__ */
