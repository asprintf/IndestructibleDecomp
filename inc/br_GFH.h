/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH image headers: the "MMM" section list that starts with "FILE_INFO",
 *   section search, the FILE_INFO/layout/block/certificate/AGBD checks
 *   (src/br_GFH_parser.c, src/br_GFH_file_info.c) and the EPP_PARAM probe
 *   (src/br_GFH_epp_param.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_GFH_H__
#define __BR_GFH_H__

#include "br_sw_types.h"

/* Section header: u32 magic ("MMM" in the low 24 bits), u16 length, u16 type. */
#define BROM_IMG_MAGIC           (0x004D4D4D)
#define BROM_IMG_END             (0x45454545)   /* "EEEE" ends the section list */
#define BROM_IMG_U32(p, off)     (*(const kal_uint32 *)((const kal_uint8 *)(p) + (off)))
#define BROM_IMG_U16(p, off)     (*(const kal_uint16 *)((const kal_uint8 *)(p) + (off)))
#define BROM_IMG_U8(p, off)      (*(const kal_uint8 *)((const kal_uint8 *)(p) + (off)))

/* Status codes. values, meaning */
#define BROM_IMG_ERR_NOT_FOUND   (0x8001)
#define BROM_IMG_ERR_OUT_NULL    (0x8002)
#define BROM_IMG_ERR_SECTION     (0x8004)
#define BROM_IMG_ERR_HEADER      (0x8005)
#define BROM_IMG_ERR_SIZE        (0x8006)
#define BROM_IMG_ERR_MAXSIZE     (0x8007)
#define BROM_IMG_ERR_LAYOUT      (0x8008)
#define BROM_IMG_ERR_REGION      (0x8009)
#define BROM_IMG_ERR_LIMIT       (0x800A)
#define BROM_IMG_ERR_ALIGN       (0x800C)
#define BROM_IMG_ERR_SEC_NULL    (0x8101)
#define BROM_IMG_ERR_CERT_NULL   (0x8104)
#define BROM_IMG_ERR_CERT_SIG    (0x8105)
#define BROM_IMG_ERR_BLK_NULL    (0x8107)
#define BROM_IMG_ERR_BLK_COUNT   (0x8108)
#define BROM_IMG_ERR_BLK_RANGE   (0x8109)
#define BROM_IMG_ERR_AGBD_NULL   (0x810B)
#define BROM_IMG_ERR_AGBD_SIG    (0x810C)
#define BROM_IMG_ERR_AREA        (0x7004)
#define BROM_IMG_ERR_AREA_FULL   (0x7007)

/* EPP parameter block in the hand-over block. */
#define BROM_EPP_PARAM_ADDR      (0x70002648)

extern kal_uint32 brom_imgFindSection(const kal_uint8 *img, kal_uint32 unused, kal_uint32 type,
                                      const kal_uint8 **out, kal_uint32 index);
extern kal_uint32 brom_imgFindFirst(const kal_uint8 *img, kal_uint32 type, const kal_uint8 **out);
extern kal_uint32 brom_imgFindNth(const kal_uint8 *img, kal_uint32 type, const kal_uint8 **out,
                                  kal_uint32 index);
extern kal_uint32 brom_imgCheckFileInfo(const kal_uint8 *img);
extern kal_uint32 brom_imgCheckLayout(const kal_uint8 *img);
extern kal_uint32 brom_imgCheckArea(const kal_uint8 *img, const kal_uint8 *sec);
extern kal_uint32 brom_imgCheckBlocks(const kal_uint8 *img, const kal_uint8 *auth);
extern kal_uint32 brom_imgCheckCert(const kal_uint8 *img, const kal_uint8 *cert);
extern kal_uint32 brom_imgCheckAgbd(const kal_uint8 *img, const kal_uint8 *sec);
extern kal_uint32 brom_isEppParam(const kal_uint8 *p);
extern kal_uint32 brom_eppParamPresent(const kal_uint8 **out);

/* ARM C library in ROM */

#endif /* __BR_GFH_H__ */
