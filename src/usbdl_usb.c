/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB download: detection, start handshake, link up/down, event log,
 *   and the byte layer on top of the CDC-ACM bulk endpoints.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_io.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* Global variables, placed at 0x700040E0 in SRAM */
kal_uint32  g_usbdl_evt_seq;                   /* 0x700040E0 */
kal_uint8  *g_usbdl_evt_log;                   /* 0x700040E4 */

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern void  bl_watchdogKick(void);

/*****************************************************************************
 * Code
 *****************************************************************************/

/************************************************************
	USBDL link up / down and UART log helpers
*************************************************************/

/* bring USB link up once; UART back to 115200, power controller */
kal_uint32 usbdl_linkUp(void)
{
	kal_uint32 r;

	if (0 != g_UsbDlState.session_active)
	{
		return g_UsbDlState.session_active;
	}

	r = brom_uartReinit(1);

	if (r >= 0xFF)
	{
		brom_logError((kal_uint16)r, 0);
	}

	usbdl_powerUp();
	g_UsbDlState.session_active = 1;
	return 1;
}

/* take USB link down and restore UART */
kal_uint32 usbdl_linkDown(void)
{
	kal_uint8 active = g_UsbDlState.session_active;

	if (0 != active)
	{
		usbdl_usbStop();
		brom_uartReinit(0);
		active = 0;
		g_UsbDlState.session_active = active;
	}

	return active;
}

/* print a NUL-terminated log line on UART with "\n\r"
 *   USBDL_PARAM_F_QUIET   : print nothing
 *   USBDL_PARAM_F_LOG_MSG : print param->msg instead if msg[0] != 0 */
void usbdl_log_print(const kal_char *text)
{
	usbdl_msg_t buf;
	usbdl_param_t *param = g_UsbDlState.param;

	if (0 != param)
	{
		if (0 != (param->flags & USBDL_PARAM_F_QUIET))
		{
			return;
		}

		if ((0 != (param->flags & USBDL_PARAM_F_LOG_MSG)) && (0 != param->msg.text[0]))
		{
			buf = param->msg;
			buf.text[63] = 0;
			text = buf.text;
		}
	}

	while (0 != *text)
	{
		bl_uartPutChar((kal_uint8)*text);
		text++;
	}

	bl_uartPutChar(10);
	bl_uartPutChar(13);
}

/************************************************************
	USBDL handshake, state init and detection functions
*************************************************************/

/* wait for start command A0 0A 50 05; reply ~byte on match, byte+1 otherwise
 * kicks watchdog every 10 s; time stamp 20 brackets wait */
kal_int32 usbdl_waitStartCmd(void)
{
	kal_uint8  byte;
	kal_uint32 idx = 0;
	kal_int32  ok  = 0;
	kal_uint32 start;
	kal_uint32 duration;
	kal_uint32 kick_stamp;
	kal_uint32 kick_period;

	bl_timeStampMark(20, 0);
	start       = g_UsbDlState.wait_start;
	duration    = g_UsbDlState.wait_duration;
	kick_stamp  = bl_getTick();
	kick_period = bl_msToTicks(10000);
	usbdl_rxReset();

	while ((0 == g_UsbDlState.timeout_enabled) || (KAL_FALSE == bl_isTimeout(start, duration)))
	{
		if (1 == usbdl_recvBytePoll(&byte))
		{
			if (USBDL_START_CMD[idx] == byte)
			{
				usbdl_sendByte((kal_uint8)~byte);
				usbdl_flush();
				idx = (kal_uint8)(idx + 1);

				if (4 == idx)
				{
					ok = 1;
					goto done;
				}
			}
			else
			{
				usbdl_sendByte((kal_uint8)(byte + 1));
				usbdl_flush();
				idx = 0;
			}
		}

		if (bl_isTimeout(kick_stamp, kick_period))
		{
			bl_watchdogKick();
			kick_stamp = bl_getTick();
		}

		if (bl_isTimeout(g_UsbDlState.log_stamp, g_UsbDlState.log_period))
		{
			usbdl_log_print("[USBDL] Waiting for start cmd over 1 min ...");
			g_UsbDlState.log_stamp = bl_getTick();
		}
	}

	usbdl_linkDown();
	brom_selectTransport(0);

done:
	bl_timeStampMark(20, 1);
	bl_timeStampSetInfo(20, ok, g_UsbDlState.timeout_sel, 0);
	return ok;
}

/* initialise download state from record 7, RGU RETN_DAT0 (0xA0030814) and bootcfg */
void usbdl_initState(void)
{
	usbdl_param_t *param;
	kal_uint32 secs;

	memset((void *)&g_UsbDlState, 0, 0x2C);
	param = (usbdl_param_t *)brom_bootImgRecord(7);
	g_UsbDlState.mode = 7;

	if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_MODE)))
	{
		g_UsbDlState.mode = (kal_uint8)(param->mode | 2);
	}
	else if (0 != brom_hwCfg20Bit2Clear())
	{
		g_UsbDlState.mode &= ~4;
	}

	g_UsbDlState.log_period      = bl_msToTicks(60000);
	g_UsbDlState.timeout_enabled = 1;
	g_UsbDlState.timeout_c4      = 40000;
	g_UsbDlState.timeout_c8      = 40000;
	g_UsbDlState.timeout_cc      = 40000;

	if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_C4)))
	{
		g_UsbDlState.timeout_c4 = param->timeout_c4;
	}

	secs = DRV_Reg32(RGU_RETN_DAT0) & 0xFF;

	if (0 != secs)
	{
		if (secs >= 0xFF)
		{
			g_UsbDlState.timeout_c8 = 0xFFFFFFFF;
		}
		else
		{
			g_UsbDlState.timeout_c8 = secs * 1000;
		}
	}
	else if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_C8)))
	{
		g_UsbDlState.timeout_c8 = param->timeout_c8;
	}

	if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_CC)))
	{
		g_UsbDlState.timeout_cc = param->timeout_cc;
	}

	if (3 == g_brom_bootcfg)
	{
		g_UsbDlState.flag_b8 = 1;
	}

	g_UsbDlState.param      = param;
	g_UsbDlState.log_stamp  = bl_getTick();
	g_UsbDlState.wait_start = g_UsbDlState.log_stamp;
}

/* detection source "cable" (mode bit 2) */
kal_uint32 usbdl_cableIn(void)
{
	return brom_a0700Bit5Set();
}

/* detection source for mode bit 1: RGU RETN_FLAG (0xA0030800) BY_FLAG_EN set, TYPE_MASK clear */
kal_uint32 usbdl_wdtFlag(void)
{
	kal_uint32 v = DRV_Reg32(RGU_RETN_FLAG);

	if ((0 != (v & 4)) && (0 == (v & 2)))
	{
		return 1;
	}

	return 0;
}

/* decide whether to enter USB download and wait for host configuration
 * return: 0 = not tried, 1 = connected, 2 = no host */
kal_uint32 usbdl_detect(void)
{
	kal_uint32 r;

	usbdl_initState();

	if ((0 != (g_UsbDlState.mode & 1)) && (0 != g_UsbDlState.flag_b8))
	{
		usbdl_linkUp();
		g_UsbDlState.timeout_sel = g_UsbDlState.timeout_c4;
	}
	else if ((0 != (g_UsbDlState.mode & 2)) && (0 != usbdl_wdtFlag()))
	{
		usbdl_linkUp();
		g_UsbDlState.timeout_sel = g_UsbDlState.timeout_c8;
	}
	else if (0 != (g_UsbDlState.mode & 4))
	{
		g_UsbDlState.timeout_sel = g_UsbDlState.timeout_cc;

		if ((0 == usbdl_cableIn()) || (0 != brom_a0700NotOne()))
		{
			goto down;
		}

		usbdl_linkUp();
	}
	else
	{
		goto done;
	}

	if (0xFFFFFFFF == g_UsbDlState.timeout_sel)
	{
		g_UsbDlState.timeout_enabled = 0;
	}

	g_UsbDlState.wait_duration = bl_msToTicks(g_UsbDlState.timeout_sel);
	r = usbdl_usbStart();
	g_UsbDlState.link_ok = (kal_uint8)r;

	if (0 != r)                                   /* the whole word is tested, not the stored byte */
	{
		/* FAKE MATCH: the ROM places the success path after the shared
		   return and branches back to it */
		goto linked;
	}

	g_UsbDlState.status = 2;
down:
	usbdl_linkDown();
done:
	return g_UsbDlState.status;

linked:
	brom_selectTransport(1);
	g_UsbDlState.status = 1;
	goto done;
}

/* poll while waiting for host; remind on UART once per log period */
kal_bool usbdl_hostWait(void)
{
	if (bl_isTimeout(g_UsbDlState.log_stamp, g_UsbDlState.log_period))
	{
		usbdl_log_print("[USBDL] Waiting for host's response over 1 min ...");
		g_UsbDlState.log_stamp = bl_getTick();
	}

	if (0 == g_UsbDlState.timeout_enabled)
	{
		return KAL_TRUE;
	}

	if (KAL_FALSE == bl_isTimeout(g_UsbDlState.wait_start, g_UsbDlState.wait_duration))
	{
		return KAL_TRUE;
	}

	return KAL_FALSE;
}

/************************************************************
	USBDL transport I/O and descriptor config functions
*************************************************************/

/* read count bytes from USB host (blocking); installed as g_brom_io.read */
kal_int32 usbdl_readBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout)
{
	kal_uint32 i;

	(void)timeout;

	for (i = 0; i < count; i++)
	{
		buf[i] = (kal_uint8)usbdl_recvByteBlocking();
	}

	return 0;
}

/* queue count bytes to USB host; caller flushes; installed as g_brom_io.write */
kal_int32 usbdl_writeBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout)
{
	kal_uint32 i;

	(void)timeout;

	for (i = 0; i < count; i++)
	{
		usbdl_sendByte(buf[i]);
	}

	return 0;
}

/* read 0xA0010224 bit 6, inverted when 0xA01C0020 bit 3 is set */
kal_uint32 usbdl_comModePin(void)
{
	kal_uint32 v = (DRV_Reg16(CONFIG_HW_MISC_224) >> 6) & 1;

	if (0 != brom_hwCfg20Bit3())
	{
		v = (0 == v) ? 1 : 0;
	}

	return v;
}

/* get COM mode (0 or 1) from parameter block flag 0x20 or usbdl_comModePin */
kal_uint8 usbdl_getComMode(void)
{
	kal_uint8 mode = 0;
	usbdl_param_t *param = g_UsbDlState.param;

	if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_FLAG81)))
	{
		mode = param->byte_51;
	}
	else if (0 != usbdl_comModePin())
	{
		mode = 1;
	}

	if ((0 != mode) && (1 != mode))
	{
		mode = 0;
	}

	return mode;
}

/* get USB VID/PID from parameter block (flag 0x40) or 0xA01C0038/30 */
kal_uint32 usbdl_getDeviceIds(kal_uint16 *vid, kal_uint16 *pid)
{
	kal_uint32 a;
	kal_uint32 b;
	usbdl_param_t *param = g_UsbDlState.param;

	if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_IDS)))
	{
		a = param->id_60;
		b = param->id_62;
	}
	else
	{
		a = brom_hwCfg38Lo16();
		b = brom_hwCfg30Lo16();

		if ((0 == a) || (0 == b))
		{
			return 0;
		}
	}

	*vid = (kal_uint16)a;
	*pid = (kal_uint16)b;
	return 1;
}

/************************************************************
	USBDL event log functions
*************************************************************/

/* return next event sequence number and increment */
kal_uint32 usbdl_evtSeq(void)
{
	return g_usbdl_evt_seq++;
}

/* append record (code, seq, arg) to 64-entry ring event log */
void usbdl_evtLog(kal_uint32 code, kal_uint32 arg)
{
	kal_uint16 idx;

	if (0 == g_usbdl_evt_log)
	{
		return;
	}

	idx  = *(kal_uint16 *)(g_usbdl_evt_log + 768);
	g_usbdl_evt_log[12 * (idx & 0x3F)] = (kal_uint8)code;
	*(kal_uint32 *)(g_usbdl_evt_log + 12 * (idx & 0x3F) + 4) = usbdl_evtSeq();
	*(kal_uint32 *)(g_usbdl_evt_log + 12 * (idx & 0x3F) + 8) = arg;
	idx = (kal_uint16)(idx + 1);

	if (64 == idx)
	{
		idx = 0;
	}

	*(kal_uint16 *)(g_usbdl_evt_log + 768) = idx;
}

/* adopt and clear event log buffer when "USBD""LDBG" signature matches */
void usbdl_evtLogInit(void)
{
	const kal_uint32 *sig = (const kal_uint32 *)USBDL_EVT_SIG_ADDR;
	kal_uint8 *buf = (kal_uint8 *)sig[2];

	if ((0 != buf) && (sig[0] == USBDL_EVT_SIG0) && (sig[1] == USBDL_EVT_SIG1))
	{
		g_usbdl_evt_log = buf;
		__rt_memclr_w(buf, USBDL_EVT_LOG_SIZE);
	}
}
