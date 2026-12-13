/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_imgverify.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Check of the loaded images and the load loop.  After brom_bdevLoadAll
 *   every loaded record is checked: GFH sections, the signature type
 *   against secure boot, the key (the record's section 3 or the ROM key
 *   when the boot configuration is 2), and the signature with the
 *   signature service.  RC data, a certificate and an AGBD image left in
 *   SRAM by the download protocol are handled on the way.  When loading or
 *   checking fails, the next boot level is tried (brom_bootNextLevel).
 *
 * Source:
 * -------
 *   ROM 0xFFF0A168 .. 0xFFF0A60D, 0xFFF0A78A .. 0xFFF0A7CB,
 *       0xFFF0A878 .. 0xFFF0A903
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

/* gcc: the value the ROM's stack slot holds where the ROM reads a variable
 * it may not have set (ADS 1.2 builds the same code as the ROM and needs
 * nothing): 0 on a fresh stack. */
#ifdef __GNUC__
#define IMGV_AS_ROM(v, x)        ((v) = (x))
#else
#define IMGV_AS_ROM(v, x)
#endif

/* Status codes.  [dump] values, names [guess] */
#define BROM_IMGV_SIG_TYPE       (0x100C)   /* FILE_INFO +0x1B does not fit           */
#define BROM_IMGV_NO_ENTRY       (0x101A)   /* boot image with FILE_INFO +0x30 = 0    */
#define BROM_IMGV_NOT_LOADED     (0x1017)
#define BROM_IMGV_NOTHING        (0x1019)
#define BROM_IMGV_FAILED         (0x7027)   /* signature check failed (detail: why)   */
#define BROM_IMGV_NO_SEC3        (0x8102)
#define BROM_IMGV_NO_SEC7        (0x810D)
#define BROM_IMGV_NO_SEC8        (0x810E)
#define BROM_IMGV_KEY_MODE_ROM   (2)        /* g_brom_bootcfg: the ROM key, flag 8    */
#define BROM_REC8_SKIP_HOST      (0xC975E033)   /* record 8 +0x2C                     */

/**********************************************************
Description : Key for the signature check.  Without secure boot (SBC)
              none; with it the ROM key when the boot configuration is 2
              (*mode = 2), else the key in section 3 (+8), which must pass
              brom_secWrapB.
Input       : kind -- unused; sec3; key, mode -- outputs (mode only set
              for the ROM key)
Output      : 0, 0x8102 (no section 3) or the result of brom_secWrapB
Assumptions : was sub_FFF0A168 (0xFFF0A168).
***********************************************************/
kal_uint32 brom_imgPickKey(kal_uint32 kind, const kal_uint8 *sec3,
                           const kal_uint8 **key, kal_uint8 *mode)
{
   kal_uint32 r = 0;

   (void)kind;
   *key = 0;

   if (0 != brom_secSbc())
   {
      if (BROM_IMGV_KEY_MODE_ROM == g_brom_bootcfg)
      {
         *mode = BROM_IMGV_KEY_MODE_ROM;
         *key  = brom_secKeyTabA();
      }
      else if (0 == sec3)
      {
         r = BROM_IMGV_NO_SEC3;
      }
      else
      {
         sec3 += 8;
         r = brom_secWrapB((kal_uint32)sec3, 1);

         if (r < 0xFF)
         {
            *key = sec3;
         }
      }
   }

   return r;
}

/**********************************************************
Description : Signature type (FILE_INFO +0x1B) allowed for the partition:
              2 for kind 3; with secure boot 3; else 1 or 3.
Input       : kind, fi -- FILE_INFO
Output      : 0 or 0x100C
Assumptions : was sub_FFF0A1B0 (0xFFF0A1B0).
***********************************************************/
kal_uint32 brom_imgCheckSigType(kal_uint32 kind, const kal_uint8 *fi)
{
   kal_uint32 r = 0;
   kal_uint32 t = BROM_IMG_U8(fi, 0x1B);

   if (BROM_PART_KIND3 == kind)
   {
      if (2 != t)
      {
         r = BROM_IMGV_SIG_TYPE;
      }
   }
   else if (0 != brom_secSbc())
   {
      if (3 != t)
      {
         r = BROM_IMGV_SIG_TYPE;
      }
   }
   else if ((1 != t) && (3 != t))
   {
      r = BROM_IMGV_SIG_TYPE;
   }

   return r;
}

/**********************************************************
Description : GFH sections of a loaded image: FILE_INFO (checked, its type
              +0x18 must be the partition kind) and sections 2, 7, 8, 3.
              Section 7 is needed for kind 1; with secure boot section 8
              for kind 1 and section 3 for all but kind 3.
Input       : rec; fi, s2, s7, s8, s3 -- outputs (0 when missing)
Output      : 0, a GFH error, 0x100F, 0x810D, 0x810E or 0x8102
Assumptions : was sub_FFF0A1DE (0xFFF0A1DE).
***********************************************************/
kal_uint32 brom_imgSections(const brom_bdev_rec_t *rec, const kal_uint8 **fi,
                            const kal_uint8 **s2, const kal_uint8 **s7,
                            const kal_uint8 **s8, const kal_uint8 **s3)
{
   kal_uint32 r = 0;
   kal_uint32 sbc;
   const kal_uint8 *img;
   const brom_brlyt_entry_t *part;

   *fi = 0;
   *s2 = 0;
   *s7 = 0;
   *s8 = 0;
   *s3 = 0;
   img = (const kal_uint8 *)rec->load_addr;

   r = brom_imgFindFirst(img, 0, fi);

   if (r >= 0xFF)
   {
      return r;
   }

   r = brom_imgCheckLayout(*fi);

   if (r >= 0xFF)
   {
      return r;
   }

   part = rec->part;

   if (part->kind != BROM_IMG_U16(*fi, 0x18))
   {
      return BROM_BDEV_KIND;
   }

   (void)brom_imgFindFirst(img, 2, s2);

   if ((brom_imgFindFirst(img, 7, s7) >= 0xFF) && (BROM_PART_BOOT == part->kind))
   {
      return BROM_IMGV_NO_SEC7;
   }

   sbc = brom_secSbc();

   if ((brom_imgFindFirst(img, 8, s8) >= 0xFF) && (0 != sbc) && (BROM_PART_BOOT == part->kind))
   {
      return BROM_IMGV_NO_SEC8;
   }

   if ((brom_imgFindFirst(img, 3, s3) >= 0xFF) && (BROM_PART_KIND3 != part->kind) && (0 != sbc))
   {
      return BROM_IMGV_NO_SEC3;
   }

   return 0;
}

/**********************************************************
Description : Check the image of one record: sections, brom_imgDecryptCheck,
              signature type and key, then the signature (brom_imgVerify
              with the BROM's handle; the clock is raised first for kind 3
              or secure boot).  For the boot partition the section
              pointers become the boot image records.
Input       : idx -- record number; rec
Output      : 0 or the first failure; 0x7027 when the signature check
              fails (its status goes to the detail word); 0x101A for a
              boot image whose FILE_INFO +0x30 is 0
Assumptions : was sub_FFF0A298 (0xFFF0A298).  The record ends in state 4.
              Time stamp 0x16 + 2 * idx.  `mode` is read even when
              brom_imgPickKey did not set it (ROM: a stack byte).
***********************************************************/
kal_uint32 brom_imgVerifyRec(kal_uint32 idx, brom_bdev_rec_t *rec)
{
   const brom_brlyt_entry_t *part = rec->part;
   kal_uint32 sbc = brom_secSbc();
   kal_uint32 r;
   kal_uint32 ts;
   kal_uint8  mode;
   const kal_uint8 *fi;
   const kal_uint8 *s2;
   const kal_uint8 *s7;
   const kal_uint8 *s8;
   const kal_uint8 *s3;
   brom_imgv_req_t req;

   IMGV_AS_ROM(mode, 0);

   r = brom_imgSections(rec, &fi, &s2, &s7, &s8, &s3);

   if (r >= 0xFF)
   {
      goto out;
   }

   r = brom_imgDecryptCheck(idx, fi, s2);

   if (r >= 0xFF)
   {
      goto out;
   }

   brom_imgvReqInit(&req, (const kal_uint8 *)BROM_IMG_U32(fi, 0x1C), 0 != sbc);
   r = brom_imgCheckSigType(part->kind, fi);

   if (r >= 0xFF)
   {
      goto out;
   }

   r = brom_imgPickKey(part->kind, s3, (const kal_uint8 **)&req.key, &mode);

   if (r >= 0xFF)
   {
      goto out;
   }

   if (BROM_IMGV_KEY_MODE_ROM == mode)
   {
      req.flags |= 8;
   }

   if ((BROM_PART_KIND3 == part->kind) || (0 != sbc))
   {
      brom_clockUp();
   }

   ts = BROM_TS_IMG_VERIFY(idx);
   bl_timeStampMark(ts, 0);
   r = brom_imgVerify((brom_sec_handle_t *)BROM_SEC_CTX_A, BROM_SEC_CTX_B2, &req, 0);
   bl_timeStampMark(ts, 1);
   bl_timeStampSetInfo(ts, sbc, BROM_IMG_U32(fi, 0x20), BROM_IMG_U32(fi, 0x1C));

   if (r >= 0xFF)
   {
      g_brom_bdev_detail = r;
      r = BROM_IMGV_FAILED;
   }
   else if ((BROM_PART_BOOT == part->kind) && (0 == BROM_IMG_U32(fi, 0x30)))
   {
      r = BROM_IMGV_NO_ENTRY;
   }

out:
   if (BROM_PART_BOOT == part->kind)
   {
      brom_bootImgSetRecords((void *)fi, (void *)s2, (void *)s7, (void *)s8);
   }

   rec->state  = BROM_REC_CHECKED;
   rec->status = (kal_uint16)r;

   if (0 == rec->detail)
   {
      rec->detail = (kal_uint16)g_brom_bdev_detail;
   }

   return r;
}

/**********************************************************
Description : Call entry 0 of the function table (brom_ftNull by default).
Input       : None
Output      : None
Assumptions : was sub_FFF0A3A6 (0xFFF0A3A6).
***********************************************************/
void brom_ftabCall0(void)
{
   ((void (*)(void))g_brom_func_table->fn0)();
}

/**********************************************************
Description : Check everything loaded: brom_patchRecCheck, then RC data (from
              0x70003640 when the RC area is locked, else brom_rcRecCheck),
              a certificate marked valid in SRAM, every loaded record
              (brom_imgVerifyRec; a record already checked keeps its
              status), an AGBD image marked in SRAM; then brom_ftabCall7
              with the boot records, and hand-over flag 8.
Input       : None
Output      : the first failure: brom_patchRecCheck, the RC result, 0x1017 (a
              record failed), 0x1019 (nothing counted) or 0x1007 (no boot
              partition); else 0
Assumptions : was sub_FFF0A3B2 (0xFFF0A3B2).  Log tags 'R' (RC), 'S'
              (certificate), 'V' (each record), 'M' (AGBD).
***********************************************************/
kal_uint32 brom_imgVerifyAll(void)
{
   kal_uint32 count = 0;
   kal_uint32 first;
   kal_uint32 r;
   kal_uint32 i;
   const brom_brlyt_entry_t *part;
   brom_bdev_rec_t *rec;

   first = brom_patchRecCheck();
   brom_clearStatus(2);
   brom_ftabCall0();

   if (0 != brom_rcLocked())
   {
      brom_clockUp();
      r = brom_rcLoad(BROM_E5_BUF, 1);
      brom_logTagged((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, 12, 'R');
   }
   else
   {
      r = brom_rcRecCheck();
   }

   if (0 == first)
   {
      first = r;
   }

   brom_clearStatus(2);

   if ((BROM_CERT_OK0 == g_brom_cert_ok[0]) && (BROM_CERT_OK1 == g_brom_cert_ok[1]))
   {
      brom_clockUp();
      r = brom_certCheck(BROM_CERT_BUF);
      brom_logTagged((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, 12, 'S');
      brom_clearStatus(2);
   }

   count = 0;

   for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
   {
      brom_clearStatus(2);
      rec  = &g_brom_bl_param.rec[i];
      part = rec->part;

      if (BROM_REC_CHECKED == rec->state)
      {
         r = rec->status;
      }
      else if ((rec->state >= BROM_REC_LOADED) && (rec->status < 0xFF))
      {
         r = brom_imgVerifyRec(i, rec);
      }
      else
      {
         continue;
      }

      brom_logTagged3(rec->status, rec->detail, (kal_uint8)i, part->kind, 'V');
      brom_bdevCountKind(part->kind, &count);

      if ((r >= 0xFF) && (0 == first))
      {
         first = BROM_IMGV_NOT_LOADED;
      }
   }

   if (0 == first)
   {
      if (0 == count)
      {
         first = BROM_IMGV_NOTHING;
      }
      else if (0 == g_brom_bootimg.desc)
      {
         first = BROM_BOOTIMG_NO_DESC;
      }
   }

   if ((BROM_AGBD_OK0 == g_brom_agbd_ok[0]) && (BROM_AGBD_OK1 == g_brom_agbd_ok[1]))
   {
      r = brom_agbdRun(g_brom_agbd_ok[2]);
      brom_logTagged((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, 13, 'M');
      brom_clearStatus(2);
   }

   brom_clockDown();
   brom_ftabCall7((const kal_uint8 *)g_brom_bootimg.desc, (const kal_uint8 *)g_brom_bootimg.rec_type2,
                  (const kal_uint8 *)brom_bootImgRecord(8));

   if ((0 != brom_scBit0()) || ((0 != brom_secCtlBit16()) && (0 == brom_rebootFlag())))
   {
      g_brom_bl_param.flags |= BROM_HANDOFF_F_SEC8;
   }

   brom_clearStatus(2);

   return first;
}

/**********************************************************
Description : Whether to load again at the next boot level: not when
              brom_hwCfgBit8 is set or the level is past max_level
              (logged as 0x102C); else the level is raised and the answer
              is yes when the kind-9 record or the boot entry failed.
Input       : None
Output      : KAL_TRUE = try again
Assumptions : was sub_FFF0A57E (0xFFF0A57E).
***********************************************************/
kal_bool brom_bootNextLevel(void)
{
   kal_uint32 entry;

   if (0 != brom_hwCfgBit8())
   {
      return KAL_FALSE;
   }

   if (g_brom_bootlevel.max_level < g_brom_bootlevel.level)
   {
      brom_logError(BROM_BDEV_LEVEL, (kal_uint16)g_brom_bootlevel.level);
      return KAL_FALSE;
   }

   g_brom_bootlevel.level++;

   if (brom_bootImgStatus2() >= 0xFF)
   {
      return KAL_TRUE;
   }

   if (brom_bootImgEntry(&entry) >= 0xFF)
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}

/**********************************************************
Description : Load and check the images, level after level, until both
              work or brom_bootNextLevel says stop.
Input       : None
Output      : 0 (hand-over flag 1 set), else the load or check status
Assumptions : was sub_FFF0A5C8 (0xFFF0A5C8).  Called by brom_bootMain.
***********************************************************/
kal_uint32 brom_bootLoadImage(void)
{
   kal_uint32 load;
   kal_uint32 check;

   for (;;)
   {
      load = brom_bdevLoadAll();
      brom_mpuModeBIfOn_1B2();
      check = brom_imgVerifyAll();

      if ((load < 0xFF) && (check < 0xFF))
      {
         break;
      }

      if (KAL_TRUE != brom_bootNextLevel())
      {
         if (load >= 0xFF)
         {
            return load;
         }

         if (check >= 0xFF)
         {
            return check;
         }

         break;
      }
   }

   g_brom_bl_param.flags |= BROM_HANDOFF_F_IMAGE;

   return 0;
}

/**********************************************************
Description : Raise the clock for the checks: unless brom_scB6Clear or
              entry 3 of the function table says it is up already,
              brom_uartReinit(1) (as when USB comes up); a failure is
              logged.
Input       : None
Output      : None
Assumptions : was sub_FFF0A78A (0xFFF0A78A).  [guess] that entry 4 sets
              the clock.
***********************************************************/
void brom_clockUp(void)
{
   kal_uint32 r;

   if ((0 == brom_scB6Clear()) && (0 == brom_ftabCall3()))
   {
      r = brom_uartReinit(1);

      if (r >= 0xFF)
      {
         brom_logError((kal_uint16)r, 0);
      }
   }
}

/**********************************************************
Description : Undo brom_clockUp: brom_uartReinit(0) when entry 3 says
              the clock is up (and not brom_scB6Clear).
Input       : None
Output      : None
Assumptions : was sub_FFF0A7B2 (0xFFF0A7B2).
***********************************************************/
void brom_clockDown(void)
{
   if ((0 == brom_scB6Clear()) && (0 != brom_ftabCall3()))
   {
      (void)brom_uartReinit(0);
   }
}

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

   if ((0 != rec) && ('R' == BROM_REC_U8(rec, 0x53)))
   {
      bits |= 1;
   }

   if ((0 != rec) && ('U' == BROM_REC_U8(rec, 0x54)))
   {
      bits |= 2;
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
