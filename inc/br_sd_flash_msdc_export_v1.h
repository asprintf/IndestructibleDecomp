/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_msdc_export_v1.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   SD boot device (descriptor type 9) on the memory card controller at
 *   MSDC_BASE: the card context, the read request, the controller
 *   registers, and the operations table handed to the next stage
 *   (g_msdc_ops: card init, read, card off, clock tuning, pins on, pins off).
 *
 *   The card is brought up in 1-bit mode at 240 kHz: CMD0, CMD8, CMD55 +
 *   ACMD41 until the card is ready, CMD2 (CID), CMD3 (RCA), CMD9 (CSD), CMD7,
 *   ACMD51 (SCR), ACMD6 (4-bit bus), ACMD42, CMD16 (512), then the data clock
 *   (15 MHz, or 7.5 MHz for a retry).  Only SD cards are handled (no CMD1).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SD_FLASH_MSDC_EXPORT_V1_H__
#define __BR_SD_FLASH_MSDC_EXPORT_V1_H__

#include "br_sw_types.h"
#include "br_shared_flash_drv.h"

/* Wait callback (bl_delayMs in the BROM). */
typedef void (*msdc_delay_t)(kal_uint32 ms);

/* Read request. */
typedef struct
{
   kal_uint32  addr;          /* byte address on the card      */
   kal_uint8  *buf;
   kal_uint32  len;           /* bytes                         */
   kal_uint32  retry;         /* 1: second attempt (slow clock) */
} msdc_req_t;

/* The ARM compiler aligns a 64-bit field to 4 bytes; gcc (EABI) to 8 unless told. */
#if defined(__GNUC__)
#define MSDC_ALIGN4              __attribute__((packed, aligned(4)))
#else
#define MSDC_ALIGN4
#endif /* __GNUC__ */

/* Card context, 0x308 bytes. */
typedef struct
{
   kal_uint32   reserved0;
   kal_uint8    err;                /* status of the last init / read         */
   kal_uint32   src_clk;            /* controller clock, kHz                  */
   kal_uint32   clk;                /* card clock, kHz                        */
   kal_uint32   reserved1;
   kal_uint32   clk_tab[4];         /* clock sources for the tuning           */
   kal_uint8    cd_level;           /* card-detect level (2)                  */
   kal_uint32   ps;                 /* copy of MSDC_PS                        */
   kal_uint8    present;            /* card detected                          */
   kal_uint32   blklen;
   kal_uint16   rca;
   kal_uint8    bus_width;          /* 1 or 4                                 */
   kal_uint8    cd_pullup;          /* cleared by ACMD42                      */
   kal_uint16   cmd_sta;            /* last MSDC_CMDSTA                       */
   kal_uint16   dat_sta;            /* last MSDC_DATSTA                       */
   kal_uint8    sd_ver;             /* CMD8: 0 no answer, 1 bad, 2 ok         */
   kal_uint8    init_timeout;       /* ACMD41 never ready                     */
   kal_uint8    timeout;            /* a wait loop ran out                    */
   kal_uint8    err_flag;
   kal_uint32   ocr;
   kal_uint32   flags;              /* MSDC_F_*                               */
   volatile kal_uint8 type;        /* MSDC_TYPE_* */
   kal_uint8    state;              /* 0 idle, 1 ready, 2 ident, 3 stby */
   kal_uint8    reserved2[2];
   kal_uint8    taac;               /* CSD fields from here                   */
   kal_uint8    nsac;
   kal_uint8    tran_speed;
   kal_uint16   ccc;
   kal_uint32   write_bl_len;       /* bytes                                  */
   kal_uint32   read_bl_len;        /* bytes                                  */
   kal_uint32   reserved3;
   kal_uint32   max_blklen;         /* (never set here)                       */
   kal_uint8    write_blk_misalign;
   kal_uint8    read_blk_misalign;
   kal_uint8    write_bl_partial;
   kal_uint8    read_bl_partial;
   kal_uint8    reserved4[12];
   kal_uint32   erase_blk_en;
   kal_uint32   sector_size;
   kal_uint32   wp_grp_size;
   kal_uint32   wp_grp_enable;
   kal_uint64   capacity MSDC_ALIGN4;  /* bytes                               */
   kal_uint32   reserved5;
   kal_uint8    dsr_imp;
   kal_uint8    csd_struct;
   kal_uint8   *ext_csd;            /* (never set here)                       */
   kal_uint8    cid_mid;            /* CID fields from here                   */
   kal_uint16   cid_oid;
   kal_uint8    cid_pnm[5];
   kal_uint8    reserved6;
   kal_uint8    cid_prv;
   kal_uint32   cid_psn;
   kal_uint16   cid_year;
   kal_uint8    cid_month;
   kal_uint8    reserved7;
   kal_uint8    scr_erase_state;    /* SCR fields from here                   */
   kal_uint8    scr_security;
   kal_uint8    scr_bus_widths;     /* bit 2: 4-bit bus                       */
   kal_uint8    scr_spec;
   kal_uint8    reserved8;
   kal_uint8    one_bit;            /* keep the 1-bit bus                     */
   kal_uint8    ready;              /* card initialised                       */
   kal_uint32   blocks;             /* C_SIZE + 1 (times the multiplier) */
   kal_uint8    hw_on;              /* controller initialised                 */
   kal_uint32   init_ms;
   kal_uint32   read_ms;
   kal_uint32   reserved9;
   msdc_delay_t delay;
   kal_uint8   *buf;                /* one sector for unaligned reads         */
   kal_uint32   buf_len;
   kal_uint32   tune_src;           /* loop variables of the tuning           */
   kal_uint32   tune_div;
   kal_uint32   tune_clk;
   kal_uint32   max_clk;            /* kHz                                    */
   kal_uint8    data[512];          /* switch status / test reads             */
   kal_uint8    reserved10[16];
   kal_uint32   saved_mode_a;       /* GPIO mode GPIO_MODE_A                   */
   kal_uint32   saved_mode_b;       /* GPIO mode GPIO_MODE_B                   */
   kal_uint32   saved_pull;         /* MSDC_GPIO_PULL                             */
   kal_uint32   saved_power;        /* bit 10 of GPIO_DOUT1                   */
   kal_uint32   reserved11;
} msdc_ctx_t;

/* Flags (msdc_ctx_t.flags). */
#define MSDC_F_BLOCK_ADDR        (0x02)     /* high capacity: block addresses     */
#define MSDC_F_SCR_SPEC          (0x04)     /* SCR says SD 1.10 or later          */
#define MSDC_F_HS_SUPPORT        (0x08)     /* CMD6 offers high speed             */
#define MSDC_F_HS                (0x10)     /* switched to high speed             */
#define MSDC_F_SD                (0x20)     /* ACMD41 answered                    */
#define MSDC_F_26M               (0x8000)

/* Card types. */
#define MSDC_TYPE_SD1            (1)
#define MSDC_TYPE_SD2            (5)
#define MSDC_TYPE_SDHC           (6)

/* Operations table handed to the next stage. */
typedef struct
{
   kal_uint32 (*card_init)(msdc_ctx_t *ctx, msdc_delay_t delay, kal_uint32 ms, msdc_req_t *req);
   kal_uint32 (*read)(msdc_ctx_t *ctx, msdc_req_t *req, msdc_delay_t delay, kal_uint32 ms);
   kal_uint32 (*card_off)(msdc_ctx_t *ctx, msdc_delay_t delay);
   kal_uint32 (*tune)(msdc_ctx_t *ctx);
   void       (*pins_on)(msdc_ctx_t *ctx);
   void       (*pins_off)(msdc_ctx_t *ctx);
} msdc_ops_t;

extern msdc_ctx_t g_msdc_ctx;                 /* driver context */
#define MSDC_CTX_ADDR            ((kal_uint32)&g_msdc_ctx)
extern msdc_req_t g_msdc_req;                 /* read request */
#define MSDC_REQ_ADDR            (&g_msdc_req)
extern kal_uint8 g_msdc_buf[];
extern kal_uint8 g_msdc_retry;                 /* 1: retry slowly */
extern kal_uint32 g_msdc_level;                /* boot level */
#define MSDC_LEVEL_SHIFT         (19)       /* each level 512 KB further on the card */

/* Controller registers. */
#define MSDC_BASE                (0xA0270000)
#define MSDC_CFG                 (MSDC_BASE + 0x00)   /* bit 0 on, 1 FIFO reset, 3-4 clock source, 7 card
                                                         clock out, 8-15 divider, 21, 24-27         */
#define MSDC_STA                 (MSDC_BASE + 0x04)   /* bit 2 data in FIFO, bit 15 busy            */
#define MSDC_PS                  (MSDC_BASE + 0x0C)   /* bits 0-2 detect on, bit 3 card pin level   */
#define MSDC_DAT                 (MSDC_BASE + 0x10)
#define MSDC_IOCON               (MSDC_BASE + 0x14)   /* bit 10: sample on the other edge           */
#define MSDC_IOCON1              (MSDC_BASE + 0x18)   /* pull-ups                                   */
#define SDC_CFG                  (MSDC_BASE + 0x20)   /* bits 0-11 block length, 16 clock, 17 4-bit */
#define SDC_CMD                  (MSDC_BASE + 0x24)
#define SDC_ARG                  (MSDC_BASE + 0x28)
#define SDC_STA                  (MSDC_BASE + 0x2C)   /* bit 0 command busy, 1 busy (CMD12), 4 data */
#define SDC_RESP0                (MSDC_BASE + 0x30)
#define SDC_CMDSTA               (MSDC_BASE + 0x40)   /* bit 0 done, 1 timeout, 2 CRC error         */
#define SDC_DATSTA               (MSDC_BASE + 0x44)   /* bit 0 done, 1 timeout, 2-9 CRC errors      */
#define MSDC_CLKCTL              (MSDC_BASE + 0x80)   /* bits 6, 7                                  */

/* SDC_CMD words: command index | response type << 7 | data and other bits. */
#define MSDC_CMD0                (0x0000)
#define MSDC_CMD2                (0x0502)
#define MSDC_CMD3                (0x0303)
#define MSDC_CMD6                (0x0886)
#define MSDC_CMD7                (0x0387)
#define MSDC_CMD8                (0x0088)
#define MSDC_CMD9                (0x0109)
#define MSDC_CMD12               (0x438C)
#define MSDC_CMD13               (0x008D)
#define MSDC_CMD16               (0x0090)
#define MSDC_CMD17               (0x0891)
#define MSDC_CMD18               (0x1092)
#define MSDC_CMD55               (0x00B7)
#define MSDC_ACMD6               (0x0086)
#define MSDC_ACMD41              (0x01A9)
#define MSDC_ACMD42              (0x00AA)
#define MSDC_ACMD51              (0x08B3)

/* Status codes. */
#define MSDC_ERR_CMD_BUSY        (2)
#define MSDC_ERR_CMD_TIMEOUT     (3)
#define MSDC_ERR_CMD_CRC         (4)
#define MSDC_ERR_CMD_WAIT        (5)
#define MSDC_ERR_VERSION         (6)
#define MSDC_ERR_BUSY1           (7)
#define MSDC_ERR_BUSY2           (8)
#define MSDC_ERR_VOLTAGE         (9)
#define MSDC_ERR_GONE            (10)
#define MSDC_ERR_NOT_READY       (11)
#define MSDC_ERR_DATA_BUSY       (12)
#define MSDC_ERR_FIFO_GONE       (13)
#define MSDC_ERR_FIFO_WAIT       (14)
#define MSDC_ERR_BLKLEN          (15)
#define MSDC_ERR_PARTIAL         (16)
#define MSDC_ERR_DAT_TIMEOUT     (17)
#define MSDC_ERR_DAT_CRC         (18)
#define MSDC_ERR_DAT_WAIT        (19)
#define MSDC_ERR_WIDTH           (20)
#define MSDC_ERR_STATUS          (21)
#define MSDC_ERR_STOP_BUSY       (22)
#define MSDC_ERR_STOP_WAIT       (23)
#define MSDC_ERR_APP_CMD         (24)
#define MSDC_ERR_R1_ERROR        (25)
#define MSDC_ERR_R1              (26)
#define MSDC_ERR_READ_WAIT       (27)
#define MSDC_ERR_CLOCK           (30)
#define MSDC_ERR_NO_BUF          (33)
#define MSDC_ERR_SHORT           (34)
#define MSDC_ERR_SWITCH          (35)
#define MSDC_ERR_CHECK           (36)
#define MSDC_ERR_TEST_READ       (37)
#define MSDC_ERR_RETRY_CRC       (38)
#define MSDC_TEST_READ_OK        (1)
#define MSDC_IDENT_FAIL          (0xF3)

/* Descriptor status codes (0x48xx). */
#define MSDC_ERR_INIT            (0x4800)
#define MSDC_ERR_HDR_READ        (0x4801)
#define MSDC_ERR_HDR             (0x4802)
#define MSDC_ERR_HDR_STEP        (0x4803)
#define MSDC_ERR_BRLYT_READ      (0x4804)
#define MSDC_ERR_BRLYT           (0x4805)
#define MSDC_ERR_EXT_READ        (0x4806)
#define MSDC_ERR_IMG_READ        (0x4807)
#define MSDC_ERR_LOAD            (0x4808)
#define MSDC_RETRY               (0x1006)   /* CRC error: boot again, slowly */

extern kal_uint32 msdc_init(void);
extern kal_uint32 msdc_deinit(void);
extern kal_uint32 msdc_readHeader(kal_uint32 *blk, brom_bdev_cb_t cb);
extern kal_uint32 msdc_findImage(kal_uint32 idx, brom_bdev_rec_t *rec);
extern kal_uint32 msdc_load(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb);
extern kal_uint32 msdc_cardInit(msdc_ctx_t *ctx, msdc_delay_t delay, kal_uint32 ms, msdc_req_t *req);
extern kal_uint32 msdc_read(msdc_ctx_t *ctx, msdc_req_t *req, msdc_delay_t delay, kal_uint32 ms);
extern kal_uint32 msdc_cardOff(msdc_ctx_t *ctx, msdc_delay_t delay, kal_uint32 ms);
extern kal_uint32 msdc_tune(msdc_ctx_t *ctx);
extern void       msdc_pinsOn(msdc_ctx_t *ctx);
extern void       msdc_pinsOff(msdc_ctx_t *ctx);

extern const msdc_ops_t g_msdc_ops;

#endif /* __BR_SD_FLASH_MSDC_EXPORT_V1_H__ */
