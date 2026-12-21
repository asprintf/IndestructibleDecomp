/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rom_tables_sec.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Security contexts and service/algorithm descriptor tables, fixed range
 *   groups and range tables, EPP argument tables and SEND_AGBD magic.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_secflow.h"
#include "br_range.h"
#include "br_dacmd.h"
#include "br_rsa.h"
#include "br_sha1.h"
#include "br_des.h"
#include "br_boot.h"
#include "br_mpu.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "br_timer.h"
#include "br_io.h"
#include "br_ftab.h"

/*****************************************************************************
 * Global constant variable
 *****************************************************************************/

void *const BROM_SEC_CTX_A  = (void *)0x70005248;
void *const BROM_SEC_CTX_B2 = (void *)0x70005258;
void *const BROM_SEC_CTX_B  = (void *)0x70005258;

const kal_uint32 BROM_SECSVC_TABLE[20] =
{
   (kal_uint32)brom_secNeed16,      (kal_uint32)brom_secArgInit,
   (kal_uint32)brom_imgvNeedWork,   (kal_uint32)brom_imgVerify,
   (kal_uint32)brom_hwDecrypt,      (kal_uint32)brom_hwEncrypt,
   (kal_uint32)brom_sigNeedWork,    (kal_uint32)brom_sigVerify,
   (kal_uint32)brom_cipherDecrypt,  (kal_uint32)brom_cipherEncrypt,
   (kal_uint32)brom_cipherPlainDec, (kal_uint32)brom_cipherPlainEnc,
   (kal_uint32)brom_hashJob,        (kal_uint32)brom_secNeedWork,
   (kal_uint32)brom_hashDesc,       (kal_uint32)brom_hashDigestLen,
   (kal_uint32)brom_pkDesc,         (kal_uint32)brom_cipherDesc,
   (kal_uint32)brom_cipherBlockLen, (kal_uint32)brom_secEngineKick
};

const kal_uint32 g_brom_sec_tab_b[] =
{
   0x00000100,
   (kal_uint32)brom_rsaStart,
   (kal_uint32)brom_rsaNop,
   (kal_uint32)brom_rsaUnsupported,
   (kal_uint32)brom_rsaRun
};

const kal_uint16 g_brom_rsa_one = 0x0001;

const kal_uint32 g_brom_sec_tab_a[] =
{
   0x00000014,
   (kal_uint32)brom_sha1Start,
   (kal_uint32)brom_sha1Nop,
   (kal_uint32)brom_sha1Run
};

const kal_uint32 g_brom_sec_tab_c[] =
{
   0x00000008,
   (kal_uint32)brom_desStart,
   (kal_uint32)brom_secCleanup,
   (kal_uint32)brom_secCallEnc,
   (kal_uint32)brom_secCallDec
};

const kal_uint32 g_brom_stack_top  = (kal_uint32)g_brom_mpu_table_a;
const kal_uint32 g_brom_stack_base = (kal_uint32)g_brom_e5_buf_end;

extern const brom_range_t range_tab_a[];
extern const brom_range_t range_tab_b[];
extern const brom_range_t range_tab_c[];
extern const brom_range_t range_tab_d[];
extern const brom_range_t range_tab_e[];
extern const kal_uint32 epp_uart_tbl[];
extern const kal_uint32 epp_misc_tbl[];

const brom_range_group_t g_brom_range_groups[] =
{
   { 0x00000001, range_tab_d,        0x00000001 },
   { 0x00000002, range_tab_b,        0x00000005 },
   { 0x00000004, range_tab_a,        0x00000006 },
   { 0x00000100, range_tab_c,        0x00000001 },
   { 0x00000008, &range_tab_c[1],    0x00000001 },
   { 0x00000010, &range_tab_c[2],    0x00000001 },
   { 0x00000020, range_tab_e,        0x00000001 }
};

const brom_range_t range_tab_a[] =
{
   { 0x70004764, 0x70006598 },
   { (kal_uint32)&g_brom_resv, 0x70002030 },
   { (kal_uint32)&g_brom_scratch, (kal_uint32)&g_brom_bl_param },
   { (kal_uint32)&g_brom_bl_param, 0x70002940 },
   { (kal_uint32)g_brom_e5_buf_end, (kal_uint32)g_brom_mpu_table_a },
   { (kal_uint32)g_brom_mpu_table_a, 0x70004764 }
};

const brom_range_t range_tab_c[] =
{
   { (kal_uint32)g_brom_e5_buf, (kal_uint32)g_brom_e5_buf_end },
   { (kal_uint32)g_brom_auth_buf, (kal_uint32)g_brom_e5_buf },
   { (kal_uint32)g_brom_cert_buf, (kal_uint32)g_brom_auth_buf }
};

const brom_range_t range_tab_b[] =
{
   { 0xFFF00000, 0xFFF0C0B8 },
   { 0xFFF00000, 0xFFFFFFFF },
   { BROM_SECCTL, 0xA0120000 },
   { BROM_HWSEED_A, BROM_HWSEED_B },
   { BROM_CTR_CTL, 0xA0720000 }
};

const brom_range_t range_tab_e[] =
{
   { (kal_uint32)&g_brom_resv, 0x7000D000 }
};

const brom_range_t range_tab_d[] =
{
   { 0x7000D000, 0x78000000 }
};

const kal_uint32 epp_uart_tbl[12] =
{
   (kal_uint32)bl_uartSetBaud,     (kal_uint32)bl_uartWaitTxEmpty,
   (kal_uint32)bl_timerStart,      (kal_uint32)bl_timerStop,
   (kal_uint32)bl_getTick,         (kal_uint32)bl_isTimeout,
   (kal_uint32)bl_ticksToUs,       (kal_uint32)bl_usToTicks,
   (kal_uint32)bl_ticksToMs,       (kal_uint32)bl_msToTicks,
   (kal_uint32)bl_delayUs,         (kal_uint32)bl_delayMs
};

const kal_uint32 epp_misc_tbl[12] =
{
   (kal_uint32)brom_uartReinit,    (kal_uint32)brom_ftabCall3,
   (kal_uint32)brom_uartClock,     (kal_uint32)brom_getTransport,
   (kal_uint32)brom_recvByte,      (kal_uint32)brom_sendByte,
   (kal_uint32)brom_recvWord16,    (kal_uint32)brom_sendWord16,
   (kal_uint32)brom_recvWord32,    (kal_uint32)brom_sendWord32,
   (kal_uint32)brom_ioReadBuf,     (kal_uint32)brom_ioWriteBuf
};

const kal_uint32 BROM_EPP_ARG_TABLE[2] =
{
   (kal_uint32)epp_uart_tbl,
   (kal_uint32)epp_misc_tbl
};

const kal_uint8 g_brom_agbd_magic[4] = { 0xC4, 0x08, 0x11, 0xA9 };
