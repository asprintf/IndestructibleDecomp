/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_dacmd.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Download-agent and security commands (src/br_dacmd.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_DACMD_H__
#define __BR_DACMD_H__

#include "br_sw_types.h"

/* Status words.  Values; meanings from where they are returned. */
#define BROM_ERR_JUMP_BL_DENIED    (0x1D0B)   /* authentication record forbids JUMP_BL */
#define BROM_ERR_ALREADY           (0x1D0C)   /* one-shot command repeated   */
#define BROM_ERR_NOT_AUTHED        (0x1D0D)   /* SLA on, host not authenticated */
#define BROM_ERR_DA_JUMP           (0x1D0F)   /* address not in a DA block   */
#define BROM_ERR_DA_FULL           (0x1D10)   /* 10 DA blocks already        */
#define BROM_ERR_DA_ALIGN          (0x1D11)
#define BROM_ERR_DA_RANGE          (0x1D12)
#define BROM_ERR_DA_EMPTY          (0x1D13)
#define BROM_ERR_DA_SHORT          (0x1D14)   /* not longer than its signature */
#define BROM_ERR_DA_UNSIGNED       (0x1D15)   /* no signature while DAA is on  */
#define BROM_ERR_DA_NONE           (0x1D16)
#define BROM_ERR_DA_COUNT          (0x1D17)
#define BROM_ERR_RESV_OFFSET       (0x1D1A)
#define BROM_ERR_RESV_LENGTH       (0x1D1B)
#define BROM_ERR_RESV_END          (0x1D1C)
#define BROM_ERR_NO_AUTH_RECORD    (0x7017)
#define BROM_ERR_E3_KEYLEN         (0x7044)
#define BROM_ERR_E3_SIG128         (0x7045)
#define BROM_ERR_E3_SIG256         (0x7046)

/* One-shot flags after g_brom_cmd_wrote (0x7000456C), cleared by
 * brom_cmdInit. */
extern kal_uint8 g_brom_cert_done;             /* 0x7000456D */
extern kal_uint8 g_brom_auth_done;             /* 0x7000456E */
extern kal_uint8 g_brom_cmd88_done;            /* 0x7000456F */
extern kal_uint8 g_brom_e3_done;               /* 0x70004570 */
extern kal_uint8 g_brom_e5_done;               /* 0x70004571 */
extern kal_uint8 g_brom_epp_done;              /* 0x70004572 */

/* Download-agent blocks: g_brom_cmd_state.da_blocks (br_cmd.h). */
#define g_brom_da_blocks           (g_brom_cmd_state.da_blocks)

/* Buffers, back to back in SRAM: the ROM takes their sizes as differences
 * of these addresses. addresses, names */
extern kal_uint8 g_brom_cert_buf[];            /* 0x70002940 */
extern kal_uint8 g_brom_auth_buf[];            /* 0x70002D40: end of g_brom_cert_buf */
extern kal_uint8 g_brom_e5_buf[];              /* 0x70003640: end of g_brom_auth_buf */
extern kal_uint8 g_brom_auth_buf_end[];        /* 0x70003640: alias for brom_rcLenCheck */
extern kal_uint8 g_brom_e5_buf_end[];          /* 0x70003A60 */
#define BROM_CMD88_MAGIC           (0xFFF0BD9C)   /* c4 08 11 a9 */

extern kal_uint32 brom_cmdResvBuf(void);
extern void       brom_cmdJumpBl(void);
extern kal_uint32 brom_daCheckJump(kal_uint32 addr);
extern void       brom_cmdJumpDa(void);
extern kal_uint32 brom_daCheckArgs(kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len);
extern kal_uint32 brom_daAddBlock(kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len);
extern void       brom_cmdSendDa(void);
extern kal_uint32 brom_cmdSendCert(void);
extern kal_uint32 brom_cmdSendAuth(void);
extern void       brom_cmd88(void);
extern kal_uint32 brom_cmdE3(void);
extern kal_uint32 brom_cmdE4(void);
extern kal_uint32 brom_cmdE5(void);
extern kal_uint32 brom_cmdE6(void);
extern kal_uint32 brom_cmdSendEpp(void);

#endif /* __BR_DACMD_H__ */
