# FAKE MATCH notes

Places where the C carries a construct that only reproduces the original instruction
sequence (register allocation, scheduling or a dead instruction) and that the plain C
would not need. Each one keeps the behaviour identical; the source marks it with a bare
`/* FAKE MATCH */` comment and the explanation lives here.

| File | Function | Why |
|---|---|---|
| `src/br_GFH_parser.c` | `brom_imgFindSection` | this extra use gives total r3 (off r2, sec r1, len r7), as in the ROM |
| `src/br_bootimg.c` | `brom_imgScrub` | the ROM reads part, address and length through a second copy of rec |
| `src/br_range.c` | `None` | inline wrappers prevent base-literal CSE and let ADS interleave the two loads. |
| `src/br_rsa.c` | `brom_rsaStart` | these uses keep arg in r5 (ctx r4, key r6), as in the ROM |
| `src/br_sd_flash_spi_nand_bmt.c` | `snand_voteInfo` | the ROM keeps a stack copy of buf |
| `src/br_sd_flash_spi_nand_bmt.c` | `snand_probe` | volatile only keeps blk on the stack as in the ROM |
| `src/br_sd_flash_spi_nand_drv.c` | `snand_readSectors` | the ROM reads spare (a volatile parameter) once here and drops it |
| `src/br_sd_flash_spi_nand_drv.c` | `snand_read` | more uses of status give it r5, as in the ROM |
| `src/br_secsvc.c` | `brom_hashJob` | the copies of work only make ADS give it r5 (and opt r6) as in the ROM: * work and opt are used equally often and ADS breaks the tie the other way. The real * source is unknown; plain `work` gives the same behaviour. |
| `src/usbdl_usb.c` | `usbdl_detect` | the ROM places the success path after the shared return and branches back to it |
| `src/usbdl_usb_port.c` | `usbdl_rxPop` | the copy j = i inside the index keeps the ROM's operand order of the address add (adds r0, r0, r2); j is just i |
