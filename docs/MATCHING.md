# FAKE MATCH notes

Places where the C carries a construct that only reproduces the original instruction
sequence (register allocation, scheduling or a dead instruction) and that the plain C
would not need. Each one keeps the behaviour identical; the source marks it with a bare
`/* FAKE MATCH */` comment and the explanation lives here.

| File | Function | Why |
|---|---|---|
| `src/br_GFH_parser.c` | `brom_imgFindSection` | this extra use gives total r3 (off r2, sec r1, len r7), as in the ROM |
| `src/br_bootdev.c` | `brom_bdevLoadRec` | this check jumps to the next statement. It gives the ROM's dead `mov r0, r4` after the call. |
| `src/br_bootimg.c` | `brom_imgScrub` | the ROM reads part, address and length through a second copy of rec |
| `src/br_range.c` | `None` | inline wrappers prevent base-literal CSE and let ADS interleave the two loads. |
| `src/br_rc_check.c` | `brom_rcRecCheck` | this check jumps to the next statement. It gives the ROM's dead `mov r0, r5` after the call. |
| `src/br_rsa.c` | `brom_rsaStart` | these uses keep arg in r5 (ctx r4, key r6), as in the ROM |
| `src/br_sd_flash_spi_nand_bmt.c` | `snand_voteInfo` | the ROM keeps a stack copy of buf |
| `src/br_sd_flash_spi_nand_bmt.c` | `snand_probe` | volatile only keeps blk on the stack as in the ROM |
| `src/br_sd_flash_spi_nand_drv.c` | `snand_readSectors` | the ROM reads spare (a volatile parameter) once here and drops it |
| `src/br_sd_flash_spi_nand_drv.c` | `snand_read` | more uses of status give it r5, as in the ROM |
| `src/br_sd_flash_spi_nand_map.c` | `snand_mapPage` | the copy of phys and the division through off only reproduce the ROM's * register use; the real source is unknown. |
| `src/br_sec_counter.c` | `brom_counterInit` | this check jumps to the code that follows anyway. It gives the ROM's dead `mov r0, r4` after the call. |
| `src/br_sec_counter.c` | `brom_counterCheck` | this check jumps to the next statement. It gives the ROM's dead `mov r0, r4` after the call (a check compiled out in the original?) |
| `src/br_secsvc.c` | `brom_cipherJob` | the check and the jump after it both go to done. It gives the ROM's dead `mov r0, r5` after the call. |
| `src/br_secsvc.c` | `brom_hashJob` | the copies of work only make ADS give it r5 (and opt r6) as in the ROM: * work and opt are used equally often and ADS breaks the tie the other way. The real * source is unknown; plain `work` gives the same behaviour. |
| `src/br_secsvc_img.c` | `brom_imgVerify` | the check and the jump after it both go to done. It gives the ROM's dead `mov r0, r4` after the call. |
| `src/usbdl_usb.c` | `usbdl_detect` | the ROM places the success path after the shared return and branches back to it |
| `src/usbdl_usb_port.c` | `usbdl_rxPop` | the copy j = i inside the index keeps the ROM's operand order of the address add (adds r0, r0, r2); j is just i |
