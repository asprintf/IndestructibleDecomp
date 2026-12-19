/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bl_param.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Hand-over block: the parameters the BROM leaves for the bootloader at
 *   0x70002040 (0x8F4 bytes, address in r4 and size in r5 at the jump, see
 *   brom_reset_tail).  It holds the header block of the boot device
 *   (br_header_block.h) and the eight image records; the boot logic
 *   (src/br_bootdev.c, src/br_imgverify.c) fills it.  br_boot.h names the
 *   later fields by offset (BROM_HANDOFF_*).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_BL_PARAM_H__
#define __BR_BL_PARAM_H__

#include "br_sw_types.h"
#include "br_header_block.h"

#define BROM_BL_PARAM_ADDR       (0x70002040)
#define BROM_BL_PARAM_VERSION    (4)        /* first word after the reset */
#define BROM_BL_PARAM_RECORDS    (8)

/* Header block of the boot device (0x804 bytes), as the header read fills
 * it (offsets BROM_BDEV_*_OFS). */
typedef struct
{
   kal_uint32   first_page;
   kal_uint8    dev_hdr[BROM_BDEV_SECTOR];
   brom_brlyt_t brlyt;
   kal_uint8    brlyt_rest[BROM_BDEV_SECTOR - sizeof(brom_brlyt_t)];
   kal_uint8    bbt[BROM_BDEV_SECTOR];
   kal_uint8    ext[BROM_BDEV_SECTOR];
} brom_bdev_hdr_t;

typedef struct
{
   kal_uint32       version;                                  /* BROM_BL_PARAM_VERSION    */
   brom_bdev_hdr_t  hdr;                                      /* 0x70002044             */
   brom_bdev_rec_t  rec[BROM_BL_PARAM_RECORDS];               /* 0x70002848             */
   kal_uint32       flags;                                    /* BROM_HANDOFF_F_* (br_boot.h) */
   kal_uint32       me_id[4];                                 /* copy of g_brom_me_id   */
   kal_uint32       cert_img;                                 /* g_brom_cert_img        */
   kal_uint32       tables[13];                               /* see brom_handoffTables; [5]
                                                                 = device context (brom_bdevSetCtx) */
} brom_bl_param_t;

extern brom_bl_param_t g_brom_bl_param;                 /* BROM_BL_PARAM_ADDR */

#endif /* __BR_BL_PARAM_H__ */
