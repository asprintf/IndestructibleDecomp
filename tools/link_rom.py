#!/usr/bin/env python3
"""Link the full 65,536-byte MT6260A BROM (0xFFF00000..0xFFF0FFFF) with ARM ADS 1.2
and verify it byte-for-byte against a local brom.bin.

usage: tools/link_rom.py [path/to/brom.bin] [--out OUT.bin]

Reconstructs and links through armlink:
  - 0xFFF00000..0xFFF0B41F (46,112 B): all C sources, 2 armasm files,
    and 22 ADS 1.2 C library members (c_t__un.l) in ROM order.
  - 0xFFF0B420..0xFFF0FFFF (19,424 B): C/library .constdata sections and
    the constant tables defined in src/br_rom_tables_*.c.

The entire 65,536-byte image is built and linked standalone without reading
brom.bin (brom.bin is only used at the end for byte-by-byte comparison; pass
--out PATH to write the linked ROM image directly).

Exits 0 when ADS 1.2 is not installed (like tools/match_c.py and match_lib.py).
"""
import hashlib, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
import build, gen_rom_syms, match_c, match_lib

ROM_BASE = 0xFFF00000
LIB_BASE = 0xFFF0AC48
REGINIT_BASE = 0xFFF0B3AC
CODE_END = 0xFFF0B420
ROM_SIZE = 0x10000
EXPECTED_SHA256 = "a337595c1942aa6a3d2b6c60408772243eb72caccd1d25d9ad8b57ddda6d6259"

# Exact order of the 22 C library objects in 0xFFF0AC48..0xFFF0B3AB (from c_t__un.l).
LIB_MEMBERS = (
    "llmullu.o",
    "llmuluu.o",
    "llshl.o",
    "memcmp.o",
    "rand.o",
    "rt_memclr.o",
    "rt_memclr_w.o",
    "rt_memcpy.o",
    "rt_memcpy_w.o",
    "rt_memset.o",
    "rt_sdiv.o",
    "rt_udiv.o",
    "strcmp.o",
    "llmul3m.o",
    "rt_div0.o",
    "rt_raise.o",
    "__raise.o",
    "sys_exit.o",
    "callvia.o",
    "defsig.o",
    "use_semi.o",
    "sys_wrch.o",
)

def extract_lib_members(lib_path, out_dir):
    """Extract the 22 required member objects from c_t__un.l into out_dir."""
    wanted = set(LIB_MEMBERS)
    found = {}
    for name, body in match_lib.members(str(lib_path)):
        if name in wanted:
            found[name] = body
    missing = [m for m in LIB_MEMBERS if m not in found]
    if missing:
        sys.exit("link_rom: missing members in %s: %s" % (lib_path, ", ".join(missing)))
    paths = []
    for name in LIB_MEMBERS:
        p = out_dir / ("c_t__un_l__" + name)
        p.write_bytes(found[name])
        paths.append(p)
    return paths


def read_elf_region(elf_bytes, start, end):
    """Copy allocated PROGBITS sections intersecting [start, end) into a bytearray."""
    sh_off, = struct.unpack_from("<I", elf_bytes, 0x20)
    sh_ent, sh_num, _ = struct.unpack_from("<HHH", elf_bytes, 0x2E)
    secs = [struct.unpack_from("<10I", elf_bytes, sh_off + i * sh_ent) for i in range(sh_num)]
    out = bytearray(end - start)
    for _, stype, sflags, saddr, soff, ssize, _, _, _, _ in secs:
        if (sflags & 2) and stype == 1 and saddr < end and saddr + ssize > start:
            lo = max(saddr, start)
            hi = min(saddr + ssize, end)
            out[lo - start:hi - start] = elf_bytes[soff + (lo - saddr):soff + (hi - saddr)]
    return out


def main():
    import argparse
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom", nargs="?", type=Path, help="local brom.bin to compare against")
    ap.add_argument("--out", type=Path, help="write the linked 65,536-byte ROM image here")
    args = ap.parse_args()
    if not args.rom and not args.out:
        sys.exit(__doc__)

    rom = None
    if args.rom:
        rom = args.rom.read_bytes()
        if len(rom) != ROM_SIZE:
            sys.exit("link_rom: expected %d-byte ROM dump, got %d" % (ROM_SIZE, len(rom)))

    ads = build.find_ads()
    if not ads:
        print("link_rom: ADS 1.2 not found (PATH or ADS_BIN): skipped")
        return 0

    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        c_files, _ = build.sources()
        c_files = [f for f in c_files if f not in build.ADS_LIBRARY_STANDIN]
        objs = build.compile_ads(ads, out, c_files)

        asm_boot = out / "asm_bl_BOOTARM.o"
        asm_reg = out / "asm_bl_regioninit.o"

        build.run([ads["armasm"], "-cpu", "ARM926EJ-S", "-apcs", "/interwork",
                   "-o", str(asm_boot), str(ROOT / "src/armasm/bl_BOOTARM.s")], "bl_BOOTARM.s")
        build.run([ads["armasm"], "-cpu", "ARM926EJ-S", "-apcs", "/interwork",
                   "-o", str(asm_reg), str(ROOT / "src/armasm/bl_regioninit.s")], "bl_regioninit.s")

        lib_dir = out / "lib"
        lib_dir.mkdir()
        lib_objs = extract_lib_members(Path(ads["lib"]), lib_dir)

        c_layout = []
        for f in c_files:
            addrs = [a for _, a in match_c.c_functions(ROOT / f)]
            if not addrs:
                continue
            c_layout.append((min(addrs), f))
        c_layout.sort()

        addr_map = gen_rom_syms.data_syms()
        defs = gen_rom_syms.c_data_defs()
        symdefs = out / "data_syms.txt"
        sym_lines = ["#<SYMDEFS># generated by tools/link_rom.py"]
        for name, a in sorted(addr_map.items(), key=lambda kv: kv[1]):
            if name not in defs:
                sym_lines.append("0x%08X D %s" % (a, name))
        symdefs.write_text("\n".join(sym_lines) + "\n")

        ro_parts = ["    ER_BOOT 0x%08X\n    {\n        asm_bl_BOOTARM.o (+RO)\n    }" % ROM_BASE]
        for lo, f in c_layout:
            stem = Path(f).stem
            ro_parts.append("    ER_%s 0x%08X\n    {\n        %s.o (+RO-CODE)\n    }" % (stem, lo, stem))
        ro_parts.append("    ER_LIB 0x%08X\n    {\n%s\n    }" % (
            LIB_BASE, "\n".join("        %s (+RO-CODE)" % p.name for p in lib_objs)))
        ro_parts.append("    ER_REGIONINIT 0x%08X\n    {\n        asm_bl_regioninit.o (+RO)\n    }" % REGINIT_BASE)

        # Full 0xFFF0B420..0xFFF0FFFF layout (every single byte linked by armlink).
        data_parts = [
            "    ER_CONST_BMT     0xFFF0B420 { br_sd_flash_spi_nand_bmt.o (+RO-DATA) }",
            "    ER_CONST_OPS_USB 0xFFF0B440 { br_rom_tables_ops_usb.o (+RO-DATA) }",
            "    ER_CONST_DEC     0xFFF0B4EC { br_img_decrypt.o (+RO-DATA) }",
            "    ER_CONST_KEYS    0xFFF0B54C { br_rom_tables_keys.o (+RO-DATA) }",
            "    ER_CONST_NOPK    0xFFF0BBAC { br_secsvc_img.o (+RO-DATA) }",
            "    ER_CONST_SEC     0xFFF0BBC0 { br_rom_tables_sec.o (+RO-DATA) }",
            "    ER_CONST_UART    0xFFF0BDA0 { bl_UART.o (+RO-DATA) }",
            "    ER_CONST_BDEV    0xFFF0BDA4 { br_rom_tables_bdev.o (+RO-DATA) }",
            "    ER_CONST_SLOT    0xFFF0BE58 { br_handoff.o (+RO-DATA) }",
            "    ER_CONST_DEFSIG  0xFFF0BE5C { c_t__un_l__defsig.o (+RO-DATA) }",
            "    ER_CONST_INIT    0xFFF0BF88 { br_rom_tables_init.o (+RO-DATA) }",
            "    ER_CONST_FILL    0xFFF0C0B8 { br_rom_tables_fill.o (+RO-DATA) }",
            "    ER_CONST_PARK    0xFFF18000 { * (+RO-DATA)\n        sigdefs.o (+RO-CODE) }",
        ]

        files = {}
        for n, f in defs.items():
            if addr_map[n] < ROM_BASE:
                files.setdefault(f, []).append(addr_map[n])
        rw_parts = [
            "    ER_DATA_%s 0x%08X UNINIT\n    {\n        %s.o (+ZI)\n    }" % (Path(f).stem, min(a), Path(f).stem)
            for f, a in sorted(files.items())
        ]
        rw_parts.append("    ER_RAND 0x70004680 UNINIT\n    {\n        *rand.o (+ZI)\n    }")
        rw_parts.append("    ER_RW_PARK 0x70008000\n    {\n        * (+RW, +ZI)\n    }")

        scat = out / "rom.scat"
        scat.write_text(
            "LR_ROM 0x%08X\n{\n%s\n}\nLR_DATA 0x%08X\n{\n%s\n}\nLR_RAM 0x70004000\n{\n%s\n}\n"
            % (ROM_BASE, "\n".join(ro_parts), CODE_END, "\n".join(data_parts), "\n".join(rw_parts))
        )

        elf = out / "rom.elf"
        layout_files = {f for _, f in c_layout}
        c_objs = [str(objs[f]) for _, f in c_layout]
        c_objs += [str(objs[f]) for f in c_files if f not in layout_files]
        cmd = (
            [ads["armlink"], "-scatter", str(scat), "-entry", "0x%08X" % ROM_BASE, "-noremove", "-o", str(elf)]
            + [str(asm_boot), str(asm_reg)]
            + c_objs
            + [str(p) for p in lib_objs]
            + [str(symdefs), ads["lib"]]
        )
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("link_rom: armlink failed\n%s\n%s" % (r.stdout, r.stderr))

        full_img = bytes(read_elf_region(elf.read_bytes(), ROM_BASE, ROM_BASE + ROM_SIZE))
        if args.out:
            args.out.write_bytes(full_img)

        sha = hashlib.sha256(full_img).hexdigest()
        if rom is not None and full_img != rom:
            diffs = [ROM_BASE + i for i in range(ROM_SIZE) if full_img[i] != rom[i]]
            print("link_rom: MISMATCH in 0x%08X..0x%08X: %d / %d bytes differ (first at 0x%08X)"
                  % (ROM_BASE, ROM_BASE + ROM_SIZE - 1, len(diffs), ROM_SIZE, diffs[0]))
            return 1

        print("link_rom: standalone build 0x%08X..0x%08X (%d bytes, %d C + 2 asm + %d lib objects): %s"
              % (ROM_BASE, ROM_BASE + ROM_SIZE - 1, ROM_SIZE, len(c_layout), len(lib_objs),
                 "BYTE-IDENTICAL (0 diffs)" if rom is not None else "built"))
        print("  SHA-256: %s (%s)" % (sha, "MATCH" if sha == EXPECTED_SHA256 else "MISMATCH"))
        return 0 if sha == EXPECTED_SHA256 else 1


if __name__ == "__main__":
    sys.exit(main())
