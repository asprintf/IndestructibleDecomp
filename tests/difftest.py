#!/usr/bin/env python3
"""Differential test: original BROM functions (Unicorn) vs reconstructed C.

usage: difftest.py <brom.bin> <reconstructed.elf>
The ROM is mapped at 0xFFF00000.  Timer (0xA00C002C) and UART (0xA0080000)
are mocked.  Not shipped with the ROM; supply your own dump.
"""
import os, random, struct, subprocess, sys
from unicorn import *
from unicorn.arm_const import *

ROM_BASE, CODE_BASE = 0xFFF00000, 0x20000000
STACK_TOP, SRAM, TRAP = 0x30010000, 0x70004000, 0x40000000
STATE = 0x700040B4
ONLY = set(filter(None, os.environ.get("ONLY", "").split(",")))
_DECOMP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "decomp")
# ROM function names and sizes (to find a hooked callee's reconstructed copy, and to
# refuse stubs that would overwrite the next function).
NAMES = {int(l.split("\t")[0], 16): l.split("\t")[1] for l in open(os.path.join(_DECOMP, "names.tsv")).read().splitlines()[1:] if l}
FSIZE = {int(l.split()[0], 16): int(l.split()[2]) for l in open(os.path.join(_DECOMP, "funcs_rebased.txt")) if l.strip()}
FARM = {int(l.split()[0], 16) for l in open(os.path.join(_DECOMP, "funcs_rebased.txt")) if l.strip() and l.split()[1] == "0"}
STUB_LEN = lambda h: 28 if h in FARM else ((h + 12 + 3) & ~3) + 4 - h

def syms(elf):
    """name -> (address, is_thumb) from the ELF symbol table (Thumb functions have bit 0 set)."""
    out = subprocess.check_output(["arm-none-eabi-readelf", "-sW", elf]).decode()
    res = {}
    for l in out.splitlines():
        p = l.split()
        if len(p) >= 8 and p[3] == "FUNC":
            v = int(p[1], 16); res[p[7]] = (v & ~1, bool(v & 1), int(p[2]))
    return res

class Box:
    def __init__(self, rom, elf, mem_init, timer, hooks=None, alias=None, tick=0, budget=20000):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u = self.uc
        u.mem_map(ROM_BASE, 0x10000); u.mem_write(ROM_BASE, rom)
        u.mem_map(CODE_BASE, 0x10000)
        u.mem_write(CODE_BASE, open(elf + ".bin", "rb").read())
        u.mem_map(STACK_TOP - 0x10000, 0x10000)
        u.mem_map(0x70000000, 0x10000)
        u.mem_map(TRAP, 0x1000)
        u.mem_map(0xA0000000, 0x100000 * 16)
        self.uart = []; self.mmio = []; self.log = []; self.timer = timer; self.tick = tick; self.budget = budget
        u.mem_write(0xA0080014, struct.pack("<I", 0x20))       # UART LSR default: tx empty (a test may override)
        for a, b in mem_init.items(): u.mem_write(a, b)
        def rd(uc, access, addr, size, val, ud):
            if addr == 0xA00C002C:
                uc.mem_write(addr, struct.pack("<I", self.timer & 0xFFFFFFFF)); self.timer += self.tick
        def wr(uc, access, addr, size, val, ud):
            if addr == 0xA0080000: self.uart.append(val & 0xFF)
            else: self.mmio.append((addr, val & 0xFFFFFFFF))
        u.hook_add(UC_HOOK_MEM_READ, rd, begin=0xA00C002C, end=0xA00C002C)
        u.hook_add(UC_HOOK_MEM_WRITE, wr, begin=0xA0000000, end=0xA0FFFFFF)
        # Stubbed callees: a tiny Thumb stub is patched over each hooked function.
        # It stores r0-r2 into a magic block (the third store traps into Python),
        # loads the result Python wrote back and returns.  Identical for both sides.
        # hooks: {address: (name, fn(box, args)->r0)}.  alias: {ROM address: reconstructed
        # address}; the same stub (same slot) is patched over the reconstructed copy too, so a
        # reconstructed caller sees exactly what the ROM caller sees.
        MAGIC = 0x50000000
        u.mem_map(MAGIC, 0x1000); u.mem_map(0x41000000, 0x1000)
        slots = {}
        for idx, h in enumerate((hooks or {})):
            base = MAGIC + 16 * idx; slots[base + 8] = (base, hooks[h])
            for at in [h] + ([alias[h]] if alias and h in alias else []):
                if at in FARM:            # ARM-mode callee: same stub in ARM code, literal at +24
                    u.mem_write(at, struct.pack("<7I", 0xE59F3010, 0xE5830000, 0xE5831004, 0xE5832008,
                                                0xE593000C, 0xE12FFF1E, base))
                    continue
                lit = (at + 12 + 3) & ~3; imm = (lit - ((at + 4) & ~3)) // 4
                code = struct.pack("<6H", 0x4B00 | imm, 0x6018, 0x6059, 0x609A, 0x68D8, 0x4770)
                u.mem_write(at, code); u.mem_write(lit, struct.pack("<I", base))
        def trap(uc, access, addr, size, val, ud):
            base, (name, fn) = slots[addr]
            r0, r1 = struct.unpack("<II", bytes(uc.mem_read(base, 8)))
            args = [r0, r1, val & 0xFFFFFFFF]
            ret = fn(self, args) & 0xFFFFFFFF
            self.log.append((name, tuple(args), ret))
            uc.mem_write(base + 12, struct.pack("<I", ret))
        for addr in slots:
            u.hook_add(UC_HOOK_MEM_WRITE, trap, begin=addr, end=addr)

    def call(self, addr, thumb, args):
        u = self.uc
        for i, a in enumerate(args[:4]): u.reg_write(UC_ARM_REG_R0 + i, a & 0xFFFFFFFF)
        for i, a in enumerate(args[4:]): u.mem_write(STACK_TOP - 0x100 + 4 * i, struct.pack("<I", a & 0xFFFFFFFF))
        u.reg_write(UC_ARM_REG_SP, STACK_TOP - 0x100)
        u.reg_write(UC_ARM_REG_LR, TRAP | 1)       # return in Thumb mode via bx
        u.mem_write(TRAP, b"\x00\xbf" * 4)         # thumb nop
        try:
            u.emu_start(addr | (1 if thumb else 0), TRAP, count=self.budget)
            self.finished = (u.reg_read(UC_ARM_REG_PC) & ~1) == TRAP     # False: hung / ran out of budget
        except UcError as e:
            self.finished = "fault: %s" % e                               # compared like any other outcome
        return u.reg_read(UC_ARM_REG_R0)
    def sram(self):
        return (bytes(self.uc.mem_read(0x70000000, 0x8000)) + bytes(self.uc.mem_read(0xA0530000, 0x100))
                + bytes(self.uc.mem_read(0xA0540000, 0x100)))

def aliases(s, hooks):
    """ROM address -> reconstructed copy, for hooked callees that are already reconstructed."""
    out = {}
    for h in hooks or {}:
        if ROM_BASE <= h < ROM_BASE + 0x10000:
            if FSIZE.get(h, 0) < STUB_LEN(h):
                raise SystemExit("stub for 0x%08X (%d bytes) would overwrite the next function" % (h, FSIZE.get(h, 0)))
            n = NAMES.get(h, "sub_%08X" % h)
            if n in s and CODE_BASE <= s[n][0] < CODE_BASE + 0x10000:
                if s[n][2] < STUB_LEN(s[n][0]):
                    raise SystemExit("stub for reconstructed %s (%d bytes) does not fit" % (n, s[n][2]))
                out[h] = s[n][0]
    return out

def run(rom, elf, s, name, orig, thumb, args, mem, timer, hooks=None, tick=0, budget=20000, post=None):
    al = aliases(s, hooks)
    a = Box(rom, elf, mem, timer, hooks, al, tick, budget); b = Box(rom, elf, mem, timer, hooks, al, tick, budget)
    ra = a.call(orig, thumb, args); rb = b.call(s[name][0], s[name][1], args)
    if post: post(b)                                    # e.g. map reconstructed code addresses back to ROM ones
    return ((ra, a.sram(), bytes(a.uart), a.mmio, a.log, a.finished),
            (rb, b.sram(), bytes(b.uart), b.mmio, b.log, b.finished))

def main():
    rom = open(sys.argv[1], "rb").read(); elf = sys.argv[2]
    s = syms(elf); R = random.Random(1234); bad = 0; n = 0; per = {}
    def check(label, name, orig, thumb, args, mem, timer, cmp_ret=True, hooks=None, tick=0, budget=20000, post=None):
        nonlocal bad, n
        if ONLY and label.split()[0] not in ONLY: return     # ONLY=name1,name2 runs a subset
        o, m = run(rom, elf, s, name, orig, thumb, args, mem, timer, hooks, tick, budget, post); n += 1
        ok = (o[0] == m[0] or not cmp_ret) and o[1:] == m[1:]
        per.setdefault(label.split()[0], [0, 0, 0]); per[label.split()[0]][0] += 1
        if isinstance(o[5], str): per[label.split()[0]][2] += 1      # original faulted
        if not ok:
            bad += 1; per[label.split()[0]][1] += 1
            if bad <= 10:
                parts = [nm for i, nm in enumerate(("ret", "mem", "uart", "mmio", "calls", "outcome")) if o[i] != m[i] and (i or cmp_ret)]
                if o[1] != m[1]:
                    i = next(k for k in range(len(o[1])) if o[1][k] != m[1][k])
                    where = 0x70000000 + i if i < 0x8000 else (0xA0530000 + i - 0x8000 if i < 0x8100 else 0xA0540000 + i - 0x8100)
                    parts.append("first mem diff at 0x%08X (orig %02X mine %02X)" % (where, o[1][i], m[1][i]))
                if o[5] != m[5]: parts.append("outcome orig %r mine %r" % (o[5], m[5]))
                print("  differs:", ", ".join(parts))
            if bad <= 10: print("MISMATCH", label, [hex(x) for x in args], hex(timer),
                                "orig", hex(o[0]), o[2][:20], o[3][:3], o[4][:3], "mine", hex(m[0]), m[2][:20], m[3][:3], m[4][:3])
    edge = [0, 1, 2, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFE, 0xFFFFFFFF]
    for t in edge + [R.getrandbits(32) for _ in range(20)]:
        check("getTick", "bl_getTick", ROM_BASE + 0xAAF8, False, [], {}, t)
    for _ in range(600):
        st, du, now = [R.choice(edge + [R.getrandbits(32)]) for _ in range(3)]
        check("isTimeout", "bl_isTimeout", ROM_BASE + 0xAB04, False, [st, du], {}, now)
    for ms in edge + [0x28400, 0x2843D, 0x2843E, 0x2843F, 164926, 1000, 60000] + [R.getrandbits(18) for _ in range(500)]:
        check("msToTicks", "bl_msToTicks", ROM_BASE + 0xAB98, False, [ms], {}, 0)
    for c in range(256):
        check("uartPutChar", "bl_uartPutChar", ROM_BASE + 0x9870, True, [c], {}, 0, cmp_ret=False)
    # log print: param block variants
    P = 0x70004300
    for flags in (0, 2, 4, 8, 12, 0x18, 0x1C, 0x80):
        for msg in (b"", b"custom message!", b"x" * 64):
            blk = struct.pack("<IIII", 0, 0, flags, 0) + msg.ljust(64, b"\0")
            mem = {P: blk, STATE + 0x28: struct.pack("<I", P)}
            sp = 0x70004800
            for text in (b"[USBDL] hello\0", b"\0", b"A" * 80 + b"\0"):
                mem2 = dict(mem); mem2[sp] = text
                check("log flags=%x" % flags, "usbdl_log_print", ROM_BASE + 0x3382, True, [sp], mem2, 0, cmp_ret=False)
    mem = {STATE + 0x28: struct.pack("<I", 0)}
    for text in (b"[USBDL] hello\0", b"\0"):
        mem2 = dict(mem); mem2[0x70004800] = text
        check("log noparam", "usbdl_log_print", ROM_BASE + 0x3382, True, [0x70004800], mem2, 0, cmp_ret=False)
    # host wait
    for _ in range(600):
        st = bytearray(0x30)
        st[0x5] = R.choice([0, 1])                       # +0x5 timeout_enabled (0x700040B9)
        struct.pack_into("<IIII", st, 0x8, R.getrandbits(32), R.choice([0, 100, R.getrandbits(32)]), 0, 0)
        struct.pack_into("<II", st, 0x1C, R.getrandbits(32), R.choice([0, 100, R.getrandbits(32)]))
        struct.pack_into("<I", st, 0x28, 0)
        mem = {STATE: bytes(st)}
        check("hostWait", "usbdl_hostWait", ROM_BASE + 0x35FE, True, [], mem, R.getrandbits(32))

    for t in edge + [R.getrandbits(32) for _ in range(20)]:
        check("getTimeStamp", "bl_getTimeStamp", ROM_BASE + 0x6BC, True, [], {}, t)
    # ---- watchdog kick
    check("watchdog", "bl_watchdogKick", ROM_BASE + 0x89DC, True, [], {}, 0, cmp_ret=False)
    # ---- time stamp table
    TS, TAB = 0x70004764, 0x70004900
    MAGIC = 0x83B0CDF4
    def ts_mem(magic, entry_ids):
        mem = {TS + 0x10: struct.pack("<II", TAB, magic)}
        blob = bytearray(4 + 45 * 24 + 16)
        for i in range(45):
            struct.pack_into("<B3xIIIII", blob, 4 + 24 * i, entry_ids[i], R.getrandbits(32), R.getrandbits(32), R.getrandbits(32), R.getrandbits(32), R.getrandbits(32))
        mem[TAB] = bytes(blob); return mem
    for _ in range(500):
        magic = R.choice([MAGIC, MAGIC, MAGIC, 0, R.getrandbits(32)])
        ids = [R.choice([0xFF, R.randrange(45), 0xFF]) for _ in range(45)]
        idv = R.choice([0, 1, 43, 44, 45, 46, 255, 0x100, R.getrandbits(32), R.randrange(45)])
        t = R.getrandbits(32)
        check("tsMark", "bl_timeStampMark", ROM_BASE + 0x5EC, True, [idv, R.choice([0, 1, 5, 0xFFFFFFFF])], ts_mem(magic, ids), t, cmp_ret=False)
        check("tsInfo", "bl_timeStampSetInfo", ROM_BASE + 0x61C, True,
              [idv, R.getrandbits(32), R.getrandbits(32), R.getrandbits(32)], ts_mem(magic, ids), t, cmp_ret=False)
    # ---- USB byte loops (callees stubbed identically on both sides)
    RECV, SEND = ROM_BASE + 0x48BA, ROM_BASE + 0x47F4
    BUF = 0x70004C00
    seq = [R.getrandbits(8) for _ in range(64)]
    def only(n, fn):
        """Log only the first n argument registers (the callee's real parameters)."""
        def w(box, args):
            r = fn(box, args); args[n:] = [0] * (3 - n); return r
        return w
    def recv_fn(box, args):
        i = sum(1 for e in box.log if e[0] == "recv"); return seq[i % 64]
    hooks = {RECV: ("recv", only(0, recv_fn)), SEND: ("send", only(1, lambda box, args: 0))}
    for cnt in list(range(0, 20)) + [63, 64, 65]:
        check("readBytes", "usbdl_readBytes", ROM_BASE + 0x3638, True, [BUF, cnt], {BUF: b"\xAA" * 80}, 0, hooks=hooks)
        check("writeBytes", "usbdl_writeBytes", ROM_BASE + 0x3652, True, [BUF, cnt], {BUF: bytes(range(80))}, 0, hooks=hooks)
    # ---- sendWord32 through SRAM function pointers
    IO = 0x70004558
    WR, FL = 0x41000000, 0x41000010
    def wr_fn(box, args):
        args[0] = bytes(box.uc.mem_read(args[0], 1))[0]   # log the byte, not its (stack) address
        return 7
    hooks = {WR: ("write", wr_fn), FL: ("flush", only(0, lambda box, args: 0x1234))}
    for v in edge + [R.getrandbits(32) for _ in range(40)] + [0x01020304, 0xA00A5005]:
        for flag in (0, 1, 0xFFFFFFFF, 3):
            for flp in (FL, 0):
                mem = {IO + 8: struct.pack("<II", WR | 1, (flp | 1) if flp else 0)}
                check("sendWord32", "brom_sendWord32", ROM_BASE + 0x8B32, True, [v, flag], mem, 0, hooks=hooks)

    # ---- timer control
    for mode in (0, 1, 2, 3, 0xFFFFFFFF, 0x80000000):
        check("timerStart", "bl_timerStart", ROM_BASE + 0xAA98, False, [mode], {}, 0, cmp_ret=False)
    check("timerStop", "bl_timerStop", ROM_BASE + 0xAABC, False, [], {}, 0, cmp_ret=False)
    for en in (0, 1, 2, 0xFFFFFFFF, 0x100):
        check("timerInit", "bl_timerInit", ROM_BASE + 0xAACC, False, [en], {}, 0, cmp_ret=False)
    # ---- region init: random SRAM, compare everything afterwards
    for _ in range(10):
        check("regionInit", "bl_regionInit", ROM_BASE + 0xB3AC, False, [], {0x70003000: bytes(R.getrandbits(8) for _ in range(0x2000))}, 0, cmp_ret=False)
    for _ in range(300):
        src = ROM_BASE + 4 * R.randrange(0x4000 - 64)
        dst = 0x70003800 + 4 * R.randrange(0x200)
        end = dst + R.choice([0, 4, 8, 4 * R.randrange(0x80), -4 & 0xFFFFFFFF, 0xFFFFFFFC, 0])
        end &= 0xFFFFFFFF
        mem = {0x70003000: bytes(R.getrandbits(8) for _ in range(0x2000))}
        check("copyWords", "bl_copyWords", ROM_BASE + 0xB3E4, False, [src, dst, end if end < 0x70005000 or end > 0xFFFF0000 else dst + 16], mem, 0, cmp_ret=False)
        st = 0x70003800 + 4 * R.randrange(0x200)
        en = st + R.choice([0, 4, 4 * R.randrange(0x80)])
        check("zeroWords", "bl_zeroWords", ROM_BASE + 0xB3F8, False, [st, en], mem, 0, cmp_ret=False)

    # ---- gate / main / time-stamp hand-over
    GATE = 0xA0530000
    for v in (0, 2, 4, 0x80000000, 0xFFFFFFFE, 1, 3, 0xFFFFFFFF):
        mem = {GATE: struct.pack("<I", v)}
        check("gateBitSet", "brom_mpuIsEnabled", ROM_BASE + 0x422, True, [], mem, 0)
        check("gateCheck", "brom_mpuCheck", ROM_BASE + 0x266, True, [], mem, 0)
        check("haltIfGated", "brom_haltIfMpuEnabled", ROM_BASE + 0x140, True, [], mem, 0, cmp_ret=False)
    BOOT, SEL = ROM_BASE + 0x85A0, ROM_BASE + 0x8A16
    mh = {BOOT: ("bootMain", only(0, lambda box, args: 0)), SEL: ("selectTransport", only(1, lambda box, args: 0))}
    for v in (0, 2, 0x80000000):
        check("main", "brom_main", ROM_BASE + 0x8148, True, [], {GATE: struct.pack("<I", v)}, 0, cmp_ret=False, hooks=mh)
    for _ in range(300):
        sig1 = R.choice([0x454D4954, 0x454D4954, R.getrandbits(32)])
        sig2 = R.choice([0x504D5453, 0x504D5453, R.getrandbits(32)])
        srct = R.choice([0, TAB, TAB, 0x70004980])
        blob = struct.pack("<IIIB3x", sig1, sig2, srct, R.choice([0, 1, 2, 3, 7, 255, R.getrandbits(8)]))
        rnd = bytes(R.getrandbits(8) for _ in range(0x1000))
        mem = {0x70004000: rnd, TS: blob + struct.pack("<II", R.getrandbits(32), R.getrandbits(32))}
        check("tsInit", "bl_timeStampInit", ROM_BASE + 0x590, True, [], mem, 0, cmp_ret=False)
        check("tsClear", "bl_timeStampClear", ROM_BASE + 0x578, True, [TAB], {0x70004000: rnd}, 0, cmp_ret=False)

    # ---- protection controller
    def regs(zero_mask=False):
        blk = bytearray(R.getrandbits(8) for _ in range(0x100)); blk2 = bytearray(R.getrandbits(8) for _ in range(0x100))
        if zero_mask: blk[0x2C:0x30] = b"\0\0\0\0"
        return {0xA0530000: bytes(blk), 0xA0540000: bytes(blk2)}
    def tables(n_a, n_b):
        def tab(n):
            out = bytearray()
            for i in range(8):
                st = 0xFFFFFFFF if i == n else R.choice([0, 0x1000, R.getrandbits(32) & ~1, 0xFFF00000])
                out += struct.pack("<IIB3x", st, R.getrandbits(32), R.choice([0, 1, 2, 0xFF]))
            return bytes(out)
        return {0x70003F60: tab(n_a), 0x70003FC0: tab(n_b)}
    for _ in range(40):
        check("mpuIsEnabled", "brom_mpuIsEnabled", ROM_BASE + 0x422, True, [], regs(), 0)
        check("mpuSetMode3", "brom_mpuSetMode3", ROM_BASE + 0x340, True, [], regs(), 0, cmp_ret=False)
        check("mpuSetMode13", "brom_mpuSetMode13", ROM_BASE + 0x348, True, [], regs(), 0, cmp_ret=False)
        check("mpuClearStatus", "brom_mpuClearStatus", ROM_BASE + 0x350, True, [], regs(), 0, cmp_ret=False)
        check("mpuClearRegions", "brom_mpuClearRegions", ROM_BASE + 0x3CC, True, [], regs(), 0, cmp_ret=False)
        check("mpuEnable", "brom_mpuEnable", ROM_BASE + 0x432, True, [], regs(R.choice([True, False])), 0)
    for _ in range(200):          # 4 KB-aligned starts/sizes, incl. wrap-around of start + size
        st = R.choice([0, 0x1000, 0xFFF00000, 0xFFFFF000, R.getrandbits(32) & ~0xFFF, 0x70003000])
        sz = R.choice([0, 0x1000, 0x10000, 0x400000, 0x1000 * R.randrange(0x400), 0xFFFFF000, 0xFFF, 0x1001])
        check("mpuSetRegion", "brom_mpuSetRegion", ROM_BASE + 0x366, True, [R.randrange(16), st, sz], regs(), 0)
    for _ in range(300):
        check("mpuSetRegion", "brom_mpuSetRegion", ROM_BASE + 0x366, True,
              [R.choice([0, 5, 15, 16, 17, 0xFFFFFFFF, R.randrange(16)]), R.getrandbits(32), R.choice([0, 0x1000, R.getrandbits(32)])], regs(), 0)
        check("mpuEnableRegion", "brom_mpuEnableRegion", ROM_BASE + 0x39E, True,
              [R.choice([0, 7, 15, 16, 31, 32, 0xFFFFFFFF, R.randrange(16)]), R.choice([0, 1, 2, 0xFFFFFFFF])], regs(), 0, cmp_ret=False)
    for fl in (0, 0x100, 0x200, 0x300, 0x1, 0xFFFFFFFF, 0x80000000):
        for _ in range(10):
            check("mpuInit", "brom_mpuInit", ROM_BASE + 0x3FA, True, [fl], regs(), 0, cmp_ret=False)
    for mode in (0, 1, 2, 3, 0xFFFFFFFF, 0x80000000):
        for _ in range(10):
            check("mpuReset", "brom_mpuReset", ROM_BASE + 0x44C, True, [mode], regs(), 0, cmp_ret=False)
    for _ in range(300):
        m = regs(R.choice([True, False])); m.update(tables(R.randrange(0, 10), R.randrange(0, 10)))
        check("mpuSetupRegions", "brom_mpuSetupRegions", ROM_BASE + 0x26E, True, [], m, 0)
    # ---- configuration readers
    CFG, BOOTCFG = 0xA01C0120, 0xA0110000
    cfgv = edge + [0x80, 0x100, 0x180, 0x7F, 0xFFFFFE7F] + [R.getrandbits(32) for _ in range(30)]
    for v in cfgv:
        check("hwCfgBit7", "brom_hwCfgBit7", ROM_BASE + 0xA9D0, True, [], {CFG: struct.pack("<I", v)}, 0)
        check("hwCfgBit8", "brom_hwCfgBit8", ROM_BASE + 0xA9DA, True, [], {CFG: struct.pack("<I", v)}, 0)
    for v in list(range(32)) + [0xFFFFFFF7, 0x12345671] + [R.getrandbits(32) for _ in range(30)]:
        check("getBootCfg", "brom_getBootCfg", ROM_BASE + 0xA9EC, True, [0x70004800], {BOOTCFG: struct.pack("<I", v), 0x70004800: b"\xAA" * 8}, 0)
    # ---- protection wrappers (real callees on both sides)
    def tables0(n_a, n_b):
        def tab(n):
            out = bytearray()
            for i in range(8):
                st = 0xFFFFFFFF if i == n else R.choice([0, 0, 0x1000, R.getrandbits(32) & ~1, 0xFFF00000])
                out += struct.pack("<IIB3x", st, R.choice([0x10000, 0x400000, R.getrandbits(32)]), R.choice([0, 1, 2, 0xFF]))
            return bytes(out)
        return {0x70003F60: tab(n_a), 0x70003FC0: tab(n_b)}
    wrappers = [("mpuStart", "brom_mpuStart", ROM_BASE + 0x14E, False), ("mpuStop", "brom_mpuStop", ROM_BASE + 0x172, False),
                ("mpuIsActive", "brom_mpuIsActive", ROM_BASE + 0x186, True), ("mpuRestart", "brom_mpuRestartOpenAddr0", ROM_BASE + 0x19A, False),
                ("mpuModeB1B2", "brom_mpuModeBIfOn_1B2", ROM_BASE + 0x1B2, False), ("mpuModeBA1CA", "brom_mpuModeBAIfOn", ROM_BASE + 0x1CA, False),
                ("mpuModeB1E2", "brom_mpuModeBIfOn_1E2", ROM_BASE + 0x1E2, False), ("mpuProgram", "brom_mpuProgramRegions", ROM_BASE + 0x200, False),
                ("mpuHook", "brom_mpuHookBefore", ROM_BASE + 0x242, False), ("mpuHook", "brom_mpuHookAfter", ROM_BASE + 0x244, False),
                ("mpuUnprotect0", "brom_mpuUnprotectAddr0", ROM_BASE + 0x246, False), ("mpuDisable", "brom_mpuDisableRegions", ROM_BASE + 0x2C4, False),
                ("mpuMode31A", "brom_mpuModeB_31A", ROM_BASE + 0x31A, False), ("mpuMode322", "brom_mpuModeBA", ROM_BASE + 0x322, False),
                ("mpuMode32E", "brom_mpuModeB_32E", ROM_BASE + 0x32E, False)]
    for _ in range(120):
        m = regs(R.choice([True, False])); m.update(tables0(R.randrange(0, 10), R.randrange(0, 10)))
        m[CFG] = struct.pack("<I", R.choice([0, 0, 0x80, R.getrandbits(32)]))
        m[0x70004090] = bytes([R.choice([0, 0, 1, 0xFF])])
        for label, name, addr, ret in wrappers:
            check(label, name, addr, True, [], m, 0, cmp_ret=ret)
    batch2(check, R, edge, only, regs, tables0)
    batch3(check, R, edge, only, s)
    for k, (c, b, f) in per.items():
        print("  %-14s %5d cases  %4d mismatches%s" % (k, c, b, "  (%d end in a fault)" % f if f else ""))
    print("cases %d, mismatches %d" % (n, bad)); return bad


# ---------------------------------------------------------------------------
# Batch 2: log buffer, watchdog, configuration wait, boot image, memory ranges,
# boot retry and the boot logic (0xFFF08160 .. 0xFFF08BB6 and helpers).
# ---------------------------------------------------------------------------
LOG, LOGBUF, RETRY, IMG, IO = 0x70004514, 0x700061CC, 0x700061B8, 0x70006554, 0x70004558
U32 = lambda *v: struct.pack("<%dI" % len(v), *[x & 0xFFFFFFFF for x in v])

def batch2(check, R, edge, only, regs, tables0):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    def log_mem(used=None, kind=None):
        blk = bytearray(rb(0x34))
        struct.pack_into("<I", blk, 4, R.choice([0, 1, 0x2F0, 0x2FF, 0x300, R.randrange(0x301)]) if used is None else used)
        struct.pack_into("<I", blk, 0xC, R.choice([0, 1, 2, 3, R.getrandbits(32)]) if kind is None else kind)
        return {LOG: bytes(blk), LOGBUF - 0x10: rb(0x320)}
    # io write / flush pointers (as in the sendWord32 test)
    WR, FL, CLOSE = 0x41000000, 0x41000010, 0x41000030
    def io_mem(flush=True, transport=None):
        return {IO: U32(R.choice([0, 1, 2, 0x101]) if transport is None else transport, 0, WR | 1, (FL | 1) if flush else 0, CLOSE | 1)}
    def wr_fn(box, args):
        args[2] = 0; args[0] = hash(bytes(box.uc.mem_read(args[0], min(args[1], 0x300))))  # log content, not address
        return 3
    io_hooks = {WR: ("write", wr_fn), FL: ("flush", only(0, lambda box, args: 9)), CLOSE: ("drain", only(0, lambda box, args: 0))}

    # ---- log buffer
    for v in list(range(40)) + edge:
        check("hexDigit", "brom_hexDigit", ROM_BASE + 0x87BA, True, [v], {}, 0)
    for _ in range(150):
        check("hexFormat", "brom_hexFormat", ROM_BASE + 0x87CA, True, [R.getrandbits(32), 0x70004800, R.choice(list(range(13)) + [0xFFFFFFFF])],
              {0x70004800: rb(16)}, 0, cmp_ret=False)
    for _ in range(200):
        m = log_mem(); m[0x70004900] = rb(0x40)
        check("logWrite", "brom_logWrite", ROM_BASE + 0x8778, True, [0x70004900, R.choice([0, 1, 5, 16, 0x40, 0x300, 0x301, 0x10000])], m, 0, cmp_ret=False)
        m = log_mem(); m[0x70004900] = rb(0x40) + b"\0"
        check("logPuts", "brom_logPuts", ROM_BASE + 0x8930, True, [0x70004900 + R.randrange(0x41)], m, 0, cmp_ret=False)
        m = log_mem(); m[LOG + 0x10] = rb(R.randrange(0, 23)) + b"\0"
        check("logWriteLine", "brom_logWriteLine", ROM_BASE + 0x87A6, True, [], m, 0, cmp_ret=False)
    for _ in range(300):
        a, b, c, d = [R.choice([0, 0xF, 0x10, 0xFFFF, 0x10000, R.getrandbits(32)]) for _ in range(4)]
        tag = R.getrandbits(8)
        check("logFormat", "brom_logFormat", ROM_BASE + 0x87F4, True, [a, b, c, d], log_mem(), 0, cmp_ret=False)
        check("logError", "brom_logError", ROM_BASE + 0x887A, True, [a, b], log_mem(), 0, cmp_ret=False)
        check("logF", "brom_logF", ROM_BASE + 0x8940, True, [a, b, c], log_mem(), 0, cmp_ret=False)
        check("logTagged", "brom_logTagged", ROM_BASE + 0x896C, True, [a, b, c, tag], log_mem(), 0, cmp_ret=False)
        check("logTagged3", "brom_logTagged3", ROM_BASE + 0x8956, True, [a, b, c, d, tag], log_mem(), 0, cmp_ret=False)
    for _ in range(60):
        m = log_mem(); m.update(io_mem(R.choice([True, False])))
        check("logFlush", "brom_logFlush", ROM_BASE + 0x8918, True, [], m, 0, cmp_ret=False, hooks=io_hooks)
        m = io_mem(R.choice([True, False])); m[0x70004900] = rb(0x40)
        check("ioWriteBuf", "brom_ioWriteBuf", ROM_BASE + 0x8BB6, True, [0x70004900, R.randrange(0x41), R.getrandbits(32)], m, 0, cmp_ret=False, hooks=io_hooks)
        check("getTransport", "brom_getTransport", ROM_BASE + 0x8A10, True, [], {IO: U32(R.getrandbits(32))}, 0)
    for w in (0, 1, 2, 3, 0xFFFFFFFF):
        for _ in range(4):
            check("clearStatus", "brom_clearStatus", ROM_BASE + 0x8994, True, [w], log_mem(), 0, cmp_ret=False)

    # ---- watchdog
    WDT = 0xA0030000
    for _ in range(40):
        m = {WDT: rb(0x20)}
        check("wdtEnable", "bl_watchdogEnable", ROM_BASE + 0x89B8, True, [R.choice([0, 1, 2, 0xFFFFFFFF])], m, 0, cmp_ret=False)
        check("wdtSwReset", "bl_watchdogSwReset", ROM_BASE + 0x89D4, True, [], m, 0, cmp_ret=False)
        check("wdtWasReset", "bl_watchdogWasReset", ROM_BASE + 0x89E4, True, [], m, 0)
        check("wdtRewrite", "bl_watchdogRewriteMode", ROM_BASE + 0x89F6, True, [], m, 0, cmp_ret=False)
    for st in (0, 0x4000, 0x8000, 0xC000, 0x3FFF, 0xFFFF3FFF):
        check("wdtWasReset", "bl_watchdogWasReset", ROM_BASE + 0x89E4, True, [], {WDT + 0xC: U32(st)}, 0)

    # ---- configuration register helpers and the ready wait
    CFG0 = 0xA01C0000
    def cfg_mem(ready=None):
        blk = bytearray(rb(0x140))
        if ready is not None: blk[0] = (blk[0] & ~1) | ready
        return {CFG0: bytes(blk), 0xA0110000: U32(R.choice([1, 2, 3, 7, 0, 5, R.getrandbits(32)]))}
    for _ in range(40):
        m = cfg_mem()
        check("hwCfgRequest", "brom_hwCfgRequest", ROM_BASE + 0xA940, True, [], m, 0, cmp_ret=False)
        check("hwCfgReady", "brom_hwCfgReady", ROM_BASE + 0xA94C, True, [], m, 0)
        check("hwCfgBit5", "brom_hwCfgBit5", ROM_BASE + 0xA956, True, [], m, 0)
        check("hwCfg130", "brom_hwCfg130Bit10", ROM_BASE + 0x6616, True, [], m, 0)
    for _ in range(60):
        ready = R.choice([0, 1]); ms = R.choice([0, 1, 50, 150, 333, 1000]); step = R.choice([26 * 3, 26 * 7, 26 * 17, 1234])   # us-scale
        m = cfg_mem(ready); m.update(log_mem(used=R.randrange(0x200)))
        check("waitHwReady", "brom_waitHwReady", ROM_BASE + 0x8890, True, [ms], m, R.getrandbits(32), tick=step, budget=400000)
        m = cfg_mem(ready); m.update(log_mem(used=R.randrange(0x200))); m[0x70004800] = rb(4)
        check("bootCfgChecked", "brom_getBootCfgChecked", ROM_BASE + 0x88F4, True, [0x70004800], m, R.getrandbits(32), tick=step * 4, budget=400000)

    # ---- boot image accessors
    def img_mem():
        D1, D2, RECS = 0x70006600, 0x70006640, 0x70006680
        blk = bytearray(rb(0x30))
        struct.pack_into("<I", blk, 0x14, R.choice([0, D1]))
        for k in range(4): struct.pack_into("<I", blk, 0x18 + 4 * k, R.choice([0, RECS + 0x60 * k]))
        struct.pack_into("<I", blk, 0x2C, R.choice([0, D2]))
        d1 = bytearray(rb(0x10)); struct.pack_into("<H", d1, 0xE, R.choice([0, 1, 0xFE, 0xFF, 0x100, 0x1007, R.getrandbits(16)]))
        d2 = bytearray(rb(0x10)); struct.pack_into("<H", d2, 0xE, R.choice([0, 1, 0xFE, 0xFF, 0x100, R.getrandbits(16)]))
        return {IMG: bytes(blk), D1: bytes(d1), D2: bytes(d2), RECS: rb(0x180), 0x70006800: rb(8)}
    for _ in range(200):
        m = img_mem()
        check("imgStatus", "brom_bootImgStatus", ROM_BASE + 0xA638, True, [], m, 0)
        check("imgStatus2", "brom_bootImgStatus2", ROM_BASE + 0xA7F6, True, [], m, 0)
        check("imgRecord", "brom_bootImgRecord", ROM_BASE + 0xA648, True, [R.choice([0, 1, 2, 3, 7, 8, 9, 0xFFFFFFFF])], m, 0)
        check("imgEntry", "brom_bootImgEntry", ROM_BASE + 0xA68C, True, [0x70006800], m, 0)
        check("imgSetRecords", "brom_bootImgSetRecords", ROM_BASE + 0xA67E, True, [R.getrandbits(32) for _ in range(4)], m, 0, cmp_ret=False)

    # ---- memory ranges
    RT = 0x70004A00
    def ranges(n):
        out = []
        for _ in range(n):
            st = R.choice([0, 0x1000, 0x70000000, 0xFFFFF000, R.getrandbits(32)]); out += [st, (st + R.choice([0, 1, 0x100, 0x10000, R.getrandbits(32)])) & 0xFFFFFFFF]
        return U32(*out) if out else b""
    def probe(rng):
        if rng and R.random() < 0.7:
            k = R.randrange(len(rng) // 8); st, en = struct.unpack_from("<II", rng, 8 * k)
            base = R.choice([st, en, st - 1, en - 1, st + 1, (st + en) // 2]) & 0xFFFFFFFF
            return base, R.choice([1, 2, 0x10, 0x100, (en - st) & 0xFFFFFFFF, ((en - st) + 2) & 0xFFFFFFFF])
        return R.getrandbits(32), R.choice([0, 1, 0x100, R.getrandbits(32), 0xFFFFFFFF])
    for _ in range(600):
        n = R.randrange(0, 5); rng = ranges(n); a, l = probe(rng)
        check("rangeCheck", "brom_rangeCheck", ROM_BASE + 0x8160, True, [a, l, RT, n], {RT: rng}, 0)
    for _ in range(300):
        groups = b""; rngs = b""; ng = R.randrange(0, 4); allr = b""
        for g in range(ng):
            n = R.randrange(0, 4); rng = ranges(n); allr += rng
            groups += U32(R.choice([1, 2, 4, 0x80, 0x100, R.getrandbits(32)]), RT + 0x100 + len(rngs), n); rngs += rng
        a, l = probe(allr)
        check("rangeGroups", "brom_rangeCheckGroups", ROM_BASE + 0x81D4, True, [a, l, RT, ng, R.choice([1, 2, 4, 0x80, 0xFF, 0x13F, 0])],
              {RT: groups, RT + 0x100: rngs}, 0)
        tab = R.choice([0xFFF0BC60, RT]); cnt = 7 if tab == 0xFFF0BC60 else ng
        a, l = R.choice([probe(allr), (0x70000000 + R.randrange(0x10000), R.choice([1, 0x100])), (R.getrandbits(32), 0x10)])
        m = {RT: groups, RT + 0x100: rngs, 0x700044FC: U32(tab, cnt) + ranges(1), 0x70004080: U32(R.choice([0x80, 0xFF, 1]), 0x70004504, R.choice([0, 1, 2]))}
        check("rangeAll", "brom_rangeCheckAll", ROM_BASE + 0x8234, True, [a, l, R.choice([1, 2, 4, 8, 0x10, 0x20, 0x80, 0x100, 0x1FF])], m, 0)
        check("rangeAdd", "brom_rangeAddExtra", ROM_BASE + 0x8274, True, [R.getrandbits(32), R.getrandbits(32)], m, 0, cmp_ret=False)
    check("rangeRomTable", "brom_rangeGetRomTable", ROM_BASE + 0x82B0, True, [0x700044FC, 0x70004500], {}, 0, cmp_ret=False)

    # ---- boot retry
    def retry_mem():
        blk = bytearray(rb(0x14))
        if R.random() < 0.6: struct.pack_into("<II", blk, 4, 0x544F4F42, 0x59544552)
        elif R.random() < 0.5: struct.pack_into("<I", blk, 4, 0x544F4F42)
        if R.random() < 0.5: struct.pack_into("<II", blk, 0xC, 0x59544552, 0x594C4544)
        blk[1] = R.choice([0, 1, 2, 0xFF])
        struct.pack_into("<H", blk, 2, R.choice([0, 1, 10, 1000, 0xFFFF]))
        return {RETRY: bytes(blk), 0x7000408C: bytes([R.choice([0, 1, 0xA])]),
                0x7000450C: R.choice([U32(0, 0), U32(R.getrandbits(32), R.getrandbits(18)), U32(0, 5)]),
                WDT: rb(0x20), 0x700028E8: rb(4)}
    for _ in range(250):
        m = retry_mem(); t = R.getrandbits(32)
        check("retryCount", "brom_retryCount", ROM_BASE + 0x82CC, True, [], m, t)
        check("retryArmed", "brom_retryArmed", ROM_BASE + 0x82D2, True, [], m, t)
        check("retryActive", "brom_retryActive", ROM_BASE + 0x82EC, True, [], m, t)
        check("retryReset", "brom_retryReset", ROM_BASE + 0x8306, True, [], m, t, cmp_ret=False)
        check("retryDelay", "brom_retryDelayRunning", ROM_BASE + 0x8322, True, [], m, t)
        check("retryInit", "brom_retryInit", ROM_BASE + 0x8422, True, [], m, t, cmp_ret=False)
        check("retryClear", "brom_retryClear", ROM_BASE + 0x8472, True, [], m, t, cmp_ret=False)
        check("retryDisable", "brom_retryDisable", ROM_BASE + 0x8768, True, [], m, t, cmp_ret=False)

    # ---- boot logic (deep callees stubbed on both sides)
    def stop_after(n, name_, ret=0):
        def f(box, args):
            args[:] = [0, 0, 0]
            if sum(1 for e in box.log if e[0] == name_) >= n - 1: box.uc.emu_stop()
            return ret
        return f
    V = {}
    def val(key):
        return lambda box, args: V[key]
    base_hooks = {ROM_BASE + 0x0646: ("s0646", only(0, lambda box, args: 0)),
                  ROM_BASE + 0x366C: ("s366C", only(0, val("366C"))),
                  ROM_BASE + 0x4314: ("usbPoll", stop_after(4, "usbPoll"))}
    base_hooks.update(io_hooks)                       # the log flush writes through the transport
    def boot_mem():
        m = {}
        m.update(log_mem(used=R.randrange(0x100))); m.update(retry_mem()); m.update(img_mem()); m.update(io_mem(transport=R.choice([0, 1, 2, 0x101])))
        m.update(regs(R.choice([True, False]))); m.update(tables0(R.randrange(0, 10), R.randrange(0, 10)))
        m.update(cfg_mem(R.choice([0, 1, 1])))
        m[0xA01C0120] = U32(R.choice([0, 0x80, R.getrandbits(32)])); m[0x70004090] = bytes([R.choice([0, 1])])
        m[0x700064CC] = R.choice([U32(0x54524155, 0x4E455F31), U32(0x54524155, 0), rb(8)])
        m[0x7000453C] = R.choice([U32(0, R.getrandbits(16)), rb(8)])
        m[0x70002000] = R.choice([U32(0x56534552), U32(0)]) + rb(0x3C)
        m[0x70004060] = U32(0, 0x41000040 | 1)      # entry 1 = jump
        m[0x70004218] = rb(0x1A0)
        m[0x70004548] = rb(0x10)
        return m
    for _ in range(150):
        V["366C"] = R.getrandbits(32); t = R.getrandbits(32)
        m = boot_mem()
        check("sramInit", "brom_sramInit", ROM_BASE + 0x8208, True, [], m, t, cmp_ret=False)
        check("logTime", "brom_logTime", ROM_BASE + 0x835C, True, [], m, t, cmp_ret=False)
        check("logImage", "brom_logImageInfo", ROM_BASE + 0x8376, True, [], m, t, cmp_ret=False)
        check("logUsb", "brom_logUsbInfo", ROM_BASE + 0x839C, True, [], m, t, cmp_ret=False, hooks=base_hooks)
        check("logSummary", "brom_logSummary", ROM_BASE + 0x83B8, True, [], m, t, cmp_ret=False, hooks=base_hooks)
        check("protOff", "brom_protectionOff", ROM_BASE + 0x83C8, True, [], m, t, cmp_ret=False)
        check("nullsub8526", "brom_nullsub_8526", ROM_BASE + 0x8526, True, [], m, t, cmp_ret=False)
        h = dict(base_hooks); h[0x41000040] = ("jumpFn", only(2, lambda box, args: 0))
        check("jumpViaTable", "brom_jumpViaTable", ROM_BASE + 0x82C0, True, [R.getrandbits(32), R.getrandbits(32)], m, t, cmp_ret=False, hooks=h)
        check("bootFail", "brom_bootFail", ROM_BASE + 0x83D0, True, [R.choice([0, 1])], m, t, cmp_ret=False, hooks=base_hooks,
              tick=R.choice([0, 26042 * 50, 26042 * 400]), budget=200000)
        check("bootCheck", "brom_bootCheck", ROM_BASE + 0x84A8, True, [0x70004800], m, t, cmp_ret=False, hooks=base_hooks,
              tick=R.choice([0, 26042 * 300]), budget=200000)
        h = dict(base_hooks)
        h[ROM_BASE + 0xAA30] = ("sAA30", only(0, lambda box, args: 0))
        h[ROM_BASE + 0x50FC] = ("s50FC", only(1, lambda box, args: 0))
        h[ROM_BASE + 0x00E4] = ("resetTail", only(3, lambda box, args: 0))
        check("prepHandoff", "brom_prepareHandoff", ROM_BASE + 0x863E, True, [0x70004800, 0x70004804], m, t, cmp_ret=False, hooks=h)
        check("jump", "brom_jump", ROM_BASE + 0x8734, True, [R.getrandbits(32), R.getrandbits(32)], m, t, cmp_ret=False, hooks={**h, **io_hooks})
        # prelude: deep callees stubbed, boot configuration wait real
        V["4E44"] = R.choice([0, 1, 0xFE, 0xFF, 0x1234])
        h = dict(base_hooks)
        def snap(box, args):     # what the stub sees: RESV signature and range-table pointer (catches reordering)
            args[:] = list(struct.unpack("<II", bytes(box.uc.mem_read(0x70002000, 4)) + bytes(box.uc.mem_read(0x700044FC, 4)))) + [0]
            return 0
        for a_, nm in ((0x5080, "s5080"), (0x9CCA, "s9CCA")): h[ROM_BASE + a_] = (nm, snap)
        h[ROM_BASE + 0x4E44] = ("s4E44", only(0, val("4E44")))
        m2 = dict(m); m2[0xA01C0130] = U32(R.choice([0, 0x400, R.getrandbits(32)]))
        check("bootPrelude", "brom_bootPrelude", ROM_BASE + 0x8528, True, [], m2, t, cmp_ret=False, hooks=h,
              tick=R.choice([26 * 5, 26 * 40, 26042 * 100]), budget=400000)
    for _ in range(5):
        check("usbPoll", "usbdl_poll", ROM_BASE + 0x47BA, True, [], {}, 0, cmp_ret=False,
              hooks={ROM_BASE + 0x4314: ("s4314", only(0, lambda box, args: 0))})
    # bootMain: every direct callee except the time stamps stubbed
    for _ in range(300):
        for k, choices in (("A5C8", [0, 1, 0xFF, 0x1234]), ("A878", [0, 0, 1]), ("9880", [0, 0, 1]),
                           ("357A", [0, 1, 1, 2, 3]), ("33D2", [0, 1])):
            V[k] = R.choice(choices)
        def check_fn(box, args):
            box.uc.mem_write(args[0], U32(0x12345678)); args[0] = 0; return 0
        h = {ROM_BASE + 0x8528: ("prelude", only(0, lambda box, args: 0)),
             ROM_BASE + 0xA5C8: ("loadImage", only(0, val("A5C8"))), ROM_BASE + 0xA878: ("sA878", only(0, val("A878"))),
             ROM_BASE + 0x9880: ("uartHost", only(0, val("9880"))), ROM_BASE + 0x357A: ("usbDetect", only(0, val("357A"))),
             ROM_BASE + 0x33D2: ("startCmd", only(0, val("33D2"))), ROM_BASE + 0x96D8: ("cmdLoop", only(0, lambda box, args: 0)),
             ROM_BASE + 0x84A8: ("bootCheck", only(1, check_fn)), 0x41000040: ("jumpFn", only(2, lambda box, args: 0))}
        m = log_mem(used=R.randrange(0x300)); m.update({0x7000467C: U32(R.choice([0, 1, 2, 3, R.getrandbits(16)])), 0x700028E8: rb(4),
             0x70004060: U32(0, 0x41000040 | 1)})   # entry 1: jump via the real brom_jumpViaTable (too small to stub)
        m.update(ts_like(R))
        check("bootMain", "brom_bootMain", ROM_BASE + 0x85A0, True, [], m, R.getrandbits(32), cmp_ret=False, hooks=h)

def ts_like(R):
    """Time-stamp table present or not (bl_timeStampMark is called for real)."""
    TS, TAB = 0x70004764, 0x70004900
    if R.random() < 0.5: return {TS + 0x10: U32(0, 0)}
    blob = bytearray(4 + 45 * 24)
    for i in range(45): blob[4 + 24 * i] = R.choice([0xFF, 9, 0])
    return {TS + 0x10: U32(TAB, 0x83B0CDF4), TAB: bytes(blob)}

# ---------------------------------------------------------------------------
# Batch 3: transport layer, UART transport, command loop and the memory,
# configuration and UART commands (0xFFF08A16 .. 0xFFF08E53, 0xFFF0930E ..,
# 0xFFF09640 .. 0xFFF09969).
# ---------------------------------------------------------------------------
def batch3(check, R, edge, only, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    UART_LSR, UART_RBR = 0xA0080014, 0xA0080000
    RD, WR, FL, DR = 0x41000000, 0x41000010, 0x41000020, 0x41000030
    def io(transport=None, flush=True, stream=b""):
        m = {IO: U32(R.choice([0, 1, 0x101]) if transport is None else transport, RD | 1, WR | 1, (FL | 1) if flush else 0, DR | 1)}
        m[0x70007000] = U32(len(stream)) + stream            # host bytes for the read stub (scratch SRAM)
        return m
    def rd_fn(box, args):                                     # read(buf, n, timeout): copy the next n host bytes
        pos = sum(e[1][0] for e in box.log if e[0] == "read")
        total = struct.unpack("<I", bytes(box.uc.mem_read(0x70007000, 4)))[0]
        data = bytes(box.uc.mem_read(0x70007004, 0xF00))[:total] + b"\x5A" * 0x400
        box.uc.mem_write(args[0], data[pos:pos + args[1]])
        args[0] = args[1]; args[1] = args[2]; args[2] = 0     # log (n, timeout), not the stack address
        return 0
    def wr_fn(box, args):
        data = bytes(box.uc.mem_read(args[0], min(args[1], 0x300)))
        args[0] = hash(data) & 0xFFFFFFFF; return 3            # log content and length
    io_hooks = {RD: ("read", rd_fn), WR: ("write", wr_fn), FL: ("flush", only(0, lambda box, args: 9)),
                DR: ("drain", only(0, lambda box, args: 0))}
    be32 = lambda v: struct.pack(">I", v & 0xFFFFFFFF)

    # ---- UART transport
    for c in list(range(0, 256, 17)) + [0xFF]:
        lsr = R.choice([0x01, 0x21, 0x61, 0xFF])
        check("uartGetChar", "bl_uartGetChar", ROM_BASE + 0x9860, True, [], {UART_LSR: U32(lsr), UART_RBR: U32(c)}, 0)
    check("uartGetChar", "bl_uartGetChar", ROM_BASE + 0x9860, True, [], {UART_LSR: U32(0x60)}, 0, cmp_ret=False, budget=2000)
    BUF = 0x70004C00
    for cnt in list(range(0, 12)) + [31, 64]:
        m = {UART_LSR: U32(0x21), UART_RBR: U32(R.getrandbits(8)), BUF: rb(80)}
        check("uartRead", "bl_uartReadBytes", ROM_BASE + 0x990E, True, [BUF, cnt, 0xFFFFFFFF], m, 0)
        check("uartWrite", "bl_uartWriteBytes", ROM_BASE + 0x9928, True, [BUF, cnt, 0xFFFFFFFF], {BUF: rb(80)}, 0)
    for lsr in (0x00, 0x20, 0x40, 0x60, 0xBF):
        for tick in (0, 1, 7, 50, 26042):
            check("uartWaitTx", "bl_uartWaitTxEmpty", ROM_BASE + 0x9942, True, [], {UART_LSR: U32(lsr)}, R.getrandbits(32),
                  cmp_ret=False, tick=tick, budget=60000)

    # ---- transport selection: stored code pointers are compared as ROM addresses
    rom_of = {}
    for nm, a in (("bl_uartReadBytes", 0x990E), ("bl_uartWriteBytes", 0x9928), ("bl_uartWaitTxEmpty", 0x9942),
                  ("usbdl_readBytes", 0x3638), ("usbdl_writeBytes", 0x3652), ("usbdl_flush", 0x4844)):
        if nm in s: rom_of[s[nm][0] | 1] = (ROM_BASE + a) | 1
    def to_rom(box):
        for off in range(4, 0x14, 4):
            v = struct.unpack("<I", bytes(box.uc.mem_read(IO + off, 4)))[0]
            if v in rom_of: box.uc.mem_write(IO + off, U32(rom_of[v]))
    # sub_FFF0047C calls entry 2 of the function table at 0x70004060 (.data): point it at a stub
    CLK = 0x41000040
    FTAB = {0x70004060: U32(0, 0, CLK | 1)}
    sel_hooks = {CLK: ("uartClock", only(0, lambda box, args: 26000000)),
                 ROM_BASE + 0x996A: ("setBaud", only(2, lambda box, args: 0))}
    for kind in (0, 1, 2, 3, 0xFF, 0x100, 0x101, 0xFFFFFFFF):
        for _ in range(3):
            check("selectTransport", "brom_selectTransport", ROM_BASE + 0x8A16, True, [kind], {IO: rb(0x14), **FTAB}, 0,
                  cmp_ret=False, hooks=sel_hooks, post=to_rom)

    # ---- byte / word / buffer I/O through the function pointers
    for _ in range(80):
        st = rb(8); fl = R.choice([True, False])
        check("recvByte", "brom_recvByte", ROM_BASE + 0x8A54, True, [], io(stream=st, flush=fl), 0, hooks=io_hooks)
        check("recvWord16", "brom_recvWord16", ROM_BASE + 0x8A8A, True, [], io(stream=st, flush=fl), 0, hooks=io_hooks)
        check("recvWord32", "brom_recvWord32", ROM_BASE + 0x8B00, True, [], io(stream=st, flush=fl), 0, hooks=io_hooks)
        v = R.choice(edge + [R.getrandbits(32)]); f = R.choice([0, 1, 2, 0xFFFFFFFF])
        check("sendByte", "brom_sendByte", ROM_BASE + 0x8A6A, True, [v & 0xFF, f], io(flush=fl), 0, cmp_ret=False, hooks=io_hooks)
        check("sendWord16", "brom_sendWord16", ROM_BASE + 0x8AC0, True, [v & 0xFFFF, f], io(flush=fl), 0, cmp_ret=False, hooks=io_hooks)
    for ln in list(range(0, 18)) + [63, 64, 255, 256]:
        for ck in (0, 1, 2, 3, 0xFFFFFFFF):
            m = io(stream=rb(ln), flush=R.choice([True, False])); m[0x70004C00] = rb(0x110)
            check("ioReadBuf", "brom_ioReadBuf", ROM_BASE + 0x8B72, True, [0x70004C00, ln, ck], m, 0, cmp_ret=False, hooks=io_hooks)

    # ---- access checks
    BLK_CNT, BLK_TAB = 0x70004574, 0x70004618
    for _ in range(400):
        cnt = R.choice([0, 1, 2, 5, 9, 9, 10, 11, 0xFFFFFFFF, R.getrandbits(32)])
        tab = b"".join(U32(a, a + R.choice([1, 0x10, 0x100, 0x1000])) for a in
                       (R.choice([0x70000000, 0x70005000, 0xA0000000, R.getrandbits(32)]) + R.randrange(0x2000) for _ in range(10)))
        addr = R.choice([0x70000000, 0x70005000, 0xA0000000, 0, 0xFFFFFFF0, R.getrandbits(32)]) + R.randrange(0x3000)
        ln = R.choice([0, 1, 4, 0x100, 0x2000, 0xFFFFFFFF, R.getrandbits(32)])
        check("checkBlockList", "brom_checkBlockList", ROM_BASE + 0x8BE8, True, [addr & 0xFFFFFFFF, ln], {BLK_CNT: U32(cnt), BLK_TAB: tab}, 0)
    V = {}
    def val(k): return lambda box, args: V[k]
    acc_hooks = {ROM_BASE + 0x8234: ("rangeAll", only(3, val("all"))), ROM_BASE + 0x9D2E: ("s9D2E", only(2, val("9D2E"))),
                 ROM_BASE + 0x8BE8: ("blockList", only(2, val("blk")))}
    vals = [0, 1, 1, 1, 2, 3, 0xFE, 0xFF, 0x100, 0x706A, 0x1D0E, 0xFFFFFFFF]
    # brom_checkBlockList (reconstructed in the same file) only ever returns 0 or a value >= 0xFF, and gcc
    # relies on that, so its stub must keep to those values.
    blk_vals = [0, 0, 0xFF, 0x100, 0x706A, 0x1D0E, 0x1D10, 0xFFFFFFFF]
    for _ in range(500):
        V.update({"all": R.choice(vals), "9D2E": R.choice(vals), "blk": R.choice(blk_vals)})
        check("checkAccess", "brom_checkAccess", ROM_BASE + 0x8C0E, True,
              [R.getrandbits(32), R.getrandbits(32), R.choice([0, 1, 2, 0xFFFFFFFF])], {}, 0, hooks=acc_hooks)

    # ---- READ / WRITE commands: real I/O helpers, access checks stubbed
    rw_hooks = dict(io_hooks)
    rw_hooks[ROM_BASE + 0x8C0E] = ("checkAccess", only(3, val("acc")))
    rw_hooks[ROM_BASE + 0x8234] = ("rangeAll", only(3, val("all")))
    TGT = 0x70005000
    for _ in range(700):
        is16 = R.choice([0, 1, 1, 0xFFFFFFFF]); flag = R.choice([0, 1, 0x80000000])
        cnt = R.choice([0, 1, 2, 3, 8, 16, R.randrange(40), 0x3FFFFFFF, 0x40000000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF])
        small = 0 < cnt <= 64
        addr = R.choice([TGT, TGT + 2, TGT + 1, TGT + 3, TGT + 0x100]) if small or R.random() < 0.5 else R.getrandbits(32)
        V["acc"] = R.choice([0, 1, 2, 3, 0xFE, 0xFF, 0x1D08, 0x706B]) if small else R.choice([0xFF, 0x1D02, 0x706B])
        V["all"] = R.choice([1, 1, 2, 3, 0xFF, 0x706A])
        width = 2 if is16 else 4
        stream = be32(addr) + be32(cnt) + rb(width * min(cnt, 64))
        m = io(stream=stream, flush=R.choice([True, True, False])); m[TGT] = rb(0x200)
        m[0x7000456C] = rb(8)                                 # g_brom_cmd_wrote and neighbours
        check("cmdWrite", "brom_cmdWrite", ROM_BASE + 0x8C6C, True, [is16, flag], m, 0, hooks=rw_hooks, budget=100000)
        rd_addr = addr if R.random() < 0.6 else R.choice([ROM_BASE + 0x1000, ROM_BASE + 0x1002, 0x70006000])
        if not small: rd_addr = addr
        m = io(stream=be32(rd_addr) + be32(cnt), flush=R.choice([True, False])); m[TGT] = rb(0x200)
        check("cmdRead", "brom_cmdRead", ROM_BASE + 0x8D90, True, [is16, flag], m, 0, hooks=rw_hooks, budget=100000)

    # ---- small commands
    for _ in range(40):
        m = io(stream=rb(4)); m[0x70004548] = rb(16)
        check("cmdGetMeId", "brom_cmdGetMeId", ROM_BASE + 0x930E, True, [], m, 0, hooks=io_hooks)
        m = io(); m[0x700064C0] = rb(0x20)
        check("cmdUart1LogEn", "brom_cmdUart1LogEn", ROM_BASE + 0x9640, True, [], m, 0, hooks=io_hooks)
    cfg_hooks = dict(io_hooks)
    for a_ in (0x4ED4, 0x4EEC, 0x4F12, 0x5E34, 0x5E08, 0xA7CC):
        cfg_hooks[ROM_BASE + a_] = ("s%04X" % a_, only(1 if a_ == 0xA7CC else 0, val(a_)))
    for _ in range(150):
        for a_ in (0x4ED4, 0x4EEC, 0x4F12, 0x5E34, 0x5E08, 0xA7CC): V[a_] = R.choice([0, 0, 1, 2, 0x100, 0xFFFFFFFF])
        check("cmdTargetCfg", "brom_cmdGetTargetConfig", ROM_BASE + 0x9358, True, [], io(), 0, hooks=cfg_hooks)
    baud_hooks = dict(io_hooks); baud_hooks.update(sel_hooks)
    for b in [0, 1, 109, 110, 111, 9600, 115200, 921599, 921600, 921601, 0xFFFFFFFF] + [R.getrandbits(20) for _ in range(30)]:
        m = io(stream=be32(b)); m[UART_LSR] = U32(R.choice([0x60, 0x40, 0x20])); m.update(FTAB)
        check("cmdSetBaud", "brom_cmdSetBaud", ROM_BASE + 0x965A, True, [], m, R.getrandbits(32), hooks=baud_hooks,
              tick=R.choice([2604, 26042, 260420]), budget=200000)    # the TX wait gives up after 3 ms = ~78000 ticks
    for _ in range(40):
        m = io(); blk = bytearray(rb(0x34)); struct.pack_into("<I", blk, 4, R.choice([0, 1, 0x2FF, 0x300, R.randrange(0x301)]))
        m[LOG] = bytes(blk); m[LOGBUF - 0x10] = rb(0x320)
        check("cmdGetBromLog", "brom_cmdGetBromLog", ROM_BASE + 0x96AA, True, [], m, 0, hooks=io_hooks)
    init_hooks = {ROM_BASE + 0x019A: ("mpuRestart", only(0, lambda box, args: 0)), ROM_BASE + 0x50E6: ("s50E6", only(0, lambda box, args: 0))}
    for _ in range(20):
        check("cmdInit", "brom_cmdInit", ROM_BASE + 0x96BE, True, [], {0x70004400: rb(0x400), RETRY: rb(0x20)}, 0, cmp_ret=False, hooks=init_hooks)

    # ---- command loop: every handler stubbed, the loop stops after the last command byte
    handlers = {0x8D90: "cmdRead", 0x8C6C: "cmdWrite", 0x8FEE: "jumpDa", 0x8F02: "jumpBl", 0x90C8: "sendDa", 0x9358: "targetCfg",
                0x9570: "sendEpp", 0x8E54: "sDA", 0x9640: "uart1LogEn", 0x965A: "setBaud", 0x96AA: "getBromLog", 0x91A8: "sendCert",
                0x930E: "getMeId", 0x920A: "sendAuth", 0x93B6: "sE3", 0x948A: "sE4", 0x94CA: "sE5", 0x952C: "sE6", 0x926C: "s88",
                0x001B2: "rearm", 0x96BE: "cmdInit"}
    cmds = [0x88, 0xA2, 0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF,
            0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xFF, 0x00, 0xA1, 0xFD, 0xFE, 0xCF, 0xD5 - 1, 0xE1 + 1]
    def loop_hooks(seq):
        def recv(box, args):
            i = sum(1 for e in box.log if e[0] == "recvByte")
            if i >= len(seq) - 1: box.uc.emu_stop()
            return seq[min(i, len(seq) - 1)]
        # only cmdRead / cmdWrite take arguments (is16, flag); the other handlers take none
        h = {ROM_BASE + a_: (nm, only(2 if nm in ("cmdRead", "cmdWrite") else 0, lambda box, args: 0x1D00))
             for a_, nm in handlers.items()}
        h[ROM_BASE + 0x8A54] = ("recvByte", only(0, recv))
        h[ROM_BASE + 0x8A6A] = ("sendByte", only(2, lambda box, args: 0))
        return h
    for c in cmds:
        check("commandLoop", "brom_commandLoop", ROM_BASE + 0x96D8, True, [], {}, 0, cmp_ret=False, hooks=loop_hooks([c, c, 0xD8]))
    for _ in range(60):
        seq = [R.choice(cmds + [R.getrandbits(8)]) for _ in range(R.randrange(2, 30))]
        check("commandLoop", "brom_commandLoop", ROM_BASE + 0x96D8, True, [], {}, 0, cmp_ret=False, hooks=loop_hooks(seq), budget=100000)

if __name__ == "__main__": sys.exit(1 if main() else 0)
