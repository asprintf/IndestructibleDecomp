/*****************************************************************************
 *
 * Filename:
 * ---------
 *   sfnor_ctrl.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Serial NOR controller (0xA0140000): command sequences and ID read.
 *
 * Source:
 * -------
 *   ROM 0xFFF031E4 .. 0xFFF0333F, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_shared_flash_drv.h"
#include "sfnor.h"

#define SFNOR_IDLE_MS            (1)

/**********************************************************
Description : Transfer mode (1: single line), set once the controller is
              idle or after 1 ms.
Input       : mode
Output      : None
Assumptions : was sub_FFF031E4 (0xFFF031E4).
***********************************************************/
void sfnorc_setMode(kal_uint32 mode)
{
   kal_uint32 v = DRV_Reg32(SFNORC_MAC_CTL);
   kal_uint32 dur;
   kal_uint32 start;

   if (1 == mode)
   {
      v = (v & ~0x10) | 0x8;
   }
   else
   {
      v |= 0x18;
   }
   dur   = bl_msToTicks(SFNOR_IDLE_MS);
   start = bl_getTick();
   while (0 == bl_isTimeout(start, dur))
   {
      if (0 != (DRV_Reg32(SFNORC_STA) & SFNORC_STA_IDLE))
      {
         break;
      }
   }
   DRV_WriteReg32(SFNORC_MAC_CTL, v);
}
/**********************************************************
Description : Start the transfer and wait for its end (no timeout).
Input       : None
Output      : None
Assumptions : was sub_FFF03226 (0xFFF03226).
***********************************************************/
void sfnorc_run(void)
{
   DRV_SetBits32(SFNORC_MAC_CTL, 0xC);
   while (0 == (DRV_Reg32(SFNORC_MAC_CTL) & 0x2))
   {
   }
   while (0 != (DRV_Reg32(SFNORC_MAC_CTL) & 0x1))
   {
   }
}
/**********************************************************
Description : Leave the transfer mode.
Input       : None
Output      : None
Assumptions : was sub_FFF0323E (0xFFF0323E).
***********************************************************/
void sfnorc_stop(void)
{
   DRV_ClearBits32(SFNORC_MAC_CTL, 0x1C);
}
/**********************************************************
Description : General transfer: copy out_len bytes into the GPRAM, run,
              copy in_len reply bytes out of it.
Input       : mode, out, in, out_len, in_len
Output      : None
Assumptions : was sub_FFF0324A (0xFFF0324A).
***********************************************************/
void sfnor_cmd(kal_uint32 mode, const kal_uint8 *out, kal_uint8 *in, kal_uint32 out_len, kal_uint32 in_len)
{
   volatile kal_uint32 *g;
   volatile kal_uint8  *r;
   kal_uint32           i;
   kal_uint32           k;
   kal_uint32           w;
   kal_uint8           *b;

   b = (kal_uint8 *)&w;
   i = 0;
   g = (volatile kal_uint32 *)SFNORC_GPRAM;

   while (i < out_len)
   {
      k = 0;
      w = 0;
      while ((i < out_len) && (k < 4))
      {
         b[k] = out[i];
         i++;
         k++;
      }
      *g = w;
      g++;
   }
   DRV_WriteReg32(SFNORC_MAC_OUTL, out_len);
   DRV_WriteReg32(SFNORC_MAC_INL, in_len);
   sfnorc_setMode(mode);
   sfnorc_run();
   sfnorc_stop();
   i = 0;
   r = (volatile kal_uint8 *)(SFNORC_GPRAM + out_len);
   for (; i < in_len; i++, r++)
   {
      *in++ = *r;
   }
}
/**********************************************************
Description : Send a command list: {mode (1 or 3), length, bytes} ... until
              another mode byte.
Input       : list (may be 0)
Output      : None
Assumptions : was sub_FFF032B2 (0xFFF032B2).  Only reached through
              0xFFF032EE, which nothing calls.
***********************************************************/
void sfnor_sendList(const kal_uint8 *list)
{
   const kal_uint8 *list_ = list;
   kal_uint32 i = 0;

   if (0 != list_)
   {
      for (;;)
      {
         if ((1 != list_[i]) && (3 != list_[i]))
         {
            break;
         }
         sfnor_cmd(list_[i], list_ + i + 2, 0, list_[i + 1], 0);
         i += list_[i + 1] + 2;
      }
   }
}
/**********************************************************
Description : Controller idle?
Input       : None
Output      : 1 idle, 0 busy
Assumptions : was sub_FFF032DE (0xFFF032DE).
***********************************************************/
kal_uint32 sfnorc_isIdle(void)
{
   if (0 != (DRV_Reg32(SFNORC_STA) & SFNORC_STA_IDLE))
   {
      return 1;
   }
   return 0;
}
/**********************************************************
Description : sfnor_sendList.  Not referenced.
Input       : list
Output      : None
Assumptions : was sub_FFF032EE (0xFFF032EE).  Not in IDA's function list.
***********************************************************/
void sfnor_sendListAlias(const kal_uint8 *list)
{
   sfnor_sendList(list);
}
/**********************************************************
Description : READ ID: three bytes.
Input       : id (out, 3 bytes)
Output      : None
Assumptions : was sub_FFF032F0 (0xFFF032F0).
***********************************************************/
void sfnor_readId(kal_uint8 *id)
{
   kal_uint8 cmd = SFNOR_CMD_READ_ID;

   sfnor_cmd(1, &cmd, id, 1, 3);
}
/**********************************************************
Description : Bit 0 of 0xA0140018.  Not referenced.
Input       : None
Output      : 0 / 1
Assumptions : was sub_FFF0330A (0xFFF0330A).  Not in IDA's function list.
***********************************************************/
kal_uint32 sfnorc_miscBit0(void)
{
   if (0 != (DRV_Reg32(SFNORC_MISC_STA) & 1))
   {
      return 1;
   }
   return 0;
}
/**********************************************************
Description : Bits 12-15 of 0xA0140018.  Not referenced.
Input       : None
Output      : the field
Assumptions : was sub_FFF0331A (0xFFF0331A).  Not in IDA's function list.
***********************************************************/
kal_uint32 sfnorc_miscField(void)
{
   return (DRV_Reg32(SFNORC_MISC_STA) << 16) >> 28;
}
/**********************************************************
Description : Pulse bit 3 of the controller register.
Input       : None
Output      : None
Assumptions : was sub_FFF03324 (0xFFF03324).
***********************************************************/
void sfnorc_kick(void)
{
   DRV_SetBits32(SFNORC_MAC_CTL, 0x8);
   DRV_ClearBits32(SFNORC_MAC_CTL, 0x8);
}
