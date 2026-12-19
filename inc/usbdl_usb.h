/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB download state (BROM SRAM globals) and routine prototypes.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __USBDL_USB_H__
#define __USBDL_USB_H__

#include "br_sw_types.h"

/* Optional parameter block pointed to by usbdl_state.param.
 * Flags word at +8 gates which fields are valid. */
#define USBDL_PARAM_F_TIMEOUT_CC   (0x002)  /* +12 valid                    */
#define USBDL_PARAM_F_QUIET        (0x004)  /* suppress log output          */
#define USBDL_PARAM_F_LOG_MSG      (0x008)  /* use msg[] as the log text    */
#define USBDL_PARAM_F_MODE         (0x010)  /* +82 supplies mode bits       */
#define USBDL_PARAM_F_FLAG81       (0x020)  /* +81 valid (COM mode)         */
#define USBDL_PARAM_F_IDS          (0x040)  /* +96/+98 device ids valid     */
#define USBDL_PARAM_F_TIMEOUT_C4   (0x080)  /* +88 valid                    */
#define USBDL_PARAM_F_TIMEOUT_C8   (0x100)  /* +92 valid                    */

/* Log text; copied as a whole (a structure assignment). size */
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

/* Download state block, fixed in SRAM at 0x700040B4. offsets;
 * field meanings marked are inferred from use only. */
typedef struct
{
   kal_uint8  mode;                 /* 0x700040B4 bit0/1/2 select transport */
   kal_uint8  status;               /* 0x700040B5 0..2, return of init */
   kal_uint8  link_ok;              /* 0x700040B6 */
   kal_uint8  session_active;       /* 0x700040B7 */
   kal_uint8  flag_b8;              /* 0x700040B8 */
   kal_uint8  timeout_enabled;      /* 0x700040B9 0 => wait forever  */
   kal_uint8  pad_ba[2];
   kal_uint32 log_stamp;            /* 0x700040BC time of last reminder  */
   kal_uint32 log_period;           /* 0x700040C0 ticks between reminders  */
   kal_uint32 timeout_c4;           /* 0x700040C4 ticks  */
   kal_uint32 timeout_c8;           /* 0x700040C8 ticks, -1 = none  */
   kal_uint32 timeout_cc;           /* 0x700040CC ticks  */
   kal_uint32 wait_start;           /* 0x700040D0 timestamp  */
   kal_uint32 wait_duration;        /* 0x700040D4 ticks  */
   kal_uint32 timeout_sel;          /* 0x700040D8 selected timeout (ms)  */
   usbdl_param_t *param;            /* 0x700040DC optional parameters  */
} usbdl_state_t;

#define USBDL_STATE_ADDR   (0x700040B4)
extern usbdl_state_t g_usbdl_state;            /* USBDL_STATE_ADDR */

extern const kal_uint8 USBDL_START_CMD[];               /* 0xFFF0B478: A0 0A 50 05, ROM data */
#define USBDL_INFO_FNS           (0xFFF0B47C)   /* two ROM function pointers */
#define USBDL_DEV_INFO           (0xFFF0B484)   /* ROM data: vendor id, string table */

/* Event log: optional ring of 64 records of 12 bytes plus a 16-bit index at
 * +768, adopted when the block at 0x70004F40 carries "USBD" "LDBG". */
extern kal_uint32 g_usbdl_evt_seq;             /* 0x700040E0 */
extern kal_uint8 *g_usbdl_evt_log;             /* 0x700040E4 */
#define USBDL_EVT_SIG_ADDR       (0x70004F40)
#define USBDL_EVT_SIG0           (0x44425355)   /* "USBD" */
#define USBDL_EVT_SIG1           (0x4742444C)   /* "LDBG" */
#define USBDL_EVT_LOG_SIZE       (772)

typedef const void *(*usbdl_info_fn)(void);

extern kal_uint32 usbdl_linkUp(void);
extern kal_uint32 usbdl_linkDown(void);
extern void       usbdl_log_print(const kal_char *text);
extern kal_int32  usbdl_waitStartCmd(void);
extern void       usbdl_initState(void);
extern kal_uint32 usbdl_cableIn(void);
extern kal_uint32 usbdl_wdtFlag(void);
extern kal_uint32 usbdl_detect(void);
extern kal_bool   usbdl_hostWait(void);
extern kal_uint32 usbdl_comModePin(void);
extern kal_uint8  usbdl_getComMode(void);
extern kal_uint32 usbdl_getDeviceIds(kal_uint16 *vid, kal_uint16 *pid);
extern kal_uint32 usbdl_evtSeq(void);
extern void       usbdl_evtLog(kal_uint32 code, kal_uint32 arg);
extern void       usbdl_evtLogInit(void);
extern const void *usbdl_getDevInfo(void);
extern const void *usbdl_getStrTable(void);
extern const usbdl_info_fn *usbdl_getInfoFns(void);
extern void       usbdl_hookUp(void);
extern void       usbdl_hookDown(void);
extern kal_uint32 usbdl_hostAlive(void);
extern void       usbdl_powerUp(void);
extern void       usbdl_registerAcm(kal_uint32 attach);
extern kal_uint32 usbdl_usbStart(void);
extern void       usbdl_usbStop(void);
extern void       usbdl_poll(void);
extern void       usbdl_rxReset(void);
extern void       usbdl_sendByte(kal_uint32 value);
extern kal_int32  usbdl_flush(void);
extern kal_uint32 usbdl_rxPop(kal_uint8 *out);
extern kal_int32  usbdl_recvByteBlocking(void);
extern kal_uint32 usbdl_recvBytePoll(kal_uint8 *out);

extern kal_int32 usbdl_readBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);
extern kal_int32 usbdl_writeBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);

/* Outside the USB code. */
extern kal_uint32 brom_uartReinit(kal_uint32 arg);
extern kal_uint32 brom_hwCfg20Bit2Clear(void);
extern kal_uint32 brom_hwCfg20Bit3(void);
extern kal_uint32 brom_hwCfg30Lo16(void);
extern kal_uint32 brom_hwCfg38Lo16(void);
extern kal_uint32 brom_a0700Bit5Set(void);
extern kal_uint32 brom_a0700NotOne(void);

#endif /* __USBDL_USB_H__ */
