/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sw_types.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Basic platform types.
 *
 * Source:
 * -------
 *   none (style choice from the style description)
 *   File name: [hint]
 *   Types: [desc] KAL names
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SW_TYPES_H__
#define __BR_SW_TYPES_H__

typedef unsigned char      kal_uint8;
typedef unsigned short     kal_uint16;
typedef unsigned int       kal_uint32;
typedef signed char        kal_int8;
typedef signed short       kal_int16;
typedef signed int         kal_int32;
typedef unsigned char      kal_bool;
typedef char               kal_char;
typedef unsigned long long kal_uint64;

typedef kal_uint8          U8;
typedef kal_uint16         U16;
typedef kal_uint32         U32;
typedef kal_int16          S16;
typedef kal_int32          S32;

#define KAL_TRUE           (1)
#define KAL_FALSE          (0)

#endif /* __BR_SW_TYPES_H__ */
