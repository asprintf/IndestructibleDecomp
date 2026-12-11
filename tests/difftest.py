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
    out = subprocess.check_output(["arm-none-eabi-nm", elf]).decode()
    return {l.split()[2]: int(l.split()[0], 16) for l in out.splitlines() if len(l.split()) == 3}

class Box:
    def __init__(self, rom, elf, mem_init, timer):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u = self.uc
        u.mem_map(ROM_BASE, 0x10000); u.mem_write(ROM_BASE, rom)
        u.mem_map(CODE_BASE, 0x10000)
        u.mem_write(CODE_BASE, open(elf + ".bin", "rb").read())
        u.mem_map(STACK_TOP - 0x10000, 0x10000)
        u.mem_map(0x70000000, 0x10000)
        u.mem_map(TRAP, 0x1000)
        u.mem_map(0xA0000000, 0x100000 * 16)
        self.uart = []; self.timer = timer
        for a, b in mem_init.items(): u.mem_write(a, b)
        u.mem_write(0xA0080014, struct.pack("<I", 0x20))
        def rd(uc, access, addr, size, val, ud):
            if addr == 0xA00C002C: uc.mem_write(addr, struct.pack("<I", self.timer))
        def wr(uc, access, addr, size, val, ud):
            if addr == 0xA0080000: self.uart.append(val & 0xFF)
        u.hook_add(UC_HOOK_MEM_READ, rd, begin=0xA00C002C, end=0xA00C002C)
        u.hook_add(UC_HOOK_MEM_WRITE, wr, begin=0xA0080000, end=0xA0080000)
    def call(self, addr, thumb, args):
        u = self.uc
        for i, a in enumerate(args): u.reg_write(UC_ARM_REG_R0 + i, a & 0xFFFFFFFF)
        u.reg_write(UC_ARM_REG_SP, STACK_TOP - 0x100)
        u.reg_write(UC_ARM_REG_LR, TRAP | 1)       # return in Thumb mode via bx
        u.mem_write(TRAP, b"\x00\xbf" * 4)         # thumb nop
        u.emu_start(addr | (1 if thumb else 0), TRAP, count=200000)
        return u.reg_read(UC_ARM_REG_R0)
    def sram(self): return bytes(self.uc.mem_read(SRAM, 0x200))

def run(rom, elf, s, name, orig, thumb, args, mem, timer):
    a = Box(rom, elf, mem, timer); b = Box(rom, elf, mem, timer)
    ra = a.call(orig, thumb, args); rb = b.call(s[name], True, args)
    return (ra, a.sram(), bytes(a.uart)), (rb, b.sram(), bytes(b.uart))

def main():
    rom = open(sys.argv[1], "rb").read(); elf = sys.argv[2]
    s = syms(elf); R = random.Random(1234); bad = 0; n = 0
    def check(label, name, orig, thumb, args, mem, timer, cmp_ret=True):
        nonlocal bad, n
        o, m = run(rom, elf, s, name, orig, thumb, args, mem, timer); n += 1
        ok = (o[0] == m[0] or not cmp_ret) and o[1] == m[1] and o[2] == m[2]
        if not ok:
            bad += 1
            if bad <= 10: print("MISMATCH", label, [hex(x) for x in args], hex(timer),
                                "orig", hex(o[0]), o[2][:20], "mine", hex(m[0]), m[2][:20])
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
    print("cases %d, mismatches %d" % (n, bad)); return bad

if __name__ == "__main__": sys.exit(1 if main() else 0)
