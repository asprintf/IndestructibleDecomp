#!/usr/bin/env python3
"""Differential test: original BROM functions (Unicorn) vs reconstructed C.

usage: difftest.py <brom.bin> <reconstructed.elf>
The ROM is mapped at 0xFFF00000.  Timer (0xA00C002C) and UART (0xA0080000)
are mocked.  Not shipped with the ROM; supply your own dump.
"""
import random, struct, subprocess, sys
from unicorn import *
from unicorn.arm_const import *

ROM_BASE, CODE_BASE = 0xFFF00000, 0x20000000
STACK_TOP, SRAM, TRAP = 0x30010000, 0x70004000, 0x40000000
STATE = 0x700040B4

def syms(elf):
    """name -> (address, is_thumb) from the ELF symbol table (Thumb functions have bit 0 set)."""
    out = subprocess.check_output(["arm-none-eabi-readelf", "-sW", elf]).decode()
    res = {}
    for l in out.splitlines():
        p = l.split()
        if len(p) >= 8 and p[3] == "FUNC":
            v = int(p[1], 16); res[p[7]] = (v & ~1, bool(v & 1))
    return res

class Box:
    def __init__(self, rom, elf, mem_init, timer, hooks=None):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u = self.uc
        u.mem_map(ROM_BASE, 0x10000); u.mem_write(ROM_BASE, rom)
        u.mem_map(CODE_BASE, 0x10000)
        u.mem_write(CODE_BASE, open(elf + ".bin", "rb").read())
        u.mem_map(STACK_TOP - 0x10000, 0x10000)
        u.mem_map(0x70000000, 0x10000)
        u.mem_map(TRAP, 0x1000)
        u.mem_map(0xA0000000, 0x100000 * 16)
        self.uart = []; self.mmio = []; self.log = []; self.timer = timer
        for a, b in mem_init.items(): u.mem_write(a, b)
        u.mem_write(0xA0080014, struct.pack("<I", 0x20))
        def rd(uc, access, addr, size, val, ud):
            if addr == 0xA00C002C: uc.mem_write(addr, struct.pack("<I", self.timer))
        def wr(uc, access, addr, size, val, ud):
            if addr == 0xA0080000: self.uart.append(val & 0xFF)
            else: self.mmio.append((addr, val & 0xFFFFFFFF))
        u.hook_add(UC_HOOK_MEM_READ, rd, begin=0xA00C002C, end=0xA00C002C)
        u.hook_add(UC_HOOK_MEM_WRITE, wr, begin=0xA0030000, end=0xA00CFFFF)
        # Stubbed callees: a tiny Thumb stub is patched over each hooked function.
        # It stores r0-r2 into a magic block (the third store traps into Python),
        # loads the result Python wrote back and returns.  Identical for both sides.
        # hooks: {address: (name, fn(box, args)->r0)}
        MAGIC = 0x50000000
        u.mem_map(MAGIC, 0x1000); u.mem_map(0x41000000, 0x1000)
        slots = {}
        for idx, h in enumerate((hooks or {})):
            base = MAGIC + 16 * idx; slots[base + 8] = (base, hooks[h])
            lit = (h + 12 + 3) & ~3; imm = (lit - ((h + 4) & ~3)) // 4
            code = struct.pack("<6H", 0x4B00 | imm, 0x6018, 0x6059, 0x609A, 0x68D8, 0x4770)
            u.mem_write(h, code); u.mem_write(lit, struct.pack("<I", base))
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
        for i, a in enumerate(args): u.reg_write(UC_ARM_REG_R0 + i, a & 0xFFFFFFFF)
        u.reg_write(UC_ARM_REG_SP, STACK_TOP - 0x100)
        u.reg_write(UC_ARM_REG_LR, TRAP | 1)       # return in Thumb mode via bx
        u.mem_write(TRAP, b"\x00\xbf" * 4)         # thumb nop
        u.emu_start(addr | (1 if thumb else 0), TRAP, count=20000)
        self.finished = (u.reg_read(UC_ARM_REG_PC) & ~1) == TRAP     # False: hung / ran out of budget
        return u.reg_read(UC_ARM_REG_R0)
    def sram(self):
        return (bytes(self.uc.mem_read(0x70003000, 0x2000)) + bytes(self.uc.mem_read(0xA0530000, 0x100))
                + bytes(self.uc.mem_read(0xA0540000, 0x100)))

def run(rom, elf, s, name, orig, thumb, args, mem, timer, hooks=None):
    a = Box(rom, elf, mem, timer, hooks); b = Box(rom, elf, mem, timer, hooks)
    ra = a.call(orig, thumb, args); rb = b.call(s[name][0], s[name][1], args)
    return ((ra, a.sram(), bytes(a.uart), a.mmio, a.log, a.finished),
            (rb, b.sram(), bytes(b.uart), b.mmio, b.log, b.finished))

def main():
    rom = open(sys.argv[1], "rb").read(); elf = sys.argv[2]
    s = syms(elf); R = random.Random(1234); bad = 0; n = 0; per = {}
    def check(label, name, orig, thumb, args, mem, timer, cmp_ret=True, hooks=None):
        nonlocal bad, n
        o, m = run(rom, elf, s, name, orig, thumb, args, mem, timer, hooks); n += 1
        ok = (o[0] == m[0] or not cmp_ret) and o[1:] == m[1:]
        per.setdefault(label.split()[0], [0, 0]); per[label.split()[0]][0] += 1
        if not ok:
            bad += 1; per[label.split()[0]][1] += 1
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
    for k, (c, b) in per.items(): print("  %-14s %5d cases  %4d mismatches" % (k, c, b))
    print("cases %d, mismatches %d" % (n, bad)); return bad

if __name__ == "__main__": sys.exit(1 if main() else 0)
