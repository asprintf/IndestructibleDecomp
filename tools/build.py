#!/usr/bin/env python3
"""Build the reconstruction (no ROM dump needed).

Unreconstructed functions are linked as symbols at their ROM addresses (tools/gen_rom_syms.py),
so the image runs next to the original ROM in the differential tests.

Compiler: ARM ADS 1.2 (the ROM's own compiler, see docs/NOTES.md "Compiler") when it is installed,
otherwise GNU arm-none-eabi-gcc.  ADS is found when `tcc -vsn` reports ADS1.2: on PATH, or in the
folder named by $ADS_BIN.  BROM_CC=ads or BROM_CC=gcc (or --cc) forces one.

ADS build: a source file whose functions are all ARM in the ROM is compiled with armcc, any other
with tcc (ADS 1.2 has no #pragma arm); flags -O1 -cpu ARM926EJ-S -apcs /interwork.  The assembly
comes from the armasm copies in src/armasm/.  The C library comes from the ADS library, which is
byte-identical to the ROM's (tools/match_lib.py), so src/br_clib.c (the gcc stand-in) is left out.
Linked with armlink; old ADS ELF marks Thumb code with $t mapping symbols, not with bit 0.

usage: build.py OUTDIR [--cc auto|ads|gcc] [--keep-objs]
       writes OUTDIR/recon.elf and OUTDIR/recon.elf.bin; prints the compiler used
"""
import argparse, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
import progress

CODE_BASE = "0x20000000"
ADS_FLAGS = ["-O1", "-cpu", "ARM926EJ-S", "-apcs", "/interwork"]
ADS_LIBRARY_STANDIN = {"src/br_clib.c"}          # replaced by the ADS library in an ADS build
ADS_LIB = "c_t__un.l"                              # Thumb, interworking, no stack checking
# armlink scatter file: code at CODE_BASE, the ADS library's rand state where the ROM keeps it
SCATTER = """LR_RECON %s
{
    ER_RO %s
    {
        * (+RO)
    }
    ER_RW +0
    {
        * (+RW, +ZI)
    }
    ER_RAND 0x70004680 UNINIT
    {
        rand.o (+ZI)
    }
%s}
"""
# a C file that defines data objects of decomp/data_syms.tsv: its zero-initialised data area at
# the lowest of their addresses (the area holds them in definition order, as in the ROM)
DATA_REGION = """    ER_DATA_%s 0x%08X UNINIT
    {
        %s.o (+ZI)
    }
"""
# a C file that defines ROM constant tables (addresses in the ROM, 0xFFF00000 up) without their
# values: its read-only data area at the lowest of those addresses (the content is not ours to ship)
DATA_RO_REGION = """    ER_CONST_%s 0x%08X
    {
        %s.o (+RO-DATA)
    }
"""
ROM_BASE = 0xFFF00000
GCC = "arm-none-eabi-gcc"
# -fcommon: a data object a C file defines without a value merges into its absolute ROM address
# from rom_syms.S
GCC_FLAGS = ["-std=gnu89", "-Os", "-Wall", "-Wextra", "-march=armv5te", "-mthumb", "-mthumb-interwork",
             "-fcommon", "-ffreestanding", "-fno-builtin", "-nostdlib", "-nostartfiles"]


def find_ads():
    """Paths of the ADS 1.2 tools and library, or None."""
    path = os.environ.get("PATH", "")
    if os.environ.get("ADS_BIN"):
        path = os.environ["ADS_BIN"] + os.pathsep + path
    tools = {t: shutil.which(t, path=path) for t in ("tcc", "armcc", "armasm", "armlink", "fromelf")}
    if not all(tools.values()):
        return None
    try:
        vsn = subprocess.run([tools["tcc"], "-vsn"], capture_output=True, text=True, timeout=120)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if "ADS1.2" not in vsn.stdout + vsn.stderr:
        return None
    lib = Path(os.environ.get("ADS12_LIB") or Path(tools["armlink"]).resolve().parent.parent / "lib")
    if not (lib / ADS_LIB).is_file() and (lib / "armlib" / ADS_LIB).is_file():
        lib = lib / "armlib"                           # Unix install layout: lib/armlib
    if not (lib / ADS_LIB).is_file():
        sys.exit("build: ADS 1.2 found but not its library %s (set ADS12_LIB)" % (lib / ADS_LIB))
    tools["lib"] = str(lib / ADS_LIB)
    return tools


def arm_only(src):
    """True if every ROM function the file reconstructs is ARM code."""
    funcs = {int(l.split()[0], 16): l.split()[1] for l in open(ROOT / "decomp/funcs_rebased.txt") if l.strip()}
    a = [x for x in progress.addrs((ROOT / src).read_text()) if x in funcs]
    return bool(a) and all(funcs[x] == "0" for x in a)


def run(cmd, what):
    r = subprocess.run(cmd, capture_output=True, text=True)
    out = "\n".join(l for l in (r.stdout + r.stderr).splitlines()
                    if l.strip() and "fixme:" not in l and not l.startswith("Finished:"))
    if r.returncode != 0:
        sys.exit("build: %s failed\n%s" % (what, out))
    return out


def sources():
    c = sorted(str(p.relative_to(ROOT)) for p in (ROOT / "src").glob("*.c"))
    asm = sorted(str(p.relative_to(ROOT)) for p in (ROOT / "src").glob("*.S") if p.name != "bl_BOOTARM.S")
    return c, asm


def _c_globals(path):
    """Names of the non-static functions a C file defines (a plain scan, enough for br_clib.c)."""
    import re
    return re.findall(r"^(?!static)[A-Za-z_][\w \t\*]*?\b(\w+)\s*\([^;{]*\)\s*\n\{", path.read_text(), re.M)


def compile_ads(ads, out, c_files):
    """Compile with ADS; returns {src: object path}."""
    def one(src):
        cc = ads["armcc"] if arm_only(src) else ads["tcc"]
        obj = out / (Path(src).stem + ".o")
        msg = run([cc] + ADS_FLAGS + ["-I" + str(ROOT / "inc"), "-c", str(ROOT / src), "-o", str(obj)], src)
        if msg: print(msg)
        return src, obj
    with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        return dict(ex.map(one, c_files))


def build_ads(ads, out, keep):
    c_files, asm = sources()
    objs = compile_ads(ads, out, [f for f in c_files if f not in ADS_LIBRARY_STANDIN])
    armasm = []
    for f in asm:
        s = "src/armasm/%s.s" % Path(f).stem
        if not (ROOT / s).is_file():
            sys.exit("build: %s has no armasm copy %s" % (f, s))
        o = out / ("asm_" + Path(f).stem + ".o")
        run([ads["armasm"], "-cpu", "ARM926EJ-S", "-apcs", "/interwork", "-o", str(o), str(ROOT / s)], s)
        armasm.append((s, o))
    # library routines no C calls (memcmp, rand, ...) are kept too: a table that refers to every name
    # the gcc stand-in defines pulls them from the ADS library, so the tests find them in either build
    names = sorted(set().union(*[set(_c_globals(ROOT / f)) for f in ADS_LIBRARY_STANDIN]))
    refs = out / "lib_refs.s"
    refs.write_text("        AREA    |.constdata.lib_refs|, DATA, READONLY\n"
                    + "".join("        IMPORT  %s\n" % n for n in names)
                    + "".join("        DCD     %s\n" % n for n in names) + "        END\n")
    o = out / "asm_lib_refs.o"
    run([ads["armasm"], "-o", str(o), str(refs)], "lib_refs.s")
    armasm.append(("lib_refs", o))
    syms = out / "rom_syms.txt"
    subprocess.run([sys.executable, str(ROOT / "tools/gen_rom_syms.py"), str(syms), "--symdefs", "--except"]
                   + [s for s, _ in armasm if s != "lib_refs"], check=True, cwd=ROOT)
    elf = out / "recon.elf"
    scat = out / "recon.scat"
    sys.path.insert(0, str(ROOT / "tools"))
    import gen_rom_syms
    addr = gen_rom_syms.data_syms(); defs = gen_rom_syms.c_data_defs()
    files = {}; rofiles = {}
    for n, f in defs.items():
        (rofiles if addr[n] >= ROM_BASE else files).setdefault(f, []).append(addr[n])
    scat.write_text(SCATTER % (CODE_BASE, CODE_BASE, "".join(
        DATA_REGION % (Path(f).stem, min(a), Path(f).stem) for f, a in sorted(files.items())) + "".join(
        DATA_RO_REGION % (Path(f).stem, min(a), Path(f).stem) for f, a in sorted(rofiles.items()))))
    run([ads["armlink"], "-scatter", str(scat), "-entry", CODE_BASE, "-noremove", "-o", str(elf)]
        + [str(o) for o in objs.values()] + [str(o) for _, o in armasm] + [str(syms), ads["lib"]], "armlink")
    run([ads["fromelf"], "-nodebug", "-bin", "-o", str(elf) + ".bin", str(elf)], "fromelf")
    if defs:                                # each C-defined data object must sit at its ROM address
        syms = subprocess.run([ads["fromelf"], "-s", str(elf)], capture_output=True, text=True).stdout
        got = {m.group(1): int(m.group(2), 16) for m in re.finditer(r"^\s*\d+\s+(\w+)\s+(0x[0-9a-fA-F]+)", syms, re.M)}
        bad = ["%s at 0x%08X, ROM 0x%08X" % (n, got.get(n, 0), addr[n]) for n in sorted(defs) if got.get(n) != addr[n]]
        if bad:
            sys.exit("build: data not at its ROM address (definition order or a missing entry in"
                     " decomp/data_syms.tsv):\n  " + "\n  ".join(bad))
    if not keep:
        for o in list(objs.values()) + [o for _, o in armasm]: o.unlink()


def build_gcc(out):
    c_files, asm = sources()
    syms = out / "rom_syms.S"
    subprocess.run([sys.executable, str(ROOT / "tools/gen_rom_syms.py"), str(syms), "--except"] + asm,
                   check=True, cwd=ROOT)
    elf = out / "recon.elf"
    r = subprocess.run([GCC] + GCC_FLAGS + ["-I" + str(ROOT / "inc"), "-Wl,-Ttext=" + CODE_BASE, "-Wl,-e,0",
                        "-Wl,--no-warn-rwx-segments", "-o", str(elf)]
                       + [str(ROOT / f) for f in c_files + asm] + [str(ROOT / "tests/stub.c"), str(syms), "-lgcc"])
    if r.returncode != 0:
        sys.exit("build: gcc failed")
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", str(elf), str(elf) + ".bin"], check=True)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=Path)
    ap.add_argument("--cc", choices=("auto", "ads", "gcc"), default=os.environ.get("BROM_CC") or "auto")
    ap.add_argument("--keep-objs", action="store_true", help="keep the ADS object files in OUTDIR")
    a = ap.parse_args(argv)
    a.out.mkdir(parents=True, exist_ok=True)
    ads = find_ads() if a.cc in ("auto", "ads") else None
    if a.cc == "ads" and not ads:
        sys.exit("build: ADS 1.2 not found (put its bin folder on PATH or in ADS_BIN)")
    if ads:
        build_ads(ads, a.out.resolve(), a.keep_objs)
        print("build: ADS 1.2 (armcc/tcc -O1)")
    else:
        build_gcc(a.out.resolve())
        print("build: gcc (ADS 1.2 not found)" if a.cc == "auto" else "build: gcc")


if __name__ == "__main__":
    main()
