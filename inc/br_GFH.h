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
/* Raw 16-bit read at a byte offset; only the key block in the challenge check still needs it. */
#define BROM_IMG_U16(p, off)     (*(const kal_uint16 *)((const U8 *)(p) + (off)))

/* Section header at the start of every GFH section. */
typedef struct
{
   U32 m_magic_ver;       /* low 24 bits BROM_IMG_MAGIC, high byte version */
   U16 m_size;            /* section length in bytes */
   U16 m_type;            /* section type */
} brom_gfh_hdr_t;

/* FILE_INFO, the first section; also the layout of the certificate and
   authentication headers checked with the same fields. */
typedef struct
{
   U32 m_magic_ver;       /* "MMM" + version */
   U16 m_size;            /* section length */
   U16 m_type;            /* 0 for FILE_INFO */
   char m_name[12];       /* "FILE_INFO" */
   U32 m_reserved14;      /* not used by the ROM */
   U16 m_file_kind;       /* compared with the partition kind */
   U8  m_reserved1A;      /* not used by the ROM */
   U8  m_sig_type;        /* BROM_IMG_SIG_* */
   U32 m_load_addr;       /* load address of the image */
   U32 m_file_len;        /* total length including the signature */
   U32 m_max_len;         /* limit for the length, -1 = none */
   U32 m_content_off;     /* end of the section list / start of the content */
   U32 m_sig_len;         /* signature length at the end of the image */
   U32 m_entry_off;       /* offset of the code to call, 0 = none */
} brom_gfh_file_info_t;

/* Section with an area (offset + length) and two flag bytes (decrypt/area). */
typedef struct
{
   U32 m_magic_ver;
   U16 m_size;
   U16 m_type;
   U8  m_flag_a;          /* area present [guess] */
   U8  m_flag_b;          /* area present [guess] */
   U16 m_reserved0A;
   U32 m_area_off;        /* offset of the area */
   U32 m_area_len;        /* length of the area */
} brom_gfh_area_t;

/* Section identified by two signature words (certificate, AGBD). */
typedef struct
{
   U32 m_magic_ver;
   U16 m_size;
   U16 m_type;
   U32 m_tag0;
   U32 m_tag1;
} brom_gfh_tag_t;

/* Authentication header: FILE_INFO layout, with block-count fields at
   the end. */
typedef struct
{
   U32 m_magic_ver;
   U16 m_size;
   U16 m_type;
   U8  m_reserved08[0x20];
   U32 m_flags;           /* bit 0: block check enabled */
   U32 m_min_blocks;      /* [guess] */
   U32 m_blocks;          /* block count */
} brom_gfh_auth_t;

/* View of a section pointer as one of the section structs. */
#define BROM_GFH_FI(p)           ((const brom_gfh_file_info_t *)(p))
#define BROM_GFH_HDR(p)          ((const brom_gfh_hdr_t *)(p))
#define BROM_GFH_AREA(p)         ((const brom_gfh_area_t *)(p))
#define BROM_GFH_TAG(p)          ((const brom_gfh_tag_t *)(p))
#define BROM_GFH_RC(p)           ((const brom_gfh_rc_sec_t *)(p))
#define BROM_GFH_CTR(p)          ((const brom_gfh_ctr_t *)(p))
#define BROM_GFH_AUTH(p)         ((const brom_gfh_auth_t *)(p))

/* RC section (type 11): 40 bytes of common/unused header, then version,
   count and flags. */
typedef struct
{
   U32 m_magic_ver;
   U16 m_size;
   U16 m_type;
   U8  m_reserved08[32];
   U16 m_version;         /* compared with the stored RC version */
   U16 m_count;           /* number of digest entries, 1..4 */
   U32 m_flags;           /* bit 0, bits 1..5 [guess] */
} brom_gfh_rc_sec_t;

/* Counter section: ID word and a 16-bit counter value. */
typedef struct
{
   U32 m_magic_ver;
   U16 m_size;
   U16 m_type;
   U32 m_id;              /* must match the device counter ID */
   U16 m_value;           /* counter value */
} brom_gfh_ctr_t;

/* Status codes. values, meaning */
#define BROM_IMG_OK              (0)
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

extern U32 brom_imgFindSection(const U8 *img, U32 unused, U32 type,
                               const U8 **out, U32 index);
extern U32 brom_imgFindFirst(const U8 *img, U32 type, const U8 **out);
extern U32 brom_imgFindNth(const U8 *img, U32 type, const U8 **out,
                           U32 index);
extern U32 brom_imgCheckFileInfo(const U8 *img);
extern U32 brom_imgCheckLayout(const U8 *img);
extern U32 brom_imgCheckArea(const U8 *img, const U8 *sec);
extern U32 brom_imgCheckBlocks(const U8 *img, const U8 *auth);
extern U32 brom_imgCheckCert(const U8 *img, const U8 *cert);
extern U32 brom_imgCheckAgbd(const U8 *img, const U8 *sec);
extern U32 brom_isEppParam(const U8 *p);
extern U32 brom_eppParamPresent(const U8 **out);

/* ARM C library in ROM */

#endif /* __BR_GFH_H__ */
