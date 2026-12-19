/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_img_decrypt.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Check of an image's encrypted section 2.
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

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define BROM_SF_OK(s)            ((s) < 0xFF)

#define BROM_SF_HANDLE           ((brom_sec_handle_t *)BROM_SEC_CTX_A)

#define BROM_BOOTCFG_BUILTIN_KEY      (2)        /* g_brom_bootcfg: images signed with the built-in key */

#define BROM_TS_DECRYPT          (15)

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* Key, IV and key-ladder words (key and ladder are
 * reached relative to IV at -0x20 and +0x10). */
const kal_uint32 BROM_DEC_KEY[8] =
{
   0x55CC837D, 0xD4008975, 0xC87405FF, 0x4DF47424,
   0xFF7508FF, 0x45FCE84F, 0x0200008B, 0xD859895D
};
const kal_uint32 BROM_DEC_IV[4] =
{
   0x9ED40400, 0x00E884A1, 0xE3F083BD, 0x2F4E6D8A
};
const kal_uint32 BROM_DEC_LADDER[12] =   /* 3 x 16 bytes */
{
   0x2D44BB70, 0xA744D227, 0xD0A9864B, 0x83FFC244,
   0x7EC8266B, 0x43E80FB2, 0x01A6348A, 0x2067F9A0,
   0x54536405, 0xD546A6B1, 0x1CC3EC3A, 0xDE377A83
};

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Section 2 of a boot-device image (bytes +8 "signed",
              +9 "encrypted", +12 offset, +16 length): check it against
              the configuration and decrypt the area with the engine.
              When secure boot is off through the parameter block, or the
              boot configuration is 2, neither flag may be set.
              Otherwise brom_secZero() must equal "signed", bit 5 of the
              configuration needs "encrypted", and without a section 2
              a boot image (kind 1) is refused when either is on.  The
              area (load address + list offset + offset, length) is
              checked and, when encrypted, decrypted in place with the built-in
              key BROM_DEC_KEY loaded.
Input       : idx -- record number (time-stamp info); fi -- FILE_INFO;
              s2 -- section 2 or NULL
Output      : 0, 0x7008, 0x8101, 0x7000, 0x7001, brom_imgCheckArea's
              status, or 0x7002 when the decryption fails (its status
              goes to the detail word)
Assumptions : Time stamp 15.  The first
              word of the key block is left unset, as in brom_secWrapC.
 meaning of the two flags.
***********************************************************/
kal_uint32 brom_imgDecryptCheck(kal_uint32 idx, const kal_uint8 *fi, const kal_uint8 *s2)
{
   kal_uint32      mode = 0;
   brom_hwc_req_t  req;
   brom_des_key_t  key;
   kal_uint32      r = 0;
   kal_uint32      off = 0;
   kal_uint32      zero;
   kal_uint32      bit5;

   if (0 != brom_secSbcOff())
   {
      off = 1;
   }

   if (BROM_BOOTCFG_BUILTIN_KEY == g_brom_bootcfg)
   {
      off = 1;
   }

   if (0 != off)
   {
      if ((0 != s2) && ((0 != BROM_GFH_AREA(s2)->m_flag_b) || (0 != BROM_GFH_AREA(s2)->m_flag_a)))
      {
         r = BROM_DEC_ERR_NOT_ALLOWED;
      }

      goto done;
   }

   zero = brom_secZero();
   bit5 = brom_scBit5();

   if (0 == s2)
   {
      if ((0 != (bit5 | zero)) && (BROM_PART_BOOT == BROM_GFH_FI(fi)->m_file_kind))
      {
         r = BROM_IMG_ERR_SEC_NULL;
         goto done;
      }
   }
   else
   {
      if (((0 != zero) && (0 == BROM_GFH_AREA(s2)->m_flag_a)) || ((0 == zero) && (0 != BROM_GFH_AREA(s2)->m_flag_a)))
      {
         r = BROM_DEC_ERR_SIGNED;
         goto done;
      }

      if ((0 != bit5) && (0 == BROM_GFH_AREA(s2)->m_flag_b))
      {
         r = BROM_DEC_ERR_ENCRYPTED;
         goto done;
      }
   }

   if (0 == s2)
   {
      goto done;
   }

   if (0 != BROM_GFH_AREA(s2)->m_flag_a)
   {
      mode = 1;
   }

   if (0 != BROM_GFH_AREA(s2)->m_flag_b)
   {
      mode |= 2;
   }

   if (0 == mode)
   {
      goto done;
   }

   r = brom_imgCheckArea(fi, s2);

   if (!BROM_SF_OK(r))
   {
      goto done;
   }

   memset(&req, 0, sizeof(req));
   req.buf       = BROM_GFH_FI(fi)->m_load_addr + BROM_GFH_FI(fi)->m_content_off + BROM_GFH_AREA(s2)->m_area_off;
   req.len       = BROM_GFH_AREA(s2)->m_area_len;
   req.key       = &key;
   key.iv        = BROM_DEC_IV;
   key.key_len   = 0;
   key.chained   = 1;
   req.ladder[0] = BROM_DEC_LADDER;
   req.ladder[1] = BROM_DEC_LADDER + 4;
   req.ladder[2] = BROM_DEC_LADDER + 8;

   if (0 != (mode & 2))
   {
      brom_secKeyLoad(BROM_DEC_KEY);
      req.opt = 3;
      bl_timeStampMark(BROM_TS_DECRYPT, 0);
      r = brom_hwDecrypt(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req);
      bl_timeStampMark(BROM_TS_DECRYPT, 1);
      bl_timeStampSetInfo(BROM_TS_DECRYPT, idx, req.len, req.buf);
      brom_secKeyClear();

      if (!BROM_SF_OK(r))
      {
         g_brom_bdev_detail = r;
         r = BROM_DEC_ERR_DECRYPT;
      }
   }

done:
   return r;
}
