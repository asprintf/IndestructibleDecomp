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

/* Image record (8 x 20 bytes at 0x70002848).  [dump] */
typedef struct
{
   kal_uint32                load_addr;  /* +0x00 */
   kal_uint32                load_len;   /* +0x04 */
   const brom_brlyt_entry_t *part;       /* +0x08 */
   kal_uint8                 unk_0c;
   kal_uint8                 state;      /* +0x0D */
   kal_uint16                status;     /* +0x0E */
   kal_uint16                detail;     /* +0x10 */
   kal_uint16                unk_12;
} brom_bdev_rec_t;

#endif /* __BR_HEADER_BLOCK_H__ */
