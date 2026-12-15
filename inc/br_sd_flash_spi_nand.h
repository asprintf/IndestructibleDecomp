/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND boot device (descriptor type 8) on the serial flash controller
 *   at 0xA0240000: command interface, page reads with the on-chip ECC
 *   status, bad-block check, the "NFIINFO" device record (4 copies on the
 *   first good page, majority vote), the remap table "BRTTBL", the
 *   descriptor functions, and the types handed to the next stage (device
 *   record, device context, operations table at 0xFFF0B440).
 *
 * Source:
 * -------
 *   ROM 0xFFF006D4 .. 0xFFF016CF, constants 0xFFF0B420 .. 0xFFF0B45F, context 0x7000477C
 *   File name: [hint]
 *   Layout: [dump], names [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SD_FLASH_SPI_NAND_H__
#define __BR_SD_FLASH_SPI_NAND_H__

#include "br_sw_types.h"
#include "br_shared_flash_drv.h"

#define SNAND_INFO_COPIES        (4)
#define SNAND_INFO_SLOT          (128)      /* bytes per copy on the page */
#define SNAND_INFO_LEN           (64)       /* bytes kept                 */

/* Page geometry: also the device record at +24.  [dump] */
typedef struct
{
   kal_uint16 unk_0;
   kal_uint16 page_size;      /* +2 */
   kal_uint16 addr_cycle;     /* +4 3..6 [guess] */
} snand_geom_t;

/* Device record "NFIINFO" (first 64 of 128 bytes per copy).  [dump] */
typedef struct
{
   kal_char     boot_tag[12];       /* +0x00 "BOOTLOADER!"                   */
   kal_uint8    unk_0c[4];
   kal_char     nfi_tag[8];         /* +0x10 "NFIINFO"                       */
   snand_geom_t geom;               /* +0x18                                 */
   kal_uint16   spare_size;         /* +0x1E per page                        */
   kal_uint16   block_pages;        /* +0x20                                 */
   kal_uint16   blocks;             /* +0x22 0: 1024 checked; else / 4       */
   kal_uint16   page_shift;         /* +0x24                                 */
   kal_uint16   block_shift;        /* +0x26                                 */
   kal_uint8    unk_28[24];
} snand_info_t;

/* Device context, 0x2BC bytes at 0x7000477C (module data).  [dump] */
typedef struct
{
   kal_uint32   bmt_count;          /* 0x000 remap entries (0: none)         */
   kal_uint32  *bmt;                /* 0x004 block -> physical block         */
   kal_uint32   bmt_unit;           /* 0x008 pages per block                 */
   kal_uint8    unk_00c;
   kal_uint8    unk_00d;            /* 0x00D cleared after the probe         */
   kal_uint8    unk_00e[2];
   kal_uint8    spare[28];          /* 0x010 spare bytes of the last read    */
   kal_uint8    page[512];          /* 0x02C one sector                      */
   kal_uint32   errs[SNAND_INFO_COPIES];   /* 0x22C differences per copy     */
   kal_uint32   sums[SNAND_INFO_COPIES];   /* 0x23C xor of the first 64 bytes */
   kal_uint8    unk_24c[8];
   snand_info_t info;               /* 0x254 the record that won the vote    */
   kal_uint16   unk_294;
   kal_uint16   page_size;          /* 0x296 */
   kal_uint16   spare_size;         /* 0x298 spare bytes per sector          */
   kal_uint16   block_pages;        /* 0x29A */
   kal_uint32   nsect;              /* 0x29C sectors of the current read     */
   kal_uint8    fdm_size;           /* 0x2A0 spare bytes kept per sector (8) */
   kal_uint8    sectors;            /* 0x2A1 sectors per page                */
   kal_uint8    unk_2a2;
   kal_uint8    addr_cycle;         /* 0x2A3 */
   kal_uint8    unk_2a4[8];
   kal_uint32   sector_bits;        /* 0x2AC (fdm_size + 512) * 8            */
   kal_uint16   saved_dir;          /* 0x2B0 0xA0010230                      */
   kal_uint16   saved_dout;         /* 0x2B2 0xA0010308                      */
   kal_uint32   saved_mode0;        /* 0x2B4 0xA0020C80                      */
   kal_uint32   saved_mode1;        /* 0x2B8 0xA0020C90                      */
} snand_dev_t;

extern snand_dev_t g_snand_dev;          /* 0x7000477C, decomp/data_syms.tsv */

/* Operations table handed to the next stage (ROM 0xFFF0B440).  [dump] */
typedef struct
{
   void       (*dev_init)(snand_dev_t *dev);
   void       (*power_on)(kal_uint32 a, kal_uint32 b);
   void       (*set_info)(const snand_info_t *info);
   void       (*power_off)(void);
   kal_uint32 (*is_bad)(kal_uint32 block);
   kal_uint32 (*read)(kal_uint32 page, kal_uint8 *buf, kal_uint32 len, kal_uint32 flags,
                      kal_uint32 *next_page, kal_uint32 *left);
   void       (*set_bmt)(kal_uint32 count, kal_uint32 *table);
   void       (*clear_bmt)(void);
} snand_ops_t;

/* SPI controller of the NAND (MAC interface).  [dump] addresses, names [guess] */
#define SNANDC_BASE                 (0xA0240000)
#define SNANDC_RESET                (SNANDC_BASE + 0x008)   /* 16-bit, 3 = reset            */
#define SNANDC_BUSY                 (SNANDC_BASE + 0x060)   /* 16-bit                       */
#define SNANDC_FIFO_STA             (SNANDC_BASE + 0x224)   /* 16-bit, low 12 bits: pending */
#define SNANDC_MAC_CTL              (SNANDC_BASE + 0x500)   /* bit 0 busy, 1 done, 2-3 go, 3-4 mode */
#define SNANDC_MAC_OUTL             (SNANDC_BASE + 0x504)   /* bytes to send                */
#define SNANDC_MAC_INL              (SNANDC_BASE + 0x508)   /* bytes to receive             */
#define SNANDC_MISC                 (SNANDC_BASE + 0x538)   /* bit 28: clear                */
#define SNANDC_GPRAM                (SNANDC_BASE + 0x800)   /* command bytes, then the reply */

/* SPI-NAND commands.  [dump] */
#define SNAND_CMD_PAGE_READ      (0x13)
#define SNAND_CMD_READ_CACHE     (0x03)
#define SNAND_CMD_GET_FEATURE    (0x0F)
#define SNAND_CMD_SET_FEATURE    (0x1F)
#define SNAND_CMD_WRITE_ENABLE   (0x06)
#define SNAND_CMD_READ_ID        (0x9F)
#define SNAND_CMD_RESET          (0xFF)
#define SNAND_FEAT_STATUS        (0xC0)
#define SNAND_FEAT_CONFIG        (0xB0)
#define SNAND_CFG_ECC_EN         (0x10)
#define SNAND_STA_BUSY           (0x01)

/* Read status codes.  [dump] */
#define SNAND_OK_LIMIT           (0x30)     /* below: success                 */
#define SNAND_ERR_BAD_BLOCK      (0x30)     /* also: block skipped             */
#define SNAND_ERR_ECC            (0x31)
#define SNAND_ERR_BAD_LIMIT      (0x32)     /* bad-block check gives up above  */
#define SNAND_ERR_ALIGN          (0x3F)
#define SNAND_ERR_ARG            (0x40)
#define SNAND_ERR_REMAP          (0x41)
#define SNAND_STOP_AT_BLOCK      (0x02)     /* read stopped at a block end     */
#define SNAND_RD_STOP_AT_BLOCK   (0x01)     /* snand_read flags                */
#define SNAND_RD_NO_BAD_CHECK    (0x04)

/* snand_probe status.  [dump] */
#define SNAND_PROBE_NO_INFO      (0xA0)
#define SNAND_PROBE_NO_GOOD      (0xA1)
#define SNAND_PROBE_COPY         (0xA2)
#define SNAND_PROBE_READ         (0xA6)
#define SNAND_PROBE_VOTE         (0xA7)
#define SNAND_PROBE_DIFFER       (0xA8)

/* Descriptor status codes (0x38xx).  [dump] */
#define SNAND_ERR_PROBE          (0x3800)
#define SNAND_ERR_BRLYT_READ     (0x3801)
#define SNAND_ERR_BRLYT          (0x3802)
#define SNAND_ERR_DEV_TYPE       (0x3803)
#define SNAND_ERR_DEV_MIX        (0x3804)
#define SNAND_ERR_BBT_COUNT      (0x3805)
#define SNAND_ERR_BBT_READ       (0x3806)
#define SNAND_ERR_BBT            (0x3807)
#define SNAND_ERR_EXT_READ       (0x3808)
#define SNAND_ERR_IMG_READ       (0x3809)
#define SNAND_ERR_LOAD           (0x380A)
#define SNAND_ERR_NO_BLOCK       (0x380B)
#define SNAND_ERR_NO_DEVICE      (0x380C)

#define SNAND_BMT_MAX            (0x7C)
#define SNAND_TS_PROBE           (0x2A)     /* time-stamp id              */

/* Spare layout chosen by the caller of snand_setGeometry.  [dump] */
typedef struct
{
   kal_uint16 spare;          /* spare bytes per 512-byte sector: 16, 26/27, 28 */
   kal_uint16 block_pages;
} snand_spare_t;

extern kal_int32  snand_voteInfo(kal_uint32 page, kal_uint32 geom, kal_uint8 *buf);       /* sub_FFF006D4 */
extern kal_uint32 snand_probe(kal_uint32 *first_page, kal_uint8 *buf);                    /* sub_FFF00906 */
extern void       snand_setBmt(kal_uint32 count, kal_uint32 *table);                      /* sub_FFF00A04 */
extern void       snand_clearBmt(void);                                                   /* sub_FFF00A22 */
extern kal_uint32 snand_mapPage(kal_uint32 page, kal_uint32 *phys);                       /* sub_FFF00A34 */
extern void       snand_devInit(snand_dev_t *dev);                                        /* sub_FFF00AA8 */
extern kal_uint32 snand_init(void);                                                       /* sub_FFF00AB8 */
extern kal_uint32 snand_deinit(void);                                                     /* sub_FFF00AD6 */
extern kal_uint32 snand_brlytType(const kal_uint8 *brlyt, kal_uint8 *type);               /* sub_FFF00AE0 */
extern kal_uint32 snand_readHeader(kal_uint32 *blk, brom_bdev_cb_t cb);                   /* sub_FFF00B32 */
extern kal_uint32 snand_nextBlock(kal_uint32 page, kal_uint32 end, kal_uint32 *next);     /* sub_FFF00CC8 */
extern kal_uint32 snand_findImage(kal_uint32 idx, brom_bdev_rec_t *rec);                  /* sub_FFF00D26 */
extern kal_uint32 snand_load(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb);    /* sub_FFF00D9C */
extern void       snand_hook(void);                                                       /* sub_FFF00E54 */
extern void       snand_pinmux(kal_uint32 on);                                            /* sub_FFF00E56 */
extern kal_uint32 snand_true(void);                                                       /* 0xFFF00EBA */
extern void       snand_hookOn(kal_uint32 on);                                            /* sub_FFF00EBE */
extern void       snand_delayUs(kal_uint32 us);                                           /* 0xFFF00ED4 */
extern void       snand_delayMs(kal_uint32 ms);                                           /* sub_FFF00EDC */
extern kal_uint32 snand_swap32(kal_uint32 v);                                             /* sub_FFF00EE4 */
extern kal_uint32 snand_cmdAddr(kal_uint32 cmd, kal_uint32 addr);                         /* sub_FFF00F02 */
extern void       snandc_setMode(kal_uint32 mode);                                           /* sub_FFF00F18 */
extern void       snandc_run(void);                                                          /* sub_FFF00F32 */
extern void       snandc_stop(void);                                                         /* sub_FFF00F4A */
extern void       snand_cmdWord(kal_uint32 word, kal_uint32 len);                         /* sub_FFF00F56 */
extern void       snand_cmd(kal_uint32 mode, const kal_uint8 *out, kal_uint8 *in,
                            kal_uint32 out_len, kal_uint32 in_len);                       /* sub_FFF00F74 */
extern kal_uint32 snand_readSectors(kal_uint32 page, kal_uint32 col, kal_uint32 nsect,
                                    kal_uint8 *buf, kal_uint8 *spare);                    /* sub_FFF00FDC */
extern kal_uint32 snand_readCur(kal_uint32 page, kal_uint32 col, kal_uint8 *buf,
                                kal_uint8 *spare);                                        /* sub_FFF0115A */
extern kal_uint32 snand_readPage(kal_uint32 page, kal_uint32 pos, kal_uint32 nsect, kal_uint8 *buf,
                                 kal_uint8 *spare, kal_uint32 unused1, kal_uint32 unused2,
                                 kal_uint32 unused3);                                     /* sub_FFF01178 */
extern void       snand_setGeometry(const snand_geom_t *geom, const snand_spare_t *spare);  /* sub_FFF011A8 */
extern kal_uint32 snand_countOnes(kal_uint32 v, kal_uint32 bits);                         /* sub_FFF01202 */
extern kal_uint32 snand_isBadBlock(kal_uint32 block);                                     /* sub_FFF0121E */
extern kal_uint32 snand_read(kal_uint32 page, kal_uint8 *buf, kal_uint32 len, kal_uint32 flags,
                             kal_uint32 *next_page, kal_uint32 *left);                    /* sub_FFF0130C */
extern void       snand_setInfo(const snand_info_t *info);                                /* sub_FFF014AE */
extern void       snand_readId(kal_uint8 *id);                                            /* sub_FFF014F4 */
extern void       snand_reset(kal_uint32 what);                                           /* sub_FFF0150E */
extern void       snand_waitReady(kal_uint32 unused);                                            /* sub_FFF015D0 */
extern void       snand_setEcc(kal_uint32 on);                                            /* sub_FFF015D4 */
extern void       snand_powerOn(kal_uint32 a, kal_uint32 b);                              /* sub_FFF01624 */
extern void       snand_powerOff(void);                                                   /* sub_FFF01662 */
extern kal_uint32 snand_detect(void);                                                     /* sub_FFF0167C */

extern const snand_ops_t g_snand_ops;                                                     /* 0xFFF0B440 */

#endif /* __BR_SD_FLASH_SPI_NAND_H__ */
