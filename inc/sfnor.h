/*****************************************************************************
 *
 * Filename:
 * ---------
 *   sfnor.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Serial NOR boot device (descriptor type 1).  The flash is read through
 *   its memory window at address 0 (switched on by bit 1 of 0xA0510000);
 *   the controller at 0xA0140000 is only used for READ ID, its idle wait
 *   and the pins.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __SFNOR_H__
#define __SFNOR_H__

#include "br_sw_types.h"
#include "br_shared_flash_drv.h"

/* Serial flash controller (MAC interface). addresses, names */
#define SFNORC_BASE              (0xA0140000)
#define SFNORC_MAC_CTL           (SFNORC_BASE + 0x000)   /* as SNANDC_MAC_CTL       */
#define SFNORC_STA               (SFNORC_BASE + 0x008)   /* bit 8: idle             */
#define SFNORC_MAC_OUTL          (SFNORC_BASE + 0x010)
#define SFNORC_MAC_INL           (SFNORC_BASE + 0x014)
#define SFNORC_MISC_STA          (SFNORC_BASE + 0x018)
#define SFNORC_GPRAM             (SFNORC_BASE + 0x800)
#define SFNORC_STA_IDLE          (0x100)

#define SFNOR_CMD_READ_ID        (0x9F)
#define SFNOR_HDR_LEN            (20)        /* "SF_BOOT" header at flash offset 0 */
#define SFNOR_MIN_STEP           (0x200)

/* Status codes (0x50xx, 0x51xx). */
#define SFNOR_ERR_TAG            (0x5000)
#define SFNOR_ERR_STEP           (0x5001)
#define SFNOR_ERR_BRLYT          (0x5002)
#define SFNOR_ERR_DEINIT         (0x5003)
#define SFNOR_ERR_NO_DEVICE      (0x5004)
#define SFNOR_ERR_BUSY           (0x5101)
#define SFNOR_ERR_LIMIT          (0x5100)

/* Header at flash offset 0. */
typedef struct
{
   kal_char   tag[16];       /* "SF_BOOT"                                     */
   kal_uint32 step;          /* +0x10 offset of the layout; 3 * step: extra   */
} sfnor_hdr_t;

/* Saved pin registers: two objects of sfnor_pins.c's data area at 0x700040A8
 * (GPIO output/direction, then the two pin-mode words). */
typedef struct
{
   kal_uint16 dout;          /* 0xA0010308 */
   kal_uint16 dir;           /* 0xA0010230 */
} sfnor_pins_t;

typedef struct
{
   kal_uint32 mode0;         /* 0xA0020C80 */
   kal_uint32 mode1;         /* 0xA0020C90 */
} sfnor_pin_mode_t;

#define SFNOR_PINS_ADDR          (0x700040A8)
extern sfnor_pins_t     g_sfnor_pins;          /* SFNOR_PINS_ADDR */
extern sfnor_pin_mode_t g_sfnor_pin_mode;      /* SFNOR_PINS_ADDR + 4 */

extern kal_uint32 sfnor_init(void);
extern kal_uint32 sfnor_deinit(void);
extern void       sfnor_map(kal_uint32 off);
extern kal_uint32 sfnor_readHeader(kal_uint32 *blk, brom_bdev_cb_t cb);
extern kal_uint32 sfnor_findImage(kal_uint32 idx, brom_bdev_rec_t *rec);
extern kal_uint32 sfnor_load(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb);
extern void       sfnor_powerOn(void);
extern kal_uint32 sfnor_waitIdle(void);
extern kal_uint32 sfnor_powerOff(void);
extern kal_uint32 sfnor_detect(void);
extern void       sfnor_mapOn(void);
extern void       sfnor_mapOff(void);
extern void       sfnor_pinSave(void);
extern void       sfnor_pinRestore(void);
extern void       sfnorc_setMode(kal_uint32 mode);
extern void       sfnorc_run(void);
extern void       sfnorc_stop(void);
extern void       sfnor_cmd(kal_uint32 mode, const kal_uint8 *out, kal_uint8 *in,
                            kal_uint32 out_len, kal_uint32 in_len);
extern void       sfnor_sendList(const kal_uint8 *list);
extern kal_uint32 sfnorc_isIdle(void);
extern void       sfnor_sendListAlias(const kal_uint8 *list);
extern void       sfnor_readId(kal_uint8 *id);
extern kal_uint32 sfnorc_miscBit0(void);
extern kal_uint32 sfnorc_miscField(void);
extern void       sfnorc_kick(void);

/* br_main.c */
extern void       brom_flashMapOn(void);
extern void       brom_flashMapOff(void);

#endif /* __SFNOR_H__ */
