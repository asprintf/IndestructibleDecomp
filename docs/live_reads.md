# Live reads from a real MT6260A

Measured over the BROM link with `mtk_dump connect read32 ...` on the author's own
phone (read-only). Use them to check the reverse engineering; values can differ per
chip, boot path and moment.

Chip report: `BROM version 0x05, HW = 6260:8000, SW = CB00:0000`.

## 0xA0530000 .. 0xA053003F (memory-protection controller, name is a [guess])

| Offset | Value | Notes |
|---|---|---|
| +0x00 | 0x0000010D | control: 0xD | 0x100, i.e. enabled bit 0 set (the BROM sets it itself, sub_FFF00432) |
| +0x04 | 0x00000003 | mode, the BROM writes 3 or 0x13 |
| +0x08 | 0x00011E6B | in a block the BROM clears at setup (0x08..0x24); non-zero live, meaning unknown |
| +0x10 | 0x000122DB | same |
| +0x28..+0x3C | 1,1,1,1,1,1 | meaning unknown |
| +0x2C | 1 | region mask: region 0 enabled |

Consequence: bit 0 was clear when `brom_main` ran (otherwise it would have hung) and
is set later by the BROM, which the live value reflects.
