/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_UART_SW.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   UART software interface.
 *
 * Source:
 * -------
 *   ROM 0xFFF09870
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BL_UART_SW_H__
#define __BL_UART_SW_H__

#include "brom_types.h"

extern void bl_uartPutChar(kal_uint8 ch);                             /* sub_FFF09870 */

#endif /* __BL_UART_SW_H__ */
