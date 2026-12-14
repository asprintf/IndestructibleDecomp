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
#include "br_header_block.h"

/* Status codes.  [dump] values, meaning [guess] */
#define BROM_IMG_ERR_RANGE       (0x100B)
#define BROM_IMG_ERR_SCRUBBED    (0x1009)
#define BROM_IMG_SCRUB_DONE      (0x1016)

/* The image ranges the memory commands may access: g_brom_bdev_state.img
 * (br_bootdev.h). */

extern kal_uint8 g_brom_img_scrubbed;          /* 0x70004670 */

extern void       brom_imgAddRange(const brom_bdev_rec_t *rec);                     /* sub_FFF09D04 */
extern kal_uint32 brom_imgCheckRange(kal_uint32 addr, kal_uint32 len);         /* sub_FFF09D2E */
extern kal_uint32 brom_imgScrub(void);                                         /* sub_FFF0A6B0 */

#endif /* __BR_IMGRANGE_H__ */
