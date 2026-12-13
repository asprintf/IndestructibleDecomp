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
 *   Accessors of the boot image information block at 0x70006554: two
 *   descriptors with a 16-bit status, and pointers to the records of types
 *   0, 2, 7 and 8 found in the loaded image.  The descriptors are image
 *   records (br_header_block.h): kind 1 and kind 9, set by
 *   brom_bdevScanLayout; the section pointers come from brom_imgVerifyRec.
 *   The block lies inside g_brom_bdev_state (br_bootdev.h).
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

/* Descriptor; only the status at +0x0E is used here.  [dump] */
typedef struct
{
   kal_uint8  unk_00[0x0E];
   kal_uint16 status;               /* +0x0E  < 0xFF: ok */
} brom_img_desc_t;

/* Record of the loaded image; byte offsets used so far.  [dump] */
#define BROM_REC_FLAGS          (0x08)   /* type 7: bit 0 = quiet hand-over          */
#define BROM_REC_LOAD_ADDR      (0x1C)   /* type 0: load address                     */
#define BROM_REC_ENTRY_OFFSET   (0x30)   /* type 0: entry = load address + this      */
#define BROM_REC_U32(rec, off)  (*(volatile kal_uint32 *)((kal_uint8 *)(rec) + (off)))
#define BROM_REC_U8(rec, off)   (*(volatile kal_uint8 *)((kal_uint8 *)(rec) + (off)))

/* Fixed in SRAM at 0x70006554.  [dump] */
typedef struct
{
   kal_uint8        unk_00[0x14];
   brom_img_desc_t *desc;           /* 0x70006568 */
   void            *rec_type0;      /* 0x7000656C */
   void            *rec_type2;      /* 0x70006570 */
   void            *rec_type7;      /* 0x70006574 */
   void            *rec_type8;      /* 0x70006578 */
   kal_uint32       unk_28;
   brom_img_desc_t *desc2;          /* 0x70006580 */
} brom_bootimg_t;

#define BROM_BOOTIMG_ADDR       (0x70006554)
#define g_brom_bootimg          (*(volatile brom_bootimg_t *)BROM_BOOTIMG_ADDR)

#define BROM_BOOTIMG_NO_DESC    (0x1007)   /* status when no descriptor is set */

extern kal_uint32 brom_bootImgStatus(void);                          /* sub_FFF0A638 */
extern void      *brom_bootImgRecord(kal_uint32 type);               /* sub_FFF0A648 */
extern void       brom_bootImgSetRecords(void *rec0, void *rec2, void *rec7, void *rec8); /* sub_FFF0A67E */
extern kal_uint32 brom_bootImgEntry(kal_uint32 *entry_ptr);          /* sub_FFF0A68C */
extern kal_uint32 brom_bootImgStatus2(void);                         /* sub_FFF0A7F6 */

#endif /* __BR_BOOTIMG_H__ */
