/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_boot.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot logic after brom_main: prelude, image check, failure path, the
 *   hand-over block for the next stage and the jump to it.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_BOOT_H__
#define __BR_BOOT_H__

#include "br_sw_types.h"
#include "br_bl_param.h"

/* Hand-over block passed to the next stage (address in r4, size in r5 at the
 * jump, see brom_reset_tail).  Only the fields written here are named. */
#define BROM_HANDOFF_ADDR        (0x70002040)
#define BROM_HANDOFF_SIZE        (0x8F4)
#define BROM_HANDOFF_FLAGS_OFS   (0x8A8)
#define BROM_HANDOFF_COPY_OFS    (0x8AC)    /* 16 bytes copied from 0x70004548 */
#define BROM_HANDOFF_WORDS_OFS   (0x8BC)    /* 6 words, see brom_prepareHandoff */
#define BROM_HANDOFF_TABLES_OFS  (0x8C0)    /* ROM table pointers, see brom_handoffTables */
#define g_brom_handoff_flags     (g_brom_bl_param.flags)   /* BROM_HANDOFF_ADDR + BROM_HANDOFF_FLAGS_OFS */
#define BROM_HANDOFF_F_IMAGE     (0x01)     /* image found (set by brom_bootLoadImage) */
#define BROM_HANDOFF_F_USBDL     (0x02)     /* start command received, entering the command loop */
#define BROM_HANDOFF_F_RETRY     (0x04)     /* this boot is a retry               */
#define BROM_HANDOFF_F_SEC8      (0x08)     /* set by brom_imgVerifyAll after security checks, meaning [unknown] */
#define BROM_HANDOFF_F_NO_START  (0x10)     /* start command not received         */

/* SRAM block kept across resets while its first word is the signature
 * "RESV", then a scratch block cleared at every boot.  The ROM takes their
 * sizes as differences of the boundary addresses (linker-style symbols).
 * addresses, names */
#define BROM_RESV_SIG            (0x56534552)   /* "RESV" */
extern kal_uint32 g_brom_resv[];               /* 0x70002000 */
extern kal_uint8  g_brom_scratch[];            /* 0x70002030: end of g_brom_resv */
extern kal_uint8  g_brom_scratch_end[];        /* 0x70002040 */

/* Function table in .data (0x70004060, 8 entries); the ROM word 0xFFF0B4E8
 * points to it.  Entry 1 is brom_jump. */
typedef void (*brom_jump_fn)(kal_uint32 entry, kal_uint32 arg);
typedef struct
{
   void         *fn0;
   brom_jump_fn  jump;              /* brom_jump */
   void         *fn2_7[6];          /* 0xFFF004C4, 0xFFF00558, 0xFFF004E0, 0xFFF00554, 0xFFF03FE6, 0xFFF063C2 */
} brom_func_table_t;
#define BROM_FUNC_TABLE_PTR      (0xFFF0B4E8)   /* ROM word: address of the table */
extern brom_func_table_t *const g_brom_func_table;          /* BROM_FUNC_TABLE_PTR */

/* SRAM variables used by the boot logic. addresses, names */
extern kal_uint8 g_brom_bootcfg;               /* 0x70004544: brom_getBootCfg result */
extern kal_uint16 g_brom_boot_mode;            /* 0x7000467C: bit 0: skip UART, bit 1: skip USB */
extern kal_uint32 g_brom_uart1_sig[];          /* 0x700064CC: "UART" "1_EN": keep log */
/* The two words one by one: br_boot.c loads each address separately. */
extern kal_uint32 g_brom_uart1_sig0;           /* 0x700064CC: "UART" */
extern kal_uint32 g_brom_uart1_sig1;           /* 0x700064D0: "1_EN" */
#define BROM_SIG_UART            (0x54524155)   /* "UART" */
#define BROM_SIG_1_EN            (0x4E455F31)   /* "1_EN" */

extern void brom_sramInit(void);
extern void brom_jumpViaTable(kal_uint32 entry, kal_uint32 arg);
extern void brom_logTime(void);
extern void brom_logImageInfo(void);
extern void brom_logUsbInfo(void);
extern void brom_logSummary(void);
extern void brom_protectionOff(void);
extern void brom_bootFail(kal_int32 print);
extern void brom_bootCheck(kal_uint32 *entry_ptr);
extern void brom_bootPreludeHook(void);
extern void brom_bootPrelude(void);
extern void brom_bootMain(void);
extern void brom_prepareHandoff(kal_uint32 *addr_ptr, kal_uint32 *size_ptr);
extern void brom_jump(kal_uint32 entry, kal_uint32 arg);

/* External ROM symbols*/
extern void       brom_reset_tail(kal_uint32 entry, kal_uint32 r4, kal_uint32 r5); /* 0xFFF000E4, src/bl_BOOTARM.S */
/* brom_commandLoop: see br_cmd.h */
extern kal_int32  usbdl_waitStartCmd(void);
extern void       bl_timeStampConvert(void);
extern kal_uint32 usbdl_comModePin(void);
extern kal_uint32 usbdl_detect(void);
extern kal_uint32 brom_a0710WaitLong(void);
extern void       brom_secBootInit(void);
extern void       brom_secBootHook(void);
extern void       brom_handoffTables(void);

#endif /* __BR_BOOT_H__ */
