/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_cmd.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Download-protocol command loop and command handlers.
 *
 * Source:
 * -------
 *   ROM 0xFFF08BE8 .. 0xFFF09860 (part), see src/br_cmd.c
 *   File name: [guess]
 *   Command bytes: [dump] from the dispatcher; names from the public-domain
 *   host tool (mtk_cmd.h) where it has them, otherwise [guess] or unnamed.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_CMD_H__
#define __BR_CMD_H__

#include "br_sw_types.h"
#include "br_range.h"

/* Command bytes handled by brom_commandLoop.  [dump] */
#define BROM_CMD_UNK_88            (0x88)
#define BROM_CMD_LEGACY_READ       (0xA2)
#define BROM_CMD_READ16            (0xD0)
#define BROM_CMD_READ32            (0xD1)
#define BROM_CMD_WRITE16           (0xD2)
#define BROM_CMD_WRITE16_NO_ECHO   (0xD3)
#define BROM_CMD_WRITE32           (0xD4)
#define BROM_CMD_JUMP_DA           (0xD5)
#define BROM_CMD_JUMP_BL           (0xD6)
#define BROM_CMD_SEND_DA           (0xD7)
#define BROM_CMD_GET_TARGET_CONFIG (0xD8)
#define BROM_CMD_SEND_EPP          (0xD9)
#define BROM_CMD_UNK_DA            (0xDA)
#define BROM_CMD_UART1_LOG_EN      (0xDB)
#define BROM_CMD_SET_BAUD          (0xDC)
#define BROM_CMD_GET_BROM_LOG      (0xDD)   /* name [guess]: sends the log length, then the log */
#define BROM_CMD_SEND_CERT         (0xE0)
#define BROM_CMD_GET_ME_ID         (0xE1)
#define BROM_CMD_SEND_AUTH         (0xE2)
#define BROM_CMD_UNK_E3            (0xE3)
#define BROM_CMD_UNK_E4            (0xE4)
#define BROM_CMD_UNK_E5            (0xE5)
#define BROM_CMD_UNK_E6            (0xE6)
#define BROM_CMD_GET_VERSION       (0xFF)   /* answered with BROM_VERSION, not echoed */

#define BROM_VERSION               (5)      /* [dump]; the host tool requires >= 5 */

/* Status words sent back by the handlers.  Values [dump]; meanings [guess]
 * from where each one is returned.  Values below 0xFF are not errors. */
#define BROM_ERR_WRITE16_ALIGN     (0x1D00)
#define BROM_ERR_WRITE32_ALIGN     (0x1D01)
#define BROM_ERR_WRITE_DENIED      (0x1D02)   /* outside the allowed ROM ranges     */
#define BROM_ERR_WRITE_BLOCKED     (0x1D03)   /* hits the run-time block list       */
#define BROM_ERR_WRITE_CHECK       (0x1D04)   /* refused by brom_imgCheckRange      */
#define BROM_ERR_WRITE_EMPTY       (0x1D05)
#define BROM_ERR_READ16_ALIGN      (0x1D06)
#define BROM_ERR_READ32_ALIGN      (0x1D07)
#define BROM_ERR_READ_DENIED       (0x1D08)
#define BROM_ERR_READ_EMPTY        (0x1D09)
#define BROM_ERR_READ_CHECK        (0x1D0A)
#define BROM_ERR_BLOCKED           (0x1D0E)
#define BROM_ERR_BLOCK_TABLE       (0x1D10)   /* block list count out of range      */
#define BROM_ERR_WRITE_TOO_LONG    (0x1D18)   /* count * width does not fit 32 bits */
#define BROM_ERR_READ_TOO_LONG     (0x1D19)
#define BROM_ERR_BAUD              (0x1D1D)

#define BROM_STATUS_IS_ERROR(s)    ((s) >= 0xFF)

/* brom_rangeCheckAll masks used by the memory commands.  [dump] */
#define BROM_RANGE_MASK_ACCESS     (0x19F)    /* reads and writes          */
#define BROM_RANGE_MASK_BYTEONLY   (0x60)     /* writes there keep only the low byte of each halfword */

#define BROM_BAUD_MIN              (110)
#define BROM_BAUD_MAX              (921600)

/* Command state in SRAM, cleared by brom_cmdInit.  [dump] addresses, names [guess] */
extern kal_uint8 g_brom_cmd_wrote;             /* 0x7000456C: set by every write command */
#define BROM_BLOCK_MAX             (10)

/* Download-agent block (SEND_DA).  [dump] */
typedef struct
{
   kal_uint32 addr;
   kal_uint32 len;
   kal_uint32 code_end;     /* addr + len - sig_len */
   kal_uint32 sig_len;
} brom_da_block_t;

/* One object at 0x70004574, 0xF4 bytes: the code addresses the block list
 * from its start (count + 0xA4).  [dump] */
typedef struct
{
   kal_uint32               block_count;                   /* +0x00 */
   brom_da_block_t          da_blocks[BROM_BLOCK_MAX];     /* +0x04 */
   brom_range_t             block_ranges[BROM_BLOCK_MAX];  /* +0xA4 */
} brom_cmd_state_t;

extern brom_cmd_state_t g_brom_cmd_state;               /* 0x70004574 */
#define g_brom_block_count         (g_brom_cmd_state.block_count)
#define g_brom_block_ranges        ((const brom_range_t *)g_brom_cmd_state.block_ranges)
extern const kal_uint8 g_brom_me_id[];                  /* 0x70004548: 16 bytes */
#define BROM_ME_ID_LEN             (16)
extern kal_uint32 g_brom_log_len;              /* 0x70004518: g_brom_log.used */

/* GET_TARGET_CONFIG bits.  Bit values [dump]; meanings from the public
 * protocol [guess]: 1 secure boot, 2 SLA, 4 DAA. */
#define BROM_CFG_SBC               (0x01)
#define BROM_CFG_SLA               (0x02)
#define BROM_CFG_DAA               (0x04)
#define BROM_CFG_BIT3              (0x08)
#define BROM_CFG_BIT4              (0x10)

extern void       brom_commandLoop(void);                                                /* sub_FFF096D8 */
extern void       brom_cmdInit(void);                                                    /* sub_FFF096BE */
extern kal_uint32 brom_checkBlockList(kal_uint32 addr, kal_uint32 len);                 /* sub_FFF08BE8 */
extern kal_uint32 brom_checkAccess(kal_uint32 addr, kal_uint32 len, kal_int32 is_read); /* sub_FFF08C0E */
extern kal_uint32 brom_cmdWrite(kal_int32 is16, kal_int32 echo);                       /* sub_FFF08C6C */
extern kal_uint32 brom_cmdRead(kal_int32 is16, kal_int32 legacy);                      /* sub_FFF08D90 */
extern kal_uint32 brom_cmdGetMeId(void);                                                 /* sub_FFF0930E */
extern kal_uint32 brom_cmdGetTargetConfig(void);                                         /* sub_FFF09358 */
extern kal_uint32 brom_cmdUart1LogEn(void);                                              /* sub_FFF09640 */
extern kal_uint32 brom_cmdSetBaud(void);                                                 /* sub_FFF0965A */
extern kal_uint32 brom_cmdGetBromLog(void);                                              /* sub_FFF096AA */

/* The download-agent and security handlers are in br_dacmd.h. */

#endif /* __BR_CMD_H__ */
