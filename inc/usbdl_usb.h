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

#include "br_sw_types.h"

/* Optional parameter block pointed to by usbdl_state.param.
 * Flags word at +8 gates which fields are valid.  [dump] sub_FFF034AC/3382 */
#define USBDL_PARAM_F_TIMEOUT_CC   (0x002)  /* +12 valid                    */
#define USBDL_PARAM_F_QUIET        (0x004)  /* suppress log output          */
#define USBDL_PARAM_F_LOG_MSG      (0x008)  /* use msg[] as the log text    */
#define USBDL_PARAM_F_MODE         (0x010)  /* +82 supplies mode bits       */
#define USBDL_PARAM_F_FLAG81       (0x020)  /* +81 valid (COM mode)         */
#define USBDL_PARAM_F_IDS          (0x040)  /* +96/+98 device ids valid     */
#define USBDL_PARAM_F_TIMEOUT_C4   (0x080)  /* +88 valid                    */
#define USBDL_PARAM_F_TIMEOUT_C8   (0x100)  /* +92 valid                    */

/* Log text; copied as a whole (a structure assignment).  [dump] size */
typedef struct
{
   kal_char   text[64];
} usbdl_msg_t;

typedef struct
{
   kal_uint32 unk_00[2];            /* +0x00 [unknown]                      */
   kal_uint32 flags;                /* +0x08                                */
   kal_uint32 timeout_cc;           /* +0x0C                                */
   usbdl_msg_t msg;                 /* +0x10 replacement log text           */
   kal_uint8  unk_50;               /* +0x50 [unknown]                      */
   kal_uint8  byte_51;              /* +0x51 (81)                           */
   kal_uint8  mode;                 /* +0x52 (82)                           */
   kal_uint8  unk_53[5];            /* +0x53 [unknown]                      */
   kal_uint32 timeout_c4;           /* +0x58 (88)                           */
   kal_uint32 timeout_c8;           /* +0x5C (92)                           */
   kal_uint16 id_60;                /* +0x60 (96) first device id           */
   kal_uint16 id_62;                /* +0x62 (98) second device id          */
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
extern usbdl_state_t g_usbdl_state;            /* USBDL_STATE_ADDR */

extern const kal_uint8 USBDL_START_CMD[];               /* 0xFFF0B478: A0 0A 50 05, ROM data */
#define USBDL_INFO_FNS           (0xFFF0B47C)   /* two ROM function pointers */
#define USBDL_DEV_INFO           (0xFFF0B484)   /* ROM data: vendor id, string table */

/* Event log: optional ring of 64 records of 12 bytes plus a 16-bit index at
 * +768, adopted when the block at 0x70004F40 carries "USBD" "LDBG". [dump] */
extern kal_uint32 g_usbdl_evt_seq;             /* 0x700040E0 */
extern kal_uint8 *g_usbdl_evt_log;             /* 0x700040E4 */
#define USBDL_EVT_SIG_ADDR       (0x70004F40)
#define USBDL_EVT_SIG0           (0x44425355)   /* "USBD" */
#define USBDL_EVT_SIG1           (0x4742444C)   /* "LDBG" */
#define USBDL_EVT_LOG_SIZE       (772)

typedef const void *(*usbdl_info_fn)(void);

extern kal_uint32 usbdl_linkUp(void);                                 /* sub_FFF03340 */
extern kal_uint32 usbdl_linkDown(void);                               /* sub_FFF03368 */
extern void       usbdl_log_print(const kal_char *text);              /* sub_FFF03382 */
extern kal_int32  usbdl_waitStartCmd(void);                           /* sub_FFF033D2 */
extern void       usbdl_initState(void);                              /* sub_FFF034AC */
extern kal_uint32 usbdl_cableIn(void);                                /* sub_FFF0355E */
extern kal_uint32 usbdl_wdtFlag(void);                                /* sub_FFF03566 */
extern kal_uint32 usbdl_detect(void);                                 /* sub_FFF0357A */
extern kal_bool   usbdl_hostWait(void);                               /* sub_FFF035FE */
extern kal_uint32 usbdl_comModePin(void);                             /* sub_FFF0366C */
extern kal_uint8  usbdl_getComMode(void);                              /* sub_FFF0368C */
extern kal_uint32 usbdl_getDeviceIds(kal_uint16 *vid, kal_uint16 *pid); /* sub_FFF036BC */
extern kal_uint32 usbdl_evtSeq(void);                                 /* sub_FFF0377C */
extern void       usbdl_evtLog(kal_uint32 code, kal_uint32 arg);      /* sub_FFF03786 */
extern void       usbdl_evtLogInit(void);                             /* sub_FFF037C4 */
extern const void *usbdl_getDevInfo(void);                            /* sub_FFF037FC */
extern const void *usbdl_getStrTable(void);                           /* sub_FFF03800 */
extern const void *usbdl_addr20(const kal_uint8 *p);                  /* sub_FFF03802 */
extern const usbdl_info_fn *usbdl_getInfoFns(void);                   /* sub_FFF03806 */
extern void       usbdl_hookUp(void);                                 /* sub_FFF0380C (empty) */
extern void       usbdl_hookDown(void);                               /* sub_FFF0380E (empty) */
extern kal_uint32 usbdl_hostAlive(void);                              /* sub_FFF0462C */
extern void       usbdl_powerUp(void);                                /* sub_FFF04654 */
extern void       usbdl_registerAcm(kal_uint32 attach);               /* sub_FFF04666 */
extern kal_uint32 usbdl_usbStart(void);                               /* sub_FFF046FE */
extern void       usbdl_usbStop(void);                                /* sub_FFF0478E */
extern void       usbdl_poll(void);                                   /* sub_FFF047BA */
extern void       usbdl_rxReset(void);                                /* sub_FFF047C2 */
extern void       usbdl_sendByte(kal_uint32 value);                   /* sub_FFF047F4 */
extern kal_int32  usbdl_flush(void);                                  /* sub_FFF04844 */
extern kal_uint32 usbdl_rxPop(kal_uint8 *out);                        /* sub_FFF0488C */
extern kal_int32  usbdl_recvByteBlocking(void);                       /* sub_FFF048BA */
extern kal_uint32 usbdl_recvBytePoll(kal_uint8 *out);                 /* sub_FFF048E6 */

extern kal_int32 usbdl_readBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);        /* sub_FFF03638 */
extern kal_int32 usbdl_writeBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout); /* sub_FFF03652 */

/* Outside the USB code. */
extern kal_uint32 brom_uartReinit(kal_uint32 arg);                    /* sub_FFF00488 */
extern kal_uint32 brom_hwCfg20Bit2Clear(void);                        /* sub_FFF0A988 */
extern kal_uint32 brom_hwCfg20Bit3(void);                             /* sub_FFF0A99A */
extern kal_uint32 brom_hwCfg30Lo16(void);                             /* sub_FFF0A9A4 */
extern kal_uint32 brom_hwCfg38Lo16(void);                             /* sub_FFF0A9AE */
extern kal_uint32 brom_a0700Bit5Set(void);                            /* sub_FFF064D4 */
extern kal_uint32 brom_a0700NotOne(void);                             /* sub_FFF064E6 */

#endif /* __USBDL_USB_H__ */
