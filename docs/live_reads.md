# Live reads from a real MT6260A

Measured over the BROM link with `mtk_dump connect read32 ...` on the author's own
phone (read-only). Use them to check the reverse engineering; values can differ per
chip, boot path and moment.

Chip report: `BROM version 0x05, HW = 6260:8000, SW = CB00:0000`.

## 0xA0530000 .. 0xA053003F (L1 cache controller, `L1CACHE_BASE`)

| Offset | Value | Notes |
|---|---|---|
| +0x00 | 0x0000010D | `CACHE_CON`: `CACHESIZE(CACHE_8kB)` (0x100) \| `CNTEN0` \| `MPDEFEN` \| `MCEN` (0xD) |
| +0x04 | 0x00000003 | `CACHE_OP`: `CMDEN \| OP(OP_INVALL)` (0x03); BROM writes 0x03 or 0x13 (`OP_FLSALL`) |
| +0x08 | 0x00011E6B | `CACHE_HCNT0L`: cache hit counter 0 (low word) |
| +0x10 | 0x000122DB | `CACHE_CCNT0L`: cache access/cycle counter 0 (low word) |
| +0x28 | 1 | `CACHE_WAYPOLICY`: `PLC_LOWER` (1) |
| +0x2C | 1 | `CACHE_EN` / `MPU_CHANNEL_EN`: `CACHE_R00` (region 0 enabled) |
| +0x30..+0x3C | 1,1,1,1 | |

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

## 0xA0110000 (`BROM_SECCTL` / `SEJ_base + 0x00`)

Plain `READ32` (`0xD1`) via BROM returns `0x1D08` (`BROM_ERR_READ_DENIED`) because `{ BROM_SECCTL, 0xA0120000 }` is in `range_tab_b`. Running `unlock2120` + `simple_da mediatek_flash/payload/payload.bin 0x70008000` (`JUMP_DA`, `0xD5`) and then `READ32` `0xA0110000` read **`0x00011241`** (`00 01 12 41`):

- bits `3..0` = `1`: `BROM_BOOTCFG` = `1` (`brom_getBootCfg`, triggers `brom_secSetSeed()` in `brom_secEngineSetup()`)
- bit `4` = `0`: `brom_secCtlBit4()` did not run (`JUMP_DA` calls `brom_secHandoff(0)`, whereas `brom_secCtlBit4()` only runs in `brom_secHandoff(1)`)
- bit `6` = `1`: set by `brom_secCtlBit6()` in `brom_secEngineSetup()`
- bit `8` = `0`: `brom_secJtagSwConGet()` = `0`
- bit `9` = `1`: set by `brom_secCtlBit9c()` in `brom_secHandoff(0)` right before `JUMP_DA`
- bit `12` = `1`: hardware state (not written by BROM)
- bit `16` = `1`: `brom_secJtagDis()` = `1` (JTAG disabled in SEJ, even though `0xA01C0060` bit 0 `brom_scJtagDis()` is `0`)

USB IDs: this phone identifies as `0421:069C` in BROM download mode (hence `mtk_dump --id 0421:069c`).
