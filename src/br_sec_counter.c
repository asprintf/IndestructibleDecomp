/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec_counter.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   The counter block at 0xA0710200: ID, get/set, init and check.
 *
 * Source:
 * -------
 *   ROM 0xFFF05894 .. 0xFFF05AAB, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_log.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_range.h"
#include "br_bootimg.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_cmd.h"
#include "br_dacmd.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_secflow.h"
#include "br_des.h"
#include "br_boot.h"
#include "br_bootdev.h"

#define BROM_SF_OK(s)            ((s) < 0xFF)

#define BROM_CTR_WAIT_MS         (10000)

/**********************************************************
Description : Counter block: 32-bit id (two half-word registers).
Input       : None
Output      : the id
Assumptions : was sub_FFF05894 (0xFFF05894).  [guess] anti-rollback counter.
***********************************************************/
kal_uint32 brom_counterId(void)
{
   return (DRV_Reg16(BROM_CTR_ID_HI) << 16) | DRV_Reg16(BROM_CTR_ID_LO);
}
/**********************************************************
Description : Write the id, start the block (brom_a0710Start with 2) and
              read it back.
Input       : id
Output      : 0, or BROM_CTR_ERR_ID_START / _ID_READ
Assumptions : was sub_FFF058A0 (0xFFF058A0).  The start result goes to the
              status detail word when that is still 0.
***********************************************************/
kal_uint32 brom_counterSetId(kal_uint32 id)
{
   kal_uint32 r = 0;
   kal_uint32 hi = id >> 16;
   kal_uint32 lo = id;
   kal_uint32 status;

   DRV_WriteReg16(BROM_CTR_ID_HI, hi);
   DRV_WriteReg16(BROM_CTR_ID_LO, lo);
   status = brom_a0710Start(BROM_CTR_START_VALUE);
   if (!BROM_SF_OK(status))
   {
      r = BROM_CTR_ERR_ID_START;
   }
   else if (brom_counterId() != id)
   {
      r = BROM_CTR_ERR_ID_READ;
   }

   if (0 == g_brom_bdev_detail)
   {
      g_brom_bdev_detail = status;
   }

   return r;
}
/**********************************************************
Description : Read the 16-bit counter value, or write the value, start the
              block (brom_a0710Start with 1) and read it back.
Input       : None / value
Output      : the value / 0, or BROM_CTR_ERR_VAL_START / _VAL_READ
Assumptions : was sub_FFF058D8 (0xFFF058D8), was sub_FFF058DE (0xFFF058DE).
              The start result goes to the status detail word when that is
              still 0.
***********************************************************/
kal_uint32 brom_counterGet(void)
{
   return DRV_Reg16(BROM_CTR_VALUE);
}

kal_uint32 brom_counterSet(kal_uint32 value)
{
   kal_uint32 r = 0;
   kal_uint32 status;

   DRV_WriteReg16(BROM_CTR_VALUE, value);
   status = brom_a0710Start(BROM_CTR_START_ID);
   if (!BROM_SF_OK(status))
   {
      r = BROM_CTR_ERR_VAL_START;
   }
   else if (brom_counterGet() != value)
   {
      r = BROM_CTR_ERR_VAL_READ;
   }

   if (0 == g_brom_bdev_detail)
   {
      g_brom_bdev_detail = status;
   }

   return r;
}
/**********************************************************
Description : Command 0xE4: program a fresh counter id.  Waits 10 s when
              the value is still 0xFFFF; seeds the generator from the
              seed register (or the random pool), makes four key blocks,
              runs them through brom_secWrapC, and writes the sum of the
              first block's words as id and 0xFFFF as value (unlocked).
Input       : value -- receives the id
Output      : 0 or BROM_CTR_ERR_*
Assumptions : was sub_FFF05914 (0xFFF05914).  The last block result goes
              to the status detail word when that is still 0.
***********************************************************/
kal_uint32 brom_counterInit(kal_uint32 *value)
{
   kal_uint32 tick;
   kal_uint32 k[4];
   kal_uint32 c[4];
   kal_uint32 d[8];
   kal_uint32 e[12];
   kal_uint32 seed;
   kal_uint32 status;
   kal_uint32 r;
   kal_uint32 i;

   brom_clearStatus(2);
   if (0xFFFF == brom_counterGet())
   {
      bl_delayMs(BROM_CTR_WAIT_MS);
   }

   seed = DRV_Reg16(BROM_CTR_SEED);
   if (0 == seed)
   {
      seed = g_brom_rnd_pool[~bl_getTick() & 0x1F];
   }

   tick = bl_getTick();
   seed = (seed << 17) + g_brom_rnd_pool[tick & 0x1F];
   brom_randFill(k, 4, seed, 1);
   brom_randFill(c, 4, seed, 0);
   brom_randFill(d, 8, seed, 0);
   brom_randFill(e, 12, seed, 0);
   status = brom_secWrapC((kal_uint32)k, 16, (kal_uint32)c, (kal_uint32)d, (kal_uint32)e, (kal_uint32)&e[4],
                          (kal_uint32)&e[8]);
   if (!BROM_SF_OK(status))
   {
      r = BROM_CTR_ERR_KEYS;
   }
   else
   {
      *value = 0;
      for (i = 0; i < 4; i++)
      {
         *value += k[i];
      }

      status = brom_a0710Unlock();
      if (!BROM_SF_OK(status))
      {
         r = BROM_CTR_ERR_UNLOCK;
      }
      else
      {
         r = brom_counterSetId(*value);
         if (BROM_SF_OK(r))
         {
            r = brom_counterSet(0xFFFF);
            /* FAKE MATCH: this check jumps to the code that follows anyway.
               It gives the ROM's dead `mov r0, r4` after the call. */
            if (!BROM_SF_OK(r))
            {
               goto lock;
            }
         }

lock:
         status = brom_a0710Lock();
         if (!BROM_SF_OK(status) && (0 == r))
         {
            r = BROM_CTR_ERR_LOCK;
         }
      }
   }

   if (0 == g_brom_bdev_detail)
   {
      g_brom_bdev_detail = status;
   }

   return r;
}
/**********************************************************
Description : Counter section check (certificate): the section's id must
              equal the block's id; the value (or, while it is 0xFFFF,
              the section's start value, at most 0xFFFE) must not be 0
              and is counted down by one.
Input       : sec -- counter section (type 12)
Output      : 0 or BROM_CTR_ERR_*
Assumptions : was sub_FFF05A04 (0xFFF05A04).
***********************************************************/
kal_uint32 brom_counterCheck(const kal_uint8 *sec)
{
   kal_uint32 status = 0;
   kal_uint32 id;
   kal_uint32 r;
   kal_uint32 v;

   brom_clearStatus(2);
   if (0 == sec)
   {
      r = BROM_CTR_ERR_NO_SEC;
   }
   else
   {
      id = brom_counterId();
      if (BROM_IMG_U32(sec, 8) != id)
      {
         r = BROM_CTR_ERR_ID;
      }
      else
      {
         v = brom_counterGet();
         if (0xFFFF == v)
         {
            v = BROM_IMG_U16(sec, 12);
            if (v >= 0xFFFF)
            {
               v = 0xFFFE;
            }
         }

         if (0 == v)
         {
            r = BROM_CTR_ERR_ZERO;
         }
         else
         {
            v--;
            status = brom_a0710Unlock();
            if (!BROM_SF_OK(status))
            {
               r = BROM_CTR_ERR_UNLOCK;
            }
            else
            {
               r = brom_counterSet((kal_uint16)v);
               /* FAKE MATCH: this check jumps to the next statement.  It
                  gives the ROM's dead `mov r0, r4` after the call (a check
                  compiled out in the original?) */
               if (!BROM_SF_OK(r))
               {
                  goto lock;
               }
lock:
               status = brom_a0710Lock();
               if (!BROM_SF_OK(status) && (0 == r))
               {
                  r = BROM_CTR_ERR_LOCK;
               }
            }
         }
      }
   }

   if (0 == g_brom_bdev_detail)
   {
      g_brom_bdev_detail = status;
   }

   return r;
}
/**********************************************************
Description : Set bits 0-2 of the counter block's control register.
Input       : None
Output      : None
Assumptions : was sub_FFF05A82 (0xFFF05A82).
***********************************************************/
void brom_counterEnable(void)
{
   DRV_WriteReg16(BROM_CTR_CTL, DRV_Reg16(BROM_CTR_CTL) | 7);
}
