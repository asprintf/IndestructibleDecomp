/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seccfg.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Security configuration: read-only configuration bits (BROM_SECCFG_A,
 *   BROM_SECCFG_B), the control word and key registers at BROM_SECCTL, the
 *   reboot path behind function-table entry 7, size checks and small table
 *   accessors of the crypto engines.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_mpu.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_boot.h"

/*****************************************************************************
 * Structure definitions
 *****************************************************************************/

typedef void (*brom_ft7_fn)(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg);

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Mark the reboot flag and reboot.
Input       : unused -- ignored
Output      : None
***********************************************************/
void brom_reboot(kal_uint32 unused)
{
   g_brom_reboot_flag = 1;
   brom_rebootWait(unused);
}
/**********************************************************
Description : Clear the reboot flag and JTAG SW control bit 8 (the opposite of
              brom_reboot).
Input       : None
Output      : None
***********************************************************/
void brom_rebootCancel(void)
{
   g_brom_reboot_flag = 0;
   brom_secJtagSwConOff();
}
/**********************************************************
Description : Set bit 9 of BROM_SECCTL through brom_secCtlBit9b.
Input       : None
Output      : None
***********************************************************/
void brom_secCtlBit9c(void)
{
   brom_secCtlBit9b();
}
/**********************************************************
Description : The reboot flag set by brom_reboot.
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_rebootFlag(void)
{
   return g_brom_reboot_flag;
}
/**********************************************************
Description : Function table entry 7: decide whether to reboot after a
              boot attempt, and do it.
Input       : rec -- boot image record (state and status bytes);
              dev -- device record; cfg -- configuration block (flags word)
Output      : None (returns only when no reboot is needed, or when the
              reboot wait ends)
***********************************************************/
void brom_ftRebootCheck(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg)
{
   kal_uint32 zero;
   kal_uint32 sbc;
   kal_uint32 hard = 0;
   kal_uint32 bit5;
   kal_uint8 *param;
   kal_uint32 flags;
   kal_bool   active;

   sbc   = brom_scSbc();
   zero  = brom_secZero();
   bit5  = brom_scImgEnc();
   param = g_brom_sec_param;

   if ((0 != param) && (0 != ((flags = *(volatile kal_uint32 *)(param + 0x40)) & 4)))
   {
      if (0 != (flags & 0x10))
      {
         hard = 1;
      }

      goto reboot;
   }

   if (0 != sbc)
   {
      goto check;
   }

   if (0 == (bit5 | zero))
   {
      if (0 != rec)
      {
         switch (rec[13])
         {
            case 0:
               break;
            case 1:
               return;
            case 2:
               break;
            case 3:
               if (*(volatile const kal_uint16 *)(rec + 14) < 0xFF)
               {
                  return;
               }
               break;
            case 4:
               if ((0 != dev) && ((0 != dev[8]) || (0 != dev[9])))
               {
                  goto check;
               }
               break;
            default:
               break;
         }
      }

      hard = 1;
      goto reboot;
   }

check:
   if ((0 == rec) || (rec[13] < 4) || (*(volatile const kal_uint16 *)(rec + 14) >= 0xFF) || (0 == cfg))
   {
      return;
   }

   flags = *(volatile const kal_uint32 *)(cfg + 8);

   if (0 == (flags & 1))
   {
      return;
   }

   if (0 != (flags & 2))
   {
      hard = 1;
   }

reboot:
   bl_timeStampMark(1, 1);
   active = brom_mpuIsActive();

   if (active)
   {
      brom_mpuStop();
   }

   brom_reboot(hard);

   if (active)
   {
      brom_mpuStart();
   }
}
/**********************************************************
Description : Call entry 7 of the function table (brom_ftRebootCheck by
              default) with the three arguments.
Input       : rec, dev, cfg -- passed on
Output      : None
***********************************************************/
void brom_ftabCall7(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg)
{
   ((brom_ft7_fn)g_brom_func_table->fn2_7[7 - 2])(rec, dev, cfg);
}
