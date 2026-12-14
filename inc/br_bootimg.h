/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootimg.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Accessors of the boot image information in g_brom_bdev_state
 *   (br_bootdev.h): two image records with a 16-bit status (kind 1 and
 *   kind 9, set by brom_bdevScanLayout), and pointers to the records of
 *   types 0, 2, 7 and 8 found in the loaded image (from brom_imgVerifyRec).
 *
 * Source:
 * -------
 *   ROM 0xFFF0A638 .. 0xFFF0A6AE, 0xFFF0A7F6
 *   File name: [guess]
 *   Layout: [dump] offsets; meaning of the records [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_BOOTIMG_H__
#define __BR_BOOTIMG_H__

#include "br_sw_types.h"

/* Record in the loaded image; byte offsets used so far.  [dump] */
#define BROM_REC_FLAGS          (0x08)   /* type 7: bit 0 = quiet hand-over          */
#define BROM_REC_LOAD_ADDR      (0x1C)   /* type 0: load address                     */
#define BROM_REC_ENTRY_OFFSET   (0x30)   /* type 0: entry = load address + this      */
#define BROM_REC_U32(rec, off)  (*(volatile kal_uint32 *)((kal_uint8 *)(rec) + (off)))
#define BROM_REC_U8(rec, off)   (*(volatile kal_uint8 *)((kal_uint8 *)(rec) + (off)))

#define BROM_BOOTIMG_NO_DESC    (0x1007)   /* status when no kind-1 record is set */

extern kal_uint32 brom_bootImgStatus(void);                          /* sub_FFF0A638 */
extern void      *brom_bootImgRecord(kal_uint32 type);               /* sub_FFF0A648 */
extern void       brom_bootImgSetRecords(void *rec0, void *rec2, void *rec7, void *rec8); /* sub_FFF0A67E */
extern kal_uint32 brom_bootImgEntry(kal_uint32 *entry_ptr);          /* sub_FFF0A68C */
extern kal_uint32 brom_bootImgStatus2(void);                         /* sub_FFF0A7F6 */

#endif /* __BR_BOOTIMG_H__ */
