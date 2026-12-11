/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_bootimg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Accessors of the boot image information block (0x70006554).
 *
 * Source:
 * -------
 *   ROM 0xFFF0A638, 0xFFF0A648, 0xFFF0A67E, 0xFFF0A68C, 0xFFF0A7F6
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_bootimg.h"

/**********************************************************
Description : Status of the image descriptor.
Input       : None
Output      : its 16-bit status, or BROM_BOOTIMG_NO_DESC (0x1007) without one
Assumptions : was sub_FFF0A638 (0xFFF0A638).
***********************************************************/
kal_uint32 brom_bootImgStatus(void)
{
   brom_img_desc_t *desc = g_brom_bootimg.desc;

   if (0 == desc)
   {
      return BROM_BOOTIMG_NO_DESC;
   }

   return desc->status;
}

/**********************************************************
Description : Record of a given type, if the image is valid.
Input       : type -- 0, 2, 7 or 8
Output      : the record pointer, or 0 (other type, or status >= 0xFF)
Assumptions : was sub_FFF0A648 (0xFFF0A648).
***********************************************************/
void *brom_bootImgRecord(kal_uint32 type)
{
   if (brom_bootImgStatus() >= 0xFF)
   {
      return 0;
   }

   switch (type)
   {
      case 0:
         return g_brom_bootimg.rec_type0;
      case 2:
         return g_brom_bootimg.rec_type2;
      case 7:
         return g_brom_bootimg.rec_type7;
      case 8:
         return g_brom_bootimg.rec_type8;
      default:
         return 0;
   }
}

/**********************************************************
Description : Store the four record pointers.
Input       : rec0, rec2, rec7, rec8
Output      : None
Assumptions : was sub_FFF0A67E (0xFFF0A67E).
***********************************************************/
void brom_bootImgSetRecords(void *rec0, void *rec2, void *rec7, void *rec8)
{
   g_brom_bootimg.rec_type0 = rec0;
   g_brom_bootimg.rec_type2 = rec2;
   g_brom_bootimg.rec_type7 = rec7;
   g_brom_bootimg.rec_type8 = rec8;
}

/**********************************************************
Description : Entry address of the loaded image (type 0 record).
Input       : entry_ptr -- receives load address + entry offset
Output      : 0 on success, otherwise brom_bootImgStatus() (entry_ptr is
              left unchanged)
Assumptions : was sub_FFF0A68C (0xFFF0A68C).
***********************************************************/
kal_uint32 brom_bootImgEntry(kal_uint32 *entry_ptr)
{
   void *rec = brom_bootImgRecord(0);

   if (0 == rec)
   {
      return brom_bootImgStatus();
   }

   *entry_ptr = BROM_REC_U32(rec, BROM_REC_LOAD_ADDR) + BROM_REC_U32(rec, BROM_REC_ENTRY_OFFSET);
   return 0;
}

/**********************************************************
Description : Status of the second descriptor.
Input       : None
Output      : its 16-bit status, or 0 without one
Assumptions : was sub_FFF0A7F6 (0xFFF0A7F6).
***********************************************************/
kal_uint32 brom_bootImgStatus2(void)
{
   brom_img_desc_t *desc = g_brom_bootimg.desc2;

   if (0 == desc)
   {
      return 0;
   }

   return desc->status;
}
