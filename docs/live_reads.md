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

## Protocol checks (2026-12-12, `mtk_dump --id 0421:069c connect get_meid read32 0x70004558 0x14 ...`)

Predicted from the reconstruction before the run; all matched.

| Probe | Seen | Reconstruction |
|---|---|---|
| `GET_VERSION` (0xFF) | `BROM version: 0x05` | `brom_commandLoop`: 0xFF answered with `BROM_VERSION`, no echo |
| `GET_BL_VER` (0xFE) | no answer line (the byte came back unchanged) | unknown commands are only echoed; a bootloader would answer with its version |
| `GET_ME_ID` (0xE1) | 16 bytes, then status OK (value not recorded) | `brom_cmdGetMeId`: length 16, data, status 0 |
| `READ32` 0x70004558, 5 words | refused ("unexpected response", nothing read) | 0x70004558 lies in `0x70003F60..0x70004764` (ROM range group mask 0x004, part of 0x19F), so `brom_checkAccess` gives 0x1D08 and `brom_cmdRead` sends only that status |
| `LEGACY_READ` 0x80000000.. | HW/SW codes read fine | address not in any range group |

A second run with `--verbose 2` (no `get_meid`) showed the bytes:

| Exchange | Bytes | Reconstruction |
|---|---|---|
| start handshake | host `a0 0a 50 05`, phone `5f f5 af fa` (each byte inverted) | `usbdl_waitStartCmd` (`0xFFF033D2`), not reconstructed yet |
| `GET_VERSION`, `GET_BL_VER` | `ff` -> `05`; `fe` -> `fe` | as above |
| `LEGACY_READ` 0x80000000..0x8000000C, 1 halfword each | echo, then `cb 00`, `00 00`, `62 60`, `80 00`; no status words | `brom_cmdRead(1, 1)` |
| `WRITE16` 0xA0030000 = 0x2200 (watchdog off) | echo addr/count, status `00 01`, value echoed, status `00 01` | `brom_cmdWrite`: the status sent is the byte-only range check result, `BROM_RANGE_FREE` = 1 |
| `READ32` 0x70004558, 5 words | echo addr/count, then only `1d 08` | `BROM_ERR_READ_DENIED`, single status, no data |

USB IDs: in download mode the phone enumerates as `0421:069C`, not MediaTek's `0E8D:0003`. The ROM holds
`0x0E8D` in the USB data at `0xFFF0B484` and no `0x069C` constant, so the IDs are replaced at run time (fuse or
configuration data, [guess]); to be found in the USB driver.
