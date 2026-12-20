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
#define USBDL_PARAM_F_TIMEOUT_CC   (0x002)  /* valid                        */
#define USBDL_PARAM_F_QUIET        (0x004)  /* suppress log output          */
#define USBDL_PARAM_F_LOG_MSG      (0x008)  /* use msg[] as the log text    */
#define USBDL_PARAM_F_MODE         (0x010)  /* supplies mode bits           */
#define USBDL_PARAM_F_FLAG81       (0x020)  /* valid (COM mode)             */
#define USBDL_PARAM_F_IDS          (0x040)  /* +96/+98 device ids valid     */
#define USBDL_PARAM_F_TIMEOUT_C4   (0x080)  /* valid                        */
#define USBDL_PARAM_F_TIMEOUT_C8   (0x100)  /* valid                        */

/* Log text; copied as a whole (a structure assignment). size */
typedef struct
{
   kal_char   text[64];
} usbdl_msg_t;

typedef struct
{
   kal_uint32 reserved0[2];
   kal_uint32 flags;
   kal_uint32 cable_timeout;
   usbdl_msg_t msg;                 /* replacement log text           */
   kal_uint8  reserved1;
   kal_uint8  com_mode;
   kal_uint8  mode;
   kal_uint8  reserved2[5];
   kal_uint32 boot_timeout;
   kal_uint32 wdt_timeout;
   kal_uint16 vid;                  /* USB vendor id                  */
   kal_uint16 pid;                  /* USB product id                 */
} usbdl_param_t;

/* Download state block; field meanings are inferred from use only. */
typedef struct
{
   kal_uint8  mode;                 /* bit0/1/2 select transport */
   kal_uint8  status;               /* 0..2, return of init */
   kal_uint8  link_ok;
   kal_uint8  session_active;
   kal_uint8  force_dl;
   kal_uint8  timeout_enabled;      /* 0 => wait forever             */
   kal_uint32 log_stamp;            /* time of last reminder             */
   kal_uint32 log_period;           /* ticks between reminders             */
   kal_uint32 boot_timeout;           /* ticks             */
   kal_uint32 wdt_timeout;           /* ticks, -1 = none             */
   kal_uint32 cable_timeout;           /* ticks             */
   kal_uint32 wait_start;           /* timestamp             */
   kal_uint32 wait_duration;        /* ticks             */
   kal_uint32 timeout_sel;          /* selected timeout (ms)             */
   usbdl_param_t *param;            /* optional parameters             */
} usbdl_state_t;

extern usbdl_state_t g_UsbDlState;

extern const kal_uint8 USBDL_START_CMD[];               /* A0 0A 50 05 */
extern const kal_uint32 g_usbdl_dev_info[];  /* vendor id, string table */
extern const kal_uint8 USBD_LANGID_DESC[];              /* 04 03 09 04 */

/* Event log: optional ring of 64 records of 12 bytes plus a 16-bit index at
 * +768, adopted when the block carries "USBD" "LDBG". */
extern kal_uint32 g_usbdl_evt_seq;
extern kal_uint8 *g_usbdl_evt_log;
extern const kal_uint32 g_usbdl_evt_sig[];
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
extern kal_uint32 brom_efuseNoUsbdlCable(void);
extern kal_uint32 brom_efuseComModeInv(void);
extern kal_uint32 brom_efuseGetUsbPid(void);
extern kal_uint32 brom_efuseGetUsbVid(void);
extern kal_uint32 brom_pmuIsChrDet(void);
extern kal_uint32 brom_pmuNotOne(void);

#endif /* __USBDL_USB_H__ */
