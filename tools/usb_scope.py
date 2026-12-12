#!/usr/bin/env python3
"""Measure the USB download path: call graph from the ROM, then done/total.

usage: usb_scope.py path/to/brom.bin [--list] [--todo]

Edges come from the ROM itself (supply your own dump):
  * Thumb BL / BLX pairs and ARM BL / BLX,
  * literal-pool words a function loads (Thumb `LDR rd,[pc,#i]`, ARM `LDR rd,[pc,#i]`)
    that hold a function start (code pointers stored in tables or SRAM),
  * pointer tables: a literal that points into ROM data, or into the initialised
    .data image (SRAM 0x70003F60.. = ROM 0xFFF0BF88..), is scanned word by word
    while the words are function starts.
Status per function comes from tools/progress.py (tested / written / named).
"""
import struct, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import progress

B = 0xFFF00000
DATA_SRAM, DATA_ROM, DATA_LEN = 0x70003F60, 0xFFF0BF88, 0x130
# Roots of the USB download path (see docs/NOTES.md).
ROOTS = {
    "usb detect + start handshake": [0xFFF0357A, 0xFFF033D2],
    "command loop + handlers": [0xFFF096D8, 0xFFF090C8, 0xFFF08FEE, 0xFFF08F02, 0xFFF091A8, 0xFFF0920A, 0xFFF09570,
                                0xFFF0926C, 0xFFF08E54, 0xFFF093B6, 0xFFF0948A, 0xFFF094CA, 0xFFF0952C, 0xFFF09D2E],
    "leftovers": [0xFFF050E6, 0xFFF0047C, 0xFFF00646],
}
USB_LO, USB_HI = 0xFFF03340, 0xFFF04E00          # the whole USB driver region is in scope
# ADS 1.2 C library (not counted in the scope; src/brom_clib.c, byte match: tools/match_lib.py)
LIB = {0xFFF0ADE0: "__rt_memclr_w", 0xFFF0AEF4: "__rt_memcpy_w", 0xFFF0AE3C: "__rt_memcpy", 0xFFF0B11C: "strcmp",
       0xFFF0B054: "__rt_udiv",
       # added 2026-12-12 with the user's agreement, after reading each in the disassembly
       0xFFF0AC94: "memcmp", 0xFFF0ACEC: "srand", 0xFFF0AD48: "rand", 0xFFF0AF64: "__rt_memset",
       0xFFF0AF7C: "__rt_sdiv"}

def load(rom_path):
    rom = open(rom_path, "rb").read()
    m = progress.measure(progress.WorkTree(progress.ROOT))
    funcs = {a: (1 if t == "Thumb" else 0, m["sizes"][a]) for a, t in m["funcs"].items()}
    return rom, funcs, m

def word(rom, a):
    return struct.unpack_from("<I", rom, a - B)[0]

def edges(rom, funcs, f):
    thumb, size = funcs[f]
    code, lits = set(), set()
    if thumb:
        i = 0
        while i + 2 <= size:
            h1 = struct.unpack_from("<H", rom, f - B + i)[0]
            h2 = struct.unpack_from("<H", rom, f - B + i + 2)[0] if i + 4 <= size else 0
            if h1 & 0xF800 == 0xF000 and h2 & 0xE800 == 0xE800:
                off = ((h1 & 0x7FF) << 12) | ((h2 & 0x7FF) << 1)
                if off & 0x400000: off -= 0x800000
                t = f + i + 4 + off
                code.add(t & ~3 if h2 & 0x1000 == 0 else t); i += 4; continue
            if h1 & 0xF800 == 0x4800:
                la = ((f + i + 4) & ~3) + (h1 & 0xFF) * 4
                if B <= la < B + 0x10000 - 3: lits.add(word(rom, la))
            i += 2
    else:
        for i in range(0, size - 3, 4):
            w = word(rom, f + i)
            if (w >> 28) != 0xF and (w >> 24) & 0xF == 0xB:
                off = (w & 0xFFFFFF) << 2
                if off & 0x2000000: off -= 0x4000000
                code.add(f + i + 8 + off)
            elif (w >> 25) == 0x7D:
                off = (w & 0xFFFFFF) << 2
                if off & 0x2000000: off -= 0x4000000
                code.add(f + i + 8 + off + (2 if w & 0x1000000 else 0))
            elif w & 0x0F7F0000 == 0x051F0000:           # LDR rd,[pc,#+-imm]
                la = f + i + 8 + ((w & 0xFFF) if w & 0x800000 else -(w & 0xFFF))
                if B <= la < B + 0x10000 - 3: lits.add(word(rom, la))
    out = {c for c in code if c in funcs and c != f}
    for v in lits:
        tgt = v & ~1
        if tgt in funcs and tgt != f and (v & 1) == funcs[tgt][0]:
            out.add(tgt); continue
        # table in ROM data (not inside a function) or in the .data image; a ROM word
        # that holds a .data address (e.g. 0xFFF0B4E8 -> 0x70004060) is followed once
        if B <= v < B + 0x10000 - 3 and DATA_SRAM <= word(rom, v & ~3) < DATA_SRAM + DATA_LEN:
            v = word(rom, v & ~3)
        if DATA_SRAM <= v < DATA_SRAM + DATA_LEN:
            p, end = DATA_ROM + (v - DATA_SRAM), DATA_ROM + DATA_LEN
        elif B <= v < B + 0x10000 and not any(a <= v < a + s for a, (t, s) in funcs.items()):
            p, end = v & ~3, B + 0x10000
        else:
            continue
        miss = 0
        while p < end and miss < 2:              # allow one non-pointer gap (e.g. a 0 entry)
            w = word(rom, p); t = w & ~1
            if t in funcs and (w & 1) == funcs[t][0]: out.add(t); miss = 0
            else: miss += 1
            p += 4
    return out

def closure(rom, funcs, roots):
    seen, todo = set(), list(roots)
    while todo:
        f = todo.pop()
        if f in seen or f not in funcs: continue
        seen.add(f)
        if f in LIB: continue
        todo += list(edges(rom, funcs, f))
    return seen

def main():
    rom, funcs, m = load(sys.argv[1])
    st, names = m["status"], m["named"]
    roots = [a for g in ROOTS.values() for a in g] + [a for a in funcs if USB_LO <= a < USB_HI]
    scope = closure(rom, funcs, roots) - set(LIB)
    def summary(label, fs):
        done = [a for a in fs if st[a] == "tested"]
        sz = sum(funcs[a][1] for a in fs); dsz = sum(funcs[a][1] for a in done)
        print("%-30s %3d / %3d tested   %5d / %5d bytes (%4.1f%%)" % (label, len(done), len(fs), dsz, sz,
                                                                      100.0 * dsz / sz if sz else 0))
    summary("USB download path (total)", scope)
    summary("  driver 0xFFF03340..04E00", [a for a in scope if USB_LO <= a < USB_HI])
    summary("  outside the driver region", [a for a in scope if not USB_LO <= a < USB_HI])
    for g, rs in ROOTS.items():
        summary("  reached from " + g, closure(rom, funcs, rs) - set(LIB))
    if "--list" in sys.argv or "--todo" in sys.argv:
        for a in sorted(scope):
            if "--todo" in sys.argv and st[a] == "tested": continue
            nm = names.get(a, ("sub_%08X" % a, ""))[0]
            print("  %08X %-6s %5d  %-13s %s" % (a, "Thumb" if funcs[a][0] else "ARM", funcs[a][1], st[a], nm))

if __name__ == "__main__":
    main()
