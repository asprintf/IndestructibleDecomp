#!/usr/bin/env python3
"""Per-function byte match of the C reconstruction against the ROM, with ARM ADS 1.2.

usage: tools/match_c.py path/to/brom.bin [--write] [-v] [NAME ...]

Compiles src/*.c with ADS 1.2 exactly as tools/build.py does, then compares every function
that names its ROM address (`was <name> (0xFFFxxxxx)` in its header comment) with the ROM:
same instruction set, same instructions.  Link-dependent fields are compared by meaning:
  - BL/BLX: the called function's name (a ROM `bx pc` entry stub counts as the function after it)
  - literal loads: the loaded word, or the name of the function / ROM data it points to
  - ADR: only the register (where its data lands depends on the layout)
A function matches when its code is the ROM's, instruction for instruction; the trailing bytes of
the ROM function must then be its own literal pool or padding.  The score (0..1) of a function that
does not match is the share of equal instructions (difflib ratio), a hint of how close it is.

The library routines of src/br_clib.c are not compiled: the ADS build links the ADS library,
which tools/match_lib.py checks byte for byte (they are reported as "library").

--write  record the result in docs/progress/match.json (read by tools/progress.py)
-v       one line per function; NAME ...  only these functions, with an instruction diff

Needs ADS 1.2 (see tools/build.py); without it the check is skipped (exit 0).
"""
import argparse, difflib, json, re, struct, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
import build, match_lib, progress

BASE = 0xFFF00000
# ROM data objects that the C defines in another file and so references by name
ROM_DATA = {0xFFF0BE58: "g_brom_bdev_slot"}
# data objects the C declares extern and the link places at their addresses (gen_rom_syms.py)
DATA_SYMS = {l.split("\t")[1]: int(l.split("\t")[0], 16)
             for l in list(open(ROOT / "decomp/data_syms.tsv"))[1:] if l.strip()}
STUB = b"\x78\x47\xc0\x46"                 # bx pc; nop: Thumb entry of an ARM routine
DEF = re.compile(r"^[A-Za-z_][^;{}()\n:]*?\b(\w+)\s*\([^;{}/]*\)\s*\{", re.M)
BLOCK = re.compile(r"/\*{10,}.*?\*/", re.S)
WAS = re.compile(r"\bwas\s+\w+\s+\(0x(FFF[0-9A-Fa-f]{5})\)", re.I)


def c_functions(path):
    """[(name, rom_addr)] for functions whose header comment names a ROM address.  A header that
    names several addresses covers that many definitions after it, in order."""
    text = path.read_text()
    blocks = list(BLOCK.finditer(text))
    out = []
    for k, b in enumerate(blocks):
        addrs = [int(x, 16) for x in WAS.findall(b.group(0))]
        if not addrs:
            continue
        end = blocks[k + 1].start() if k + 1 < len(blocks) else len(text)
        defs = [m.group(1) for m in DEF.finditer(text, b.end(), end)]
        if len(defs) == len(addrs) or len(addrs) == 1:
            out += list(zip(defs, addrs))
        else:
            print("match_c: %s: header naming %d addresses is followed by %d functions: skipped"
                  % (path.name, len(addrs), len(defs)), file=sys.stderr)
    return out


class Rom:
    def __init__(self, data):
        self.data = data
        self.funcs = {}
        for l in open(ROOT / "decomp/funcs_rebased.txt"):
            p = l.split()
            if p:
                self.funcs[int(p[0], 16)] = (p[1] == "1", int(p[2]))
        self.name = {}
        for l in list(open(ROOT / "decomp/names.tsv"))[1:]:
            p = l.split("\t")
            self.name[int(p[0], 16)] = p[1]

    def u16(self, a): return struct.unpack_from("<H", self.data, a - BASE)[0]
    def u32(self, a): return struct.unpack_from("<I", self.data, a - BASE)[0]

    def target(self, a):
        a &= ~1
        if self.data[a - BASE:a - BASE + 4] == STUB and a + 4 in self.name:
            a += 4
        if a in self.funcs:
            return self.name.get(a, "sub_%08X" % a)    # gen_rom_syms.py links unnamed ones as sub_
        return self.name.get(a, "0x%08X" % a)

    def word(self, v):
        if (v & ~1) in self.funcs:
            return self.target(v)
        if v in ROM_DATA:
            return ROM_DATA[v]
        if BASE <= v < BASE + len(self.data):
            return "<rom-data>"
        return v


def tokens(code, thumb, start, call_at, lit_at, data_spans=()):
    """Instruction tokens of `code` (bytes at address `start`). call_at(off, target) gives the name
    of a BL target, lit_at(off_of_literal) the meaning of a literal word.  data_spans: (from, to)
    offsets of data inside the code (a literal pool after a branch), compared word by word through
    lit_at."""
    out, i, n = [], 0, len(code)
    while i < n:
        span = next((sp for sp in data_spans if sp[0] <= i < sp[1]), None)
        if span is not None:
            if (start + i) & 3 or i + 4 > span[1]:
                out.append(("PAD",) if i + 2 <= n else None); i += 2; continue
            out.append(("WORD", lit_at(i))); i += 4; continue
        if thumb:
            if i + 2 > n: break
            h = struct.unpack_from("<H", code, i)[0]
            if 0xF000 <= h < 0xF800 and i + 4 <= n:
                l = struct.unpack_from("<H", code, i + 2)[0]
                if l >= 0xE800:
                    off = ((h & 0x7FF) << 12 | (l & 0x7FF) << 1)
                    if off & 0x400000: off -= 0x800000
                    t = start + i + 4 + off
                    if l < 0xF800: t &= ~3             # BLX: ARM target
                    out.append(("BL", call_at(i, t))); i += 4; continue
            if 0xE000 <= h < 0xE800:
                off = (h & 0x7FF) << 1
                if off & 0x800: off -= 0x1000
                t = start + i + 4 + off
                if not (start <= t < start + n):             # tail call: the target's name
                    out.append(("B", call_at(i, t))); i += 2; continue
            if 0x4800 <= h < 0x5000:
                la = ((start + i + 4) & ~3) + (h & 0xFF) * 4
                out.append(("LDR", (h >> 8) & 7, lit_at(la - start))); i += 2; continue
            if 0xA000 <= h < 0xA800:
                out.append(("ADR", (h >> 8) & 7)); i += 2; continue
            out.append(h); i += 2
        else:
            if i + 4 > n: break
            w = struct.unpack_from("<I", code, i)[0]
            if (w & 0x0E000000) == 0x0A000000 or (w & 0xFE000000) == 0xFA000000:
                off = (w & 0xFFFFFF) << 2
                if off & 0x2000000: off -= 0x4000000
                t = start + i + 8 + off
                if (w & 0xFE000000) == 0xFA000000:
                    t += 2 * ((w >> 24) & 1); kind = "BL"
                else:
                    kind = "BL" if w & 0x01000000 else ("B", w >> 28)
                r = call_at(i, t)                 # a relocation (the called name) comes first
                if kind != "BL" and start <= t < start + n and str(r).startswith(("0x", "local+")):
                    r = "local+%d" % (t - start)      # a branch inside the function
                out.append((kind, r)); i += 4; continue
            if (w & 0x0F7F0000) == 0x051F0000:
                d = w & 0xFFF
                la = start + i + 8 + (d if w & 0x00800000 else -d)
                out.append(("LDR", (w >> 12) & 15, w & 0xF0400000, lit_at(la - start))); i += 4; continue
            if (w & 0x0FEF0000) in (0x028F0000, 0x024F0000):
                out.append(("ADR", (w >> 12) & 15)); i += 4; continue
            out.append(w); i += 4
    return out


class ObjFuncs:
    """Functions of one ADS object: name -> (section, offset, code bytes, thumb)."""
    def __init__(self, path):
        self.o = match_lib.Obj(path.name, path.read_bytes())
        self.funcs, self.at = {}, {}
        for k, (n, v, info, sh) in enumerate(self.o.syms):
            if info & 0xF == 2 and sh in self.o.data and not n.startswith("$"):
                self.funcs[n] = (sh, v, self.o.sizes[k])
                self.at[(sh, v)] = n
        # a data area this object defines: its ROM address, from a decomp/data_syms.tsv object in it
        self.secbase = {}
        for n, v, info, sh in self.o.syms:
            if info & 0xF == 1 and sh and n in DATA_SYMS:
                self.secbase[sh] = DATA_SYMS[n] - v
        self.rel = {}
        for sec, rels in self.o.rels.items():
            for off, info in rels:
                self.rel[(sec, off)] = self.o.syms[info >> 8]

    def code_end(self, sec, off, size):
        """End of code: the first data mapping symbol ($d) after the function's last code mapping
        symbol, else its size.  Data between two pieces of code (a switch's jump table) is compared
        as part of the code."""
        maps = self.o.thumb_at.get(sec, [])
        code = [v for v, m in maps if m in ("t", "a") and off <= v < off + size]
        last = max(code) if code else off
        ends = [v for v, m in maps if m == "d" and last < v < off + size]
        return min(ends) - off if ends else size

    def describe(self, sym, addend):
        n, v, info, sh = sym
        if sh == 0 and n in DATA_SYMS:                  # a data object placed at its ROM address
            return DATA_SYMS[n] + addend
        if sh in self.secbase:                          # this object's own data placed at its ROM address
            return self.secbase[sh] + v + addend
        if sh == 0:                                     # undefined: a function or data elsewhere
            return n if addend in (0, 1) else (n, addend)
        if info & 0xF == 2 or (sh, addend & ~1) in self.at:
            return self.at.get((sh, (v + addend) & ~1), n)
        return "<rom-data>"                             # this object's own data (strings, tables)


def compare(rom, obj, name, addr):
    sec, off, size = obj.funcs[name]
    rthumb, rsize = rom.funcs[addr]
    nxt = min([a for a in rom.funcs if a > addr] + [BASE + len(rom.data)])
    othumb = obj.o.is_thumb(sec, off)
    if othumb != rthumb:
        return "mode", 0.0, "ROM %s, ADS %s" % ("Thumb" if rthumb else "ARM", "Thumb" if othumb else "ARM"), None
    data = obj.o.data[sec]
    n = obj.code_end(sec, off, size)
    # literal pools between pieces of code (ADS dumps one after a branch when the range runs out)
    maps = sorted(obj.o.thumb_at.get(sec, []))
    spans = []
    for k, (v, m) in enumerate(maps):
        if m == "d" and off <= v < off + n:
            e = next((w for w, m2 in maps[k + 1:] if m2 in ("t", "a")), off + n)
            spans.append((v - off, min(e, off + n) - off))

    def o_call(i, t):
        s = obj.rel.get((sec, off + i))
        if s:
            return obj.describe(s, 0)
        return obj.at.get((sec, t & ~1), "local+%d" % (t - off))     # t: section offset
    def o_lit(lo):
        p = off + lo
        if p < 0 or p + 4 > len(data):
            return None
        w = struct.unpack_from("<I", data, p)[0]
        s = obj.rel.get((sec, p))
        if s:
            d = obj.describe(s, w)
            return rom.word(d) if isinstance(d, int) and BASE <= d < BASE + len(rom.data) else d
        # an absolute ROM address in the C (a ROM table or constant used by address) means the
        # same as that word in the ROM's literal pool
        return rom.word(w) if BASE <= w < BASE + len(rom.data) else w
    def r_call(i, t):
        return rom.target(t)
    def r_lit(lo):
        a = addr + lo
        return rom.word(rom.u32(a)) if BASE <= a < BASE + len(rom.data) - 3 else None

    # start = section offset: a Thumb literal address is word-aligned in the section, not in the function
    mine = tokens(data[off:off + n], othumb, off, o_call, o_lit, spans)
    theirs_all = rom.data[addr - BASE:addr - BASE + max(rsize, n)]
    theirs = tokens(theirs_all[:n], rthumb, addr, r_call, r_lit, spans)
    if rsize < n <= nxt - addr:
        rsize = n                           # IDA's size can leave out a return after a call that never returns
    ok = mine == theirs and n <= rsize
    if ok:
        # the rest of the ROM function must be literals this code loads, or padding
        lits = set()
        step = 2 if rthumb else 4
        for i in range(0, n, step):
            if rthumb:
                h = rom.u16(addr + i)
                if 0x4800 <= h < 0x5000:
                    lits.add(((addr + i + 4) & ~3) + (h & 0xFF) * 4)
            else:
                w = rom.u32(addr + i)
                if (w & 0x0F7F0000) == 0x051F0000:
                    d = w & 0xFFF; lits.add(addr + i + 8 + (d if w & 0x00800000 else -d))
        p = addr + n
        while p < addr + rsize:
            if p in lits: p += 4
            elif rom.data[p - BASE:p - BASE + 2] in (b"\x00\x00", b"\xc0\x46") and (p & 3) == 2: p += 2
            else: break
        if p < addr + rsize:
            return "size", 0.99, "code equal, but the ROM function has %d more bytes" % (addr + rsize - p), (mine, theirs)
        return "match", 1.0, "", (mine, theirs)
    score = difflib.SequenceMatcher(None, mine, theirs, autojunk=False).ratio()
    note = "" if n <= rsize else "ADS code is %d bytes longer" % (n - rsize)
    return "differs", score, note, (mine, theirs)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom")
    ap.add_argument("names", nargs="*")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    ads = build.find_ads()
    if not ads:
        print("match_c: ADS 1.2 not found (PATH or ADS_BIN): skipped")
        return 0
    rom = Rom(open(a.rom, "rb").read())
    c_files = sorted(str(p.relative_to(ROOT)) for p in (ROOT / "src").glob("*.c"))
    results = {}
    with tempfile.TemporaryDirectory() as tmp:
        if a.names:                                   # only the files that define the named functions
            c_files = [f for f in c_files if any(n in a.names for n, _ in c_functions(ROOT / f))]
        objs = build.compile_ads(ads, Path(tmp), [f for f in c_files if f not in build.ADS_LIBRARY_STANDIN])
        for f in c_files:
            for name, addr in c_functions(ROOT / f):
                if addr not in rom.funcs or (a.names and name not in a.names):
                    continue
                if f in build.ADS_LIBRARY_STANDIN:
                    results[addr] = (name, f, "library", 1.0, "ADS library, see tools/match_lib.py", None)
                    continue
                obj = ObjFuncs(objs[f])
                if name not in obj.funcs:
                    results[addr] = (name, f, "missing", 0.0, "not in the ADS object", None)
                    continue
                results[addr] = (name, f) + compare(rom, obj, name, addr)
    asm = set()
    for f in (ROOT / "src").glob("*.S"):              # byte-identical, tests/match_asm.sh
        asm |= progress.addrs(f.read_text())
    count = {}
    for addr in sorted(results):
        name, f, st, score, note, toks = results[addr]
        count[st] = count.get(st, 0) + 1
        if a.verbose or a.names:
            print("%08X %-28s %-8s %5.1f%% %s" % (addr, name, st, 100 * score, note))
        if a.names and toks and st != "match":
            fmt = lambda t: ("%04X" % t if t < 0x10000 else "%08X" % t) if isinstance(t, int) else repr(t)
            for l in difflib.unified_diff([fmt(t) for t in toks[1]], [fmt(t) for t in toks[0]],
                                          "ROM", "ADS", lineterm="", n=2):
                print("   " + l)
    matched = count.get("match", 0) + count.get("library", 0)
    print("match_c: %d of %d C functions byte-match with ADS 1.2 (%d C, %d library); %s"
          % (matched, len(results), count.get("match", 0), count.get("library", 0),
             ", ".join("%d %s" % (v, k) for k, v in sorted(count.items()) if k not in ("match", "library"))))
    if a.write and not a.names:
        out = {"compiler": "ARM ADS 1.2 [Build 805], armcc/tcc -O1 -cpu ARM926EJ-S -apcs /interwork",
               "generated_by": "tools/match_c.py",
               "functions": {"%08X" % addr: {"name": r[0], "status": r[2], "score": round(r[3], 3)}
                             for addr, r in sorted(results.items())},
               "assembly": sorted("%08X" % x for x in asm)}
        p = ROOT / "docs/progress/match.json"
        p.write_text(json.dumps(out, indent=1) + "\n")
        print("match_c: wrote", p.relative_to(ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main())
