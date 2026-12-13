/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_bootdev.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot devices.  Each device the BROM can boot from has a descriptor in the
 *   ROM table at 0xFFF0BDA4 (32 bytes each, ended by type 10): serial NOR
 *   (type 1, src/sfnor.c), SPI-NAND (type 8, src/snand.c) and the SD/eMMC
 *   controller (type 9, not reconstructed yet).  The boot logic (0xFFF09EE4,
 *   0xFFF09D4C) calls init, the optional map switch, the header read, and
 *   per image record the image lookup and the load.
 *
 *   The header read fills a 0x804-byte block: word 0 = first page (NAND),
 *   +0x004 device header (512 bytes), +0x204 boot layout "BRLYT" (180
 *   bytes, 8 partition entries), +0x404 remap table "BRTTBL" (NAND type
 *   10), +0x604 one more sector.
 *
 * Source:
 * -------
 *   ROM table 0xFFF0BDA4, callers 0xFFF09D4C / 0xFFF09EE4 / 0xFFF0A078
 *   File name: ours
 *   Layout: [dump], names [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_BOOTDEV_H__
#define __BROM_BOOTDEV_H__

#include "brom_types.h"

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

/* Progress callback of the header read and the load: (stage or record index,
 * status, buffer, length).  [dump] */
typedef void (*brom_bdev_cb_t)(kal_uint32 stage, kal_uint32 status, void *buf, kal_uint32 len);

/* Device descriptor (ROM table 0xFFF0BDA4).  [dump] */
typedef struct
{
   kal_uint32  type;                                                     /* +0x00 */
   kal_uint32  (*init)(void);                                            /* +0x04 */
   kal_uint32  (*deinit)(void);                                          /* +0x08 */
   void        (*map)(kal_uint32 off);                                   /* +0x0C may be 0 */
   kal_uint32  (*read_header)(kal_uint32 *blk, brom_bdev_cb_t cb);       /* +0x10 */
   kal_uint32  (*find_image)(kal_uint32 idx, brom_bdev_rec_t *rec);      /* +0x14 */
   kal_uint32  (*load)(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb); /* +0x18 */
   kal_uint32  min_level;                                                /* +0x1C */
} brom_bdev_desc_t;

/* Slot of the hand-over block (0x70002914) that points to the active device
 * context; the ROM keeps its address in a constant at 0xFFF0BE58
 * (src/brom_boot.c).  [dump] */
extern void **const g_brom_bdev_slot;

/* Status word next to the log (0x70004540).  [dump] */
#define g_brom_bdev_detail       (*(volatile kal_uint32 *)0x70004540)

/* Not reconstructed (ROM). */
extern void       sub_FFF0A842(kal_uint32 type);                         /* select the boot device */
extern void       sub_FFF0AA24(void *ctx);                               /* store the context pointer */

#endif /* __BROM_BOOTDEV_H__ */
