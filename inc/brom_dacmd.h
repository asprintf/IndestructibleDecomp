/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_dacmd.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Download-agent and security commands (src/brom_dacmd.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_DACMD_H__
#define __BROM_DACMD_H__

#include "brom_types.h"

/* Status words.  Values [dump]; meanings [guess] from where they are returned. */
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
 * brom_cmdInit.  [dump] */
#define g_brom_cert_done           (*(volatile kal_uint8 *)0x7000456D)
#define g_brom_auth_done           (*(volatile kal_uint8 *)0x7000456E)
#define g_brom_cmd88_done          (*(volatile kal_uint8 *)0x7000456F)
#define g_brom_e3_done             (*(volatile kal_uint8 *)0x70004570)
#define g_brom_e5_done             (*(volatile kal_uint8 *)0x70004571)
#define g_brom_epp_done            (*(volatile kal_uint8 *)0x70004572)

/* Download-agent blocks, after g_brom_block_count (0x70004574). */
typedef struct
{
   kal_uint32 addr;
   kal_uint32 len;
   kal_uint32 code_end;     /* addr + len - sig_len */
   kal_uint32 sig_len;
} brom_da_block_t;

#define g_brom_da_blocks           ((volatile brom_da_block_t *)0x70004578)

/* Buffers.  [dump] */
#define BROM_RESV_BUF_A            (0x70002004)
#define BROM_RESV_BUF_A_SIZE       (0x2C)
#define BROM_RESV_BUF_B            (0x70002030)
#define BROM_RESV_BUF_B_SIZE       (0x10)
#define BROM_CERT_BUF              (0x70002940)
#define BROM_AUTH_BUF              (0x70002D40)
#define BROM_E5_BUF                (0x70003640)
#define BROM_CMD88_MAGIC           (0xFFF0BD9C)   /* c4 08 11 a9 */

extern kal_uint32 brom_cmdResvBuf(void);                                         /* sub_FFF08E54, 0xDA */
extern void       brom_cmdJumpBl(void);                                          /* sub_FFF08F02 */
extern kal_uint32 brom_daCheckJump(kal_uint32 addr);                             /* sub_FFF08FA0 */
extern void       brom_cmdJumpDa(void);                                          /* sub_FFF08FEE */
extern kal_uint32 brom_daCheckArgs(kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len); /* sub_FFF09044 */
extern kal_uint32 brom_daAddBlock(kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len);  /* sub_FFF09094 */
extern void       brom_cmdSendDa(void);                                          /* sub_FFF090C8 */
extern kal_uint32 brom_cmdSendCert(void);                                        /* sub_FFF091A8 */
extern kal_uint32 brom_cmdSendAuth(void);                                        /* sub_FFF0920A */
extern void       brom_cmd88(void);                                              /* sub_FFF0926C */
extern kal_uint32 brom_cmdE3(void);                                              /* sub_FFF093B6 */
extern kal_uint32 brom_cmdE4(void);                                              /* sub_FFF0948A */
extern kal_uint32 brom_cmdE5(void);                                              /* sub_FFF094CA */
extern kal_uint32 brom_cmdE6(void);                                              /* sub_FFF0952C */
extern kal_uint32 brom_cmdSendEpp(void);                                         /* sub_FFF09570 */

#endif /* __BROM_DACMD_H__ */
