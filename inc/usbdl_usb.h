/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB download state (BROM SRAM globals) and routine prototypes.
 *
 * Source:
 * -------
 *   SRAM block at 0x700040B4, ROM 0xFFF03382 .. 0xFFF048BA
 *   File name: [guess]
 *   Layout: [dump] offsets, [guess] field meanings
 *
 *============================================================================
 ****************************************************************************/
#ifndef __USBDL_USB_H__
#define __USBDL_USB_H__

#include "brom_types.h"

/* Optional parameter block pointed to by usbdl_state.param.
 * Flags word at +8 gates which fields are valid.  [dump] sub_FFF034AC/3382 */
#define USBDL_PARAM_F_TIMEOUT_CC   (0x002)  /* +12 valid                    */
#define USBDL_PARAM_F_QUIET        (0x004)  /* suppress log output          */
#define USBDL_PARAM_F_LOG_MSG      (0x008)  /* use msg[] as the log text    */
#define USBDL_PARAM_F_MODE         (0x010)  /* +82 supplies mode bits       */
#define USBDL_PARAM_F_FLAG81       (0x020)  /* +81 valid                    */
#define USBDL_PARAM_F_TIMEOUT_C4   (0x080)  /* +88 valid                    */
#define USBDL_PARAM_F_TIMEOUT_C8   (0x100)  /* +92 valid                    */

typedef struct
{
   kal_uint32 unk_00[2];            /* +0x00 [unknown]                      */
   kal_uint32 flags;                /* +0x08                                */
   kal_uint32 timeout_cc;           /* +0x0C                                */
   kal_char   msg[64];              /* +0x10 replacement log text           */
   kal_uint8  unk_50;               /* +0x50 [unknown]                      */
   kal_uint8  byte_51;              /* +0x51 (81)                           */
   kal_uint8  mode;                 /* +0x52 (82)                           */
   kal_uint8  unk_53[5];            /* +0x53 [unknown]                      */
   kal_uint32 timeout_c4;           /* +0x58 (88)                           */
   kal_uint32 timeout_c8;           /* +0x5C (92)                           */
} usbdl_param_t;

/* Download state block, fixed in SRAM at 0x700040B4.  [dump] offsets;
 * field meanings marked [guess] are inferred from use only. */
typedef struct
{
   kal_uint8  mode;                 /* 0x700040B4 bit0/1/2 select transport [guess] */
   kal_uint8  status;               /* 0x700040B5 0..2, return of init      [guess] */
   kal_uint8  link_ok;              /* 0x700040B6                           [guess] */
   kal_uint8  session_active;       /* 0x700040B7                           [guess] */
   kal_uint8  flag_b8;              /* 0x700040B8                           [guess] */
   kal_uint8  timeout_enabled;      /* 0x700040B9 0 => wait forever         [dump]  */
   kal_uint8  pad_ba[2];
   kal_uint32 log_stamp;            /* 0x700040BC time of last reminder     [dump]  */
   kal_uint32 log_period;           /* 0x700040C0 ticks between reminders   [dump]  */
   kal_uint32 timeout_c4;           /* 0x700040C4 ticks                     [dump]  */
   kal_uint32 timeout_c8;           /* 0x700040C8 ticks, -1 = none          [dump]  */
   kal_uint32 timeout_cc;           /* 0x700040CC ticks                     [dump]  */
   kal_uint32 wait_start;           /* 0x700040D0 timestamp                 [dump]  */
   kal_uint32 wait_duration;        /* 0x700040D4 ticks                     [dump]  */
   kal_uint32 timeout_sel;          /* 0x700040D8 selected timeout (ms)     [dump]  */
   usbdl_param_t *param;            /* 0x700040DC optional parameters       [dump]  */
} usbdl_state_t;

#define USBDL_STATE_ADDR   (0x700040B4)
#define g_usbdl_state      (*(volatile usbdl_state_t *)USBDL_STATE_ADDR)

extern void     usbdl_log_print(const kal_char *text);       /* sub_FFF03382 */
extern kal_bool usbdl_hostWait(void);                        /* sub_FFF035FE */
extern void     usbdl_poll(void);                            /* sub_FFF047BA */
extern void     sub_FFF04314(void);                          /* USB event poll, ROM */

/* Not reconstructed yet: provided by the ROM itself (tests/rom_syms.ld). */
extern kal_int32 usbdl_recvByteBlocking(void);                        /* sub_FFF048BA */
extern kal_int32 usbdl_sendByte(kal_int32 value);                     /* sub_FFF047F4 */

extern kal_int32 usbdl_readBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);        /* sub_FFF03638 */
extern kal_int32 usbdl_writeBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout); /* sub_FFF03652 */

#endif /* __USBDL_USB_H__ */
