#!/usr/bin/env python3
"""Byte-match the ROM's C library area against the ARM ADS 1.2 C library.

usage: tools/match_lib.py path/to/brom.bin [ADS_LIB_DIR]

The ROM was linked with the ADS 1.2 C library (see docs/NOTES.md, "Compiler").
This check needs only the library archives of an ADS 1.2 installation
(c_t__se.l, c_a__se.l, ...), not the ADS tools: it walks the ROM's library area
0xFFF0AC48 .. 0xFFF0B3AC, finds the library object whose code sits at each
address, places it there, applies its relocations itself (R_ARM_PC24,
R_ARM_THM_CALL, R_ARM_ABS32) and requires every byte to equal the ROM.  The
library code itself is never copied into this repository.

ADS_LIB_DIR defaults to $ADS12_LIB.  Without it the check is skipped (exit 0),
like tests/match_asm_rvct.sh: gcc stays the primary toolchain.
"""
import os, struct, sys

BASE = 0xFFF00000
AREA = (0xFFF0AC48, 0xFFF0B3AC)          # ROM library code (ends where bl_regionInit starts)
ARCHIVES = ("c_t__se.l", "c_t__sn.l", "c_t__ue.l", "c_t__un.l", "c_a__se.l", "c_a__sn.l", "c_a__ue.l", "c_a__un.l")
R_ARM_PC24, R_ARM_ABS32, R_ARM_REL32, R_ARM_THM_CALL = 1, 2, 3, 10


def members(path):
    data = open(path, "rb").read()
    if not data.startswith(b"!<arch>\n"):
        return
    pos, longnames = 8, b""
    while pos + 60 <= len(data):
        hdr = data[pos:pos + 60]
        name = hdr[:16].decode("latin1").strip()
        size = int(hdr[48:58].decode("latin1").strip() or 0)
        body = data[pos + 60:pos + 60 + size]
        if name == "//":
            longnames = body
        elif name.startswith("/") and name[1:].isdigit() and longnames:
            o = int(name[1:])
            name = longnames[o:longnames.index(b"\n", o)].decode("latin1")
        if name not in ("/", "//") and body.startswith(b"\x7fELF"):
            yield name.rstrip("/"), body
        pos += 60 + size + (size & 1)


class Obj:
    """The parts of an ELF32 little-endian relocatable object we need."""
    def __init__(self, label, data):
        self.label = label
        sh_off, = struct.unpack_from("<I", data, 0x20)
        sh_ent, sh_num, sh_str = struct.unpack_from("<HHH", data, 0x2E)
        secs = [struct.unpack_from("<10I", data, sh_off + i * sh_ent) for i in range(sh_num)]
        strtab = secs[sh_str]
        def nm(tab, o):
            s = data[tab[4] + o:]
            return s[:s.index(b"\0")].decode("latin1")
        self.secs = [(nm(strtab, s[0]), s) for s in secs]
        self.data = {}                     # section index -> bytes (PROGBITS only)
        for i, (n, s) in enumerate(self.secs):
            if s[1] == 1:
                self.data[i] = data[s[4]:s[4] + s[5]]
        self.syms, self.rels, self.sizes = [], {}, {}
        for i, (n, s) in enumerate(self.secs):
            if s[1] == 2:                  # SYMTAB
                st = self.secs[s[6]][1]
                for k in range(s[5] // 16):
                    name, value, size, info, other, shndx = struct.unpack_from("<IIIBBH", data, s[4] + 16 * k)
                    self.syms.append((nm(st, name), value, info, shndx))
                    self.sizes[len(self.syms) - 1] = size
        for i, (n, s) in enumerate(self.secs):
            if s[1] == 9:                  # REL
                self.rels[s[7]] = [struct.unpack_from("<II", data, s[4] + 8 * k) for k in range(s[5] // 8)]
        self.text = [i for i, (n, s) in enumerate(self.secs) if s[1] == 1 and s[2] & 4 and n.startswith(".text")]
        self.thumb_at = {}
        for i in self.text:                # mapping symbols $a / $t / $d
            maps = sorted((v, n[1]) for n, v, info, sh in self.syms if sh == i and n[:2] in ("$a", "$t", "$d"))
            self.thumb_at[i] = maps

    def is_thumb(self, sec, off):
        mode = "a"
        for v, m in self.thumb_at.get(sec, []):
            if v <= off and m in "at":
                mode = m
        return mode == "t"

    def masked(self, sec):
        """Offsets of relocated bytes in a code section."""
        out = set()
        for off, info in self.rels.get(sec, []):
            out.update(range(off, off + 4))
        return out


def find_layout(rom, objs, needed=frozenset()):
    """Walk the area: at each address the object whose code (relocated bytes masked) matches."""
    lay, pos = [], AREA[0]
    while pos < AREA[1]:
        hit = None
        for o in objs:
            for sec in o.text:
                code = o.data[sec]
                if not code or pos + len(code) > AREA[1] + 4:
                    continue
                m = o.masked(sec)
                r = rom[pos - BASE:pos - BASE + len(code)]
                if all(i in m or code[i] == r[i] for i in range(0, len(code))):
                    key = (len(code), -len(m), any(n in needed for n, v, i, sh in o.syms if sh == sec))
                    if hit is None or key > hit[2]:
                        hit = (o, sec, key)
        if hit is None:
            return lay, pos
        lay.append((pos, hit[0], hit[1]))
        hit = hit[:2]
        pos += (len(hit[0].data[hit[1]]) + 3) & ~3
    return lay, None


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    libdir = sys.argv[2] if len(sys.argv) > 2 else os.environ.get("ADS12_LIB", "")
    if not libdir or not os.path.isfile(os.path.join(libdir, "c_t__se.l")):
        print("match_lib: ADS 1.2 library not found (give ADS_LIB_DIR or set ADS12_LIB): skipped")
        return 0
    rom = open(sys.argv[1], "rb").read()
    objs = [Obj("%s(%s)" % (a, n), b) for a in ARCHIVES if os.path.isfile(os.path.join(libdir, a))
            for n, b in members(os.path.join(libdir, a))]
    lay, stuck = find_layout(rom, objs)
    if stuck is None:                  # second pass: among identical candidates take the one defining what others use
        defined = {n for p_, o, sec in lay for n, v, i, sh in o.syms if sh == sec}
        needed = {o.syms[info >> 8][0] for p_, o, sec in lay for off, info in o.rels.get(sec, [])} - defined
        lay, stuck = find_layout(rom, objs, frozenset(needed))
    absym = {n: v for o in objs for n, v, i, sh in o.syms if sh == 0xFFF1 and i >> 4 == 1}
    if stuck is not None:
        print("match_lib: no library object matches at 0x%08X" % stuck)
        return 1
    # global symbols of the placed objects
    gsym, placed = {}, {}
    for pos, o, sec in lay:
        placed[(id(o), sec)] = pos
        for n, v, info, sh in o.syms:
            if sh == sec and info >> 4 in (1, 2) and not n.startswith("$"):
                gsym.setdefault(n, pos + v + (1 if o.is_thumb(sec, v) else 0))
    bad, notes = 0, []
    for pos, o, sec in lay:
        code = bytearray(o.data[sec])
        for off, info in o.rels.get(sec, []):
            n, v, sinfo, sh = o.syms[info >> 8]
            typ, P = info & 0xFF, pos + off
            weak_undef = sh == 0 and sinfo >> 4 == 2
            if (id(o), sh) in placed:                                  # this section
                S = placed[(id(o), sh)] + v + (1 if o.is_thumb(sh, v) else 0)
            elif n in gsym:
                S = gsym[n]
            elif n in absym:
                S = absym[n]
            elif typ == R_ARM_THM_CALL and weak_undef:
                S = "next"                                              # weak, undefined: BL to the next instruction
            elif typ in (R_ARM_ABS32, R_ARM_REL32):
                S = None                                                # data section or symbol outside the ROM
            else:
                print("  %08X %s: unresolved %s" % (P, o.label, n)); bad += 1; continue
            if typ in (R_ARM_ABS32, R_ARM_REL32):
                if S is None:                                           # placed outside this area: take the ROM's word
                    notes.append("%08X %s: %s = 0x%08X in the ROM" % (P, o.label, n or "?", struct.unpack_from("<I", rom, P - BASE)[0]))
                    struct.pack_into("<I", code, off, struct.unpack_from("<I", rom, P - BASE)[0])
                    continue
                w, = struct.unpack_from("<I", code, off)
                struct.pack_into("<I", code, off, (S + w - (P if typ == R_ARM_REL32 else 0)) & 0xFFFFFFFF)
            elif typ == R_ARM_PC24:
                w, = struct.unpack_from("<I", code, off)
                a = (w & 0xFFFFFF) << 2
                a = a - (1 << 26) if a & (1 << 25) else a
                if S & 1 and (w >> 24) == 0xEB:                         # ARM BL to Thumb: BLX
                    d = (S & ~1) + a - P
                    w = 0xFA000000 | ((d >> 1) & 1) << 24
                elif S & 1:                                             # ARM B to Thumb: the __32 ARM entry
                    S = gsym.get("__32" + n, S)
                    d = (S & ~1) + a - P
                else:
                    d = S + a - P
                struct.pack_into("<I", code, off, (w & 0xFF000000) | ((d >> 2) & 0xFFFFFF))
            elif typ == R_ARM_THM_CALL:
                h1, h2 = struct.unpack_from("<HH", code, off)
                a = ((h1 & 0x7FF) << 12) | ((h2 & 0x7FF) << 1)
                a = a - (1 << 23) if a & (1 << 22) else a
                if S == "next":
                    d = 0; h2 = 0xF800
                elif S & 1:
                    d = (S & ~1) + a - P; h2 = 0xF800
                else:                                                   # Thumb BL to ARM: BLX
                    d = S + a - (P & ~3); h2 = 0xE800
                struct.pack_into("<HH", code, off, 0xF000 | ((d >> 12) & 0x7FF), h2 | ((d >> 1) & 0x7FF))
            else:
                print("  %08X %s: relocation type %d not handled" % (P, o.label, typ)); bad += 1
        r = rom[pos - BASE:pos - BASE + len(code)]
        same = bytes(code) == r
        names = ", ".join(n for n, v, i, sh in o.syms if sh == sec and i >> 4 == 1 and not n.startswith("$"))
        print("%08X %4d  %-26s %s  %s" % (pos, len(code), o.label, "identical" if same else "MISMATCH", names))
        if not same:
            bad += 1
            for i in range(0, len(code), 4):
                if code[i:i + 4] != r[i:i + 4]:
                    print("    +%03X lib %s rom %s" % (i, code[i:i + 4][::-1].hex(), r[i:i + 4][::-1].hex()))
        pad = rom[pos - BASE + len(code):pos - BASE + ((len(code) + 3) & ~3)]
        if pad.strip(b"\0"):
            print("    padding after the object is not zero: %s" % pad.hex()); bad += 1
    for n_ in notes:
        print("  note: " + n_)
    total = sum(len(o.data[s]) for p, o, s in lay)
    print("match_lib: %d objects, %d bytes: %s" % (len(lay), total, "all identical to the ROM" if not bad else "%d problems" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
