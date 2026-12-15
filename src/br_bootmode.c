/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootmode.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot mode from the loaded image.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A878 .. 0xFFF0A903, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_hwcfg.h"
#include "br_ftab.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_GFH.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_secflow.h"
#include "br_dacmd.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

#define BROM_REC8_SKIP_HOST      (0xC975E033)   /* record 8 +0x2C                     */

/**********************************************************
Description : Boot mode bits from the loaded images: 0x8000 when
              brom_scBit8, 0x4000 when record 8 has 0xC975E033 at +0x2C
              (both: skip the host checks), bit 0 for 'R' at +0x53 and
              bit 1 for 'U' at +0x54 of record 7 (skip UART / USB).  They
              are added to g_brom_boot_mode; skipping both UART and USB
              alone keeps the UART check.  Logged as error 7.
Input       : None
Output      : 1 = skip the host checks
Assumptions : was sub_FFF0A878 (0xFFF0A878).  The ROM also ORs in a
              variable that is always 0 (`more`).
***********************************************************/
kal_uint32 brom_bootModeFromImage(void)
{
   kal_uint32 bits = 0;
   kal_uint32 more = 0;
   kal_uint32 skip = 0;
   kal_uint32 mode;
   kal_uint32 bit_u;
   const kal_uint8 *rec;

   if (0 != brom_scBit8())
   {
      bits = 0x8000;
      skip = 1;
   }

   rec = (const kal_uint8 *)brom_bootImgRecord(8);

   if ((0 != rec) && (BROM_REC8_SKIP_HOST == BROM_REC_U32(rec, 0x2C)))
   {
      bits |= 0x4000;
      skip = 1;
   }

   rec = (const kal_uint8 *)brom_bootImgRecord(7);

   if ((0 != rec) && ('R' == rec[0x53]))
   {
      bits |= 1;
   }

   bit_u = 2;
   if ((0 != rec) && ('U' == BROM_REC_U8(rec, 0x54)))
   {
      bits |= bit_u;
   }

   mode = bits | more | g_brom_boot_mode;
   g_brom_boot_mode = (kal_uint16)mode;

   if (3 == (mode & ~0xC000))
   {
      g_brom_boot_mode = (kal_uint16)((mode >> 1) << 1);
   }

   if (0 != bits)
   {
      brom_logError(7, bits);
   }

   return skip;
}
