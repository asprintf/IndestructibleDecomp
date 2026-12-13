/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_shared_flash_drv.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot devices.  Each device the BROM can boot from has a descriptor in the
 *   ROM table at 0xFFF0BDA4 (32 bytes each, ended by type 10): serial NOR
 *   (type 1, src/sfnor.c), SPI-NAND (type 8, src/br_sd_flash_spi_nand.c) and the SD
 *   card controller (type 9, src/br_sd_flash_msdc.c).  The boot logic (0xFFF09EE4,
 *   0xFFF09D4C) calls init, the optional map switch, the header read
 *   (br_header_block.h), and per image record the image lookup and the
 *   load.
 *
 * Source:
 * -------
 *   ROM table 0xFFF0BDA4, callers 0xFFF09D4C / 0xFFF09EE4 / 0xFFF0A078
 *   File name: [hint]
 *   Layout: [dump], names [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SHARED_FLASH_DRV_H__
#define __BR_SHARED_FLASH_DRV_H__

#include "br_sw_types.h"
#include "br_header_block.h"

/* Progress callback of the header read and the load: (stage or record index,
 * status, buffer, length).  [dump] */
typedef void (*brom_bdev_cb_t)(kal_uint32 stage, kal_uint32 status, void *buf, kal_uint32 len);

/* Device descriptor (ROM table 0xFFF0BDA4).  [dump] */
typedef struct
{
   kal_uint8   type;                                                     /* +0x00 */
   kal_uint8   pad_01[3];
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
 * (src/br_boot.c).  [dump] */
extern void **const g_brom_bdev_slot;

/* Status word next to the log (0x70004540).  [dump] */
#define g_brom_bdev_detail       (*(volatile kal_uint32 *)0x70004540)

/* Descriptor table in the ROM, ended by type 10.  [dump] */
#define BROM_BDEV_TABLE          ((const brom_bdev_desc_t *)0xFFF0BDA4)
#define BROM_BDEV_END            (10)

extern void       brom_bdevSelect(kal_uint32 type);                      /* sub_FFF0A842, br_bootdev.c */
extern void       brom_bdevSetCtx(void *ctx);                            /* sub_FFF0AA24, br_boot.c */

#endif /* __BR_SHARED_FLASH_DRV_H__ */
