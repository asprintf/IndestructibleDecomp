/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seccfg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security configuration: read-only configuration bits (0xA01C0060,
 *   0xA01C0130), the control word and key registers at 0xA0110000, the
 *   reboot path behind function-table entry 7, size checks and small table
 *   accessors of the crypto engines.
 *
 * Source:
 * -------
 *   ROM 0xFFF06398 .. 0xFFF0648F, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

typedef void (*brom_ft7_fn)(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg);

/**********************************************************
Description : Mark the reboot flag and reboot.
Input       : unused -- the ROM ignores it
Output      : None
Assumptions : was sub_FFF06398 (0xFFF06398).
***********************************************************/
void brom_reboot(kal_uint32 unused)
{
   g_brom_reboot_flag = 1;
   brom_rebootWait(unused);
}
/**********************************************************
Description : Clear the reboot flag and control bit 8 (the opposite of
              brom_reboot).
Input       : None
Output      : None
Assumptions : was sub_FFF063A6 (0xFFF063A6).  Not called in this ROM.
***********************************************************/
void brom_rebootCancel(void)
{
   g_brom_reboot_flag = 0;
   brom_secCtlBit8Off();
}
/**********************************************************
Description : Set bit 9 of BROM_SECCTL through brom_secCtlBit9b.
Input       : None
Output      : None
Assumptions : was sub_FFF063B4 (0xFFF063B4).
***********************************************************/
void brom_secCtlBit9c(void)
{
   brom_secCtlBit9b();
}
/**********************************************************
Description : The reboot flag set by brom_reboot.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF063BC (0xFFF063BC).
***********************************************************/
kal_uint32 brom_rebootFlag(void)
{
   return g_brom_reboot_flag;
}
/**********************************************************
Description : Function table entry 7: decide whether to reboot after a
              boot attempt, and do it.
Input       : rec -- boot image record (state +13, status +14);
              dev -- device record (bytes +8, +9); cfg -- flags word +8
Output      : None (returns only when no reboot is needed, or when the
              reboot wait ends)
Assumptions : was sub_FFF063C2 (0xFFF063C2).  With parameter flag 0x4 the
              reboot always happens.  When SBC, brom_secZero and bit 5 are
              all off, the image state decides (0, 2, >= 5: reboot; 1: no;
              3: reboot unless the status is below 0xFF; 4: reboot unless
              the device has byte +8 or +9 set, then as below).  Otherwise a
              loaded image (state >= 4, status below 0xFF) reboots when cfg
              flag 0x1 is set.  The argument passed to brom_reboot (1 for
              flag 0x10 / state cases / cfg flag 0x2) is ignored.  Around
              the reboot the protection unit is stopped and restarted.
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
   bit5  = brom_scBit5();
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
Assumptions : was sub_FFF06476 (0xFFF06476).
***********************************************************/
void brom_ftabCall7(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg)
{
   ((brom_ft7_fn)g_brom_func_table->fn2_7[7 - 2])(rec, dev, cfg);
}
