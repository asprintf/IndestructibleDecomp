/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_hwcfg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Configuration register readers.  Bit 7 of 0xA01C0120 switches the
 *   memory protection wrappers off (see brom_mpu.c); the boot configuration
 *   field at 0xA0110000 is checked by the boot prelude.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A9D0, 0xFFF0A9DA, 0xFFF0A9EC, 0xFFF0A940, 0xFFF0A94C, 0xFFF0A956,
 *       0xFFF06616, 0xFFF08890, 0xFFF088F4
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "bl_time_stamp_util.h"
#include "brom_log.h"
#include "brom_hwcfg.h"

/**********************************************************
Description : Bit 7 of the configuration register 0xA01C0120.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A9D0 (0xFFF0A9D0).  When 1, every protection
              wrapper in brom_mpu.c returns without doing anything.
***********************************************************/
kal_uint32 brom_hwCfgBit7(void)
{
   return (DRV_Reg32(BROM_HWCFG_120) >> 7) & 1;
}

/**********************************************************
Description : Bit 8 of the configuration register 0xA01C0120.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A9DA (0xFFF0A9DA).  Callers at 0xFFF09F6C and
              0xFFF0A580, not analysed yet.
***********************************************************/
kal_uint32 brom_hwCfgBit8(void)
{
   return (DRV_Reg32(BROM_HWCFG_120) >> 8) & 1;
}

/**********************************************************
Description : Read the 4-bit boot configuration field.
Input       : raw_ptr -- receives the raw field (0..15)
Output      : 1, 2 or 3 for raw 1, 2, 3; BROM_BOOTCFG_7 (4) for raw 7;
              BROM_BOOTCFG_INVALID (0xFF) otherwise
Assumptions : was sub_FFF0A9EC (0xFFF0A9EC).
***********************************************************/
kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr)
{
   kal_uint32 raw;

   raw = DRV_Reg32(BROM_BOOTCFG) & 0xF;
   *raw_ptr = raw;

   switch (raw)
   {
      case 1:
         return 1;
      case 2:
         return 2;
      case 3:
         return 3;
      case 7:
         return BROM_BOOTCFG_7;
      default:
         return BROM_BOOTCFG_INVALID;
   }
}

/**********************************************************
Description : Set the request bit (bit 2) of 0xA01C0000.
Input       : None
Output      : None
Assumptions : was sub_FFF0A940 (0xFFF0A940).
***********************************************************/
void brom_hwCfgRequest(void)
{
   DRV_WriteReg32(BROM_HWCFG_BASE, DRV_Reg32(BROM_HWCFG_BASE) | 4);
}

/**********************************************************
Description : Ready bit (bit 0) of 0xA01C0000.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A94C (0xFFF0A94C).
***********************************************************/
kal_uint32 brom_hwCfgReady(void)
{
   return DRV_Reg32(BROM_HWCFG_BASE) & 1;
}

/**********************************************************
Description : Bit 5 of 0xA01C0020.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0A956 (0xFFF0A956).
***********************************************************/
kal_uint32 brom_hwCfgBit5(void)
{
   return (DRV_Reg32(BROM_HWCFG_020) >> 5) & 1;
}

/**********************************************************
Description : Bit 10 of 0xA01C0130.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF06616 (0xFFF06616).  When it is 0, an invalid boot
              configuration halts the boot (brom_bootPrelude).
***********************************************************/
kal_uint32 brom_hwCfg130Bit10(void)
{
   return (DRV_Reg32(BROM_HWCFG_130) >> 10) & 1;
}

/**********************************************************
Description : Wait for the ready bit of 0xA01C0000.  Every 100 us without
              it, set the request bit again and log the register.
Input       : us -- time limit in microseconds
Output      : 1 when ready, 0 on timeout
Assumptions : was sub_FFF08890 (0xFFF08890).
***********************************************************/
kal_uint32 brom_waitHwReady(kal_uint32 us)
{
   kal_uint32 limit      = bl_usToTicks(us);
   kal_uint32 start      = bl_getTick();
   kal_uint32 period     = bl_usToTicks(100);
   kal_uint32 last_retry = bl_getTick();

   while ((0 == brom_hwCfgReady()) && (KAL_FALSE == bl_isTimeout(start, limit)))
   {
      if (KAL_FALSE != bl_isTimeout(last_retry, period))
      {
         brom_hwCfgRequest();
         brom_logError(BROM_ERR_READY_POLL, DRV_Reg32(BROM_HWCFG_BASE) & 0xFFFF);
         last_retry = bl_getTick();
      }
   }

   if (0 != brom_hwCfgReady())
   {
      return 1;
   }

   return 0;
}

/**********************************************************
Description : Read the boot configuration after waiting up to 1000 us for
              the ready bit (logs BROM_ERR_BOOTCFG_WAIT if it never came).
Input       : raw_ptr -- receives the raw field
Output      : as brom_getBootCfg
Assumptions : was sub_FFF088F4 (0xFFF088F4).
***********************************************************/
kal_uint32 brom_getBootCfgChecked(kal_uint32 *raw_ptr)
{
   if (0 == brom_waitHwReady(1000))
   {
      brom_logError(BROM_ERR_BOOTCFG_WAIT, 0);
   }

   return brom_getBootCfg(raw_ptr);
}
