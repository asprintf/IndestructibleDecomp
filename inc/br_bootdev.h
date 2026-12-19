/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootdev.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot from a device: which devices may be tried (mask and list), the
 *   search for a device with a valid header, the image records and their
 *   load (src/br_bootdev.c), and the signature check of the loaded images
 *   (src/br_imgverify.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_BOOTDEV_H__
#define __BR_BOOTDEV_H__

#include "br_sw_types.h"
#include "br_header_block.h"
#include "br_shared_flash_drv.h"
#include "br_range.h"

/* Entry of the device list (ROM 0xFFF0BE24, ended by type 10): when a
 * device's driver calls brom_bdevSelect, the mask of the devices still to
 * try is reduced to mask. */
typedef struct
{
   kal_uint8  type;
   kal_uint8  pad;
   kal_uint16 mask;
} brom_bdev_sel_t;

extern const brom_bdev_sel_t BROM_BDEV_LIST[];
#define BROM_BDEV_MASK_DEFAULT   (0x302)    /* types 1, 8, 9 */

/* Boot level, at 0x70004668: a device is tried only when its min_level is
 * not below the level (unless brom_hwCfgBit8); each retry raises it, up to
 * max_level. */
typedef struct
{
   kal_uint32 level;                        /* 0x70004668 */
   kal_uint32 max_level;                    /* 0x7000466C highest min_level of the devices */
} brom_bootlevel_t;

extern brom_bootlevel_t g_brom_bootlevel;               /* 0x70004668 */

/* Devices that may be tried, at 0x70004674. */
typedef struct
{
   kal_uint16             mask;             /* 0x70004674 bit n: device type n */
   kal_uint16             pad_02;
   const brom_bdev_sel_t *list;             /* 0x70004678 */
} brom_bdevsel_t;

extern brom_bdevsel_t g_brom_bdevsel;                   /* 0x70004674 */
/* g_brom_bdevsel.list on its own: br_bootdev.c loads its address directly. */
extern const brom_bdev_sel_t *g_brom_bdev_list;        /* 0x70004678 */
extern kal_uint8 g_brom_bdev_type;             /* 0x7000408D: last brom_bdevSelect */

/* Callbacks for the header read and the load, kept across a reset of the
 * state below; cb_type: the device type they are for (10: none). */
typedef struct
{
   const brom_bdev_desc_t *dev;             /* +0x00 device whose header was read */
   kal_uint8               cb_type;         /* +0x04 */
   kal_uint8               pad_05[3];
   brom_bdev_cb_t          hdr_cb;          /* +0x08 */
   brom_bdev_cb_t          load_cb;         /* +0x0C */
} brom_bdev_keep_t;

/* Loaded image ranges the memory commands may access (src/br_cmd.c),
 * cleared as a whole by brom_imgScrub. */
#define BROM_IMG_MAX             (8)

typedef struct
{
   brom_range_t      range[BROM_IMG_MAX];   /* +0x00 0x700064E4 */
   kal_uint32        hash[BROM_IMG_MAX][2]; /* +0x40 0x70006524 descriptor words +8, +12 */
   kal_uint32        count;                 /* +0x80 0x70006564 */
} brom_img_ranges_t;

/* Boot device state, 0xC4 bytes at 0x700064D4 (cleared by
 * brom_bdevResetState, except keep).  rec_boot, rec_type* and rec_kind9 are
 * the boot image information read by br_bootimg.c. */
typedef struct
{
   brom_bdev_keep_t  keep;                  /* +0x00 0x700064D4 */
   brom_img_ranges_t img;                   /* +0x10 0x700064E4 */
   brom_bdev_rec_t  *rec_boot;              /* +0x94 0x70006568 kind 1  */
   void             *rec_type0;             /* +0x98 records of types 0, 2, 7 and 8 */
   void             *rec_type2;             /* +0x9C in the loaded image (set by    */
   void             *rec_type7;             /* +0xA0 brom_imgVerifyRec)             */
   void             *rec_type8;             /* +0xA4 */
   kal_uint32        unk_a8;
   brom_bdev_rec_t  *rec_kind9;             /* +0xAC 0x70006580 kind 9  */
   const kal_uint8  *patch_fi;              /* +0xB0 0x70006584 sections of the checked kind-9 */
   const kal_uint8  *patch_s14;             /* +0xB4                image (brom_patchCheck) */
   const void       *patch_desc;            /* +0xB8 */
   const kal_uint8  *patch_marks;           /* +0xBC */
   brom_bdev_rec_t  *rec_rc;                /* +0xC0 0x70006594 kind 10 */
} brom_bdev_state_t;

#define BROM_BDEV_STATE_ADDR     (0x700064D4)
extern brom_bdev_state_t g_brom_bdev_state;             /* BROM_BDEV_STATE_ADDR */

/* Time stamp ids. */
#define BROM_TS_BDEV_OPEN        (10)
#define BROM_TS_BDEV_LOAD(i)     ((kal_uint8)(2 * (i) + 0x15))
#define BROM_TS_IMG_VERIFY(i)    ((kal_uint8)(2 * (i) + 0x16))

/* Status codes. values, names */
#define BROM_BDEV_NONE           (0x1005)   /* no device in the list gave a header      */
#define BROM_BDEV_RETRY          (0x1006)   /* a driver asks to start over              */
#define BROM_BDEV_DUP_BOOT       (0x1008)   /* two kind-1 partitions                    */
#define BROM_BDEV_RANGE1         (0x100D)   /* load range not in range group 0x1F       */
#define BROM_BDEV_KIND           (0x100F)   /* FILE_INFO type differs from the partition */
#define BROM_BDEV_NO_IMAGE       (0x1012)   /* a record failed to load                  */
#define BROM_BDEV_EMPTY          (0x1013)   /* no used partition counted                */
#define BROM_BDEV_NOTHING        (0x1018)   /* nothing loaded                           */
#define BROM_BDEV_RANGE2         (0x101E)   /* load range not in range group 0x20       */
#define BROM_BDEV_DUP_KIND9      (0x101F)
#define BROM_BDEV_DUP_RC         (0x1022)
#define BROM_BDEV_RC_LOCKED      (0x1023)
#define BROM_BDEV_MASKED         (0x1025)   /* device not in the mask                   */
#define BROM_BDEV_NO_DESC        (0x1026)   /* type not in the descriptor table         */
#define BROM_BDEV_LEVEL          (0x102C)   /* device needs a higher boot level         */

/* src/br_bootdev.c */
extern void        brom_bdevMaxLevel(void);
extern void        brom_bdevInit(void);
extern void        brom_bdevCountKind(kal_uint32 kind, kal_uint32 *count);
extern kal_uint32  brom_bdevLoadRec(kal_uint32 idx, brom_bdev_rec_t *rec,
                                    const brom_bdev_desc_t *dev, brom_bdev_cb_t cb);
extern kal_uint32  brom_bdevScanLayout(void);
extern const brom_bdev_desc_t *brom_bdevFind(kal_uint32 type);
extern kal_uint32  brom_bdevOpen(const brom_bdev_desc_t **dev, brom_bdev_cb_t *load_cb);
extern kal_uint32  brom_bdevLoadAll(void);
extern void        brom_bdevResetRecords(void);
extern void        brom_bdevResetState(void);
extern void        brom_nullsub_A788(void);
extern void        brom_bdevSetupMask(void);
extern kal_bool    brom_bdevAllowed(kal_uint32 type);
extern void        brom_nullsub_A86E(void);
extern kal_uint32  brom_bdevMask(void);
extern const brom_bdev_sel_t *brom_bdevList(void);

/* src/br_imgverify.c */
extern kal_uint32  brom_imgPickKey(kal_uint32 kind, const kal_uint8 *sec3,
                                   const kal_uint8 **key, kal_uint8 *mode);
extern kal_uint32  brom_imgCheckSigType(kal_uint32 kind, const kal_uint8 *fi);
extern kal_uint32  brom_imgSections(const brom_bdev_rec_t *rec, const kal_uint8 **fi,
                                    const kal_uint8 **s2, const kal_uint8 **s7,
                                    const kal_uint8 **s8, const kal_uint8 **s3);
extern kal_uint32  brom_imgVerifyRec(kal_uint32 idx, brom_bdev_rec_t *rec);
extern void        brom_ftabCall0(void);
extern kal_uint32  brom_imgVerifyAll(void);
extern kal_bool    brom_bootNextLevel(void);
extern kal_uint32  brom_bootLoadImage(void);
extern void        brom_clockUp(void);
extern void        brom_clockDown(void);
extern kal_uint32  brom_bootModeFromImage(void);

#endif /* __BR_BOOTDEV_H__ */
