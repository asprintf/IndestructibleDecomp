/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_header_block.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Header block of the boot devices.  The header read of a boot device
 *   (br_shared_flash_drv.h) fills a 0x804-byte block: first_page (NAND),
 *   512-byte device header, 180-byte boot layout "BRLYT" (8 partition
 *   entries), 512-byte remap table "BRTTBL" (NAND type 10), and one
 *   trailing sector.  The image records that the boot logic hands over
 *   point to the layout entries.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_HEADER_BLOCK_H__
#define __BR_HEADER_BLOCK_H__

#include "br_sw_types.h"

/* Header block filled by the header read (descriptor slot 4). */
#define BROM_BDEV_HDR_OFS        (0x004)
#define BROM_BDEV_BRLYT_OFS      (0x204)
#define BROM_BDEV_BBT_OFS        (0x404)
#define BROM_BDEV_EXT_OFS        (0x604)
#define BROM_BDEV_BRLYT_LEN      (180)
#define BROM_BDEV_SECTOR         (512)

/* Boot layout ("BRLYT"): word 3 = end of the boot area (pages on NAND, bytes on
 * NOR), followed by 8 partition entries of 20 bytes each. */
#define BROM_BRLYT_END_WORD      (3)
#define BROM_BRLYT_ENTRY(b, i)   ((const kal_uint8 *)(b) + 20 + 20 * (i))
#define BROM_BRLYT_ENTRIES       (8)
#define BROM_BRLYT_ENTRY_MAGIC   (0x42424242)   /* "BBBB" */

/* Partition entry, as the records point to it. */
typedef struct
{
   kal_uint32 magic;          /* "BBBB"                                  */
   kal_uint8  dev_type;       /* NAND: 9 or 10 (10: with remap table)    */
   kal_uint16 kind;
   kal_uint32 start;          /* first page / byte offset                */
   kal_uint32 end;            /* end page (NAND)                         */
   kal_uint32 flags;          /* bit 0: entry used                       */
} brom_brlyt_entry_t;

/* Boot layout as a structure (the hand-over block holds one, br_bl_param.h). */
typedef struct
{
   kal_uint32         hdr[BROM_BRLYT_END_WORD + 2];   /* "BRLYT", word 3 = end of the boot area */
   brom_brlyt_entry_t entry[BROM_BRLYT_ENTRIES];
} brom_brlyt_t;

/* Partition kinds (brom_brlyt_entry_t.kind) the boot logic treats specially. */
#define BROM_PART_BOOT           (1)     /* the image to boot; one only                 */
#define BROM_PART_KIND3          (3)     /* needs no section 3; FILE_INFO signature type must be 2 (RSA) */
#define BROM_PART_KIND9          (9)     /* one only; not counted as a boot image       */
#define BROM_PART_RC             (10)    /* loaded to g_brom_e5_buf, checked as RC data  */

/* Record states (brom_bdev_rec_t.state). */
#define BROM_REC_FREE            (0)
#define BROM_REC_LISTED          (1)     /* used entry in the layout (brom_bdevScanLayout) */
#define BROM_REC_FAILED          (2)     /* lookup or load failed (brom_bdevLoadRec)       */
#define BROM_REC_LOADED          (3)
#define BROM_REC_CHECKED         (4)     /* signature checked (brom_imgVerifyRec)          */

/* Image record (8 x 20 bytes). */
typedef struct
{
   kal_uint32                load_addr;
   kal_uint32                load_len;
   const brom_brlyt_entry_t *part;
   kal_uint8                 index;      /* record number                         */
   kal_uint8                 state;      /* BROM_REC_*                            */
   kal_uint16                status;     /* 0xFF: not done yet                    */
   kal_uint16                detail;     /* copy of g_brom_bdev_detail            */
} brom_bdev_rec_t;

#endif /* __BR_HEADER_BLOCK_H__ */
