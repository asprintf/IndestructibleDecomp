/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_header_block.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Header block of the boot devices.  The header read of a boot device
 *   (br_shared_flash_drv.h) fills a 0x804-byte block: word 0 = first page
 *   (NAND), +0x004 device header (512 bytes), +0x204 boot layout "BRLYT"
 *   (180 bytes, 8 partition entries), +0x404 remap table "BRTTBL" (NAND
 *   type 10), +0x604 one more sector.  The image records that the boot
 *   logic hands over point to the layout entries.
 *
 * Source:
 * -------
 *   Header reads 0xFFF00B32 / 0xFFF0178C / 0xFFF02F7A, records 0x70002848
 *   File name: [hint]
 *   Layout: [dump], names [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_HEADER_BLOCK_H__
#define __BR_HEADER_BLOCK_H__

#include "br_sw_types.h"

/* Header block filled by the header read (descriptor slot 4).  [dump] */
#define BROM_BDEV_HDR_OFS        (0x004)
#define BROM_BDEV_BRLYT_OFS      (0x204)
#define BROM_BDEV_BBT_OFS        (0x404)
#define BROM_BDEV_EXT_OFS        (0x604)
#define BROM_BDEV_BRLYT_LEN      (180)
#define BROM_BDEV_SECTOR         (512)

/* Boot layout ("BRLYT"): word 3 = end of the boot area (pages on NAND, bytes on
 * NOR); 8 partition entries of 20 bytes from +20.  [dump] */
#define BROM_BRLYT_END_WORD      (3)
#define BROM_BRLYT_ENTRY(b, i)   ((const kal_uint8 *)(b) + 20 + 20 * (i))
#define BROM_BRLYT_ENTRIES       (8)
#define BROM_BRLYT_ENTRY_MAGIC   (0x42424242)   /* "BBBB" */

/* Partition entry, as the records point to it.  [dump] */
typedef struct
{
   kal_uint32 magic;          /* +0x00 "BBBB"                                  */
   kal_uint8  dev_type;       /* +0x04 NAND: 9 or 10 (10: with remap table)    */
   kal_uint8  unk_05;
   kal_uint16 kind;           /* +0x06                                         */
   kal_uint32 start;          /* +0x08 first page / byte offset                */
   kal_uint32 end;            /* +0x0C end page (NAND)                         */
   kal_uint32 flags;          /* +0x10 bit 0: entry used                       */
} brom_brlyt_entry_t;

/* Boot layout as a structure (the hand-over block holds one, br_bl_param.h).  [dump] */
typedef struct
{
   kal_uint32         hdr[BROM_BRLYT_END_WORD + 2];   /* +0x00 "BRLYT", word 3 = end of the boot area */
   brom_brlyt_entry_t entry[BROM_BRLYT_ENTRIES];      /* +0x14 */
} brom_brlyt_t;

/* Partition kinds (brom_brlyt_entry_t.kind) the boot logic treats specially.
 * [dump] values, names [guess] */
#define BROM_PART_BOOT           (1)     /* the image to boot; one only                 */
#define BROM_PART_KIND3          (3)     /* needs no section 3; FILE_INFO +0x1B must be 2 */
#define BROM_PART_KIND9          (9)     /* one only; not counted as a boot image       */
#define BROM_PART_RC             (10)    /* loaded to 0x70003640 and checked as RC data  */

/* Record states (brom_bdev_rec_t.state).  [dump] values, names [guess] */
#define BROM_REC_FREE            (0)
#define BROM_REC_LISTED          (1)     /* used entry in the layout (brom_bdevScanLayout) */
#define BROM_REC_FAILED          (2)     /* lookup or load failed (brom_bdevLoadRec)       */
#define BROM_REC_LOADED          (3)
#define BROM_REC_CHECKED         (4)     /* signature checked (brom_imgVerifyRec)          */

/* Image record (8 x 20 bytes at 0x70002848).  [dump] */
typedef struct
{
   kal_uint32                load_addr;  /* +0x00 */
   kal_uint32                load_len;   /* +0x04 */
   const brom_brlyt_entry_t *part;       /* +0x08 */
   kal_uint8                 index;      /* +0x0C record number                         */
   kal_uint8                 state;      /* +0x0D BROM_REC_*                            */
   kal_uint16                status;     /* +0x0E 0xFF: not done yet                    */
   kal_uint16                detail;     /* +0x10 copy of g_brom_bdev_detail            */
   kal_uint16                unk_12;
} brom_bdev_rec_t;

#endif /* __BR_HEADER_BLOCK_H__ */
