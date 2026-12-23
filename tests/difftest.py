#!/usr/bin/env python3
"""Differential test: original BROM functions (Unicorn) vs reconstructed C.

usage: [JOBS=n] [ONLY=label,...] difftest.py <brom.bin> <reconstructed.elf>
Runs on JOBS worker processes (default: all cores; JOBS=1 = serial).  Every worker generates the
whole case sequence (same random numbers as a serial run) and executes case i when i % JOBS is
its index, so the cases do not depend on JOBS.
The ROM is mapped at 0xFFF00000.  Timer (0xA00C002C) and UART (0xA0080000)
are mocked.  Not shipped with the ROM; supply your own dump.
"""
import bisect, os, random, struct, subprocess, sys, time
from unicorn import *
from unicorn.arm_const import *

ROM_BASE, CODE_BASE = 0xFFF00000, 0x20000000
STACK_TOP, SRAM, TRAP = 0x30010000, 0x70004000, 0x40000000
STATE = 0x700040B4
ONLY = set(filter(None, os.environ.get("ONLY", "").split(",")))
JOBS = max(1, int(os.environ.get("JOBS", "0") or 0) or os.cpu_count() or 1)
_DECOMP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "decomp")
# ROM function names and sizes (to find a hooked callee's reconstructed copy, and to
# refuse stubs that would overwrite the next function).
NAMES = {int(l.split("\t")[0], 16): l.split("\t")[1] for l in open(os.path.join(_DECOMP, "names.tsv")).read().splitlines()[1:] if l}
FSIZE = {int(l.split()[0], 16): int(l.split()[2]) for l in open(os.path.join(_DECOMP, "funcs_rebased.txt")) if l.strip()}
FARM = {int(l.split()[0], 16) for l in open(os.path.join(_DECOMP, "funcs_rebased.txt")) if l.strip() and l.split()[1] == "0"}
STUB_LEN = lambda h: 28 if h in FARM else ((h + 12 + 3) & ~3) + 4 - h

def syms(elf):
    """name -> (address, is_thumb) from the ELF symbol table. Thumb functions have bit 0 set (gcc);
    in an ADS 1.2 image (old ELF, EABI version 2) the mode comes from the $a/$t mapping symbols."""
    out = subprocess.check_output(["arm-none-eabi-readelf", "-sW", elf]).decode()
    res = {}
    marks = sorted((int(p[1], 16), p[7] == "$t") for p in (l.split() for l in out.splitlines())
                   if len(p) >= 8 and p[7] in ("$a", "$t") and p[6] != "ABS")
    def mode(v):                                        # last $a/$t at or before v
        i = bisect.bisect_right(marks, (v, True)) - 1
        return i >= 0 and marks[i][1]
    for l in out.splitlines():
        p = l.split()
        if len(p) >= 8 and p[3] == "FUNC" and not p[7].startswith("$"):
            v = int(p[1], 16); res[p[7]] = (v & ~1, bool(v & 1) or (p[6] != "ABS" and mode(v)), int(p[2]))
        elif len(p) >= 8 and p[3] == "OBJECT" and p[7] not in res:
            res[p[7]] = (int(p[1], 16), False, int(p[2]))
    return res

class Box:
    def __init__(self, rom, elf, mem_init, timer, hooks=None, alias=None, tick=0, budget=20000, fifo=None, mmio_cb=None):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u = self.uc
        u.mem_map(ROM_BASE, 0x10000); u.mem_write(ROM_BASE, rom)
        u.mem_map(CODE_BASE, 0x10000)
        u.mem_write(CODE_BASE, open(elf + ".bin", "rb").read())
        u.mem_map(STACK_TOP - 0x10000, 0x10000)
        u.mem_map(0x70000000, 0x10000)
        u.mem_map(TRAP, 0x1000)
        u.mem_map(0xA0000000, 0x100000 * 16)
        if any(a < 0x10000 for a in mem_init):                 # low memory (a flash window at 0)
            u.mem_map(0, 0x10000)
        self.uart = []; self.mmio = []; self.log = []; self.timer = timer; self.tick = tick; self.budget = budget
        u.mem_write(0xA0080014, struct.pack("<I", 0x20))       # UART LSR default: tx empty (a test may override)
        for a, b in mem_init.items(): u.mem_write(a, b)
        self.reads = 0
        def rd(uc, access, addr, size, val, ud):
            if addr == 0xA00C002C:
                self.reads += 1
                uc.mem_write(addr, struct.pack("<I", self.timer & 0xFFFFFFFF)); self.timer += self.tick
        # mmio_cb: {register: fn(box, value)} run on a write (a device model answering commands);
        # it must not draw random numbers (both sides run it)
        def wr(uc, access, addr, size, val, ud):
            if addr == 0xA0080000: self.uart.append(val & 0xFF)
            else: self.mmio.append((addr, val & 0xFFFFFFFF))
            if mmio_cb and addr in mmio_cb: mmio_cb[addr](self, val & 0xFFFFFFFF)
        u.hook_add(UC_HOOK_MEM_READ, rd, begin=0xA00C002C, end=0xA00C002C)
        # USB endpoint FIFOs (0xA0900020 + 4 * ep): each byte read takes the next byte of `fifo`
        self.fifo = list(fifo or [])
        def fifo_rd(uc, access, addr, size, val, ud):
            uc.mem_write(addr, bytes([self.fifo.pop(0) if self.fifo else 0x5A]))
        if fifo is not None:
            u.hook_add(UC_HOOK_MEM_READ, fifo_rd, begin=0xA0900020, end=0xA090003F)
        u.hook_add(UC_HOOK_MEM_WRITE, wr, begin=0xA0000000, end=0xA0FFFFFF)
        # mmio_cb["read"]: {register: fn(box) -> value or None} run before a read of the register
        # (e.g. a FIFO that pops a word per read); same rule: no random numbers
        rd_cb = (mmio_cb or {}).get("read", {})
        def mrd(uc, access, addr, size, val, ud):
            v = rd_cb[addr](self)
            if v is not None: uc.mem_write(addr, struct.pack("<I", v & 0xFFFFFFFF))
        for a in rd_cb:
            u.hook_add(UC_HOOK_MEM_READ, mrd, begin=a, end=a)
        # Stubbed callees: a tiny Thumb stub is patched over each hooked function.
        # It stores r0-r2 into a magic block (the third store traps into Python),
        # loads the result Python wrote back and returns.  Identical for both sides.
        # hooks: {address: (name, fn(box, args)->r0[, False])}.  alias: {ROM address: (reconstructed
        # address, is ARM)}; the same stub (same slot) is patched over the reconstructed copy too, so a
        # reconstructed caller sees exactly what the ROM caller sees.
        MAGIC = 0x50000000
        u.mem_map(MAGIC, 0x1000); u.mem_map(0x41000000, 0x1000)
        slots = {}
        for idx, h in enumerate((hooks or {})):
            base = MAGIC + 16 * idx; slots[base + 8] = (base, hooks[h][:2])
            for at, arm in [(h, h in FARM)] + ([alias[h]] if alias and h in alias else []):
                if arm:                   # ARM-mode callee: same stub in ARM code, literal at +24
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
        # Semihosting (the library's signal path): SYS_WRITEC (r0 = 3) logs the character, SYS_EXIT
        # (r0 = 0x18) logs the reason and stops the run (outcome "exit"); any other SVC is logged too.
        self.exited = False
        def intr(uc, intno, ud):
            if intno != 2:                # not an SVC: stop like a fault
                self.exited = "exception %d" % intno; uc.emu_stop(); return
            op, a = uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)
            if op == 3:
                self.log.append(("SYS_WRITEC", (uc.mem_read(a, 1)[0],), 0))
            else:
                self.log.append(("SVC", (op, a), 0))
                if op == 0x18: self.exited = "exit"; uc.emu_stop()
        u.hook_add(UC_HOOK_INTR, intr)
        # the stub uses r3 as its scratch register: keep the caller's r3 (4th argument) for the hook
        self.r3 = 0
        def keep_r3(uc, addr, size, ud): self.r3 = uc.reg_read(UC_ARM_REG_R3)
        for h in (hooks or {}):
            for at, _ in [(h, 0)] + ([alias[h]] if alias and h in alias else []):
                u.hook_add(UC_HOOK_CODE, keep_r3, begin=at, end=at)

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
            if self.exited: self.finished = self.exited                   # semihosting exit
        except UcError as e:
            self.finished = "fault: %s" % e                               # compared like any other outcome
        self.r1 = u.reg_read(UC_ARM_REG_R1)
        return u.reg_read(UC_ARM_REG_R0)
    def sram(self):
        return (bytes(self.uc.mem_read(0x70000000, 0x8000)) + bytes(self.uc.mem_read(0xA0530000, 0x100))
                + bytes(self.uc.mem_read(0xA0540000, 0x100)))

def aliases(s, hooks):
    """ROM address -> (reconstructed copy, is ARM), for hooked callees that are already reconstructed.
    The copy's instruction set comes from its own symbol: the ADS build compiles some files as ARM."""
    out = {}
    for h in hooks or {}:
        if len(hooks[h]) > 2 and hooks[h][2] is False:     # (name, fn, False): reached only through a ROM
            continue                                        # table, so the reconstructed copy keeps its code
        if ROM_BASE <= h < ROM_BASE + 0x10000:
            if FSIZE.get(h, 0) < STUB_LEN(h):
                raise SystemExit("stub for 0x%08X (%d bytes) would overwrite the next function" % (h, FSIZE.get(h, 0)))
            n = NAMES.get(h, "sub_%08X" % h)
            if n in s and CODE_BASE <= s[n][0] < CODE_BASE + 0x10000:
                need = ((s[n][0] + 12 + 3) & ~3) + 4 - s[n][0] if s[n][1] else 28
                if s[n][2] < need:
                    raise SystemExit("stub for reconstructed %s (%d bytes) does not fit" % (n, s[n][2]))
                out[h] = (s[n][0], not s[n][1])
    return out

def canonical(box, addrs):
    """A word at each address that points into the stack (a pointer to a caller's local
    structure, whose place differs between ROM and C) is replaced, on both sides, by the
    two words it points to, folded into one: equal pointees compare equal."""
    for at in addrs or ():
        p = struct.unpack("<I", bytes(box.uc.mem_read(at, 4)))[0]
        if STACK_TOP - 0x10000 <= p < STACK_TOP:
            w0, w1 = struct.unpack("<II", bytes(box.uc.mem_read(p, 8)))
            box.uc.mem_write(at, struct.pack("<I", (w0 * 0x9E3779B1 ^ w1 ^ 0x5A5A0000) & 0xFFFFFFFF))

def run(rom, elf, s, name, orig, thumb, args, mem, timer, hooks=None, tick=0, budget=20000, post=None, fifo=None, canon=None, ret64=False, mmio_cb=None):
    al = aliases(s, hooks)
    a = Box(rom, elf, mem, timer, hooks, al, tick, budget, fifo, mmio_cb); b = Box(rom, elf, mem, timer, hooks, al, tick, budget, fifo, mmio_cb)
    ra = a.call(orig, thumb, args); rb = b.call(s[name][0], s[name][1], args)
    if ret64:                                           # 64-bit result: r1 is part of the return value
        for box in (a, b):                              # a stack pointer in r1 (e.g. the character of a semihosting
            if STACK_TOP - 0x10000 <= box.r1 < STACK_TOP:   # write at a fault): compare the byte it points to
                box.r1 = 0x5A000000 | box.uc.mem_read(box.r1, 1)[0]
        ra |= a.r1 << 32; rb |= b.r1 << 32
    if post: post(b)                                    # e.g. map reconstructed code addresses back to ROM ones
    canonical(a, canon); canonical(b, canon)
    out = ((ra, a.sram(), bytes(a.uart), a.mmio, a.log, a.finished, a.reads),
           (rb, b.sram(), bytes(b.uart), b.mmio, b.log, b.finished, b.reads))
    a.uc = b.uc = None          # free the engines now: the hook closures make a cycle that the
    return out                  # collector frees late, and a worker then runs out of memory

def main():
    if JOBS == 1:
        res = [shard(0, 1)]
    else:
        # ProcessPoolExecutor, not multiprocessing.Pool: when a worker dies (e.g. killed for memory) the
        # executor raises BrokenProcessPool, where Pool would wait forever for the lost shard
        import multiprocessing as mp
        from concurrent.futures import ProcessPoolExecutor
        with ProcessPoolExecutor(JOBS, mp_context=mp.get_context("fork")) as ex:
            res = list(ex.map(shard, range(JOBS), [JOBS] * JOBS))
    n = sum(r[0] for r in res); bad = sum(r[1] for r in res); per = {}
    for r in res:
        for k, v in r[2].items():
            t = per.setdefault(k, [0, 0, 0, 0.0]); t[:] = [a + b for a, b in zip(t, v)]
    shown = 0
    for i, text in sorted(m for r in res for m in r[3]):    # the first 10 mismatches in case order
        if shown == 10: break
        print(text, end=""); shown += 1
    order = {}
    for r in res:                                           # labels in the order a serial run meets them
        for k, first in r[4].items(): order[k] = min(order.get(k, first), first)
    for k in sorted(per, key=order.get):
        c, b, f, sec = per[k]                               # sec: CPU seconds summed over the workers
        print("  %-14s %5d cases  %4d mismatches %7.1fs%s" % (k, c, b, sec, "  (%d end in a fault)" % f if f else ""))
    print("cases %d, mismatches %d" % (n, bad)); return bad

def shard(me, jobs):
    """Generate every case; run those with index % jobs == me.  -> (cases, mismatches, per label,
    [(index, mismatch text)] (first 10 of this shard), {label: index of its first case})"""
    import io
    rom = open(sys.argv[1], "rb").read(); elf = sys.argv[2]
    s = syms(elf); R = random.Random(1234); bad = 0; n = 0; per = {}; idx = 0; msgs = []; first = {}
    def check(label, name, orig, thumb, args, mem, timer, cmp_ret=True, hooks=None, tick=0, budget=20000, post=None, fifo=None, ticks=False, canon=None, ret64=False, mmio_cb=None):
        nonlocal bad, n, idx
        if ONLY and label.split()[0] not in ONLY: return     # ONLY=name1,name2 runs a subset
        i = idx; idx += 1
        first.setdefault(label.split()[0], i)
        if i % jobs != me: return
        out = io.StringIO(); print_ = lambda *a: print(*a, file=out)
        t0 = time.process_time()
        o, m = run(rom, elf, s, name, orig, thumb, args, mem, timer, hooks, tick, budget, post, fifo, canon, ret64, mmio_cb); n += 1
        hung = (o[5] is False and m[5] is False) or (isinstance(o[5], str) and o[5] == m[5])   # both cut off by the budget, or the same fault: r0 is arbitrary
        ok = (o[0] == m[0] or not cmp_ret or hung) and o[1:6] == m[1:6] and (not ticks or o[6] == m[6])   # ticks: compare timer reads
        per.setdefault(label.split()[0], [0, 0, 0, 0.0]); per[label.split()[0]][0] += 1
        per[label.split()[0]][3] += time.process_time() - t0
        if isinstance(o[5], str) and o[5].startswith("fault"): per[label.split()[0]][2] += 1   # original faulted (not a semihosting exit)
        if not ok:
            bad += 1; per[label.split()[0]][1] += 1
            if bad <= 10:
                parts = [nm for i, nm in enumerate(("ret", "mem", "uart", "mmio", "calls", "outcome")) if o[i] != m[i] and (i or cmp_ret)]
                if o[1] != m[1]:
                    i = next(k for k in range(len(o[1])) if o[1][k] != m[1][k])
                    where = 0x70000000 + i if i < 0x8000 else (0xA0530000 + i - 0x8000 if i < 0x8100 else 0xA0540000 + i - 0x8100)
                    parts.append("first mem diff at 0x%08X (orig %02X mine %02X)" % (where, o[1][i], m[1][i]))
                if o[5] != m[5]: parts.append("outcome orig %r mine %r" % (o[5], m[5]))
                if ticks and o[6] != m[6]: parts.append("timer reads orig %d mine %d" % (o[6], m[6]))
                if o[4] != m[4]:
                    k = next((k for k in range(min(len(o[4]), len(m[4]))) if o[4][k] != m[4][k]), min(len(o[4]), len(m[4])))
                    parts.append("first call diff at #%d: orig %r mine %r" % (k, o[4][k:k + 2], m[4][k:k + 2]))
                print_("  differs:", ", ".join(parts))
            if bad <= 10: print_("MISMATCH", label, [hex(x) for x in args], hex(timer),
                                "orig", hex(o[0]), o[2][:20], o[3][:3], o[4][:3], "mine", hex(m[0]), m[2][:20], m[3][:3], m[4][:3])
            if bad <= 10: msgs.append((i, out.getvalue()))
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
                check("sendWord32", "brom_sendWord32", ROM_BASE + 0x8B32, True, [v, flag], mem, 0, cmp_ret=False, hooks=hooks)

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
        check("mpuSetMode3", "brom_cacheInvAll", ROM_BASE + 0x340, True, [], regs(), 0, cmp_ret=False)
        check("mpuSetMode13", "brom_cacheCleanAll", ROM_BASE + 0x348, True, [], regs(), 0, cmp_ret=False)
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
        check("hwCfgBit7", "brom_efuseDisCache", ROM_BASE + 0xA9D0, True, [], {CFG: struct.pack("<I", v)}, 0)
        check("hwCfgBit8", "brom_efuseDisBootLevel", ROM_BASE + 0xA9DA, True, [], {CFG: struct.pack("<I", v)}, 0)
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
                ("mpuModeB1B2", "brom_cacheCleanIfOnA", ROM_BASE + 0x1B2, False), ("mpuModeBA1CA", "brom_cacheCleanInvIfOn", ROM_BASE + 0x1CA, False),
                ("mpuModeB1E2", "brom_cacheCleanIfOnB", ROM_BASE + 0x1E2, False), ("mpuProgram", "brom_mpuProgramRegions", ROM_BASE + 0x200, False),
                ("mpuHook", "brom_mpuHookBefore", ROM_BASE + 0x242, False), ("mpuHook", "brom_mpuHookAfter", ROM_BASE + 0x244, False),
                ("mpuUnprotect0", "brom_mpuUnprotectAddr0", ROM_BASE + 0x246, False), ("mpuDisable", "brom_mpuDisableRegions", ROM_BASE + 0x2C4, False),
                ("mpuMode31A", "brom_cacheCleanAllOpA", ROM_BASE + 0x31A, False), ("mpuMode322", "brom_cacheCleanInvAll", ROM_BASE + 0x322, False),
                ("mpuMode32E", "brom_cacheCleanAllOpB", ROM_BASE + 0x32E, False)]
    for _ in range(120):
        m = regs(R.choice([True, False])); m.update(tables0(R.randrange(0, 10), R.randrange(0, 10)))
        m[CFG] = struct.pack("<I", R.choice([0, 0, 0x80, R.getrandbits(32)]))
        m[0x70004090] = bytes([R.choice([0, 0, 1, 0xFF])])
        for label, name, addr, ret in wrappers:
            check(label, name, addr, True, [], m, 0, cmp_ret=ret)
    batch2(check, R, edge, only, regs, tables0)
    batch3(check, R, edge, only, s)
    batch4(check, R, edge, only, s)
    batch5(check, R, edge, only, s)
    batch6(check, R, edge, only, s)
    batch7(check, R, edge, only, s)
    clib(check, R, edge, s)
    batch8(check, R, edge, s)
    batch9(check, R, edge, s)
    batch10(check, R, edge, s)
    batch11(check, R, edge, s)
    batch12(check, R, edge, s)
    return n, bad, per, msgs, first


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
        check("logF", "brom_logFlash", ROM_BASE + 0x8940, True, [a, b, c], log_mem(), 0, cmp_ret=False)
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
        check("hwCfgRequest", "brom_efuseReqLoad", ROM_BASE + 0xA940, True, [], m, 0, cmp_ret=False)
        check("hwCfgReady", "brom_efuseIsReady", ROM_BASE + 0xA94C, True, [], m, 0)
        check("hwCfgBit5", "brom_efuseDisNorBoot", ROM_BASE + 0xA956, True, [], m, 0)
        check("hwCfg130", "brom_efuseAllowBadBootCfg", ROM_BASE + 0x6616, True, [], m, 0)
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
    check("rangeRomTable", "brom_rangeGetFixedTable", ROM_BASE + 0x82B0, True, [0x700044FC, 0x70004500], {}, 0, cmp_ret=False)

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
        check("nullsub8526", "brom_bootPreludeHook", ROM_BASE + 0x8526, True, [], m, t, cmp_ret=False)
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
    init_hooks = {ROM_BASE + 0x019A: ("mpuRestart", only(0, lambda box, args: 0))}     # brom_secInit (0x50E6) runs for real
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


# ---------------------------------------------------------------------------
# Batch 4: USB download driver (0xFFF03340 .. 0xFFF04E00): controller access,
# device core / EP0, CDC-ACM function, detection, start handshake, byte layer;
# plus the function-table wrappers, configuration readers and time helpers
# it uses.
# ---------------------------------------------------------------------------
USB, DEV, ACM, IFL = 0xA0900000, 0x70004F4C, 0x700041BC, 0x70004130
PARAM, EVT, STRS, SCR = 0x70006800, 0x70006900, 0x70006D00, 0x70007000   # SCR: 0x1000 bytes, must not overlap the others
EP_IN, EP_OUT, EP_INTR, IFACE = 0x7000500C, 0x70005054, 0x700050C0, 0x70004F70
XFER, SETUP = 0x70005120, 0x70005110
STUB = lambda k: 0x41000100 + 16 * k          # callback stubs
FT = lambda e: 0x41000040 + 16 * (e - 2)       # function table entries 2..6
U16 = lambda *v: struct.pack("<%dH" % len(v), *[x & 0xFFFF for x in v])

def batch4(check, R, edge, only, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    # stored code / string pointers: compare as ROM addresses
    cmap = {}
    for a_, nm in NAMES.items():
        if nm in s and CODE_BASE <= s[nm][0] < CODE_BASE + 0x10000:
            cmap[s[nm][0] | (1 if s[nm][1] else 0)] = a_ | (0 if a_ in FARM else 1)
    for nm, a_ in (("g_usbdl_name_comm", 0xFFF04914), ("g_usbdl_name_data", 0xFFF04928), ("g_usbdl_name_vcom", 0xFFF04940)):
        if nm in s: cmap[s[nm][0]] = a_
    def to_rom(box):
        blk = bytearray(box.uc.mem_read(0x70004000, 0x1400))
        for o in range(0, len(blk), 4):
            v = struct.unpack_from("<I", blk, o)[0]
            if v in cmap: struct.pack_into("<I", blk, o, cmap[v])
        box.uc.mem_write(0x70004000, bytes(blk))
    # callback / table stubs
    names = {}
    def cb(k, name, n=0, fn=None):
        names[STUB(k)] = (name, only(n, fn or (lambda box, args: 0)))
        return STUB(k) | 1
    CB_RESET, CB_EP0, CB_TX1, CB_TX2, CB_TX3, CB_RX1, CB_RX2 = [cb(i, "cb%d" % i) for i in range(7)]
    CREQ = cb(7, "classReq", 2); INIT = cb(8, "ifInit", 1); ENA = cb(9, "ifEnable"); EPRST = cb(10, "epReset")
    RXCB = cb(11, "ep0Rx", 1)
    FTAB = {0x70004060: U32(0, 0, FT(2) | 1, FT(3) | 1, FT(4) | 1, FT(5) | 1, FT(6) | 1, 0)}
    V = {}
    def val(k): return lambda box, args: V[k]
    ft_hooks = {FT(2): ("ftab2", only(0, lambda box, args: 26000000)), FT(3): ("ftab3", only(0, lambda box, args: 0x33)),
                FT(4): ("ftab4", only(1, val("ft4"))), FT(5): ("ftab5", only(1, lambda box, args: 0)),
                FT(6): ("ftab6", only(1, lambda box, args: 0))}
    V["ft4"] = 0
    def H(*extra):
        h = dict(names); h.update(ft_hooks)
        for e in extra: h.update(e)
        return h

    def regs():
        m = {USB: rb(0x40), USB + 0x240: rb(4), 0xA09108C0: rb(8), 0xA0010220: rb(8), 0xA01C0020: rb(4),
             0xA01C0030: rb(4), 0xA01C0038: rb(4), 0xA0030800: rb(4), 0xA0030814: U32(pick([0, 0, 1, 40, 0xFE, 0xFF, R.getrandbits(32)])),
             0xA0700A00: rb(4), 0xA0710000: rb(4)}
        return m
    def strtab():
        if R.random() < 0.5: return 0xFFF0B498, {}
        m = {STRS: U32(R.getrandbits(16), STRS + 0x40, STRS + 0x60, STRS + 0x80)}
        return STRS, m
    def world(counts=True):
        """Random USB state with valid pointers."""
        m = regs(); m.update(FTAB)
        st = bytearray(rb(0x2C))
        st[3] = pick([0, 1]); st[5] = pick([0, 1, 1])
        struct.pack_into("<I", st, 0x28, pick([0, PARAM]))
        m[STATE] = bytes(st)
        m[PARAM] = rb(0x64)
        m[0x700040E0] = U32(R.getrandbits(32), pick([0, EVT]), R.getrandbits(32))
        m[EVT] = rb(772)
        m[EVT + 768] = U16(pick([0, 1, 62, 63, R.randrange(64), R.getrandbits(16)]))
        m[0x700040EC] = bytes([pick([0, 1])]) + rb(3) + U32(CB_RESET, 0, 0, CB_EP0, CB_TX1, CB_TX2, CB_TX3, CB_RX1, CB_RX2) + rb(16)
        # interface list
        cnt = pick([0, 1, 2, 3]) if counts else 0
        ent = b"".join(U32(STRS + 0xA0 + 0x10 * i, INIT, pick([ENA, ENA, 0])) for i in range(3))
        m[IFL] = bytes([cnt]) + rb(11) + ent + rb(92)
        m[STRS + 0xA0] = b"ACM X\0".ljust(0x30, b"\0")
        # ACM state
        sv, sm = strtab(); m.update(sm)
        acm = bytearray(rb(0x58))
        acm[0] = pick([0, 1, 1, 2]); acm[1] = pick([0, 1])
        struct.pack_into("<I", acm, 4, pick([0, 1, 5, 63]))
        struct.pack_into("<3I", acm, 0x1C, pick([EP_IN + 20, EP_IN + 56, SCR + 0xF00]), pick([EP_OUT + 20, EP_OUT + 56, SCR + 0xF01]),
                         pick([EP_INTR + 20, SCR + 0xF02]))
        struct.pack_into("<9I", acm, 0x30, EP_INTR, pick([EP_IN, EP_IN + 36]), pick([EP_OUT, EP_OUT + 36]), pick([EP_IN, EP_IN + 36]),
                         pick([EP_OUT + 36, EP_OUT + 72]), IFACE, IFACE + 52, IFACE + 104, R.getrandbits(32))
        acm[0x50] = pick([0, 1, 2, R.getrandbits(8)])
        struct.pack_into("<I", acm, 0x54, sv)
        m[ACM] = bytes(acm)
        m[SCR] = rb(0x1000)
        # device block
        dev = bytearray(rb(0x27C))
        dev[17] = pick([0, 1, 1, 2])
        for i in range(3):                                     # interfaces
            o = 0x24 + 52 * i
            struct.pack_into("<IIH", dev, o, STRS + 0xA0, pick([CREQ, CREQ, 0]), pick([9, 28, R.randrange(31)]))
            dev[o + 10 + 4] = pick([0, 1, 2, 2, 3])
            struct.pack_into("<3I", dev, o + 40, *[pick([EP_IN, EP_IN + 36, EP_OUT, EP_OUT + 36, EP_OUT + 72, EP_INTR]) for _ in range(3)])
        for k in range(6):                                     # endpoints
            o = 0xC0 + 36 * k
            struct.pack_into("<H", dev, o + 12, pick([7, 7, R.randrange(17)]))
            struct.pack_into("<I", dev, o + 16, pick([EPRST, 0]))
            dev[o + 2] = R.getrandbits(8)
        for k in range(10):
            struct.pack_into("<I", dev, 0x198 + 4 * k, STRS + 0x100 + 0x20 * k)
        struct.pack_into("<I", dev, 0x1C0, pick([0x70004160, SCR]))
        struct.pack_into("<I", dev, 0x1E4, pick([RXCB, 0]))
        dev[0x1CD] = pick([0, 1, 2, 3, 3, 4]); dev[0x1D3] = pick([0, 1, 2, 3, 4])
        if counts:
            dev[0x1E8:0x1ED] = bytes([pick([0, 1, 2]), pick([0, 1, 2, 3]), pick([0, 1]), pick([0, 1, 2, 3]), pick([0, 1, 3, 10])])
        struct.pack_into("<I", dev, 0x1F0, pick([0xFFF0B484, STRS + 0x300]))
        struct.pack_into("<I", dev, 0x1F4, pick([0, 1, 5, 63, 64]))
        struct.pack_into("<I", dev, 0x238, pick([0, 1, 7, 64]))
        m[DEV] = bytes(dev)
        sd = bytearray(rb(0x400))
        for k in range(10): sd[0x100 + 0x20 * k] = R.randrange(0x21)
        m[STRS + 0x40] = bytes(sd[:0x3C0])
        m[0x70004160] = rb(92)
        return m
    def setup_pkt(types, reqs):
        return bytes([pick(types), pick(reqs)]) + U16(pick([0, 1, 2, 0x100, 0x200, 0x300, 0x301, 0x309, R.getrandbits(16)]),
                                                     pick([0, 1, 2, 3, 0x81, 0x82, 0x83, 0x84, 0x80, 0x8F, R.getrandbits(16)]),
                                                     pick([0, 1, 2, 7, 8, 18, 64, 0xFF, 0xFFFF]))

    # ---- controller access
    for _ in range(40):
        m = world()
        check("usbhwResetCb", "usbhw_resetCallbacks", ROM_BASE + 0x3F0E, True, [], m, 0, cmp_ret=False)
        check("usbhwClearHalts", "usbhw_clearHalts", ROM_BASE + 0x3F42, True, [], m, 0, cmp_ret=False)
        for kind in (0, 3, 4, 5, 1, 2, 6, 0xFFFFFFFF):
            check("usbhwSetCb", "usbhw_setCallback", ROM_BASE + 0x3F66, True, [kind, pick([0, 1, 2, 3]), R.getrandbits(32)], m, 0, cmp_ret=False)
        for ep in (0, 1, 2, 3):
            check("usbhwIsHalted", "usbhw_isHalted", ROM_BASE + 0x3FA8, True, [ep, pick([0, 1, 2])], m, 0)
        check("usbhwPullup", "usbhw_setPullup", ROM_BASE + 0x3FCA, True, [pick([0, 1, 2, 0xFFFFFFFF])], m, 0, cmp_ret=False)
        check("usbhwPower", "usbhw_power", ROM_BASE + 0x3FE6, True, [pick([0, 1, 2])], m, R.getrandbits(32), cmp_ret=False,
              hooks=H(), tick=pick([30000, 60000]), budget=60000)
        check("usbhwPowerTab", "usbhw_powerViaTable", ROM_BASE + 0x404A, True, [pick([0, 1])], m, 0, cmp_ret=False, hooks=H())
        for nm, a_ in (("usbhw_pullupOn", ROM_BASE + 0x4056), ("usbhw_setPowerReg", ROM_BASE + 0x405A), ("usbhw_enableEp0Intr", ROM_BASE + 0x4062),
                       ("usbhw_resetIntrEnables", ROM_BASE + 0x4070), ("usbhw_reinit", ROM_BASE + 0x4080), ("usbhw_latchTxIntr", ROM_BASE + 0x4306),
                       ("usbhw_ep0RxCount", ROM_BASE + 0x4278)):
            check("usbhwSmall", nm, a_, True, [], m, 0, cmp_ret=(a_ == ROM_BASE + 0x4278))
        check("usbhwSetAddr", "usbhw_setAddress", ROM_BASE + 0x409A, True, [R.getrandbits(8), pick([0, 1])], m, 0, cmp_ret=False)
        for a_, nm in ((ROM_BASE + 0x40A4, "usbhw_cfgTxEp"), (ROM_BASE + 0x40B4, "usbhw_cfgRxEp"), (ROM_BASE + 0x40C4, "usbhw_txEpEnable"), (ROM_BASE + 0x40FC, "usbhw_rxEpEnable")):
            check("usbhwEp", nm, a_, True, [pick([0, 1, 2, 3, 7]), R.getrandbits(16), pick([0, 1, 2])], m, 0, cmp_ret=False)
        for ep in (0, 1, 2, 3):
            check("usbhwSetHalt", "usbhw_setHalt", ROM_BASE + 0x418C, True, [ep, pick([0, 1, 2]), pick([0, 1, 2])], m, 0, cmp_ret=False)
            check("usbhwRxCount", "usbhw_rxCount", ROM_BASE + 0x42C4, True, [ep], m, 0)
            check("usbhwRxClear", "usbhw_rxClear", ROM_BASE + 0x42E8, True, [ep], m, 0, cmp_ret=False)
            check("usbhwTxReady", "usbhw_txReady", ROM_BASE + 0x428E, True, [ep], m, 0, cmp_ret=False)
        check("usbhwEp0Status", "usbhw_ep0Status", ROM_BASE + 0x4208, True, [SCR, SCR + 4], m, 0, cmp_ret=False)
        for op in (0, 1, 2, 3, 4):
            check("usbhwEp0Ctrl", "usbhw_ep0Ctrl", ROM_BASE + 0x4230, True, [op, pick([0, 1, 2]), pick([0, 1, 2])], m, 0, cmp_ret=False)
        check("usbhwIsr", "usbhw_isr", ROM_BASE + 0x4314, True, [], m, 0, cmp_ret=False, hooks=H())
        check("usbhwEmpty", "usbhw_assert", ROM_BASE + 0x3F0C, True, [R.getrandbits(32) for _ in range(3)], m, 0, cmp_ret=False)
        check("usbhwEmpty", "usbhw_phyHook", ROM_BASE + 0x4382, True, [pick([0, 1])], m, 0, cmp_ret=False)
        check("usbhwClock", "usbhw_clockOff", ROM_BASE + 0x4370, True, [0], m, 0, cmp_ret=False)
        check("usbhwClock", "usbhw_clockOn", ROM_BASE + 0x4378, True, [0], m, 0, cmp_ret=False)
        check("waitA0710", "brom_rtcWaitBusy", ROM_BASE + 0x4DF8, True, [pick([0, 1, 50, 1000, 0xFFFFFFFF])], m, R.getrandbits(32),
              tick=pick([1, 30, 3000]), budget=40000)
    for cnt in [0, 1, 2, 7, 8, 64, 0x10000, 0x10002, 0x20001]:
        for ep in (0, 1, 2):
            m = world()
            buf, bud = (0xA0A00000, 800000) if cnt == 0x10000 else (SCR, 20000)    # 0x10000 moves 65536 bytes
            check("usbhwFifo", "usbhw_readFifo", ROM_BASE + 0x415E, True, [ep, cnt, buf], m, 0, cmp_ret=False, fifo=rb(80), budget=bud)
            check("usbhwFifo", "usbhw_writeFifo", ROM_BASE + 0x4162, True, [ep, cnt, buf], m, 0, cmp_ret=False, budget=bud)
    check("usbhwFifo", "usbhw_readFifo", ROM_BASE + 0x415E, True, [1, 3, 0], world(), 0, cmp_ret=False, budget=3000)
    # usbhw_readFifoEx (ROM_BASE + 0x4134) is the byte-matched tail-call body exercised by usbhw_readFifo above
    check("usbhwFifo", "usbhw_writeFifo", ROM_BASE + 0x4162, True, [1, 0, 0], world(), 0, cmp_ret=False, budget=3000)
    for isr_bits in range(40):                                  # every interrupt combination
        m = world(); m[USB + 2] = bytes([R.getrandbits(8)]); m[USB + 4] = bytes([R.getrandbits(8)]); m[USB + 6] = bytes([R.getrandbits(8) & pick([0, 0xFF])])
        check("usbhwIsr", "usbhw_isr", ROM_BASE + 0x4314, True, [], m, 0, cmp_ret=False, hooks=H())

    # ---- device core
    for _ in range(60):
        m = world()
        check("usbdClear", "usbd_clearState", ROM_BASE + 0x3814, True, [], m, 0, cmp_ret=False)
        check("usbdSetRxCb", "usbd_setEp0RxCb", ROM_BASE + 0x38CE, True, [R.getrandbits(32)], m, 0, cmp_ret=False)
        m[SCR + 0x10] = setup_pkt([0x80], [6])
        check("usbdSend", "usbd_ep0Send", ROM_BASE + 0x38D4, True, [XFER, SCR + 0x10, R.getrandbits(32), pick([0, 1, 2, 18, 0xFFFF, 0x10000, 0xFFFFFFFF, 0x80000000])],
              m, 0, cmp_ret=False)
        check("usbdResetEps", "usbd_resetEps", ROM_BASE + 0x38EA, True, [], m, 0, cmp_ret=False, hooks=H())
        mm = dict(m); mm[DEV + 0x1D8] = U32(pick([0, 1, 63, 64, 65, 200, 0xFFFFFFFF, 0x80000000]), SCR)
        check("usbdTxData", "usbd_ep0TxData", ROM_BASE + 0x39C2, True, [], mm, 0, cmp_ret=False, budget=800000)
        for a_, nm, kind in ((ROM_BASE + 0x3A14, "usbd_getStatus", 0), (ROM_BASE + 0x3AFC, "usbd_getInterface", 0), (ROM_BASE + 0x3B0E, "usbd_getConfiguration", 0),
                             (ROM_BASE + 0x3B42, "usbd_setInterface", 0), (ROM_BASE + 0x3B4E, "usbd_setConfiguration", 0), (ROM_BASE + 0x3B8E, "usbd_getDescriptor", 0),
                             (ROM_BASE + 0x3C18, "usbd_setAddress", 0)):
            m[SETUP] = setup_pkt([0x80, 0x81, 0x82, 0x83, 0, 1, 2, 0x21], [0, 6, 8, 9])
            check("usbdReq", nm, a_, True, [XFER, SETUP], m, 0)
        for setf in (0, 1):
            m[SETUP] = setup_pkt([0, 1, 2, 3, 0x80], [1, 3])
            check("usbdFeature", "usbd_feature", ROM_BASE + 0x3A88, True, [SETUP, setf], m, 0)
        m[SETUP] = setup_pkt([0, 0x80, 0x81, 0x82, 1, 2], list(range(16)) + [0xFF])
        check("usbdStd", "usbd_stdRequest", ROM_BASE + 0x3C5A, True, [XFER, SETUP], m, 0, cmp_ret=False)
        pkt = setup_pkt([0, 0x80, 0x81, 0x82, 0x21, 0xA1, 0x20, 0x22, 0x40, 0xC0, 0x60, 2], list(range(13)) + [0x20, 0x21])
        if pkt[0] & 0x60 == 0x20: pkt = pkt[:4] + bytes([pick([0, 1, 2])]) + pkt[5:]
        check("usbdSetup", "usbd_setup", ROM_BASE + 0x3D10, True, [], m, 0, cmp_ret=False, hooks=H(), fifo=pkt + rb(16))
        check("usbdRxData", "usbd_ep0RxData", ROM_BASE + 0x3D8A, True, [], m, 0, cmp_ret=False, hooks=H(), budget=3000)
        mm = dict(m); mm[USB + 0x11] = bytes([R.getrandbits(8)]); mm[USB + 0x16] = bytes([pick([0, 8, R.getrandbits(8)])])
        check("usbdEp0Isr", "usbd_ep0Isr", ROM_BASE + 0x3DA2, True, [], mm, 0, cmp_ret=False, hooks=H(), fifo=pkt + rb(80), budget=40000)
        check("usbdOnReset", "usbd_onReset", ROM_BASE + 0x3E34, True, [], m, 0, cmp_ret=False, hooks=H())
        check("usbdInit", "usbd_init", ROM_BASE + 0x3EB0, True, [1, 1, pick([0, 1, 1, 2])], m, 0, cmp_ret=False, hooks=H(), post=to_rom,
              budget=60000)
        check("usbdAddIf", "usbd_addInterface", ROM_BASE + 0x4388, True, [R.getrandbits(32), R.getrandbits(32), R.getrandbits(32), R.getrandbits(32)],
              m, 0, cmp_ret=False)
        check("usbdDevClass", "usbd_setDevClass", ROM_BASE + 0x43A6, True, [R.getrandbits(32) for _ in range(4)], m, 0, cmp_ret=False)
        check("usbdClrIf", "usbd_clearInterfaces", ROM_BASE + 0x43BA, True, [], m, 0, cmp_ret=False)
        check("usbdClrIf", "usbd_clearDevClass", ROM_BASE + 0x43C2, True, [], m, 0, cmp_ret=False)
        mm = dict(m); mm[DEV + 0x1E8] = bytes([pick([0, 1, 2, 0xFF]) for _ in range(5)])
        for a_, nm in ((ROM_BASE + 0x43CC, "usbd_allocIntrEp"), (ROM_BASE + 0x43E6, "usbd_allocInEp"), (ROM_BASE + 0x4402, "usbd_allocOutEp"), (ROM_BASE + 0x441E, "usbd_allocIface")):
            check("usbdAlloc", nm, a_, True, [SCR + 0x20], mm, 0)
        check("usbdAddStr", "usbd_addString", ROM_BASE + 0x443C, True, [R.getrandbits(32)], mm, 0)
        check("usbdConf", "usbd_buildConfDesc", ROM_BASE + 0x4464, True, [], m, 0, cmp_ret=False, budget=60000)
        check("usbdClrCnt", "usbd_clearCounts", ROM_BASE + 0x44E2, True, [], m, 0, cmp_ret=False)
        check("usbdBuild", "usbd_buildDescriptors", ROM_BASE + 0x44EC, True, [], m, 0, cmp_ret=False, hooks=H(), budget=60000)
        check("usbdEnable", "usbd_enableInterfaces", ROM_BASE + 0x45EA, True, [], m, 0, cmp_ret=False, hooks=H())

    # ---- CDC-ACM
    for _ in range(60):
        m = world()
        check("acmLineCoding", "usbacm_lineCodingToUart", ROM_BASE + 0x4960, True, [SCR + 0x40, SCR + 0x80], m, 0, cmp_ret=False)
        mm = dict(m); mm[USB + 0x11] = bytes([pick([0, 1, 0xFF, R.getrandbits(8)])]); mm[USB + 0x16] = bytes([pick([0, 7, 8, 3])])
        check("acmSetLC", "usbacm_setLineCodingDone", ROM_BASE + 0x4974, True, [XFER], mm, 0, cmp_ret=False, fifo=rb(16))
        m[SETUP] = setup_pkt([0x21, 0xA1], [0x20, 0x21, 0x22, 0x23, 0x20, 0x21, 0x22, 0x23, 0, 4, 5, 0x24, 0xFF])
        check("acmClassReq", "usbacm_classRequest", ROM_BASE + 0x49A8, True, [XFER, SETUP], m, 0, cmp_ret=False, post=to_rom, budget=5000)
        for a_, nm in ((ROM_BASE + 0x4A00, "usbacm_commInit"), (ROM_BASE + 0x4B64, "usbacm_dataInit"), (ROM_BASE + 0x4CA4, "usbacm_vcomInit")):
            check("acmInit", nm, a_, True, [STRS + 0xA0], m, 0, cmp_ret=False, hooks=H(), post=to_rom)
        for a_, nm in ((ROM_BASE + 0x4AF6, "usbacm_commEnable"), (ROM_BASE + 0x4B04, "usbacm_dataRxReset"), (ROM_BASE + 0x4B48, "usbacm_dataTxReset"),
                       (ROM_BASE + 0x4B5A, "usbacm_dataTxDone"), (ROM_BASE + 0x4C80, "usbacm_vcomRxReset"), (ROM_BASE + 0x4C92, "usbacm_vcomTxReset"),
                       (ROM_BASE + 0x4DD4, "usbacm_clearPtrs"), (ROM_BASE + 0x4DE4, "usbacm_clearPtrs2"), (ROM_BASE + 0x4B02, "usbacm_commHook"),
                       (ROM_BASE + 0x4C7E, "usbacm_dataHook"), (ROM_BASE + 0x4DD2, "usbacm_vcomHook")):
            check("acmSmall", nm, a_, True, [], m, 0, cmp_ret=False)
        check("acmDataRx", "usbacm_dataRx", ROM_BASE + 0x4B16, True, [], m, 0, cmp_ret=False, fifo=rb(260), budget=40000)
        check("acmEnable", "usbacm_dataEnable", ROM_BASE + 0x4C42, True, [], m, 0, cmp_ret=False)
        check("acmEnable", "usbacm_vcomEnable", ROM_BASE + 0x4DA0, True, [], m, 0, cmp_ret=False)

    # ---- download layer
    BIR, LOGERR, SEL = ROM_BASE + 0xA648, ROM_BASE + 0x887A, ROM_BASE + 0x8A16
    for _ in range(60):
        m = world()
        V.update({"reinit": pick([0, 1, 0xFE, 0xFF, 0x1234, 0xFFFFFFFF]), "ft4": pick([0, 0xFF, 0x7001])})
        lh = H({ROM_BASE + 0x0488: ("uartReinit", only(1, val("reinit"))), LOGERR: ("logError", only(2, lambda box, args: 0))})
        check("dlLinkUp", "usbdl_linkUp", ROM_BASE + 0x3340, True, [], m, 0, cmp_ret=False, hooks=lh)
        check("dlLinkDown", "usbdl_linkDown", ROM_BASE + 0x3368, True, [], m, 0, hooks=H({ROM_BASE + 0x0488: ("uartReinit", only(1, val("reinit"))),
              ROM_BASE + 0x478E: ("usbStop", only(0, lambda box, args: 0))}))
        V["bir"] = pick([0, PARAM, PARAM])
        m[0x70004544] = bytes([pick([0, 1, 3, 3, 7])])
        check("dlInitState", "usbdl_initState", ROM_BASE + 0x34AC, True, [], m, R.getrandbits(32), cmp_ret=False,
              hooks=H({BIR: ("bootImgRecord", only(1, val("bir")))}))
        for a_, nm in ((ROM_BASE + 0x355E, "usbdl_cableIn"), (ROM_BASE + 0x3566, "usbdl_wdtFlag"), (ROM_BASE + 0x366C, "usbdl_comModePin"), (ROM_BASE + 0x368C, "usbdl_getComMode"),
                       (ROM_BASE + 0x377C, "usbdl_evtSeq"), (ROM_BASE + 0x37FC, "usbdl_getDevInfo"), (ROM_BASE + 0x3800, "usbdl_getStrTable"), (ROM_BASE + 0x3806, "usbdl_getInfoFns"),
                       (ROM_BASE + 0x380C, "usbdl_hookUp"), (ROM_BASE + 0x380E, "usbdl_hookDown")):
            check("dlSmall", nm, a_, True, [], m, 0, cmp_ret=a_ not in (ROM_BASE + 0x380C, ROM_BASE + 0x380E))
        check("dlIds", "usbdl_getDeviceIds", ROM_BASE + 0x36BC, True, [SCR + 0x10, SCR + 0x14], m, 0)
        check("dlEvtLog", "usbdl_evtLog", ROM_BASE + 0x3786, True, [R.getrandbits(8), R.getrandbits(32)], m, 0, cmp_ret=False)
        mm = dict(m); mm[0x70004F40] = U32(pick([0x44425355, 0x44425355, 0]), pick([0x4742444C, 0x4742444C, 1]), pick([EVT, EVT, 0]))
        check("dlEvtInit", "usbdl_evtLogInit", ROM_BASE + 0x37C4, True, [], mm, 0, cmp_ret=False)
        V["wait"] = pick([0, 1, 1])
        check("dlHostAlive", "usbdl_hostAlive", ROM_BASE + 0x462C, True, [], m, 0, hooks=H({ROM_BASE + 0x35FE: ("hostWait", only(0, val("wait")))}))
        check("dlPowerUp", "usbdl_powerUp", ROM_BASE + 0x4654, True, [], mm, 0, cmp_ret=False, hooks=H())
        check("dlRegister", "usbdl_registerAcm", ROM_BASE + 0x4666, True, [pick([0, 1, 1, 2])], m, 0, cmp_ret=False, post=to_rom,
              hooks=H({ROM_BASE + 0x3EB0: ("usbdInit", only(3, lambda box, args: 0))}))
        check("dlStop", "usbdl_usbStop", ROM_BASE + 0x478E, True, [], m, 0, cmp_ret=False, hooks=H())
        check("dlRxReset", "usbdl_rxReset", ROM_BASE + 0x47C2, True, [], m, 0, cmp_ret=False, fifo=rb(260), budget=40000)
        out = SCR + 0x30
        check("dlRxPop", "usbdl_rxPop", ROM_BASE + 0x488C, True, [out], m, 0)
        check("dlRecvPoll", "usbdl_recvBytePoll", ROM_BASE + 0x48E6, True, [out], m, 0, hooks=H({ROM_BASE + 0x4314: ("isr", only(0, lambda box, args: 0))}))
    # detection: initState stubbed (the test seeds the state), link up/down and sources stubbed
    for _ in range(300):
        m = world()
        st = bytearray(m[STATE]); st[0] = R.getrandbits(3); st[1] = pick([0, 1, 2]); st[4] = pick([0, 1])
        struct.pack_into("<3I", st, 0x10, *[pick([0, 1000, 40000, 0xFFFFFFFF]) for _ in range(3)])
        m[STATE] = bytes(st)
        V.update({"wdt": pick([0, 1]), "cable": pick([0, 1, 1]), "notone": pick([0, 0, 1]), "start": pick([0, 1, 2, 0x100])})
        dh = {ROM_BASE + 0x34AC: ("initState", only(0, lambda box, args: 0)), ROM_BASE + 0x3340: ("linkUp", only(0, lambda box, args: 1)),
              ROM_BASE + 0x3368: ("linkDown", only(0, lambda box, args: 0)), ROM_BASE + 0x46FE: ("usbStart", only(0, val("start"))), SEL: ("selectTransport", only(1, lambda box, args: 0))}
        check("dlDetect", "usbdl_detect", ROM_BASE + 0x357A, True, [], m, 0, hooks=dh)
    # start handshake: host bytes come from the rxPop stub
    HS = [0xA0, 0x0A, 0x50, 0x05]
    for _ in range(300):
        m = world(); m.update(ts_like(R))
        st = bytearray(m[STATE]); st[5] = pick([0, 1])
        struct.pack_into("<IIIIIII", st, 0x8, R.getrandbits(32), pick([100, 0xFFFFFFFF, 26042 * 60000]), 0, 0, 0,
                         R.getrandbits(32), pick([500, 5000, 0xFFFFFFFF]))
        m[STATE] = bytes(st)
        seq = []
        for _ in range(R.randrange(1, 12)):
            seq += pick([HS, HS[:R.randrange(4)] + [R.getrandbits(8)], [pick(HS)], [None]])
        def pop_fn(box, args, seq=seq):
            i = sum(1 for e in box.log if e[0] == "rxPop")
            out, args[0] = args[0], 0                 # stack address: differs between the two sides
            if i >= len(seq): box.uc.emu_stop(); return 0
            if seq[i] is None: return 0
            box.uc.mem_write(out, bytes([seq[i]])); return 1
        hh = {ROM_BASE + 0x488C: ("rxPop", only(1, pop_fn)), ROM_BASE + 0x4314: ("isr", only(0, lambda box, args: 0)),
              ROM_BASE + 0x47F4: ("sendByte", only(1, lambda box, args: 0)), ROM_BASE + 0x4844: ("flush", only(0, lambda box, args: 3)),
              ROM_BASE + 0x47C2: ("rxReset", only(0, lambda box, args: 0)), ROM_BASE + 0x3368: ("linkDown", only(0, lambda box, args: 0)),
              SEL: ("selectTransport", only(1, lambda box, args: 0))}
        check("dlStartCmd", "usbdl_waitStartCmd", ROM_BASE + 0x33D2, True, [], m, R.getrandbits(32), hooks=hh,
              tick=pick([1, 100, 26042 * 1000, 26042 * 20000]), budget=200000)
    # start / byte layer with the poll stubbed
    for _ in range(120):
        m = world()
        V["alive"] = R.randrange(1, 12); V["cfg_at"] = R.randrange(0, 12)
        def alive_fn(box, args):
            i = sum(1 for e in box.log if e[0] == "hostAlive")
            if i + 1 == V["cfg_at"]: box.uc.mem_write(DEV + 0x1CD, b"\x03")
            return 1 if i < V["alive"] else 0
        def cmode(box, args): return V["cmode"]
        V["cmode"] = pick([0, 1])
        sh = H({ROM_BASE + 0x368C: ("getComMode", only(0, cmode)), ROM_BASE + 0x4666: ("registerAcm", only(1, lambda box, args: 0)),
                ROM_BASE + 0x462C: ("hostAlive", only(0, alive_fn)), ROM_BASE + 0x4314: ("isr", only(0, lambda box, args: 0))})
        check("dlUsbStart", "usbdl_usbStart", ROM_BASE + 0x46FE, True, [], m, 0, hooks=sh, budget=100000)
        V["done_at"] = R.randrange(0, 6)
        def isr_tx(box, args):
            i = sum(1 for e in box.log if e[0] == "isr")
            if i >= V["done_at"]: box.uc.mem_write(ACM + 8, b"\x01")
            if i > 20: box.uc.emu_stop()
            return 0
        def isr_rx(box, args):
            i = sum(1 for e in box.log if e[0] == "isr")
            if i >= V["done_at"]: box.uc.mem_write(DEV + 0x238, U32(V["rx_n"]))
            return 0
        for _k in range(3):
            mm = dict(m); mm[DEV + 0x1F4] = U32(pick([0, 1, 62, 63, 63, 64]))
            check("dlSendByte", "usbdl_sendByte", ROM_BASE + 0x47F4, True, [R.getrandbits(32)], mm, 0, cmp_ret=False,
                  hooks=H({ROM_BASE + 0x4314: ("isr", only(0, isr_tx))}), budget=100000)
            check("dlFlush", "usbdl_flush", ROM_BASE + 0x4844, True, [], mm, 0,
                  hooks=H({ROM_BASE + 0x4314: ("isr", only(0, isr_tx))}), budget=100000)
        mm = dict(m); mm[DEV + 0x238] = U32(pick([0, 0, 1, 5])); V["rx_n"] = pick([1, 3, 64])
        check("dlRecvBlock", "usbdl_recvByteBlocking", ROM_BASE + 0x48BA, True, [], mm, 0,
              hooks=H({ROM_BASE + 0x4314: ("isr", only(0, isr_rx))}), budget=100000)

    # ---- function table wrappers, configuration readers, time helpers
    for _ in range(40):
        m = world(); m[0xA0080014] = U32(pick([0x60, 0x40]))
        V["ft4"] = R.getrandbits(32)
        check("ftab", "brom_uartClock", ROM_BASE + 0x047C, True, [], m, 0, hooks=H())
        check("ftab", "brom_ftabCall3", ROM_BASE + 0x04AC, True, [], m, 0, hooks=H())
        check("ftab", "brom_ftabCall5", ROM_BASE + 0x04B8, True, [R.getrandbits(32)], m, 0, cmp_ret=False, hooks=H())
        check("ftabReinit", "brom_uartReinit", ROM_BASE + 0x0488, True, [pick([0, 1])], m, R.getrandbits(32),
              hooks=H({ROM_BASE + 0x996A: ("setBaud", only(2, lambda box, args: 0))}), tick=pick([26, 26042]), budget=100000)
        for a_, nm in ((ROM_BASE + 0xA988, "brom_efuseNoUsbdlCable"), (ROM_BASE + 0xA99A, "brom_efuseComModeInv"), (ROM_BASE + 0xA9A4, "brom_efuseGetUsbPid"),
                       (ROM_BASE + 0xA9AE, "brom_efuseGetUsbVid"), (ROM_BASE + 0x64F8, "brom_pmuChrDet"), (ROM_BASE + 0x64D4, "brom_pmuIsChrDet"),
                       (ROM_BASE + 0x6508, "brom_one"), (ROM_BASE + 0x64E6, "brom_pmuNotOne")):
            check("hwcfgUsb", nm, a_, True, [], m, 0)
    for v in edge + [25, 26, 27, 0x9D49517, 0x9D49518, 0x9D49519, 1000, 2000] + [R.getrandbits(32) for _ in range(150)] + [R.getrandbits(20) for _ in range(150)]:
        check("timeConv", "bl_ticksToUs", ROM_BASE + 0xAB40, False, [v], {}, 0)
        check("timeConv", "bl_usToTicks", ROM_BASE + 0xAB4C, False, [v], {}, 0)
        check("timeConv", "bl_ticksToMs", ROM_BASE + 0xAB88, False, [v], {}, 0)
    for v in (0, 1, 50, 2000, 100000):
        for tick in (1000, 26042, 400000):
            check("delay", "bl_delayUs", ROM_BASE + 0xABD8, False, [v], {}, R.getrandbits(32), cmp_ret=False, tick=tick, budget=200000)
            check("delay", "bl_delayMs", ROM_BASE + 0xAC04, False, [v // 50], {}, R.getrandbits(32), cmp_ret=False, tick=tick * 20, budget=200000)


# ---------------------------------------------------------------------------
# Batch 5: download-agent and security commands, image header checks, the
# security helpers, the rest of the function table, time-stamp conversion,
# UART baud set-up and the hand-over table pointers.
# ---------------------------------------------------------------------------
def batch5(check, R, edge, only, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    th = lambda a: (ROM_BASE + a) not in FARM
    be32 = lambda v: struct.pack(">I", v & 0xFFFFFFFF)
    def stk(box, k):                      # the first k stack arguments of a stubbed callee
        sp = box.uc.reg_read(UC_ARM_REG_SP)
        return list(struct.unpack("<%dI" % k, bytes(box.uc.mem_read(sp, 4 * k))))
    def rd32(box, a, k=1): return list(struct.unpack("<%dI" % k, bytes(box.uc.mem_read(a, 4 * k))))
    V = {}
    def val(k): return lambda box, args: V[k]
    def seq(name, k):                     # i-th call returns V[k][i]
        return lambda box, args: V[k][min(sum(1 for e in box.log if e[0] == name), len(V[k]) - 1)]
    # host I/O through the g_brom_io function pointers (as in batch 3)
    RD, WR, FL, DR, JMP = 0x41000000, 0x41000010, 0x41000020, 0x41000030, 0x41000040
    FT = lambda e: 0x41000080 + 16 * (e - 2)
    def io(stream=b"", flush=None):
        fl = pick([True, True, False]) if flush is None else flush
        m = {IO: U32(pick([0, 1, 0x101]), RD | 1, WR | 1, (FL | 1) if fl else 0, DR | 1)}
        m[0x70007000] = U32(len(stream)) + stream
        return m
    def rd_fn(box, args):
        pos = sum(e[1][0] for e in box.log if e[0] == "read")
        total = rd32(box, 0x70007000)[0]
        data = bytes(box.uc.mem_read(0x70007004, 0x700))[:total] + b"\x5A" * 0x1000
        box.uc.mem_write(args[0], data[pos:pos + args[1]])
        args[0] = args[1]; args[1] = args[2]; args[2] = 0
        return 0
    def wr_fn(box, args):
        data = bytes(box.uc.mem_read(args[0], min(args[1], 0x300)))
        args[0] = hash(data) & 0xFFFFFFFF; return 3
    io_hooks = {RD: ("read", rd_fn), WR: ("write", wr_fn), FL: ("flush", only(0, lambda box, args: 9)),
                DR: ("drain", only(0, lambda box, args: 0))}
    FTAB = {0x70004060: U32(0, JMP | 1, FT(2) | 1, FT(3) | 1, FT(4) | 1, FT(5) | 1, FT(6) | 1, 0)}

    # ---- function table entries 0, 2..5
    check("ftNull", "brom_ftNull", ROM_BASE + 0xA60E, th(0xA60E), [], {}, 0, cmp_ret=False)
    ft_hooks = {FT(3): ("ft3", only(0, val("ft3")))}
    for v in (0, 1, 2, 0xFFFFFFFF, 26000000):
        V["ft3"] = v
        check("ftUartClock", "brom_ftUartClock", ROM_BASE + 0x4C4, th(0x4C4), [], dict(FTAB), 0, hooks=ft_hooks)
    dl_hooks = {ROM_BASE + 0xABD8: ("delayUs", only(1, lambda box, args: 0))}
    for on in (0, 1, 2, 0xFFFFFFFF, 0x100, 0, 1):
        for _ in range(12):
            m = {0xA0170140: rb(4), 0xA0010108: rb(4)}
            check("ftClockSwitch", "brom_ftClockSwitch", ROM_BASE + 0x4E0, th(0x4E0), [on], m, 0, hooks=dl_hooks)
    for a in edge:
        check("ftZero", "brom_ftZero", ROM_BASE + 0x554, th(0x554), [a], {}, 0)
    for v in [0, 0x1000, 0xEFFF, 0xFFFF] + [R.getrandbits(16) for _ in range(20)]:
        check("ftClockBit12", "brom_ftClockIsHigh", ROM_BASE + 0x558, th(0x558), [], {0xA0010108: U32(v | (R.getrandbits(16) << 16))}, 0)

    # ---- time stamps: unit conversion of the whole table
    for t in edge + [R.getrandbits(32) for _ in range(60)]:
        check("tsToUs", "bl_timeStampToUs", ROM_BASE + 0x6C4, th(0x6C4), [t], {}, 0)
        check("tsToMs", "bl_timeStampToMs", ROM_BASE + 0x6CC, th(0x6CC), [t], {}, 0)
    TS, TAB = 0x70004764, 0x70004900
    for _ in range(120):
        tab = bytearray(rb(4 + 45 * 24))
        tab[0] = pick([0, 0, 0, 1, 2, R.getrandbits(8)])
        for i in range(45):
            if R.random() < 0.3: struct.pack_into("<I", tab, 4 + 24 * i + 16, 0)
            if R.random() < 0.3: struct.pack_into("<I", tab, 4 + 24 * i + 20, 0)
        ctl = U32(R.getrandbits(32), R.getrandbits(32), R.getrandbits(32)) + bytes([pick([0, 1, 2, 2, 1, 3, 0xFF])]) + rb(3)
        ctl += U32(TAB, pick([0x83B0CDF4, 0x83B0CDF4, 0x83B0CDF4, 0, R.getrandbits(32)]))
        check("tsConvert", "bl_timeStampConvert", ROM_BASE + 0x646, th(0x646), [], {TS: ctl, TAB: bytes(tab)}, 0,
              cmp_ret=False, budget=400000)

    # ---- UART baud set-up
    check("uartBaudHook", "bl_uartBaudHook", ROM_BASE + 0x99CC, th(0x99CC), [], {}, 0, cmp_ret=False)
    for _ in range(150):
        clk = pick([26000000, 26000000, 52000000, 13000000, 1, 0x7FFFFFFF, R.getrandbits(28)])
        baud = pick([110, 9600, 19200, 57600, 115200, 230400, 460800, 921600, 1, 3, R.getrandbits(22) + 1])
        check("uartSetBaud", "bl_uartSetBaud", ROM_BASE + 0x996A, th(0x996A), [clk, baud], {0xA0080000: rb(0x30)}, 0,
              cmp_ret=False, budget=100000)

    # ---- security helpers
    def secreg(): return {0xA01C0060: rb(4), 0xA01C0130: rb(4)}
    PARB, AUTHB = 0x70007800, 0x70007900
    def secmem(p=None, a=None):
        m = secreg()
        p = pick([0, PARB]) if p is None else p; a = pick([0, AUTHB]) if a is None else a
        m[0x70004214] = U32(p); m[0x70004220] = U32(a)
        m[PARB] = rb(0x80); m[AUTHB] = rb(0x100)
        m[AUTHB + 0x380] = U32(R.getrandbits(32), pick([64, 128, 64, 128, 32, 0, 256, R.getrandbits(32)]))
        return m
    wi = {ROM_BASE + 0x4DF8: ("waitIdle", only(1, seq("waitIdle", "wi")))}
    for _ in range(40):
        V["wi"] = [pick([0, 1, 1, 2]) for _ in range(3)]
        n = pick([0, 1, 2, 5, 0xFFFFFFFF, R.getrandbits(32)])
        check("a0710Start", "brom_rtcWriteTrigger", ROM_BASE + 0x4E24, th(0x4E24), [n], {0xA0710068: rb(16)}, 0, hooks=wi)
        check("a0710WaitLong", "brom_rtcWaitIdle", ROM_BASE + 0x4E44, th(0x4E44), [], {}, 0, hooks=wi)
        check("a0710Unlock", "brom_rtcUnlock", ROM_BASE + 0x4E5C, th(0x4E5C), [], {0xA0710068: rb(16)}, 0, hooks=wi)
        key = pick([0x9136, 0x9136, 0, 0x586A, 0x19136 & 0xFFFF, R.getrandbits(16)])
        check("a0710Lock", "brom_rtcLock", ROM_BASE + 0x4E8A, th(0x4E8A), [], {0xA0710068: U16(key) + rb(14)}, 0, hooks=wi)
    for _ in range(150):
        m = secmem()
        check("secSbc", "brom_secSbc", ROM_BASE + 0x4ED4, th(0x4ED4), [], m, 0)
        check("secSla", "brom_secSla", ROM_BASE + 0x4EEC, th(0x4EEC), [], m, 0)
        check("secDaa", "brom_secDaa", ROM_BASE + 0x4F12, th(0x4F12), [], m, 0)
        check("secKeyTab", "brom_secKeyTabA", ROM_BASE + 0x4F40, th(0x4F40), [], m, 0)
        check("secKeyTab", "brom_secKeyTabB", ROM_BASE + 0x4F52, th(0x4F52), [], m, 0)
    def bd6(box, args):                   # (ctx_a, ctx_b, blk[6], b, 0): log the block contents and both extra args
        blk = rd32(box, args[2], 6); args[2] = hash(tuple(blk)) & 0xFFFFFFFF
        args.extend([box.r3] + stk(box, 1)); return V["r"]
    def dc6(box, args):                   # sub_FFF06E50 -> 0xFFF06DC6 (ctx_a, ctx_b2, blk[8]); blk[2] -> small block
        blk = rd32(box, args[2], 8)
        sm = bytes(box.uc.mem_read(blk[2] + 4, 9)); blk[2] = hash(sm) & 0xFFFFFFFF
        args[2] = hash(tuple(blk)) & 0xFFFFFFFF; return V["r"]
    def eba(box, args):
        args.extend([box.r3] + stk(box, 1)); return V["r"]
    sec_hooks = {ROM_BASE + 0x6BD6: ("s6BD6", bd6), ROM_BASE + 0x5EC2: ("s5EC2", only(2, val("r"))),
                 ROM_BASE + 0x6DC6: ("s6DC6", dc6), ROM_BASE + 0x7E7E: ("s7E7E", only(1, val("r"))),
                 ROM_BASE + 0x7EBA: ("s7EBA", eba)}
    for _ in range(80):
        V["r"] = pick([0, 1, 0xFF, 0x7000, R.getrandbits(32)])
        a, b, c, d, e, f, g = [R.getrandbits(32) for _ in range(7)]
        m = secmem(); m[0x70007C00] = rb(0x40)
        check("secWrapA", "brom_hashKeyBlock", ROM_BASE + 0x4F64, th(0x4F64), [a, b], m, 0, hooks=sec_hooks)
        check("secWrapB", "brom_rcVerifyKey", ROM_BASE + 0x4F94, th(0x4F94), [a, b], m, 0, hooks=sec_hooks)
        check("secWrapC", "brom_hwDecryptLadder", ROM_BASE + 0x4FB2, th(0x4FB2), [a, b, c, 0x70007C00, e, f, g], m, 0, hooks=sec_hooks)
        check("secInit", "brom_secInit", ROM_BASE + 0x50E6, th(0x50E6), [], {0x70004540: rb(16)}, 0, cmp_ret=False)
        check("secZero", "brom_secZero", ROM_BASE + 0x65E0, th(0x65E0), [], {}, 0)
        check("secNull", "brom_secNull", ROM_BASE + 0x6510, th(0x6510), [], {}, 0, cmp_ret=False)
        CTX, CFG = 0x70007A00, 0x70007B00
        fl = pick([0, 0x10, 0x20, 0x40, 0x30, 0x50, 0x60, 0x70, R.getrandbits(32)])
        m2 = {CTX: rb(0x40), CFG: rb(16) + U32(fl) + rb(8)}
        check("secCleanup", "brom_secCleanup", ROM_BASE + 0x806E, th(0x806E), [a, CTX, CFG], m2, 0, hooks=sec_hooks)
        m3 = {0x70007C00: rb(8)}
        check("secCall", "brom_secCallEnc", ROM_BASE + 0x80B4, th(0x80B4), [a, b, c, 0x70007C00], m3, 0, hooks=sec_hooks)
        check("secCall", "brom_secCallDec", ROM_BASE + 0x80C6, th(0x80C6), [a, b, c, 0x70007C00], m3, 0, hooks=sec_hooks)
    for ln in [0, 1, 7, 13, 14, 15, 20, 21, 22, 28, 0xFFFFFFFF, 14 + 0x100] + [R.getrandbits(5) for _ in range(10)]:
        m = {0x70007C00: rb(0x40), 0x70007D00: rb(0x40)}
        check("keyParts", "brom_keyParts", ROM_BASE + 0x80E0, th(0x80E0), [0x70007C00, ln, 0x70007D00], m, 0, cmp_ret=False)
        check("keyCopy3", "brom_keyCopy3", ROM_BASE + 0x8104, th(0x8104), [0x70007C00, ln, 0x70007D00], m, 0, cmp_ret=False)

    # ---- image header: a FILE_INFO section followed by "MMM" sections, "EEEE" at the end
    IMGB, OUT = 0x70005000, 0x70007E00
    def image():
        n = R.randrange(0, 7)
        secs = []
        hl = pick([0x40, 0x40, 0x34, 0x80, 4, 6])
        for _ in range(n):
            ln = pick([8, 12, 0x10, 0x20, 0x40, 0x10, R.randrange(0, 0x40) & ~1])
            secs.append((pick([0, 1, 2, 9, 10, 9, 0x100, R.getrandbits(16)]), ln))
        body = bytearray()
        for t, ln in secs:
            mg = pick([0x4D4D4D, 0x4D4D4D, 0x4D4D4D, 0x4D4D4C]) | (R.getrandbits(8) << 24)
            sec = bytearray(rb(max(ln, 8))); struct.pack_into("<IHH", sec, 0, mg, ln, t)
            body += sec[:max(ln, 8)] if ln >= 8 else sec
        if R.random() < 0.7: body += U32(0x45454545)
        hdr = bytearray(rb(max(hl, 0x40)))
        struct.pack_into("<IHH", hdr, 0, pick([0x4D4D4D, 0x4D4D4D, 0x4D4D4D, 0x4D4D4E]) | (R.getrandbits(8) << 24), hl,
                         pick([0, 0, 0, 0, 1]))
        name = pick([b"FILE_INFO\0", b"FILE_INFO\0", b"FILE_INFO\0", b"FILE_INFOX", b"FILE_INF\0\0"])
        hdr[8:18] = name
        tot = hl + len(body)
        total = pick([tot, tot, tot, tot - 4, tot + 4, 0, 0x100000, 0x100001, R.getrandbits(12)])
        mx = pick([0x100000, total, total + 1, max(total - 1, 0), 0, 0x80000000, 0x80000001])
        struct.pack_into("<III", hdr, 0x20, mx, R.getrandbits(32), total)
        return bytes(hdr[:hl] if hl >= 0x40 else hdr) + bytes(body[:0x800]), secs
    for _ in range(500):
        img, secs = image()
        base = pick([IMGB, IMGB, IMGB, IMGB + 2, IMGB + 1])
        types = [t for t, _ in secs] + [0, 9, 10, 1]
        m = {IMGB - 4: rb(4) + img[:0x900] + rb(0x40), OUT: rb(8)}
        t = pick(types); idx = pick([0, 0, 1, 2, 0xFFFFFFFF])
        check("imgFindSection", "brom_imgFindSection", ROM_BASE + 0x99D0, th(0x99D0), [base, pick([0, 1, 2]), t, OUT, idx], m, 0)
        check("imgFindFirst", "brom_imgFindFirst", ROM_BASE + 0x9A5A, th(0x9A5A), [base, t, OUT], m, 0)
    def fileinfo():
        hdr = bytearray(rb(0x40))
        struct.pack_into("<IHH", hdr, 0, pick([0x4D4D4D, 0x4D4D4D, 0x4D4D4D, 0x4D4D4E]) | (R.getrandbits(8) << 24), 0x40,
                         pick([0, 0, 0, 0, 2]))
        hdr[8:18] = pick([b"FILE_INFO\0", b"FILE_INFO\0", b"FILE_INFO\0", b"FILE_INFOX"])
        mx = pick([0x100000, 0x200000, 0x80000000, 0x80000001, 0, 1, 0x1000, R.getrandbits(32)])
        tot = pick([1, 0x100, 0x1000, 0x100000, 0x100001, 0, mx, mx + 1, max(mx - 1, 0), R.getrandbits(20)])
        v2c = pick([0, 0, 1, 0x100, mx, mx - 1, mx - tot, mx - tot + 1, max(mx - tot - 1, 0), R.getrandbits(32)])
        v30 = pick([0, 0, tot, tot - 1, tot + 1, mx - v2c, mx - v2c - 1, mx - v2c + 1, R.getrandbits(32)])
        v24 = pick([0xFFFFFFFF, 0xFFFFFFFF, mx, mx - 1, mx + 1, 0, R.getrandbits(32)])
        hdr[0x1B] = pick([0, 0, 1, 0xFF])
        struct.pack_into("<IIIII", hdr, 0x20, mx & 0xFFFFFFFF, v24 & 0xFFFFFFFF, tot & 0xFFFFFFFF, v2c & 0xFFFFFFFF, v30 & 0xFFFFFFFF)
        return bytes(hdr)
    for _ in range(1200):
        m = {IMGB: fileinfo()}
        check("imgCheckFileInfo", "brom_imgCheckFileInfo", ROM_BASE + 0x9A9C, th(0x9A9C), [IMGB], m, 0)
        check("imgCheckLayout", "brom_imgCheckLayout", ROM_BASE + 0x9AF0, th(0x9AF0), [IMGB], m, 0)
    SB = 0x70005800
    for _ in range(300):
        n = pick([0, 1, 2, 9, 10, 11, 0xFFFFFFFF, R.getrandbits(32)])
        mn = pick([0, 1, n, n - 1, n + 1, R.getrandbits(32)]) & 0xFFFFFFFF
        blk = rb(0x28) + U32(R.getrandbits(32) | pick([0, 1]), mn, n) + rb(0x10)
        img, sec = pick([0, IMGB, IMGB]), pick([0, SB, SB, SB])
        check("imgCheckBlocks", "brom_imgCheckBlocks", ROM_BASE + 0x9BC8, th(0x9BC8), [img, sec], {IMGB: rb(16), SB: blk}, 0)
        w1 = pick([0x4C544353, 0x4C544353, 0x44424741, 0x44424741, R.getrandbits(32)])
        w2 = pick([0x54524543, 0x54524543, 0x4D544B5F, 0x4D544B5F, R.getrandbits(32)])
        m = {IMGB: rb(16), SB: rb(8) + U32(w1, w2) + rb(8)}
        check("imgCheckCert", "brom_imgCheckCert", ROM_BASE + 0x9C0C, th(0x9C0C), [img, sec], m, 0)
        check("imgCheckAgbd", "brom_imgCheckAgbd", ROM_BASE + 0x9C48, th(0x9C48), [img, sec], m, 0)
    for txt in (b"EPP_PARAM\0", b"EPP_PARAM\0", b"EPP_PARAM1", b"EPP_PARA\0", b"epp_param\0", b"\0", b"EPP_PARAM\0x"):
        for p in (0, SB):
            check("isEppParam", "brom_isEppParam", ROM_BASE + 0x9C84, th(0x9C84), [p], {SB: txt + rb(4)}, 0)
        for out in (0, OUT):
            check("eppParamPresent", "brom_eppParamPresent", ROM_BASE + 0xA7CC, th(0xA7CC), [out],
                  {0x70002648: txt + rb(4), OUT: rb(4)}, 0)
    IR = 0x700064E4
    for _ in range(200):
        cnt = R.randrange(0, 8)
        m = {IR: rb(0x80) + U32(cnt), OUT: U32(R.getrandbits(32), R.getrandbits(32), OUT + 0x40) + rb(4), OUT + 0x40: rb(16)}
        check("imgAddRange", "brom_imgAddRange", ROM_BASE + 0x9D04, th(0x9D04), [OUT], m, 0, cmp_ret=False)
        tab = b""
        for _ in range(8):
            st = pick([0x70005000, 0x70005800, 0x10000000, R.getrandbits(32)]); tab += U32(st, st + pick([0, 1, 0x100, 0x1000, R.getrandbits(32)]))
        cnt = pick([0, 1, 2, 5, 8, R.randrange(0, 9)])
        addr = pick([0x70005000, 0x70005800, 0x70005010, 0x10000000, 0x70004FFF, R.getrandbits(32)])
        ln = pick([0, 1, 0x10, 0x100, 0x1000, 0xFFFFFFFF, R.getrandbits(32)])
        check("imgCheckRange", "brom_imgCheckRange", ROM_BASE + 0x9D2E, th(0x9D2E), [addr, ln], {IR: tab + rb(0x40) + U32(cnt)}, 0)
    RECS, DESC, DST = 0x70002848, 0x70005C00, 0x70005E00
    for _ in range(120):
        recs = b""
        for i in range(8):
            ln = pick([0, 1, 7, 0x20, 0x40])
            recs += U32(DST + 0x40 * i, ln, DESC + 16 * i) + bytes([R.getrandbits(8), pick([0, 1, 2, 3, 3, 4, 0xFF])]) + rb(6)
        desc = b"".join(rb(6) + U16(pick([9, 10, 9, 10, 0, 1, 11, 0x109])) + rb(8) for _ in range(8))
        m = {RECS: recs, DESC: desc, DST: rb(0x200), IR: rb(0x84), 0x70004670: bytes([pick([0, 0, 0, 1, 2])]), IMG: rb(0x20)}
        check("imgScrub", "brom_imgScrub", ROM_BASE + 0xA6B0, th(0xA6B0), [], m, 0, budget=200000)

    # ---- hand-over table pointers
    for dev in list(range(0, 12)) + [0xFF, R.getrandbits(8)]:
        m = {0x700064D4: U32(OUT), OUT: bytes([dev]) + rb(3), 0x70002040 + 0x8C0: rb(0x40)}
        check("handoffTables", "brom_handoffTables", ROM_BASE + 0xAA30, th(0xAA30), [], m, 0, cmp_ret=False)

    # ---- download-agent block list
    BLK = 0x70004574
    def da_state(cnt=None):
        cnt = pick([0, 1, 2, 5, 9, 10, 10, 11]) if cnt is None else cnt
        blocks = b""
        for _ in range(10):
            a = pick([0x70005000, 0x70005800, 0x10000000, R.getrandbits(32) & ~1]) + 0x10 * R.randrange(16)
            ln = pick([0x10, 0x100, 0x1000, R.getrandbits(16)]); sg = pick([0, 0x10, R.getrandbits(8)])
            blocks += U32(a, ln, (a + ln - sg) & 0xFFFFFFFF, sg)
        st = U32(cnt) + blocks + rb(0x50) + rb(0x20)
        return {BLK: st, 0x7000456C: bytes([pick([0, 0, 1, 2])] + [pick([0, 0, 0, 1]) for _ in range(7)])}
    for _ in range(300):
        m = da_state(); m.update(secmem())
        addr = pick([0x70005000, 0x70005008, 0x70005800, 0x7000580F, 0x10000000, R.getrandbits(32)]) + R.randrange(0x40)
        if R.random() < 0.5:                      # block boundaries: start, start - 1, code end, code end - 1
            b = 4 + 16 * R.randrange(10); a_, _, e_, _ = struct.unpack_from("<4I", m[BLK], b)
            addr = pick([a_, a_ - 1, e_, e_ - 1])
        check("daCheckJump", "brom_daCheckJump", ROM_BASE + 0x8FA0, th(0x8FA0), [addr & 0xFFFFFFFF], m, 0)
    ck_hooks = {ROM_BASE + 0x4F12: ("daa", only(0, val("daa"))), ROM_BASE + 0x8234: ("rangeAll", only(3, val("all")))}
    for _ in range(300):
        V.update({"daa": pick([0, 1, 2]), "all": pick([0, 1, 1, 1, 2, 0xFE, 0xFF, 0x706A, 0xFFFFFFFF])})
        ln = pick([0, 1, 2, 0x10, 0x100, R.getrandbits(32)])
        sg = pick([0, 0, ln, ln - 1, ln + 1, 0x10, R.getrandbits(32)]) & 0xFFFFFFFF
        addr = pick([0x70005000, 0x70005001, 0x70005002, R.getrandbits(32)])
        check("daCheckArgs", "brom_daCheckArgs", ROM_BASE + 0x9044, th(0x9044), [addr, ln, sg], {}, 0, hooks=ck_hooks)
        m = da_state(pick([0, 1, 5, 9, 10, 11, 0xFFFFFFFF, 0x80000000]))
        check("daAddBlock", "brom_daAddBlock", ROM_BASE + 0x9094, th(0x9094), [R.getrandbits(32), R.getrandbits(32), R.getrandbits(32)], m, 0)

    # ---- the commands: host I/O real, security / crypto callees stubbed
    def entry_fn(box, args):
        box.uc.mem_write(args[0], U32(V["entry"])); args[:] = [0, 0, 0]; return V["imgret"]
    def chal_fn(box, args):                       # sub_FFF053D8(&chal, &len)
        box.uc.mem_write(args[0], U32(0x70007800)); box.uc.mem_write(args[1], U32(V["clen"]))
        args[:] = [0, 0, 0]; return V["c1"]
    def sig_fn(box, args):                        # sub_FFF05448(sig, n): log the signature, not its stack address
        args[0] = hash(bytes(box.uc.mem_read(args[0], min(args[1], 0x110)))) & 0xFFFFFFFF; args[2] = 0; return V["c2"]
    def val_fn(box, args):                        # sub_FFF05914(&value)
        box.uc.mem_write(args[0], U32(V["val"])); args[:] = [0, 0, 0]; return V["c1"]
    def e6_fn(box, args):                         # sub_FFF05E74(&data, &word)
        box.uc.mem_write(args[0], U32(0x70007800)); box.uc.mem_write(args[1], U32(V["val"]))
        args[:] = [0, 0, 0]; return V["c1"]
    def r3_fn(k):
        def f(box, args): args.append(box.r3); return V[k]
        return f
    def epp_fn(box, args):                        # sub_FFF0577E(addr, len, a3, a4, &out)
        box.uc.mem_write(stk(box, 1)[0], U32(V["val"])); args.append(box.r3); return V["c2"]
    H = dict(io_hooks)
    H.update({ROM_BASE + 0x4EEC: ("sla", only(0, val("sla"))), ROM_BASE + 0x4F12: ("daa", only(0, val("daa"))),
              ROM_BASE + 0xA6B0: ("scrub", only(0, val("scrub"))), ROM_BASE + 0x8BE8: ("blockList", only(2, val("blk"))),
              ROM_BASE + 0x8234: ("rangeAll", only(3, val("all"))),
              ROM_BASE + 0x83D0: ("bootFail", only(1, lambda box, args: 0)), ROM_BASE + 0xA68C: ("imgEntry", entry_fn),
              JMP: ("jump", only(2, lambda box, args: 0)),
              ROM_BASE + 0x54EC: ("s54EC", r3_fn("c1")), ROM_BASE + 0x5160: ("s5160", only(1, val("c1"))),
              ROM_BASE + 0x5178: ("s5178", only(1, val("c2"))), ROM_BASE + 0x5304: ("s5304", only(1, val("c1"))),
              ROM_BASE + 0x531A: ("s531A", only(1, val("c2"))), ROM_BASE + 0x55CA: ("s55CA", only(2, val("c1"))),
              ROM_BASE + 0x55E6: ("s55E6", only(1, val("c2"))), ROM_BASE + 0x53D8: ("s53D8", chal_fn),
              ROM_BASE + 0x5448: ("s5448", sig_fn), ROM_BASE + 0x5914: ("s5914", val_fn),
              ROM_BASE + 0x5E5E: ("s5E5E", only(1, val("c1"))), ROM_BASE + 0x5FDC: ("s5FDC", only(2, val("c2"))),
              ROM_BASE + 0x5E74: ("s5E74", e6_fn), ROM_BASE + 0x5736: ("s5736", r3_fn("c1")),
              ROM_BASE + 0x577E: ("s577E", epp_fn)})
    st_vals = [0, 0, 0, 1, 0xFE, 0xFF, 0x100, 0x7017, 0xFFFFFFFF]
    blk_vals = [0, 0, 0, 0xFF, 0x1D0E, 0xFFFFFFFF]       # brom_checkBlockList returns 0 or >= 0xFF only
    def world():
        V.update({"sla": pick([0, 0, 1, 2]), "daa": pick([0, 0, 1]), "scrub": pick([0x1016, R.getrandbits(32)]),
                  "blk": pick(blk_vals), "all": pick([1, 1, 1, 0, 2, 0xFF, 0x706A]), "entry": R.getrandbits(32),
                  "imgret": pick(st_vals), "c1": pick(st_vals), "c2": pick(st_vals), "clen": pick([0, 1, 16, 64]),
                  "val": R.getrandbits(32)})
        m = da_state(); m.update(secmem()); m.update(FTAB)
        m[0x70004538] = rb(16)                          # boot status words, auth_ok, ME ID start
        m[0x70004545] = bytes([pick([0, 0, 1, 2])])
        m[0x70002000] = rb(0x40); m[0x70007800] = rb(0x100)
        return m
    TGT = 0x70005800
    for _ in range(500):
        fl = pick([0, 1, 2, 3, 1, 2, R.getrandbits(32)]); bs = 44 if fl & 2 else 16
        off = pick([0, 1, bs - 1, bs, bs + 1, R.randrange(bs), R.getrandbits(32)])
        ln = pick([0, 1, bs, bs + 1, bs - off, bs - off + 1, R.randrange(1, bs + 1), R.getrandbits(32)]) & 0xFFFFFFFF
        m = world(); m.update(io(be32(fl) + be32(off) + be32(ln) + rb(48)))
        check("cmdResvBuf", "brom_cmdResvBuf", ROM_BASE + 0x8E54, th(0x8E54), [], m, 0, hooks=H, budget=100000)
    for _ in range(300):
        m = world(); m.update(io())
        check("cmdJumpBl", "brom_cmdJumpBl", ROM_BASE + 0x8F02, th(0x8F02), [], m, 0, cmp_ret=False, hooks=H, budget=100000)
        addr = pick([0x70005000, 0x70005800, R.getrandbits(32)]) + R.randrange(0x40)
        m = world(); m.update(io(be32(addr)))
        check("cmdJumpDa", "brom_cmdJumpDa", ROM_BASE + 0x8FEE, th(0x8FEE), [], m, 0, cmp_ret=False, hooks=H, budget=100000)
    for _ in range(600):
        m = world()
        ln = pick([0, 1, 2, 0x10, 0x20, 0x40, R.randrange(0x41)]); sg = pick([0, 0, 0x10, ln, ln - 1 if ln else 0, 0x40])
        addr = pick([TGT, TGT, TGT + 1, TGT + 2])
        if R.random() < 0.1: addr, V["all"] = R.getrandbits(32), pick([0, 2, 0xFF])
        m.update(io(be32(addr) + be32(ln) + be32(sg) + rb(0x48)))
        m[TGT] = rb(0x80)
        check("cmdSendDa", "brom_cmdSendDa", ROM_BASE + 0x90C8, th(0x90C8), [], m, 0, cmp_ret=False, hooks=H, budget=200000)
    for _ in range(300):
        ln = pick([0, 1, 4, 0x40, 0x100])
        m = world(); m.update(io(be32(ln) + rb(0x100))); m[0x70002940] = rb(0x100); m[0x70002D40] = rb(0x100)
        check("cmdSendCert", "brom_cmdSendCert", ROM_BASE + 0x91A8, th(0x91A8), [], m, 0, hooks=H, budget=200000)
        check("cmdSendAuth", "brom_cmdSendAuth", ROM_BASE + 0x920A, th(0x920A), [], m, 0, hooks=H, budget=200000)
        m[0x70003640] = rb(0x100)
        check("cmdSendRootCert", "brom_cmdSendRootCert", ROM_BASE + 0x94CA, th(0x94CA), [], m, 0, hooks=H, budget=200000)
        m = world(); m.update(io())
        check("cmdE4", "brom_cmdCtrInit", ROM_BASE + 0x948A, th(0x948A), [], m, 0, hooks=H, budget=100000)
        check("cmdGetRootCert", "brom_cmdGetRootCert", ROM_BASE + 0x952C, th(0x952C), [], m, 0, hooks=H, budget=100000)
    MAG = bytes([0xC4, 0x08, 0x11, 0xA9])
    for _ in range(300):
        mg = bytearray(MAG)
        if R.random() < 0.3: mg[R.randrange(4)] ^= 1 << R.randrange(8)
        ln = pick([0, 1, 0x10, 0x40])
        m = world(); m.update(io(bytes(mg) + be32(TGT) + be32(ln) + rb(0x40))); m[TGT] = rb(0x80)
        check("cmd88", "brom_cmdSendAgbd", ROM_BASE + 0x926C, th(0x926C), [], m, 0, cmp_ret=False, hooks=H, budget=200000)
    for _ in range(500):
        m = world()
        kl = pick([64, 128, 64, 128, 32, 0, 256])
        m[AUTHB + 0x384] = U32(kl)
        n = pick([2 * kl, 2 * kl, 128, 256, 0, 2 * kl + 1])
        m.update(io(be32(n) + rb(0x110)))
        check("cmdSlaAuth", "brom_cmdSlaAuth", ROM_BASE + 0x93B6, th(0x93B6), [], m, 0, hooks=H, budget=200000)
    for _ in range(400):
        ln = pick([0, 1, 0x10, 0x40])
        m = world(); m.update(io(be32(TGT) + be32(ln) + be32(R.getrandbits(32)) + be32(R.getrandbits(32)) + rb(0x40)))
        m[TGT] = rb(0x80)
        check("cmdSendEpp", "brom_cmdSendEpp", ROM_BASE + 0x9570, th(0x9570), [], m, 0, hooks=H, budget=200000)


# ---------------------------------------------------------------------------
# Batch 6: security configuration bits, key registers, reboot path,
# crypto size checks and table accessors (0xFFF06398 .. 0xFFF067E8).
# ---------------------------------------------------------------------------
def batch6(check, R, edge, only, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    th = lambda a: (ROM_BASE + a) not in FARM
    def cfgregs():
        return {0xA01C0060: rb(4), 0xA01C0130: rb(4), 0xA0110000: rb(0x80)}
    getters = [("scImgEnc", "brom_scImgEnc", ROM_BASE + 0x65E4), ("scSbc", "brom_scSbc", ROM_BASE + 0x65EE), ("scDaa", "brom_scDaa", ROM_BASE + 0x65F8),
               ("scSla", "brom_scSla", ROM_BASE + 0x6602), ("scKeyIdxA", "brom_scKeyIdxA", ROM_BASE + 0x6622), ("scKeyIdxB", "brom_scKeyIdxB", ROM_BASE + 0x662E),
               ("scOne", "brom_scOne", ROM_BASE + 0x663A), ("scRootCert", "brom_scRootCert", ROM_BASE + 0x663E), ("scField9", "brom_scField9", ROM_BASE + 0x6656),
               ("scB5", "brom_scB5", ROM_BASE + 0x666A), ("scEppVerify", "brom_scEppVerify", ROM_BASE + 0x668A), ("secTab", "brom_hashDesc", ROM_BASE + 0x678A),
               ("secTab", "brom_hashDigestLen", ROM_BASE + 0x678E), ("secTab", "brom_pkDesc", ROM_BASE + 0x6794), ("secTab", "brom_cipherDesc", ROM_BASE + 0x6798),
               ("secTab", "brom_cipherBlockLen", ROM_BASE + 0x679C), ("secZero2", "brom_secZero2", ROM_BASE + 0x67BA)]
    for _ in range(60):
        m = cfgregs()
        for label, name, a in getters:
            check(label, name, a, a not in FARM, [], m, 0)
        ctl = [("secCtl", "brom_secCtlBit4", ROM_BASE + 0x653C), ("secCtl", "brom_secCtlBit9", ROM_BASE + 0x65C8), ("secCtl", "brom_secCtlBit9b", ROM_BASE + 0x64C8),
               ("secCtl", "brom_secCtlBit9c", ROM_BASE + 0x63B4), ("secKeyClear", "brom_secKeyClear", ROM_BASE + 0x6528)]
        for label, name, a in ctl:
            check(label, name, a, a not in FARM, [], m, 0, cmp_ret=False)
        check("secCtl", "brom_secJtagSwCon", ROM_BASE + 0x65A4, th(0x65A4), [pick([0, 1, 2, 0x100, 0xFFFFFFFF])], m, 0, cmp_ret=False)
        m2 = dict(m); m2[0x70007C00] = rb(32)
        check("secKeyLoad", "brom_secKeyLoad", ROM_BASE + 0x6512, th(0x6512), [0x70007C00], m2, 0, cmp_ret=False)
        check("sejPowerOn", "brom_sejPowerOn", ROM_BASE + 0x67A2, th(0x67A2), [pick([0, 1, 2, 0xFFFFFFFF])], m, 0)
    for tick in (500, 2000, 13000, 0x196E, 0x196F, 0x32DC, 0x32DD, 0x32DE):
        check("rebootWait", "brom_rebootWait", ROM_BASE + 0x6490, th(0x6490), [], cfgregs(), R.getrandbits(32),
              cmp_ret=False, tick=tick, budget=300000, ticks=True)
        check("reboot", "brom_reboot", ROM_BASE + 0x6398, th(0x6398), [pick([0, 1, 7])], cfgregs(), R.getrandbits(32),
              cmp_ret=False, tick=tick, budget=300000, ticks=True)
    check("rebootWait", "brom_rebootWait", ROM_BASE + 0x6490, th(0x6490), [], cfgregs(), 0, cmp_ret=False, budget=5000)
    PARB, REC, DEV, CFG = 0x70007800, 0x70007900, 0x70007A00, 0x70007B00
    for _ in range(600):
        m = cfgregs()
        m[0xA01C0060] = U32(R.getrandbits(32) & ~pick([0, 0x2, 0x20, 0x22, 0x22, 0x22]))
        m[0x70004214] = U32(pick([0, 0, PARB]))
        m[PARB] = rb(0x40) + U32(R.getrandbits(32) & ~pick([0, 4, 4]) | pick([0, 0x10]))
        m[REC] = rb(13) + bytes([pick([0, 1, 2, 3, 4, 4, 5, 6, 0xFF])]) + U16(pick([0, 0xFE, 0xFF, 0x100, 0xFFFF])) + rb(4)
        m[DEV] = rb(8) + bytes([pick([0, 0, 1]), pick([0, 0, 1])]) + rb(6)
        m[CFG] = rb(8) + U32(R.getrandbits(32) & ~pick([0, 1, 2, 3])) + rb(4)
        m[0x70004764] = rb(0x18); m[0xA0530000] = rb(0x40); m[0x70004090] = bytes([pick([0, 1])])
        args = [pick([0, REC, REC, REC]), pick([0, DEV, DEV]), pick([0, CFG, CFG])]
        check("ftRebootCheck", "brom_ftRebootCheck", ROM_BASE + 0x63C2, th(0x63C2), args, m, R.getrandbits(32),
              cmp_ret=False, tick=4000, budget=300000)
    for _ in range(200):                          # second path: SBC or bit 5 set, loaded image, cfg flag 0x1
        m = cfgregs(); m[0xA01C0060] = U32(R.getrandbits(32) | pick([0x2, 0x20, 0x22]))
        m[0x70004214] = U32(0)
        m[REC] = rb(13) + bytes([pick([2, 3, 4, 5])]) + U16(pick([0, 0xFE, 0xFF])) + rb(4)
        m[CFG] = rb(8) + U32(R.getrandbits(32) | 1) + rb(4)
        m[0x70004764] = rb(0x18); m[0xA0530000] = rb(0x40); m[0x70004090] = bytes([pick([0, 1])])
        check("ftRebootCheck", "brom_ftRebootCheck", ROM_BASE + 0x63C2, th(0x63C2), [REC, DEV, CFG], m, R.getrandbits(32),
              cmp_ret=False, tick=4000, budget=300000)
    OUT = 0x70007E00
    for n in edge + [15, 16, 17, 0xE5F, 0xE60, 0xE61, 0x1000] + [R.getrandbits(13) for _ in range(20)]:
        for out in (0, OUT):
            m = {OUT: rb(4)}
            check("secNeed", "brom_secNeed16", ROM_BASE + 0x669C, th(0x669C), [n, out], m, 0)
            check("secNeed", "brom_secNeedWork", ROM_BASE + 0x6704, th(0x6704), [n, out], m, 0)
            check("secNeed", "brom_sigNeedWork", ROM_BASE + 0x67D0, th(0x67D0), [n, out], m, 0)
    for _ in range(300):
        arg = pick([0, OUT, OUT, OUT])
        buf = pick([0, 0, 0x70005000, 0x70005001, 0x70005002, R.getrandbits(32)])
        ln = pick([0, 1, 255, 256, 257, 0xFFFFFFFF, R.getrandbits(32)])
        check("secArgInit", "brom_secArgInit", ROM_BASE + 0x66B0, th(0x66B0),
              [arg, buf, ln, R.getrandbits(32), R.getrandbits(32)], {OUT: rb(16)}, 0)
    for _ in range(200):
        ln = pick([0, 3, 4, 8, 16, 63, 64, R.randrange(65)])
        kl = pick([4, 8, 12, 16, 20, 64, 5, 7, R.randrange(4, 65)])
        m = {0x70007C00: rb(0x40), 0x70007D00: rb(0x40), 0x70007E00: rb(0x40)}
        check("xorWords", "brom_xorWords", ROM_BASE + 0x671C, th(0x671C), [0x70007C00, ln, 0x70007D00, 0x70007E00, kl], m, 0,
              cmp_ret=False, budget=100000)

# ---------------------------------------------------------------------------
# Batch 7: crypto engines.  SHA-1 (0xFFF07A68 .. 0xFFF07E4B).
# ---------------------------------------------------------------------------
def batch7(check, R, edge, only, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    th = lambda a: (ROM_BASE + a) not in FARM
    CTX, DATA, DIG, ARG = 0x70007000, 0x70005000, 0x70007100, 0x70007200
    def ctx(widx=None, bidx=None, flag=None):
        c = bytearray(rb(0x6C))
        lo = pick([R.getrandbits(29), 0x1FFFFFFF - R.randrange(300), 0])
        struct.pack_into("<II", c, 0x40, lo, pick([0, R.getrandbits(32), 0xFFFFFFFF]))
        struct.pack_into("<I", c, 0x5C, flag if flag is not None else pick([0, 1, 1, R.getrandbits(32)]))
        struct.pack_into("<ii", c, 0x60, R.randrange(16) if widx is None else widx, R.randrange(4) if bidx is None else bidx)
        return bytes(c)
    lens = list(range(0, 70)) + [119, 120, 121, 127, 128, 129, 183, 184, 200, 511, 1000]
    for _ in range(400):
        buf = DATA + pick([0, 0, 1, 2, 3, 4])
        n = pick([0, 0, 1, 20, R.getrandbits(32)])
        m = {CTX: ctx(), ARG: U32(buf, n, R.getrandbits(32), R.getrandbits(32))}
        check("sha1Start", "brom_sha1Start", ROM_BASE + 0x7A68, th(0x7A68), [R.getrandbits(32), CTX, ARG], m, 0)
        check("sha1Init", "brom_sha1Init", ROM_BASE + 0x7ABC, th(0x7ABC), [CTX], m, 0, cmp_ret=False)
        check("sha1Output", "brom_sha1Output", ROM_BASE + 0x7BBE, th(0x7BBE), [CTX, DIG + pick([0, 1, 3])], m, 0, cmp_ret=False)
        check("sha1Block", "brom_sha1Block", ROM_BASE + 0x7C4C, th(0x7C4C), [CTX], m, 0, cmp_ret=False, budget=60000)
    check("sha1Nop", "brom_sha1Nop", ROM_BASE + 0x7A96, th(0x7A96), [], {}, 0)
    for widx in range(16):
        for bidx in range(7):
            for _ in range(3):
                m = {CTX: ctx(widx, bidx)}
                check("sha1Pad", "brom_sha1Pad", ROM_BASE + 0x7B54, th(0x7B54), [CTX], m, 0, cmp_ret=False)
    for widx in range(16):
        for bidx in range(4):
            for _ in range(4):
                m = {CTX: ctx(widx, bidx)}
                check("sha1Final", "brom_sha1Final", ROM_BASE + 0x7BF0, th(0x7BF0), [CTX, DIG], m, 0, cmp_ret=False, budget=60000)
    for n in lens:
        for fresh in (True, False, False):
            m = {CTX: ctx(0, 0, 1) if fresh else ctx(), DATA: rb(max(n, 1))}
            m[ARG] = U32(DATA, n, 0, 0)
            check("sha1Update", "brom_sha1Update", ROM_BASE + 0x7AF0, th(0x7AF0), [CTX, DATA + pick([0, 1]), n], m, 0,
                  cmp_ret=False, budget=400000)
            check("sha1Run", "brom_sha1Run", ROM_BASE + 0x7A9A, th(0x7A9A), [R.getrandbits(32), CTX, ARG, DIG], m, 0, budget=400000)

    batch7_rsa(check, R, edge, s)
    batch7_des(check, R, edge, s)

# RSA engine (0xFFF06E64 .. 0xFFF07A67): 16-bit limbs, most significant first.
def batch7_rsa(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    th = lambda a: (ROM_BASE + a) not in FARM
    A, B, C, D = 0x70006000, 0x70006400, 0x70006800, 0x70006C00
    BN = 0x70007F00                                   # bn structs {len, d}
    CTX = 0x70005000; ENG = CTX + 0x2C; KEY = 0x70004000; IN, OUT = 0x70006000, 0x70006800
    def L(v, n): return b"".join(struct.pack("<H", (v >> (16 * (n - 1 - i))) & 0xFFFF) for i in range(n))
    def rlimbs(n, zeros=True):
        out = bytearray(rb(2 * n))
        if zeros:
            for i in range(n):
                if R.random() < 0.2: out[2 * i:2 * i + 2] = pick([b"\0\0", b"\xff\xff", b"\x01\0"])
        return bytes(out)
    def mkN(n):
        N = R.getrandbits(16 * n) | 1 | (1 << (16 * n - 1 - R.randrange(15)))
        return N, (-pow(N, -1, 1 << 16)) % 65536
    # ---- leaves
    for _ in range(300):
        n = pick([0, 1, 2, 3, 5, 8, 17, 64])
        la_ = rlimbs(n + 2)
        m = {A - 4: rb(4) + la_, B: rlimbs(n + 2), C: rlimbs(n + 2)}   # limb -1 readable: bnBit at limb == len
        if R.random() < 0.3: m[B] = la_[:2 * R.randrange(n + 1)] + m[B][2 * R.randrange(n + 1):]
        check("bnCopy", "brom_bnCopy", ROM_BASE + 0x6FB8, th(0x6FB8), [C, A, n], m, 0, cmp_ret=False)
        check("bnFill", "brom_bnFill", ROM_BASE + 0x7042, th(0x7042), [C, pick([0, 1, 0xFFFF]), n], m, 0, cmp_ret=False)
        check("bnCmpN", "brom_bnCmpN", ROM_BASE + 0x704E, th(0x704E), [A, pick([A, B]), pick([n, -1, 0])], m, 0)
        check("bnSubN", "brom_bnSubN", ROM_BASE + 0x7076, th(0x7076), [A, n, B, pick([C, A])], m, 0, cmp_ret=False)
        check("bnAddN", "brom_bnAddN", ROM_BASE + 0x70D6, th(0x70D6), [A, n, B, pick([C, A])], m, 0, cmp_ret=False)
        check("bnMulLimb", "brom_bnMulLimb", ROM_BASE + 0x70B6, th(0x70B6), [A, n, pick([0, 1, 0xFFFF, R.getrandbits(16)]), C], m, 0, cmp_ret=False)
        m[BN] = U32(pick([n, 0, -1]), A, pick([n, n + 1, 1]), B, 2 * n + 1, C)
        check("bnSigLen", "brom_bnSigLen", ROM_BASE + 0x7296, th(0x7296), [BN], m, 0)
        check("bnCmp", "brom_bnCmp", ROM_BASE + 0x72AE, th(0x72AE), [BN, pick([BN, BN + 8])], m, 0)
        check("bnBitLen", "brom_bnBitLen", ROM_BASE + 0x6FF4, th(0x6FF4), [pick([BN, BN + 8])], m, 0)
        check("bnBit", "brom_bnBit", ROM_BASE + 0x6FC8, th(0x6FC8), [BN, pick([0, 1, 15, 16, 17, R.randrange(16 * n + 20)])], m, 0)
        if n <= 17:
            m[BN] = U32(pick([n, 1, 0]), A, pick([n, 2, 1]), B, pick([2 * n, 2 * n + 1, n + 3]), C)
            check("bnMul", "brom_bnMul", ROM_BASE + 0x77B0, th(0x77B0), [BN, BN + 8, BN + 16], m, 0, cmp_ret=False, budget=200000)
    for v in range(1, 1 << 16, 97):                   # bit length of a single limb, every bisection path
        check("bnBitLen", "brom_bnBitLen", ROM_BASE + 0x6FF4, th(0x6FF4), [BN], {BN: U32(2, A), A: L(v, 2)}, 0)
    for k in range(17):
        check("bnBitLen", "brom_bnBitLen", ROM_BASE + 0x6FF4, th(0x6FF4), [BN], {BN: U32(1, A), A: L((1 << k) & 0xFFFF, 1)}, 0)
    check("rsaNop", "brom_rsaNop", ROM_BASE + 0x6F4A, th(0x6F4A), [], {}, 0)
    check("rsaUnsupported", "brom_rsaUnsupported", ROM_BASE + 0x6F4E, th(0x6F4E), [], {}, 0)
    for _ in range(20):
        check("rsaEngInit", "brom_rsaEngInit", ROM_BASE + 0x7770, th(0x7770), [ENG], {ENG: rb(0xE34)}, 0, cmp_ret=False)
    # ---- engine state with a modulus set directly: mod bn at BN, eng fields
    MODBN = BN + 0x40
    def eng_mem(N, n, n0, lead=0, same=False):
        e = bytearray(rb(0xE34))
        struct.pack_into("<i", e, 0x318, n if same or R.random() < 0.8 else pick([0, n + 1]))
        struct.pack_into("<I", e, 0x324, MODBN)
        struct.pack_into("<H", e, 0x00C, n0)
        e[0x52A:0x52A + 2 * (n + 1)] = L(N, n + 1)
        e[0x428:0x52A] = bytes(0x102)                  # mult[0]: read for digit 0, never written; junk there can make the ROM loop forever
        for off in (0x008, 0x210, 0x314, 0x62C): struct.pack_into("<i", e, off, R.randrange(3))
        return {ENG: bytes(e), MODBN: U32(n + lead, D), D: L(N, n + lead)}
    for _ in range(150):                               # set modulus
        n = pick([1, 2, 3, 4, 8, 64]); N, n0 = mkN(n); lead = pick([0, 0, 1, 2])
        m = eng_mem(N, n, n0, lead)
        if R.random() < 0.3:
            e = bytearray(m[ENG]); e[0x52C + R.randrange(2 * n)] ^= 1 << R.randrange(8); m[ENG] = bytes(e)
        check("rsaSetMod", "brom_rsaSetMod", ROM_BASE + 0x752E, th(0x752E), [ENG, MODBN, R.getrandbits(32)], m, 0, cmp_ret=False)
    for _ in range(400):                               # quotient digit: win = q N + r
        n = pick([1, 2, 3, 4, 6, 8]); N, n0 = mkN(n)
        m = eng_mem(N, n, n0, same=True)
        q = pick([0, 1, 2, 0xFFFF, 0xFFFE, 0x8000, R.getrandbits(16), R.getrandbits(16)])
        r = pick([0, N - 1, R.randrange(N)])
        w = q * N + r if R.random() < 0.9 else R.randrange(N << 16)     # a digit above 0xFFFF never ends
        m[C] = L(w, n + 1) + rb(4)
        check("rsaQuotDigit", "brom_rsaQuotDigit", ROM_BASE + 0x70F4, th(0x70F4), [ENG, C, C + 0x200], m, 0,
              cmp_ret=False, budget=400000)
    for _ in range(300):                               # long division
        n = pick([1, 2, 3, 4, 6, 8]); N, n0 = mkN(n)
        m = eng_mem(N, n, n0, same=True)
        xl = pick([0, 1, n - 1, n, n + 1, 2 * n, 2 * n + 1, R.randrange(1, 2 * n + 2)])
        x = pick([R.getrandbits(16 * xl), R.randrange(N), N, N * R.getrandbits(16), 0]) & ((1 << (16 * xl)) - 1) if xl else 0
        m[A] = L(x, xl) + rb(2)
        m[BN] = U32(xl, A, pick([2 * n, 2 * n + 2]), B, pick([n, n + 1]), C)
        check("rsaDivMod", "brom_rsaDivMod", ROM_BASE + 0x7308, th(0x7308), [ENG, BN, BN + 8, BN + 16], m, 0,
              cmp_ret=False, budget=2000000)
    for _ in range(300):                               # Montgomery multiplication
        n = pick([1, 2, 3, 4, 8, 16]); N, n0 = mkN(n)
        m = eng_mem(N, n, n0, same=True)
        if R.random() < 0.1: m[ENG] = m[ENG][:0xC] + U32(R.getrandbits(16))[:2] + m[ENG][0xE:]   # wrong n0inv
        la, lb = pick([n, n, 1, n - 1 if n > 1 else 1]), pick([n, n, 1])
        a, b = R.randrange(min(N, 1 << (16 * la))), R.randrange(min(N, 1 << (16 * lb)))
        if R.random() < 0.05: a = (1 << (16 * la)) - 1
        m[A], m[B] = L(a, la), L(b, lb)
        m[BN] = U32(la, A, lb, B, 0, C)
        check("rsaMontMul", "brom_rsaMontMul", ROM_BASE + 0x786C, th(0x786C), [ENG, BN, pick([BN, BN + 8]), BN + 16], m, 0,
              cmp_ret=False, budget=2000000)
    for _ in range(80):                                # modular exponentiation
        n = pick([1, 2, 3, 4, 8]); N, n0 = mkN(n)
        m = eng_mem(N, n, n0, same=True)
        xl = pick([n, n - 1 if n > 1 else 1, 1]); el = pick([1, 2, 3])
        m[A] = L(R.randrange(min(N, 1 << (16 * xl))), xl); m[B] = L(pick([0, 1, 3, 65537, R.getrandbits(16 * el)]) & ((1 << (16 * el)) - 1), el)
        m[BN] = U32(xl, A, el, B, n, C)
        check("rsaModExp", "brom_rsaModExp", ROM_BASE + 0x7430, th(0x7430), [ENG, BN, BN + 8, BN + 16], m, 0,
              cmp_ret=False, budget=8000000)
    # ---- job runner and the descriptor ops
    def job(N, n, n0, e, el, mode, blk, in_len, out_len, lead=0):
        c = bytearray(rb(0x2C))
        c[0] = mode
        struct.pack_into("<iiHxxIiIiIiI", c, 4, blk, in_len, n0, IN, n + lead, KEY, el, KEY + 0x200, out_len, OUT)
        m = {CTX: bytes(c), ENG: rb(0xE34), KEY: L(N, n + lead), KEY + 0x200: L(e, el), IN: rb(2 * max(in_len, 1) + 8), OUT: rb(2 * max(out_len, 1) + 8)}
        e2 = bytearray(m[ENG]); struct.pack_into("<i", e2, 0x210, pick([0, 0, 0, 0, 1])); m[ENG] = bytes(e2)
        return m
    for _ in range(150):
        n = pick([1, 2, 3, 4]); N, n0 = mkN(n); mode = pick([0, 1])
        blk = pick([n - 1, n, 1, 0, n + 1]) if mode == 0 else pick([n - 1, n, 1, 0, n + 1])
        in_len = pick([n, 2 * n, 3 * n, n + 1, 1, R.randrange(1, 4 * n + 2)])   # 0: no blocks, the ROM walks backwards forever
        out_len = pick([64, 3 * n, 2, 0])
        el = pick([1, 2]); e = pick([0, 1, 3, 65537, R.getrandbits(16 * el)]) & ((1 << (16 * el)) - 1)
        m = job(N, n, n0, e, el, mode, blk, in_len, out_len, pick([0, 0, 1]))
        if R.random() < 0.1: m[KEY] = bytes(2 * n)
        check("rsaExp", "brom_rsaExp", ROM_BASE + 0x75BE, th(0x75BE), [ENG, CTX, CTX + 0x24], m, 0,
              budget=20000000, canon=[ENG + 0x324])
    def key_mem(N, n, n0, blk, e, el, flags):
        k = U32(el, n) + struct.pack("<HH", n0, blk)
        k += L(e, el).ljust(4 if flags & 0x80 else 0x100, b"\0") + L(N, n)
        return k
    for _ in range(300):
        n = pick([64, 128, 64, 32]); N, n0 = mkN(n)
        flags = pick([0x80, 0, 0x88, 0x08, 0x81, R.getrandbits(32)])
        blk = pick([n - 1, n - 1, n, 0])
        arg = U32(IN + pick([0, 0, 0, 2]), pick([2 * n, 2 * n, 0, 3, 2 * n + 1]), OUT + pick([0, 0, 0, 1]), pick([512, 0, 5, 2 * n, 2 * n + 2, 6]),
                  flags, pick([KEY, KEY, KEY, 0]))
        m = {CTX: rb(0x2C), KEY: key_mem(N, n, n0, blk, 65537, 2, flags), BN: arg}
        check("rsaStart", "brom_rsaStart", ROM_BASE + 0x6E64, th(0x6E64), [R.getrandbits(32), CTX, BN], m, 0)
    for _ in range(120):                               # run: size checks (engine stubbed by small sizes)
        n = pick([64, 128, 4, 2]); N, n0 = mkN(max(n, 2))
        c = bytearray(rb(0x2C))
        in_len = pick([n, n, n - 1, n + 1, 2 * n, 1]); blk = pick([n - 1, n, 1]); out_len = pick([n - 1, 2 * n, 0, 1000])
        struct.pack_into("<iiHxxIiIiIiI", c, 4, blk, in_len, n0, IN, n, KEY, 2, KEY + 0x200, out_len, OUT)
        m = {CTX: bytes(c), ENG: rb(0xE34), KEY: L(N, n), KEY + 0x200: L(3, 2), IN: rb(2 * max(in_len, 1)), OUT: rb(16)}
        if n > 4: m[ENG] = m[ENG][:0x210] + U32(1) + m[ENG][0x214:]      # busy: keep the long ones short
        check("rsaRun", "brom_rsaRun", ROM_BASE + 0x6F54, th(0x6F54), [R.getrandbits(32), CTX], m, 0,
              budget=20000000, canon=[ENG + 0x324])
    for n, flags, e, el in ((64, 0x80, 65537, 2), (64, 0, 3, 1), (128, 0x80, 65537, 2), (64, 0x80, 65537, 2)):
        N, n0 = mkN(n)                                 # full start + run with real key sizes
        x = R.randrange(N)
        m = {CTX: rb(0x2C), KEY: key_mem(N, n, n0, n - 1, e, el, flags), IN: L(x, n), OUT: rb(2 * n + 8),
             BN: U32(IN, 2 * n, OUT, 2 * n, flags, KEY)}
        check("rsaStart", "brom_rsaStart", ROM_BASE + 0x6E64, th(0x6E64), [0, CTX, BN], m, 0)
        c = bytearray(0x2C); c[0] = 0
        k_off = 0x10 if flags & 0x80 else 0x10C
        struct.pack_into("<iiHxxIiIiIiI", c, 4, n - 1, n, n0, IN, n, KEY + k_off, el, KEY + 0xC, n, OUT)
        m2 = dict(m); m2[CTX] = bytes(c) + bytes(0xE34)
        check("rsaRun", "brom_rsaRun", ROM_BASE + 0x6F54, th(0x6F54), [0, CTX], m2, 0, budget=200000000, canon=[ENG + 0x324])


# Block cipher engine at 0xA01100BC (0xFFF07E4C .. 0xFFF0806D).
def batch7_des(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    th = lambda a: (ROM_BASE + a) not in FARM
    CTX, ARG, KD, KEY, IV, OPT, IN, OUT = 0x70007000, 0x70007100, 0x70007120, 0x70007140, 0x70007160, 0x70007170, 0x70006000, 0x70006400
    def regs(done=True):
        r = bytearray(rb(0x40))
        v = struct.unpack_from("<I", r, 4)[0] & ~0x8000 | (0x8000 if done else 0)
        struct.pack_into("<I", r, 4, v)
        return {0xA01100BC: bytes(r)}
    for _ in range(100):
        m = {KEY: rb(32), OUT: rb(8)}
        check("desKeyPart", "brom_desKeyPart", ROM_BASE + 0x7E4C, th(0x7E4C), [KEY + R.randrange(8), OUT + pick([0, 1])], m, 0, cmp_ret=False)
        m.update(regs())
        check("desSetKeys", "brom_desSetKeys", ROM_BASE + 0x7E7E, th(0x7E7E), [pick([0, KEY, KEY + 3])], m, 0, cmp_ret=False)
    for _ in range(500):
        flags = R.getrandbits(32) & ~pick([0, 8]) | pick([0, 0, 8])
        n = pick([0, 8, 16, 24, 64, 5, 9]); out_len = pick([n, n, 8, 24]) or 8
        m = regs(R.random() < 0.95)
        m.update({CTX: rb(48), IN: rb(72), OUT: rb(72), ARG: U32(IN, n, OUT, out_len, flags, KD)})
        check("desRun", "brom_desRun", ROM_BASE + 0x7EBA, th(0x7EBA), [R.getrandbits(32), CTX, ARG, pick([0, 1, 2]), pick([0, 2, 1, 3, R.getrandbits(32)])],
              m, 0, budget=60000)
    for _ in range(800):
        flags = R.getrandbits(4) | (R.getrandbits(28) << 4 if R.random() < 0.2 else 0)
        n = pick([8, 8, 16, 0, 12, 64]); out_len = pick([n, n, n, n + 8, max(n - 8, 0)])
        klen = pick([7, 14, 21, 21, 0, 8, 22])
        kd = U32(pick([KEY, KEY, 0]), pick([IV, IV, 0]), klen) + bytes([pick([0, 1, 1, 2])]) + rb(3)
        m = regs()
        m.update({CTX: rb(48), KEY: rb(24), IV: rb(8), OPT: U32(R.getrandbits(32) & ~pick([0, 1, 1])), KD: kd,
                  ARG: U32(IN + pick([0, 0, 0, 2]), n, OUT + pick([0, 0, 0, 1]), out_len, flags, pick([KD, KD, KD, 0]))})
        check("desStart", "brom_desStart", ROM_BASE + 0x7F58, th(0x7F58), [R.getrandbits(32), CTX, ARG, OPT], m, 0)


# ---------------------------------------------------------------------------
# C library (ADS 1.2 routines, src/br_clib.c) and the two empty functions.
# ---------------------------------------------------------------------------
def clib(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    th = lambda a: (ROM_BASE + a) not in FARM
    A, B = 0x70006800, 0x70007000                 # two work areas of 0x400 bytes
    def areas(): return {A: rb(0x400), B: rb(0x400)}
    check("nullsub", "brom_earlyInitHook", ROM_BASE + 0x64CC, False, [], {}, 0, cmp_ret=False)
    for v in (0, 1, 0xFFFFFFFF):
        check("nullsub", "bl_timerInitHook", ROM_BASE + 0xAA94, False, [v], {}, 0)
    # memory routines: return dst + n; _w variants with aligned pointers
    sizes = list(range(0, 70)) + [127, 128, 129, 255, 256, 257, 0x3F0]
    for _ in range(3):
        for n in sizes:
            for da in range(4):
                m = areas()
                check("memclr", "__rt_memclr", ROM_BASE + 0xAD98, False, [A + 0x10 + da, n], m, 0, budget=60000)
                check("memset", "__rt_memset", ROM_BASE + 0xAF64, False, [A + 0x10 + da, pick([0, 0x5A, 0xFF, 0x1234, -1, R.getrandbits(32)]), n], m, 0, budget=60000)
                for sa in range(4):
                    check("memcpy", "__rt_memcpy", ROM_BASE + 0xAE3C, False, [A + 0x10 + da, B + 0x10 + sa, n], m, 0, budget=60000)
            m = areas()
            check("memclrW", "__rt_memclr_w", ROM_BASE + 0xADE0, False, [A + 0x10, n], m, 0, budget=60000)
            check("memcpyW", "__rt_memcpy_w", ROM_BASE + 0xAEF4, False, [A + 0x10, B + 0x10, n], m, 0, budget=60000)
    # memcmp: equal prefixes of every length, then one differing byte
    for _ in range(1500):
        n = pick([0, 1, 2, 3, 4, 5, 7, 8, 9, 16, 31, 32, 33, R.randrange(200)])
        da, sa = pick([0, 0, 1, 2, 3]), pick([0, 0, 1, 2, 3])
        base = rb(n + 8); other = bytearray(base)
        if n and R.random() < 0.8:
            i = R.randrange(n); other[i] = pick([other[i] ^ 0x80, (other[i] + 1) & 0xFF, R.getrandbits(8)])
        m = {A + da: base, B + sa: bytes(other)}
        check("memcmp", "memcmp", ROM_BASE + 0xAC94, True, [A + da, B + sa, n], m, 0, budget=60000)
    # strcmp: word path (both aligned) and byte path; zero bytes at every position
    for _ in range(3000):
        la = R.randrange(0, 24); s1 = bytearray(R.randrange(1, 256) for _ in range(la)) + b"\0"
        s2 = bytearray(s1)
        r_ = R.random()
        if r_ < 0.4 and la:
            i = R.randrange(la + 1); s2[i] = pick([0, 1, 0x7F, 0x80, 0xFF, R.getrandbits(8)])
        elif r_ < 0.6:
            s2 = s2[:-1] + bytearray(R.randrange(1, 256) for _ in range(R.randrange(1, 5))) + b"\0"
        elif r_ < 0.7:
            s2 = bytearray(R.randrange(0, 256) for _ in range(R.randrange(0, 8))) + b"\0"
        da, sa = pick([0, 0, 0, 1, 2, 3]), pick([0, 0, 0, 1, 2, 3])
        m = {A + da: bytes(s1) + rb(8), B + sa: bytes(s2) + rb(8)}
        check("strcmp", "strcmp", ROM_BASE + 0xB11C, False, [A + da, B + sa], m, 0, budget=60000)
    # divides: divisor first, quotient and remainder (r1) compared
    vals = edge + [3, 7, 10, 26, 1000, 26041, 0x10000, 0xFFFF, 0x80000001, 0x7FFFFFFE]
    for _ in range(4000):
        d = pick(vals + [R.getrandbits(R.randrange(1, 33)) for _ in range(3)])
        x = pick(vals + [R.getrandbits(R.randrange(1, 33)) for _ in range(3)])
        if d == 0 and R.random() < 0.9: d = 1 + R.getrandbits(8)
        check("udiv", "__rt_udiv", ROM_BASE + 0xB054, False, [d, x], {}, 0, ret64=True, budget=60000)
        check("sdiv", "__rt_sdiv", ROM_BASE + 0xAF7C, False, [d, x], {}, 0, ret64=True, budget=60000)
    # 64-bit helpers (r0:r1 results)
    w = lambda: pick(edge + [R.getrandbits(32), R.getrandbits(16), 0x10000, 0xFFFF0000])
    for _ in range(1500):
        check("llmath", "_ll_mul", ROM_BASE + 0xB1BC, th(0xB1BC), [w(), w(), w(), w()], {}, 0, ret64=True)
        check("llmath", "_ll_mullu", ROM_BASE + 0xAC4C, th(0xAC4C), [w(), w(), w()], {}, 0, ret64=True)
        check("llmath", "_ll_muluu", ROM_BASE + 0xAC58, th(0xAC58), [w(), w()], {}, 0, ret64=True)
        n = pick(list(range(0, 66)) + [127, 128, 255, 256, 257, 0x120, 0x7FFFFFFF, 0x80000000, 0x8000001F,
                                       0x80000020, 0x80000021, 0xFFFFFFE0, 0xFFFFFFFF, R.getrandbits(32)])
        check("llmath", "_ll_shift_l", ROM_BASE + 0xAC6C, th(0xAC6C), [w(), w(), n], {}, 0, ret64=True)
    # signal path: messages through semihosting SYS_WRITEC, then SYS_EXIT
    MSG = 0x70006C00
    for _ in range(400):
        sig = pick(list(range(0, 16)) + [2, 2, 2, 8, 9, 9, -1, 0x80000001, R.getrandbits(32)])
        typ = pick([0, 1, 2, 0x04000000, 0x08000000, 0x10000000, 0x20000000, 0x40000000, 0x80000000,
                    0x0C000000, 0x30000000, MSG, R.getrandbits(32)])
        if sig == 8: typ = pick([MSG, MSG, MSG + 5])
        m = {MSG: bytes(R.randrange(1, 256) for _ in range(R.randrange(0, 20))) + b"\0"}
        check("signal", "__default_signal_handler", ROM_BASE + 0xB278, th(0xB278), [sig, typ], m, 0, budget=60000)
        check("signal", "__raise", ROM_BASE + 0xB208, th(0xB208), [sig, typ], m, 0, budget=60000)
        check("signal", "__32__rt_raise", ROM_BASE + 0xB1EC, th(0xB1EC), [sig, typ], m, 0, budget=60000, cmp_ret=False)
    for c in [0, 10, 0x41, 0x7F, 0x80, 0xFF, 0x141, 0xFFFFFFFF]:
        check("signal", "_ttywrch", ROM_BASE + 0xB398, th(0xB398), [c], {}, 0, cmp_ret=False)
    for c in (0, 1, 0xFFFFFFFF):
        check("signal", "_sys_exit", ROM_BASE + 0xB250, th(0xB250), [c], {}, 0, cmp_ret=False)
    check("signal", "__rt_div0", ROM_BASE + 0xB1DC, th(0xB1DC), [], {}, 0, budget=60000, cmp_ret=False)
    # __call_via_r2: the function in r2 gets r0, r1, r2, r3 unchanged
    def via(box, args):
        args.append(box.r3); return args[0] ^ args[1] ^ 0x5A5A
    for _ in range(30):
        check("signal", "__call_via_r2", ROM_BASE + 0xB26C, th(0xB26C),
              [R.getrandbits(32), R.getrandbits(32), 0x41000010 | 1, R.getrandbits(32)], {}, 0,
              hooks={0x41000010: ("fn", via)})
    # rand / srand / _rand_init: state block 0x70004680 (j, k, 55 words)
    ST = 0x70004680
    for seed in edge + [R.getrandbits(32) for _ in range(30)]:
        check("srand", "srand", ROM_BASE + 0xACEC, True, [seed], {ST: rb(0xE4)}, 0, cmp_ret=False)
    check("srand", "_rand_init", ROM_BASE + 0xAD18, True, [], {ST: rb(0xE4)}, 0, cmp_ret=False)
    for _ in range(600):
        j, k = pick([0, 1, 23, 30, 53, 54, 0, -1, R.randrange(55)]), pick([0, 1, 30, 54, 54, 0, -1, -2, R.randrange(55)])
        m = {ST: struct.pack("<ii", j, k) + rb(55 * 4)}
        check("rand", "rand", ROM_BASE + 0xAD48, True, [], m, 0)


# ---------------------------------------------------------------------------
# Batch 8: security services behind the service table 0xFFF0BBCC
# (0xFFF067E8 .. 0xFFF06E63): signature verification, cipher jobs, hash job,
# image verification, cipher with hardware keys.  The drivers hand stack
# blocks to descriptor ops: the hooks log the blocks' words, with words that
# point into the stack replaced by a marker.
# ---------------------------------------------------------------------------
def batch8(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    STK = lambda w: STACK_TOP - 0x10000 <= w < STACK_TOP
    SRAM_OK = lambda a, n: 0x70000000 <= a and a + n <= 0x70008000
    def rd32(box, a, k=1): return list(struct.unpack("<%dI" % k, bytes(box.uc.mem_read(a, 4 * k))))
    def stk(box, k):
        return rd32(box, box.uc.reg_read(UC_ARM_REG_SP), k)
    def ptee(box, p, n):                  # a block argument: its words; a stack address itself is not logged
        if p == 0: return 0
        if not SRAM_OK(p, 4 * n) and not STK(p): return p
        return (0 if STK(p) else p,) + tuple(0x5A5A5A5A if STK(w) else w for w in rd32(box, p, n))
    V = {}
    def nxt(box, name):                   # i-th call of `name` returns V[name][i] (last one repeats)
        v = V[name]; i = sum(1 for e in box.log if e[0] == name); return v[min(i, len(v) - 1)]
    def op(name, n):                      # (h, work, block, opt)
        def f(box, args):
            args[2] = ptee(box, args[2], n); args.append(box.r3); return nxt(box, name)
        return f
    def op5(name, n):                     # hash run (h, work, block, digest, opt): writes V["dig"] to digest
        def f(box, args):
            d = box.r3
            if SRAM_OK(d, 32) or STK(d): box.uc.mem_write(d, V["dig"])
            args[2] = ptee(box, args[2], n); args.extend([0 if STK(d) else d] + stk(box, 1)); return nxt(box, name)
        return f
    def pkrun(name):                      # public-key run (h, work, pin[6], opt): writes V["pkout"] to pin.out
        def f(box, args):
            w = rd32(box, args[2], 6)
            if SRAM_OK(w[2], 32): box.uc.mem_write(w[2], V["pkout"])
            args[2] = ptee(box, args[2], 6); args.append(box.r3); return nxt(box, name)
        return f
    def only2(box, args): args[2] = 0; return 0
    rets = lambda: [pick([0, 0, 0, 0, 0, 1, 0xFE, 0xFF, 0x100, 0x6004, R.getrandbits(32)]) for _ in range(5)]
    H, WORK, JOB, OUT, SIG, OPT, DATA, KEY = 0x70007000, 0x70007100, 0x70007200, 0x70007300, 0x70007400, 0x70007500, 0x70007600, 0x70007700
    F = 0x41000000
    PROG, REL, HS, HF, HR, PS, PF, PU, PR = (F + 16 * i for i in range(9))
    CS, CF, CE, CD = (F + 16 * i for i in range(9, 13))
    hooks = {PROG: ("progress", only2), REL: ("release", only2),
             HS: ("hStart", op("hStart", 2)), HF: ("hFinish", op("hFinish", 2)), HR: ("hRun", op5("hRun", 2)),
             PS: ("pStart", op("pStart", 6)), PF: ("pFinish", op("pFinish", 6)), PU: ("pUpdate", op("pUpdate", 6)),
             PR: ("pRun", pkrun("pRun"))}
    for k in ("hStart", "hFinish", "hRun", "pStart", "pFinish", "pUpdate", "pRun"): V[k] = [0]
    fn = lambda a: pick([a | 1] * 12 + [0])
    def handle(sig_len):
        return U32(pick([0, OUT, OUT]), pick([0, 1, sig_len - 1, sig_len, sig_len + 1, R.getrandbits(32)]),
                   pick([0, PROG | 1, PROG | 1]), pick([0, REL | 1, REL | 1]))
    # ---- signature verification
    for i in range(1500):
        for k in ("hStart", "hFinish", "hRun", "pStart", "pFinish", "pRun"): V[k] = rets()
        V["dig"] = rb(32); V["pkout"] = pick([V["dig"], V["dig"][:20] + rb(12), rb(32)])
        sig_len = pick([0, 20, 31, 32, 256, R.randrange(300), R.getrandbits(32)])
        dlen = pick([0, 20, 20, 32, 33, R.randrange(300)])
        if R.random() < 0.6: dlen = min(dlen, sig_len) if sig_len < 0x1000 else dlen
        job = U32(pick([0, KEY, KEY]), R.getrandbits(32), fn(PS), fn(PF), fn(PU), fn(PR),
                  R.getrandbits(32), fn(HS), fn(HF), fn(HR), pick([DATA, R.getrandbits(32)]), R.getrandbits(32),
                  pick([SIG, SIG, SIG + 1, OUT]), sig_len, pick([R.randrange(8), R.randrange(8), R.getrandbits(32)]), dlen)
        m = {H: handle(sig_len), JOB: job, OUT: rb(0x100), SIG: pick([V["dig"], rb(32)]) + rb(0x100), OPT: rb(0x40)}
        args = [H, WORK, pick([JOB] * 20 + [0]), pick([0, 0, 0, 1, 0x80000000]), pick([0, OPT, OPT])]
        check("sigVerifyEx", "brom_sigVerifyEx", ROM_BASE + 0x67E8, True, args, m, 0, hooks=hooks)
        if i % 5 == 0:
            check("sigVerify", "brom_sigVerify", ROM_BASE + 0x69D6, True, [H, WORK, args[2], args[4]], m, 0, hooks=hooks)
    # ---- cipher jobs (real drivers on both sides, ops hooked)
    for k, a in (("cStart", CS), ("cFinish", CF), ("cEnc", CE), ("cDec", CD)): hooks[a] = (k, op(k, 6))
    L = [0x70007800, 0x70007810, 0x70007820]
    def cjob():
        return (U32(pick([DATA, R.getrandbits(32)]), R.getrandbits(32), pick([OUT, R.getrandbits(32)]), R.getrandbits(32),
                    pick([R.randrange(256), R.getrandbits(32)]), pick([KEY] * 9 + [0]), R.getrandbits(32), fn(CS), fn(CF), fn(CE), fn(CD))
                + bytes([pick([0, 0, 1, 2, 0xFF])]) + rb(3) + U32(R.getrandbits(32), *[pick(L * 6 + [0]) for _ in range(3)]))
    for i in range(1200):
        for k in ("cStart", "cFinish", "cEnc", "cDec"): V[k] = rets()
        m = {H: handle(0), JOB: cjob(), 0x70007800: rb(0x30)}
        enc, opt = pick([0, 1, 2]), pick([0, OPT])
        check("cipherJob", "brom_cipherJob", ROM_BASE + 0x69E8, True, [H, WORK, pick([JOB] * 20 + [0]), enc, opt], m, 0, hooks=hooks)
        if i % 4 == 0:
            check("cipherPlain", "brom_cipherPlain", ROM_BASE + 0x6B6C, True, [H, WORK, JOB, enc, opt], m, 0, hooks=hooks)
            check("cipherWrap", "brom_cipherDecrypt", ROM_BASE + 0x6B42, True, [H, WORK, JOB, opt], m, 0, hooks=hooks)
            check("cipherWrap", "brom_cipherEncrypt", ROM_BASE + 0x6B54, True, [H, WORK, JOB, opt], m, 0, hooks=hooks)
            check("cipherWrap", "brom_cipherPlainDec", ROM_BASE + 0x6BB2, True, [H, WORK, JOB, opt], m, 0, hooks=hooks)
            check("cipherWrap", "brom_cipherPlainEnc", ROM_BASE + 0x6BC4, True, [H, WORK, JOB, opt], m, 0, hooks=hooks)
    # ---- hash job
    DIG = 0x70007900
    for _ in range(300):
        for k in ("hStart", "hFinish", "hRun"): V[k] = rets()
        V["dig"] = rb(32)
        m = {JOB: U32(pick([DATA, R.getrandbits(32)]), R.getrandbits(32), R.getrandbits(32), HS | 1, HF | 1, HR | 1), DIG: rb(0x40)}
        check("hashJob", "brom_hashJob", ROM_BASE + 0x6BD6, True, [H, WORK, JOB, DIG + pick([0, 0, 4]), pick([0, OPT])], m, 0, hooks=hooks)
    # ---- size check, small record
    for n in edge + [0xE5F, 0xE60, 0xE61, 0x1000] + [R.getrandbits(13) for _ in range(20)]:
        for out in (0, OPT):
            check("secNeedWorkC", "brom_imgvNeedWork", ROM_BASE + 0x6C1C, True, [n, out], {OPT: rb(4)}, 0)
    for _ in range(60):
        m = {OPT: rb(16)}
        a, b = R.getrandbits(32), R.getrandbits(32)
        check("imgvReqInit", "brom_imgvReqInit", ROM_BASE + 0x6C34, True, [OPT, a, b], m, 0, cmp_ret=False)
        check("imgvReqInit", "brom_imgvReqInit1", ROM_BASE + 0x6C40, True, [OPT, a], m, 0, cmp_ret=False)
    # ---- image verification: header lookup, layout check and brom_sigVerifyEx stubbed
    IMG, HDR, REQ = 0x70005000, 0x70007A00, 0x70007B00
    def find(box, args):                  # brom_imgFindSection(img, 0, type, out, index): *out = HDR
        out = box.r3
        if STK(out) or SRAM_OK(out, 4): box.uc.mem_write(out, U32(HDR))
        args.extend([0 if STK(out) else out] + stk(box, 1)); return V["find"]
    def sigv(box, args):                  # brom_sigVerifyEx(h, work, job[16], hash_only, opt)
        args[2] = ptee(box, args[2], 16); args.extend([box.r3] + stk(box, 1)); return V["sigv"]
    ih = {ROM_BASE + 0x99D0: ("findSection", find), ROM_BASE + 0x9AF0: ("checkLayout", lambda box, a: V["layout"]),
          ROM_BASE + 0x67E8: ("sigVerifyEx", sigv)}
    for _ in range(1500):
        V["find"], V["layout"] = pick([0, 0, 0, 0xFE, 0xFF, 0x8001]), pick([0, 0, 0, 0xFE, 0x8008])
        V["sigv"] = R.getrandbits(32)
        sig_len = pick([0, 19, 20, 32, 255, 256, 0x123, 0x124, 0x200, R.getrandbits(32)])
        dlen = pick([0, 4, 0x40, 0x101, R.randrange(0x400)])
        img = IMG + pick([0, 0, 0, 1, 2])
        hdr = bytearray(rb(0x40)); hdr[27] = pick([0, 1, 1, 2, 2, 3, 3, 3, 4, 5, 0xFF])
        struct.pack_into("<I", hdr, 0x20, (dlen + sig_len) & 0xFFFFFFFF); struct.pack_into("<I", hdr, 0x2C, sig_len)
        m = {HDR: bytes(hdr), REQ: U32(img, pick([R.randrange(16), R.getrandbits(32)]), R.getrandbits(32), KEY),
             IMG: rb(0x800)}
        sig = img + dlen
        if SRAM_OK(sig, 4) and R.random() < 0.7: m[sig] = U32(1)
        check("imgVerify", "brom_imgVerify", ROM_BASE + 0x6C44, True, [H, WORK, pick([REQ] * 20 + [0]), pick([0, OPT])], m, 0, hooks=ih)
    # ---- cipher with hardware keys: real drivers, the ROM cipher ops (from the ROM descriptor) hooked
    hh = {ROM_BASE + 0x7F58: ("cStart", op("cStart", 6), False), ROM_BASE + 0x806E: ("cFinish", op("cFinish", 6), False),
          ROM_BASE + 0x80B4: ("cEnc", op("cEnc", 6), False), ROM_BASE + 0x80C6: ("cDec", op("cDec", 6), False)}
    for i in range(600):
        for k in ("cStart", "cFinish", "cEnc", "cDec"): V[k] = rets()
        m = {REQ: U32(pick([DATA, R.getrandbits(32)]), R.getrandbits(32), pick([KEY] * 9 + [0]), R.getrandbits(32),
                      *([pick(L * 6 + [0]) for _ in range(3)] + [R.getrandbits(32)])), 0x70007800: rb(0x30)}
        req = pick([REQ] * 20 + [0])
        check("hwCipher", "brom_hwCipher", ROM_BASE + 0x6DC6, True, [H, WORK, req, pick([0, 1, 2])], m, 0, hooks=hh)
        if i % 3 == 0:
            check("hwCipher", "brom_hwDecrypt", ROM_BASE + 0x6E50, True, [H, WORK, req], m, 0, hooks=hh)
            check("hwCipher", "brom_hwEncrypt", ROM_BASE + 0x6E54, True, [H, WORK, req], m, 0, hooks=hh)

    # ======== part 2: check flows (src/br_secflow.c) ========
    # Small configuration readers run for real, driven by their registers; larger callees are stubbed.
    # A stubbed callee from the same file returns only what it can return: gcc folds its range into the caller.
    CFG = lambda: {0xA01C0060: rb(4), 0xA01C0130: rb(4)}
    MEID, STATUS = 0x70004548, 0x70004540
    SECS, CERT, CTRS, S11, S3, LIST = 0x70005400, 0x70005A00, 0x70005B00, 0x70005B40, 0x70005B80, 0x70007D00
    EIMG, EARG, IMG2, REC = 0x70006400, 0x70006800, 0x70006C00, 0x70007C00
    OUTBUF = 0x700060B8
    ENT = F + 16 * 13
    def st(): return pick([0, 0, 0, 0, 1, 0xFE, 0xFF, 0x100, 0x8001, R.getrandbits(32)])
    def secfind(box, args):               # brom_imgFindSection(img, 0, type, out, index): *out = V["sec"][type]
        out = box.r3; sta, ptr = V["sec"].get(args[2], (0x8001, 0))
        if STK(out) or SRAM_OK(out, 4): box.uc.mem_write(out, U32(ptr))
        args.extend([0 if STK(out) else out] + stk(box, 1)); return sta
    def imgv(box, args):                  # brom_imgVerify(h, work, req[4], opt): writes V["dig"] to opt
        d = box.r3
        if SRAM_OK(d, 32) or STK(d): box.uc.mem_write(d, V["dig"])
        args[2] = ptee(box, args[2], 4); args.append(0 if STK(d) else d); return V["imgv"]
    def wrapc(box, args):                 # brom_hwDecryptLadder(buf, len, iv, key, e, f, g): writes V["wrapc"] to buf
        if SRAM_OK(args[0], 16) or STK(args[0]): box.uc.mem_write(args[0], V["wrapc"])
        args[0] = ptee(box, args[0], 4); args[2] = ptee(box, args[2], 4)
        args.extend([ptee(box, box.r3, 8)] + [ptee(box, w, 4) for w in stk(box, 3)]); return V["wrapC"]
    def hjob(box, args):                  # brom_hashJob(h, work, job[6], digest, opt)
        d = box.r3
        if SRAM_OK(d, 32) or STK(d): box.uc.mem_write(d, V["dig"])
        args[2] = ptee(box, args[2], 6); args.extend([0 if STK(d) else d] + stk(box, 1)); return V["hash"]
    def cplain(box, args):                # brom_cipherPlain(h, work, req[11], enc, opt)
        args[2] = ptee(box, args[2], 11); args.extend([box.r3] + stk(box, 1)); return V["pk"]
    def outp(name, k):                    # f(&out): *out = V[name + "_out"]
        def f(box, args):
            if STK(args[0]) or SRAM_OK(args[0], 4): box.uc.mem_write(args[0], U32(V[name + "_out"]))
            if STK(args[0]): args[0] = 0
            args[1:] = [0, 0]; return V[name]
        return f
    def a0710(name, n):                   # brom_rtcWriteTrigger(which) / Unlock() / Lock(): may change a counter register
        def f(box, args):
            k = sum(1 for e in box.log if e[0] == name)     # V key == log name, as nxt() counts by it
            if V["poke"] and V["poke"][0] == (name, k): box.uc.mem_write(V["poke"][1], V["poke"][2])
            args[n:] = [0] * (3 - n); return nxt(box, name)
        return f
    def rcsec(box, args):                 # brom_rcSections(img, &hdr, &s3, &s11)
        for a, v in zip((args[1], args[2], box.r3), V["rcs_out"]):
            if STK(a) or SRAM_OK(a, 4): box.uc.mem_write(a, U32(v))
        args[1:] = [0, 0]; return V["rcs"]
    def wrapa(box, args):                 # brom_hashKeyBlock(data, digest)
        if STK(args[1]) or SRAM_OK(args[1], 32): box.uc.mem_write(args[1], V["dig"])
        args[1] = 0 if STK(args[1]) else args[1]; args[2] = 0; return V["wrapA"]
    def ent(box, args):                   # the image's code: no arguments (0x88) or four (EPP)
        args.append(box.r3); args[V["entry_n"]:] = [0] * (4 - V["entry_n"]); return V["entry"]
    def only1(box, args): args[1:] = [0, 0]; return 0
    SH = {ROM_BASE + 0x99D0: ("findSection", secfind), ROM_BASE + 0x9AF0: ("checkLayout", lambda box, a: V["layout"]),
          ROM_BASE + 0x9C0C: ("checkCert", lambda box, a: V["chk"]), ROM_BASE + 0x9BC8: ("checkBlocks", lambda box, a: V["chk"]),
          ROM_BASE + 0x9C48: ("checkAgbd", lambda box, a: V["chk"]),
          ROM_BASE + 0x4F94: ("secWrapB", lambda box, a: V["wrapB"]), ROM_BASE + 0x4FB2: ("secWrapC", wrapc),
          ROM_BASE + 0x4F64: ("secWrapA", wrapa),
          ROM_BASE + 0x6C44: ("imgVerify", imgv), ROM_BASE + 0x5A04: ("counterCheck", lambda box, a: V["ctr"]),
          ROM_BASE + 0x6BD6: ("hashJob", hjob), ROM_BASE + 0x6B6C: ("cipherPlain", cplain),
          ROM_BASE + 0x8234: ("rangeCheckAll", lambda box, a: nxt(box, "rangeCheckAll")),
          ROM_BASE + 0xA7CC: ("eppParam", outp("pp", 0)), ROM_BASE + 0xA648: ("bootImgRecord", lambda box, a: only1(box, a) or V["rec"]),
          ROM_BASE + 0x4E24: ("a0710Start", a0710("a0710Start", 1)), ROM_BASE + 0x4E5C: ("a0710Unlock", a0710("a0710Unlock", 0)),
          ROM_BASE + 0x4E8A: ("a0710Lock", a0710("a0710Lock", 0)),
          ROM_BASE + 0xAC04: ("delayMs", only1), ROM_BASE + 0xABD8: ("delayUs", only1),
          ENT: ("entry", ent)}
    def base():
        m = CFG(); m[MEID] = rb(16); m[STATUS] = U32(pick([0, 0, R.getrandbits(32)]))
        m[0x70004214] = rb(0x20); m[0x700051C8] = rb(0x14)
        return m
    def hdrb(kind=None, typ=2, ln=None, entry=None):
        h = bytearray(rb(0x40))
        struct.pack_into("<H", h, 24, kind if kind is not None else pick([6, 7, 10, R.getrandbits(16)]))
        h[27] = typ
        if ln is not None: struct.pack_into("<I", h, 0x20, ln)
        if entry is not None: struct.pack_into("<I", h, 0x30, entry)
        return bytes(h)
    def setv():
        V.update(layout=st(), chk=st(), wrapB=st(), imgv=st(), ctr=pick([0, 0, 0, 0x703C, 0x703E, 0x8113]), hash=st(), pk=st(), wrapC=st(), wrapA=st(),
                 entry=R.getrandbits(32), pp=st(), pp_out=pick([0, EARG, R.getrandbits(32)]), rec=pick([0, REC, REC]),
                 dig=rb(32), wrapc=rb(16))
        for k in ("rangeCheckAll", "a0710Start", "a0710Unlock", "a0710Lock"): V[k] = [pick([0, 1, 1, 1, 2, 0xFF, 0x7000]) for _ in range(3)]
        V["poke"] = pick([None] * 8 + [(("a0710" + pick(["Start", "Unlock", "Lock"]), R.randrange(2)), 0xA0710210 + 4 * R.randrange(3), rb(2))])
    def secs(*types):
        return {t: (pick([0] * 8 + [0xFF, 0x8001]), pick([p] * 10 + [0])) for t, p in types}
    # ---- small helpers
    for _ in range(200):
        n = pick([0, 1, 2, 4, 8, 12, R.randrange(32)])
        check("randFill", "brom_randFill", ROM_BASE + 0x505C, True, [OPT, n, R.getrandbits(32), pick([0, 1, 1, 2])],
              {OPT: rb(0x80), 0x70004000: rb(0x400)}, 0, cmp_ret=False)
    for _ in range(300):
        setv(); m = base(); m[REC] = rb(0x40); m[0xA0710200] = rb(4)
        check("secHandoff", "brom_secHandoff", ROM_BASE + 0x50FC, True, [pick([0, 1, 1, 2, R.getrandbits(32)])], m, 0, cmp_ret=False, hooks=SH)
    for _ in range(100):
        m = base(); idv = pick([m[MEID], rb(16), m[MEID][:15] + rb(1)]); m[OPT] = idv
        check("checkMeId", "brom_checkMeId", ROM_BASE + 0x5146, True, [OPT], m, 0)
    for v in edge + [0x3FF, 0x400, 0x401, 0x41F, 0x420, 0x421, 0x8FF, 0x900, 0x901] + [R.getrandbits(12) for _ in range(20)]:
        check("lenCheck", "brom_certLenCheck", ROM_BASE + 0x5160, True, [v], {}, 0)
        check("lenCheck", "brom_authLenCheck", ROM_BASE + 0x5304, True, [v], {}, 0)
        check("lenCheck", "brom_rcLenCheck", ROM_BASE + 0x5E5E, True, [v], {}, 0)
    # ---- certificate and authentication records
    for _ in range(800):
        setv(); m = base()
        m[HDR] = hdrb(typ=pick([2, 2, 2, 2, 1, 3])); cs = bytearray(rb(0x100))
        if R.random() < 0.7: cs[0x30:0x40] = m[MEID]
        m[CERT] = bytes(cs); m[CTRS] = rb(0x20)
        V["sec"] = secs((0, HDR), (4, CERT), (12, CTRS))
        check("certCheck", "brom_certCheck", ROM_BASE + 0x5178, True, [IMG2], m, 0, hooks=SH)
    for _ in range(600):
        setv(); m = base(); m[0x70004220] = rb(12)
        m[HDR] = hdrb(typ=pick([2, 2, 2, 2, 0, 4])); m[SECS] = rb(0x200)
        V["sec"] = secs((0, HDR), (5, SECS))
        check("authCheck", "brom_authCheck", ROM_BASE + 0x531A, True, [IMG2], m, 0, hooks=SH)
    # ---- challenge / response
    for _ in range(200):
        m = {0xA0710014: rb(4), 0xA0710018: rb(4), 0xA071001C: rb(4)}
        check("hwSeed", "brom_hwSeed", ROM_BASE + 0x53B8, True, [OPT], m, 0)
    for _ in range(300):
        setv(); m = base(); m.update({0xA0710014: rb(4), 0xA0710018: rb(4), 0xA071001C: rb(4), 0x700042A0: rb(0x90), 0x70004000: rb(0x200)})
        check("authChallenge", "brom_authChallenge", ROM_BASE + 0x53D8, True, [OPT, OPT + 4], m, 0, hooks=SH)
    def auth_mem(m):
        a = bytearray(rb(0x600))
        struct.pack_into("<I", a, 0x28, pick([0, 1, 1, R.getrandbits(32)]))
        struct.pack_into("<I", a, 0x2C, pick([0, 1, 2, 4, 8, R.getrandbits(32)]))
        struct.pack_into("<H", a, 0x38A, pick([8, 16, 0x40, 0x80]))
        m[SECS] = bytes(a); m[0x70004220] = U32(pick([SECS] * 8 + [0])); return a
    for _ in range(500):
        setv(); m = base(); a = auth_mem(m)
        idx = R.randrange(4); m[0x7000422C] = U32(pick([idx, idx, idx, R.randrange(8)]))
        chal = rb(0x40); m[0x700042A0] = chal
        out = bytearray(rb(0x110)); n = struct.unpack_from("<H", a, 0x38A)[0]
        if R.random() < 0.6: out[2 * n - 16:2 * n] = chal[16 * idx:16 * idx + 16]
        m[OUTBUF] = bytes(out)
        check("authResponse", "brom_authResponse", ROM_BASE + 0x5448, True, [SIG, pick([0, 256, R.getrandbits(16)])], m, 0, hooks=SH)
    for _ in range(600):
        setv(); m = base(); a = auth_mem(m)
        idx = pick([0, 1, 2, 3, 7, 0x100])
        if R.random() < 0.6 and idx < 8: a[0x34 + 32 * idx:0x54 + 32 * idx] = V["dig"]; m[SECS] = bytes(a)
        m[OUTBUF] = pick([V["dig"], V["dig"], V["dig"][:20] + rb(12), rb(32)]) + rb(0xE0)
        ln, sl = pick([0, 0x100, 0x400, R.getrandbits(32)]), pick([0, 0x100, R.getrandbits(32)])
        check("daBlockCheck", "brom_daBlockCheck", ROM_BASE + 0x54EC, True, [idx, DATA, ln, sl], m, 0, hooks=SH)
    # ---- command 0x88 image, EPP image
    for _ in range(300):
        setv()
        check("agbdRange", "brom_agbdRangeCheck", ROM_BASE + 0x55CA, True, [R.getrandbits(32), R.getrandbits(32)], {}, 0, hooks=SH)
        check("eppRange", "brom_eppRangeCheck", ROM_BASE + 0x5736, True,
              [R.getrandbits(32), pick([0, 1, R.getrandbits(32)]), R.getrandbits(32), pick([0, 0, 1, R.getrandbits(32)])], {}, 0, hooks=SH)
    for _ in range(800):
        setv(); m = base(); m[0x700051D0] = rb(12); V["entry_n"] = 0
        m[HDR] = hdrb(kind=pick([6] * 6 + [7, R.getrandbits(16)]), typ=pick([2, 2, 2, 2, 1]),
                      entry=pick([(ENT | 1) - EIMG & 0xFFFFFFFF] * 6 + [0]))
        cs = bytearray(rb(0x40))
        if R.random() < 0.7: cs[0x10:0x20] = m[MEID]
        m[CERT] = bytes(cs); V["sec"] = secs((0, HDR), (6, CERT))
        check("agbdRun", "brom_agbdRun", ROM_BASE + 0x55E6, True, [EIMG], m, 0, hooks=SH)
    for _ in range(800):
        setv(); m = base(); m[EIMG] = rb(0x400); m[EARG] = rb(0x200); V["entry_n"] = 4
        ln = pick([0x100, 0x100, 0x100, 0x3FF, 0, 0x40])
        m[HDR] = hdrb(kind=pick([7] * 6 + [6, R.getrandbits(16)]), typ=pick([2, 2, 2, 2, 3]),
                      ln=pick([ln] * 6 + [ln + 1, R.getrandbits(32)]), entry=pick([(ENT | 1) - EIMG & 0xFFFFFFFF] * 6 + [0]))
        V["sec"] = secs((0, HDR),)
        check("eppRun", "brom_eppRun", ROM_BASE + 0x577E, True, [EIMG, ln, EARG, pick([0, 0x10, 0x200]), OPT], m, 0, hooks=SH)
    # ---- counter block
    def ctr_mem(m):
        for a in (0xA0710200, 0xA0710204, 0xA0710210, 0xA0710214):
            m[a] = rb(4)
        m[0xA0710218] = U32(pick([0, 1, 2, 0xFFFF, 0xFFFF, R.getrandbits(16)]))
        if R.random() < 0.3: m[0xA0710204] = U32(0)
        return m
    for _ in range(300):
        setv(); m = ctr_mem(base())
        check("counterId", "brom_counterId", ROM_BASE + 0x5894, True, [], m, 0)
        check("counterId", "brom_counterGet", ROM_BASE + 0x58D8, True, [], m, 0)
        check("counterEnable", "brom_counterEnable", ROM_BASE + 0x5A82, True, [], m, 0, cmp_ret=False)
        check("counterSet", "brom_counterSetId", ROM_BASE + 0x58A0, True, [R.getrandbits(32)], m, 0, hooks=SH)
        check("counterSet", "brom_counterSet", ROM_BASE + 0x58DE, True, [pick([0, 0xFFFF, R.getrandbits(16), R.getrandbits(32)])], m, 0, hooks=SH)
    SHC = {k: v for k, v in SH.items() if k != ROM_BASE + 0x5A04}     # the function under test itself is not stubbed
    for _ in range(500):
        setv(); m = ctr_mem(base()); m[0x70004330] = rb(0x80); m[0x70004000] = rb(0x200)
        check("counterInit", "brom_counterInit", ROM_BASE + 0x5914, True, [OPT], m, R.getrandbits(32), hooks=SH, budget=100000)
    for _ in range(600):
        setv(); m = ctr_mem(base()); c = bytearray(rb(0x20))
        if R.random() < 0.7: c[8:12] = bytes(m[0xA0710214][:2] + m[0xA0710210][:2])
        struct.pack_into("<H", c, 12, pick([0, 1, 2, 0xFFFE, 0xFFFF, R.getrandbits(16)]))
        m[CTRS] = bytes(c)
        check("counterCheck", "brom_counterCheck", ROM_BASE + 0x5A04, True, [pick([CTRS] * 10 + [0])], m, 0, hooks=SHC)
    # ---- RC record
    RC = 0x700051DC
    def rc_mem(m, lst=None):
        r = bytearray(rb(0x6C))
        if R.random() < 0.8: r[0:8] = U32(0x495F4352, 0x0054494E)
        struct.pack_into("<III", r, 8, R.getrandbits(3) | pick([0, R.getrandbits(32) & ~7]), R.getrandbits(32), pick([0, 1, 2, 3, 5, R.getrandbits(32)]))
        struct.pack_into("<HH", r, 0x5C, pick([0, 1, 5, R.getrandbits(16)]), pick([0, 1, 2, 4, 8, R.getrandbits(16)]))
        struct.pack_into("<II", r, 0x64, pick([0, S3]), pick([LIST] * 8 + [0]) if lst is None else lst)
        m[RC] = bytes(r); return r
    for _ in range(300):
        m = base(); rc_mem(m)
        check("rcState", "brom_rcValid", ROM_BASE + 0x5E08, True, [], m, 0)
        check("rcState", "brom_rcLocked", ROM_BASE + 0x5E1C, True, [], m, 0)
        check("rcState", "brom_rcBuf", ROM_BASE + 0x5E04, True, [], m, 0)
        check("rcState", "brom_rcGet", ROM_BASE + 0x5E74, True, [OPT, OPT + 4], m, 0)
        check("rcState", "brom_secCfgActive", ROM_BASE + 0x5E34, True, [], m, 0)
        check("rcInit", "brom_rcInit", ROM_BASE + 0x5E96, True, [], m, 0, cmp_ret=False)
    for _ in range(600):
        setv(); m = base(); r = rc_mem(m)
        lst = bytearray(rb(32 * 10)); k = R.randrange(10)
        if R.random() < 0.7: lst[32 * k:32 * k + 32] = V["dig"]
        m[LIST] = bytes(lst)
        check("rcCheck", "brom_rcCheck", ROM_BASE + 0x5EC2, True, [DATA, pick([0, 1, 2])], m, 0, hooks=SH)
    for _ in range(400):
        m = base(); h = bytearray(rb(0x40)); s11 = bytearray(rb(0x30))
        struct.pack_into("<H", s11, 42, pick([0, 1, 2, 4, 5, R.getrandbits(16)]))
        ln = R.getrandbits(12); struct.pack_into("<III", h, 0x20, ln, 0, 0)
        lo = pick([0, R.randrange(ln + 1)]); n = struct.unpack_from("<H", s11, 42)[0]
        sl = pick([0, 0x100, R.getrandbits(32)] + [ln - lo - 32 * n + d & 0xFFFFFFFF for d in (-1, 0, 0, 1)])   # boundary: room for exactly n digests
        struct.pack_into("<II", h, 0x28, lo, sl)
        m[HDR] = bytes(h); m[S11] = bytes(s11)
        check("rcLayout", "brom_rcCheckLayout", ROM_BASE + 0x5DBC, True, [pick([HDR] * 8 + [0]), pick([S11] * 8 + [0])], m, 0)
        check("rcKey", "brom_rcKey", ROM_BASE + 0x5F34, True, [S11, S3, OPT, OPT + 4], m, 0)
        setv(); V["sec"] = secs((0, HDR), (3, S3), (11, S11))
        check("rcSections", "brom_rcSections", ROM_BASE + 0x5F64, True, [IMG2, OPT, OPT + 4, OPT + 8], m, 0, hooks=SH)
    SHL = dict(SH); SHL[ROM_BASE + 0x5F64] = ("rcSections", rcsec)
    for _ in range(1000):
        setv(); m = base(); r = rc_mem(m)
        V["rcs"] = pick([0, 0, 0, 0, 0xFF, 0x8005, 0x811B, R.getrandbits(32) | 0x100])   # what brom_rcSections can return
        V["rcs_out"] = [HDR, pick([S3, 0]), S11]
        s11 = bytearray(rb(0x30))
        if R.random() < 0.5: s11[8:40] = r[0x3C:0x5C]
        ver = struct.unpack_from("<H", r, 0x5C)[0]
        struct.pack_into("<H", s11, 40, pick([ver, ver, ver + 1 & 0xFFFF, ver - 1 & 0xFFFF, R.getrandbits(16)]))
        f9 = (struct.unpack("<I", m[0xA01C0060])[0] >> 9) & 0x1F
        struct.pack_into("<I", s11, 44, pick([1 | f9 << 1] * 4 + [f9 << 1, R.getrandbits(32)]))
        if R.random() < 0.5: V["dig"] = bytes(r[0x14:0x34])
        m[S11] = bytes(s11); m[0x700043B0] = rb(8)
        m[HDR] = hdrb(kind=pick([10] * 6 + [7, R.getrandbits(16)]), typ=pick([2, 2, 2, 2, 1]))
        check("rcLoad", "brom_rcLoad", ROM_BASE + 0x5FDC, True, [IMG2, pick([0, 1, 2])], m, 0, hooks=SHL)



# ---------------------------------------------------------------------------
# Batch 9: boot devices SPI-NAND (src/br_sd_flash_spi_nand.c, 0xFFF006D4 .. 0xFFF016CF) and serial NOR
# (src/sfnor.c, 0xFFF02F44 .. 0xFFF03337).  Both sides run against the same Python model of the
# flash: on every write that starts a controller transfer the model reads the command bytes from
# the GPRAM and writes its answer behind them, as the chip would.
# ---------------------------------------------------------------------------
NC, NC_CTL, NC_GP = 0xA0240000, 0xA0240500, 0xA0240800
FC, FC_CTL, FC_GP = 0xA0140000, 0xA0140000, 0xA0140800
SN_DEV, SN_SLOT = 0x7000477C, 0x70002914

def nand_model(psz, ssz, pages, status, ident, cfg, ecc_rows=()):
    """SPI-NAND behind the controller at 0xA0240000.  pages: {row: bytes} (others read 0xFF); a page
    is psz data bytes and then ssz spare bytes per 512-byte sector.  status: the GET FEATURE 0xC0
    answers in turn (the last one repeats); ident: READ ID bytes; cfg: feature 0xB0; ecc_rows: pages whose
    read ends with an uncorrectable ECC status (0x20), given once after the PAGE READ."""
    size = psz + ssz * max(1, psz // 512)
    def run(box, val):
        if not val & 0x4:                                   # only the start of a transfer (|= 0xC)
            return
        m = box.__dict__.setdefault("nand", {"cache": b"\xff" * size, "st": 0, "cfg": cfg})
        u = box.uc
        outl, inl = struct.unpack("<II", bytes(u.mem_read(NC + 0x504, 8)))
        if outl + inl > 0x400:                              # more than the GPRAM: no answer (and no
            return                                          # gigabyte-sized reply for a bad length)
        cmd = bytes(u.mem_read(NC_GP, 4))
        op, rep = cmd[0], b""
        if op == 0x9F:
            rep = ident
        elif op == 0x0F and cmd[1] == 0xC0 and m.get("ecc"):
            rep = b"\x20"; m["ecc"] = 0
        elif op == 0x0F and cmd[1] == 0xC0:
            rep = bytes([status[min(m["st"], len(status) - 1)]]); m["st"] += 1
        elif op == 0x0F:
            rep = bytes([m["cfg"] if cmd[1] == 0xB0 else 0x5A])
        elif op == 0x1F and cmd[1] == 0xB0:
            m["cfg"] = cmd[2]
        elif op == 0x13:
            row = cmd[1] << 16 | cmd[2] << 8 | cmd[3]
            m["cache"] = pages.get(row, b"\xff" * size); m["ecc"] = row in ecc_rows
        elif op == 0x03:
            col = cmd[1] << 8 | cmd[2]
            rep = (m["cache"][col:col + inl]).ljust(inl, b"\xff")
        if rep:
            u.mem_write(NC_GP + outl, rep[:inl])
    return {NC_CTL: run}

def nor_model(ident):
    """Serial NOR controller at 0xA0140000: READ ID answers `ident`."""
    def run(box, val):
        if not val & 0x4:
            return
        u = box.uc
        outl, inl = struct.unpack("<II", bytes(u.mem_read(FC + 0x10, 8)))
        if bytes(u.mem_read(FC_GP, 1))[0] == 0x9F and outl + inl <= 0x400:
            u.mem_write(FC_GP + outl, ident[:inl])
    return {FC_CTL: run}

def batch9(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    U16 = lambda *v: struct.pack("<%dH" % len(v), *[x & 0xFFFF for x in v])
    STK = lambda w: STACK_TOP - 0x10000 <= w < STACK_TOP
    def rd32(box, a, k=1): return list(struct.unpack("<%dI" % k, bytes(box.uc.mem_read(a, 4 * k))))
    def stk(box, k): return rd32(box, box.uc.reg_read(UC_ARM_REG_SP), k)
    def blk(box, p, n):                   # a buffer argument: its content (a stack address is not logged)
        if STK(p) or 0x70000000 <= p <= 0x70008000 - n:
            return (0 if STK(p) else p, bytes(box.uc.mem_read(p, n)))
        return p
    V = {}
    F = 0x41000000
    CB = F                                                  # progress callback (stage, status, buf, len)
    def cb(box, args):
        args.append(box.r3); args[2] = blk(box, args[2], min(box.r3, 64)) if box.r3 < 0x10000 else args[2]; return 0
    # boot-device selection (ROM 0xFFF0A842) reads the device list at *0x70004678
    DEVLIST = 0x70007F00
    def sel_mem():
        return {0x70004678: U32(DEVLIST), 0x70004674: U32(R.getrandbits(16)),
                DEVLIST: bytes([1, 0]) + U16(R.getrandbits(16)) + bytes([8, 0]) + U16(R.getrandbits(16))
                         + bytes([9, 0]) + U16(R.getrandbits(16)) + bytes([10, 0, 0, 0])}
    # ---- SPI-NAND: pure helpers
    for v in edge + [0x12345678, 0x00FF00FF] + [R.getrandbits(32) for _ in range(30)]:
        check("snSwap", "snand_swap32", ROM_BASE + 0xEE4, True, [v], {}, 0)
        check("snCmdAddr", "snand_cmdAddr", ROM_BASE + 0xF02, True, [pick([3, 0x13, 0x1FF, R.getrandbits(32)]), v], {}, 0)
    for _ in range(200):
        check("snOnes", "snand_countOnes", ROM_BASE + 0x1202, True, [R.getrandbits(32), pick([0, 1, 8, 31, 32, 33, R.getrandbits(6)])], {}, 0)
    check("snHooks", "snand_hook", ROM_BASE + 0xE54, True, [R.getrandbits(32)], {}, 0, cmp_ret=False)
    check("snHooks", "snand_hookOn", ROM_BASE + 0xEBE, True, [R.getrandbits(32)], {}, 0, cmp_ret=False)
    check("snHooks", "snand_true", ROM_BASE + 0xEBA, True, [], {}, 0)
    for _ in range(10):
        t, d = R.getrandbits(32), pick([0, 1, 5, 1000])
        check("snDelay", "snand_delayUs", ROM_BASE + 0xED4, True, [d], {}, t, cmp_ret=False, tick=500, ticks=True, budget=200000)
        check("snDelay", "snand_delayMs", ROM_BASE + 0xEDC, True, [pick([0, 1, 2])], {}, t, cmp_ret=False, tick=5000, ticks=True, budget=200000)

    def dev_bytes(psz=None, ssz=None, bp=None, fdm=8, bmt=None, info=b""):
        d = bytearray(rb(0x2BC))
        if psz is not None:
            struct.pack_into("<HHH", d, 0x296, psz, ssz, bp)
            d[0x2A0] = fdm; d[0x2A1] = psz >> 9
            ps = {512: 9, 2048: 11, 4096: 12}.get(psz, 11)      # the record's copy (+0x254): page size,
            struct.pack_into("<HHHHHHH", d, 0x26E, psz, 3, ssz * max(1, psz // 512), bp,      # spare,
                             pick([8, 16, 1024]), ps, ps + {32: 5, 64: 6, 128: 7}.get(bp, 6))  # pages, blocks
        if bmt is None:                   # a random count and pointer would read anywhere
            bmt = pick([(0, 0, 0)] * 3 + [(R.randrange(1, 8), 0x70007100, bp or 64)])
        struct.pack_into("<III", d, 0, *bmt)
        if info:
            d[0x254:0x254 + len(info)] = info
        return bytes(d)
    def ctx(dev, at=SN_DEV):
        m = {SN_SLOT: U32(at), at: dev, 0x70007100: U32(*[R.randrange(16) for _ in range(8)])}
        m[NC_CTL] = U32(pick([2, 2, 2, 0x2 | (R.getrandbits(32) & ~3)]))
        m[NC_GP] = rb(0x200)
        return m
    # ---- geometry, remap table
    for _ in range(300):
        geom = 0x70007000
        m = ctx(dev_bytes()); m[geom] = U16(R.getrandbits(16), pick([512, 2048, 4096, R.getrandbits(16)]), R.getrandbits(16))
        m[geom + 8] = U16(pick([16, 26, 27, 28, 0, 64, R.getrandbits(16)]), pick([32, 64, R.getrandbits(16)]))
        check("snGeom", "snand_setGeometry", ROM_BASE + 0x11A8, True, [geom, geom + 8], m, 0, cmp_ret=False)
        check("snDevInit", "snand_devInit", ROM_BASE + 0xAA8, True, [SN_DEV], m, 0, cmp_ret=False)
        check("snBmt", "snand_clearBmt", ROM_BASE + 0xA22, True, [], m, 0, cmp_ret=False)
        check("snBmt", "snand_setBmt", ROM_BASE + 0xA04, True, [pick([0, 1, 0x7C, R.getrandbits(32)]), pick([0, 0x70007100])], m, 0, cmp_ret=False)
        unit = pick([32, 64, 128])
        m = ctx(dev_bytes(bmt=(pick([0, 0, 1, 5, 0x7C]), 0x70007100, unit))); m[0x70007100] = rb(0x200)
        check("snMapPage", "snand_mapPage", ROM_BASE + 0xA34, True, [pick([0, 1, unit - 1, unit, 4 * unit + 3, R.getrandbits(14), R.getrandbits(32)]), 0x70007300], m, 0)
    # ---- controller primitives (with the chip model)
    def ident_n(): return pick([b"\x00\xc8\x21", b"\xff\xef\xaa", b"\x00\x00\x00", b"\xff\xff\xff", b"\xc2\x20\x16", rb(3),
                                b"\x00\x00\xc8", b"\xff\xff\x01"])     # only the third byte differs
    for _ in range(150):
        model = nand_model(2048, 16, {}, [pick([0, 1, 0x20, 0x10])] * 2 + [0], ident_n(), pick([0, 0x10, 0xFF, R.getrandbits(8)]))
        m = ctx(dev_bytes())
        check("snCtrl", "snandc_setMode", ROM_BASE + 0xF18, True, [pick([0, 1, 2, R.getrandbits(32)])], m, 0, cmp_ret=False)
        check("snCtrl", "snandc_run", ROM_BASE + 0xF32, True, [], m, 0, cmp_ret=False)
        check("snCtrl", "snandc_stop", ROM_BASE + 0xF4A, True, [], m, 0, cmp_ret=False)
        check("snCmdWord", "snand_cmdWord", ROM_BASE + 0xF56, True, [R.getrandbits(32), pick([0, 1, 3, 4])], m, 0, cmp_ret=False, mmio_cb=model)
        out = 0x70007000; m[out] = rb(16)
        check("snCmd", "snand_cmd", ROM_BASE + 0xF74, True, [pick([0, 1, 2]), out, 0x70007100, pick([0, 1, 2, 4, 5, 9]), pick([0, 1, 3, 8])], m, 0, cmp_ret=False, mmio_cb=model)
        check("snReadId", "snand_readId", ROM_BASE + 0x14F4, True, [0x70007100], m, 0, cmp_ret=False, mmio_cb=model)
        check("snDetect", "snand_detect", ROM_BASE + 0x167C, True, [], m, 0, mmio_cb=model)
        t, tk = R.getrandbits(32), pick([100, 3000, 40000])        # 100: 30 us (782 ticks) takes 8 reads
        m[NC + 0x224] = U16(pick([0, 0, 0x1000, 0x123]))
        check("snReset", "snand_reset", ROM_BASE + 0x150E, True, [pick([0, 1, 2, 3, R.getrandbits(32)])], m, t, cmp_ret=False, mmio_cb=model, tick=tk, ticks=True, budget=200000)
        check("snReset", "snand_waitReady", ROM_BASE + 0x15D0, True, [R.getrandbits(32)], m, t, cmp_ret=False, mmio_cb=model, tick=tk, ticks=True, budget=200000)
        check("snEcc", "snand_setEcc", ROM_BASE + 0x15D4, True, [pick([0, 1, 2])], m, 0, cmp_ret=False, mmio_cb=model)
        m[0xA0010308] = rb(2); m[0xA0010230] = rb(2); m[0xA0020C80] = rb(4); m[0xA0020C90] = rb(4)
        check("snPinmux", "snand_pinmux", ROM_BASE + 0xE56, True, [pick([0, 1, 2])], m, 0, cmp_ret=False)
        check("snPower", "snand_powerOn", ROM_BASE + 0x1624, True, [1, 0x30C77FFF], m, t, cmp_ret=False, mmio_cb=model, tick=tk, ticks=True, budget=300000)
        check("snPower", "snand_powerOff", ROM_BASE + 0x1662, True, [], m, t, cmp_ret=False, mmio_cb=model, tick=tk, ticks=True, budget=300000)
        check("snPower", "snand_init", ROM_BASE + 0xAB8, True, [], m, t, mmio_cb=model, tick=tk, ticks=True, budget=300000)
        check("snPower", "snand_deinit", ROM_BASE + 0xAD6, True, [], m, t, mmio_cb=model, tick=tk, ticks=True, budget=300000)
    # ---- flash images
    def sects(psz): return max(1, psz // 512)
    def mkpage(psz, ssz, data=b"", marker=0xFF):
        sp = bytearray(rb(ssz * sects(psz)) if R.random() < 0.5 else b"\xff" * (ssz * sects(psz)))
        sp[0] = marker
        return bytes(data[:psz]).ljust(psz, b"\xff") + bytes(sp)
    def bad_marker(): return pick([0x00, 0x3F, 0x7E, 0x0F, 0xFE, 0x7F])   # < 7 bits: bad; 0xFE/0x7F: 7 bits, good
    def info_rec(psz, ssz, bp, nblocks, cycles=None):
        ps = {512: 9, 2048: 11, 4096: 12}.get(psz, 11)
        bs = ps + {32: 5, 64: 6, 128: 7}.get(bp, 6)
        r = (b"BOOTLOADER!\0" + rb(4) + b"NFIINFO\0" + U16(0, psz, cycles or pick([3, 3, 3, 4, 5, 6]))
             + U16(ssz * sects(psz), bp, nblocks, ps, bs) + rb(24))
        return r + rb(64)
    def damage(rec):
        r = bytearray(rec); k = pick(range(9))
        if k == 0: r[R.randrange(12)] ^= 1 << R.randrange(8)
        elif k == 1: r[16 + R.randrange(8)] ^= 1 << R.randrange(8)
        elif k == 2: struct.pack_into("<H", r, 26, pick([512, 2048, 4096, 1024, R.getrandbits(16)]))
        elif k == 3: struct.pack_into("<H", r, 28, pick([2, 3, 4, 5, 6, 7, R.getrandbits(16)]))
        elif k == 4: r[40 + R.randrange(24)] ^= 0xFF                  # inside the 64 summed bytes
        elif k == 5: r[64 + R.randrange(64)] ^= 0xFF                  # outside
        elif k == 6: r = bytearray(rb(128))
        elif k == 7: struct.pack_into("<H", r, 26, 4096)
        elif k == 8: struct.pack_into("<H", r, 26, 1024)
        return bytes(r)
    def info_page(psz, ssz, bp, nblocks, marker=0xFF, clean=False):
        base = info_rec(psz, ssz, bp, nblocks, 3 if clean else None)
        if clean:                                                     # a probe that succeeds (mostly)
            return mkpage(psz, ssz, b"".join([base] * 4) + rb(psz), marker)
        recs = [base] * 4
        for _ in range(pick([0, 0, 0, 1, 1, 2, 3, 4])):
            i = R.randrange(4); recs[i] = damage(recs[i])
        if R.random() < 0.15:                                         # two pairs
            other = info_rec(psz, ssz, bp, nblocks); recs[2] = recs[3] = other
        elif R.random() < 0.1:                                        # four good copies, no two alike (-1)
            recs = [r[:40] + rb(24) + r[64:] for r in recs]
        elif R.random() < 0.1:                                        # an odd page size in every copy:
            recs = [r[:26] + U16(1024) + r[28:] for r in recs]        # small errors in both geometries (0xA7)
        return mkpage(psz, ssz, b"".join(recs) + rb(psz), marker)
    def geometry():
        psz = pick([2048, 2048, 2048, 512, 4096])
        return psz, 16, pick([32, 64, 64])
    def nand(psz, ssz, pages, status=None, ident=None, cfg=None, ecc_rows=()):
        return nand_model(psz, ssz, pages, status or [pick([0, 0, 0, 1, 0x20, 0x10, 0x30])] + [pick([0, 0x20, 0x01])] * 2 + [0],
                          ident or pick([b"\x00\xc8\x21", b"\xff\xef\xaa"]), R.getrandbits(8) if cfg is None else cfg, ecc_rows)
    BUF = 0x70005000
    # ---- page reads
    for _ in range(400):
        psz, ssz, bp = geometry()
        pages = {}
        for row in pick([[0, 1, 5], [R.randrange(1 << 16)], [3, 64, 65]]):
            pages[row] = mkpage(psz, ssz, rb(psz), pick([0xFF, 0xFF, bad_marker()]))
        unit = bp
        bmt = pick([(0, 0, 0), (0, 0, 0), (4, 0x70007100, unit)])
        m = ctx(dev_bytes(psz, ssz, bp, bmt=bmt)); m[0x70007100] = U32(*[R.randrange(4) for _ in range(4)]); m[BUF] = rb(0x900)
        row = pick(list(pages) + [R.randrange(1 << 16)])
        nsect = pick([1, 1, 2, sects(psz), 0])
        col = pick([0, 0, 512, 1024, R.randrange(psz)]) if psz > 512 else 0
        sp = pick([0, 0x70007200])
        model = nand(psz, ssz, pages)
        check("snReadSect", "snand_readSectors", ROM_BASE + 0xFDC, True, [row, col, nsect, BUF, sp], m, R.getrandbits(32), mmio_cb=model, tick=pick([200, 40000]), ticks=True, budget=400000)
        m[SN_DEV + 0x29C] = U32(nsect)
        check("snReadSect", "snand_readCur", ROM_BASE + 0x115A, True, [row, col, BUF, sp], m, R.getrandbits(32), mmio_cb=model, tick=40000, budget=400000)
        pos = pick([0, 512 + ssz, 2 * (512 + ssz), R.randrange(psz + 64), 511 + ssz, 2 * (512 + ssz) - 1])
        check("snReadSect", "snand_readPage", ROM_BASE + 0x1178, True, [row, pos, nsect, BUF, sp, R.getrandbits(32), 1, 1], m, R.getrandbits(32), mmio_cb=model, tick=40000, budget=400000)
    # ---- bad-block check and multi-page read
    for _ in range(300):
        psz, ssz, bp = geometry()
        pages = {}
        nb = 6
        for b in range(nb):
            for p in (0, 1, bp - 3, bp - 1, 2, bp - 2):
                pages[b * bp + p] = mkpage(psz, ssz, rb(psz), pick([0xFF] * 6 + [bad_marker()]))
        m = ctx(dev_bytes(psz, ssz, bp)); m[BUF] = rb(0x1000)
        model = nand(psz, ssz, pages)
        check("snBad", "snand_isBadBlock", ROM_BASE + 0x121E, True, [pick(range(nb + 1))], m, R.getrandbits(32), mmio_cb=model, tick=40000, budget=600000)
        page = pick([0, 1, bp - 1, bp - 2, bp, 2 * bp - 1, 3 * bp + 5, R.randrange(nb * bp)])
        ln = pick([0, 1, 4, 180, 512, 513, psz, psz + 4, 2 * psz, 3 * psz + 700, R.randrange(4 * psz)])
        out = pick([BUF, BUF, BUF + 2, 0])
        m[0x70007300] = rb(8)
        check("snRead", "snand_read", ROM_BASE + 0x130C, True,
              [page, out, ln, pick([0, 1, 4, 5, R.getrandbits(4)]), pick([0x70007300, 0]), pick([0x70007304, 0])], m, R.getrandbits(32),
              mmio_cb=model, tick=40000, budget=3000000)
        end = pick([page + 1, page + bp, page + 3 * bp, nb * bp, R.randrange(8 * bp)])
        check("snNextBlock", "snand_nextBlock", ROM_BASE + 0xCC8, True, [page, end, 0x70007300], m, R.getrandbits(32), mmio_cb=model, tick=40000, budget=3000000)
    # ---- device record vote, probe, info
    for _ in range(400):
        psz, ssz, bp = geometry()
        nblocks = pick([0, 16, 32, 8])
        pages = {0: info_page(psz, ssz, bp, nblocks, pick([0xFF] * 4 + [bad_marker()]))}
        good = 0
        if R.random() < 0.4:                                          # bad blocks at the start
            good = pick([1, 2, 3])
            for b in range(good):
                pages[b * bp] = info_page(psz, ssz, bp, nblocks, bad_marker()) if b == 0 else mkpage(psz, ssz, rb(psz), bad_marker())
            pages[good * bp] = info_page(psz, ssz, bp, nblocks)
        if R.random() < 0.1:                                          # all blocks bad (small device)
            nblocks = 8
            for b in range(3): pages[b * bp] = mkpage(psz, ssz, rb(psz), 0)
        m = ctx(dev_bytes(psz, ssz, bp)); m[BUF] = rb(0x900)
        model = nand(psz, ssz, pages)
        check("snVote", "snand_voteInfo", ROM_BASE + 0x6D4, True, [pick([0, 0, good * bp, 1]), pick([0, 1]), BUF], m, R.getrandbits(32), mmio_cb=model, tick=40000, budget=600000)
        check("snProbe", "snand_probe", ROM_BASE + 0x906, True, [0x70007300, BUF], m, R.getrandbits(32), mmio_cb=model, tick=40000, budget=6000000)
        m[0x70007400] = info_rec(psz, ssz, bp, nblocks)
        if R.random() < 0.3: m[0x70007400] = damage(m[0x70007400])
        elif R.random() < 0.15:                                       # page size below 512: one sector
            r = bytearray(m[0x70007400]); struct.pack_into("<H", r, 26, pick([0, 256, 511]))
            struct.pack_into("<H", r, 30, pick([16, 32, 52, 54, 56])); m[0x70007400] = bytes(r)   # 1 or 2 sectors: known/unknown
        check("snSetInfo", "snand_setInfo", ROM_BASE + 0x14AE, True, [0x70007400], m, 0, cmp_ret=False)
        for k in range(4):
            m[0x70007500 + 20 + 20 * k] = (U32(pick([0x42424242] * 5 + [R.getrandbits(32)])) + bytes([pick([0, 9, 9, 10, 10, 1, R.getrandbits(8)])])
                                          + rb(11) + U32(pick([1, 1, 0, R.getrandbits(32)])))
        check("snLytType", "snand_brlytType", ROM_BASE + 0xAE0, True, [0x70007500, 0x70007300], m, 0)
    # ---- descriptor functions: header read, image lookup, load
    HDRV = 0x70007A00
    def find(box, args):                  # brom_imgFindFirst(img, type, &out): *out = HDRV
        if STK(args[2]) or 0x70000000 <= args[2] < 0x70007FFC: box.uc.mem_write(args[2], U32(V["hdr"]))
        args[0] = blk(box, args[0], 56); args[2] = 0 if STK(args[2]) else args[2]; return V["find"]
    def layout(box, args): args[1:] = [0, 0]; return V["layout"]
    IH = {ROM_BASE + 0x9A5A: ("findFirst", find), ROM_BASE + 0x9AF0: ("checkLayout", layout), CB: ("cb", cb)}
    def brlyt(end, types):
        b = bytearray(b"BRLYT\0" + rb(6) + U32(end) + rb(4))
        for t in types:
            b += U32(pick([0x42424242] * 6 + [R.getrandbits(32)])) + bytes([t]) + rb(3) + U32(R.getrandbits(32), R.getrandbits(32), pick([1, 1, 0]))
        return bytes(b).ljust(180, b"\0")
    for _ in range(300):
        psz, ssz, bp = pick([(2048, 16, 64)] * 4 + [geometry()])
        good = pick([0, 0, 0, 1])
        clean = R.random() < 0.8
        pages = {good * bp: info_page(psz, ssz, bp, 16, clean=clean)}
        if good: pages[0] = info_page(psz, ssz, bp, 16, bad_marker(), clean=clean)
        p0 = good * bp
        n_ent = pick([1, 2, 8])
        if R.random() < 0.7:                                          # one device type throughout
            t = pick([10, 10, 10, 9, 0]); types = [t] * n_ent
        else:
            types = [pick([0, 9, 10, 10, 1]) for _ in range(n_ent)]
        lyt = brlyt(pick([p0 + 2, p0 + 3, p0 + 4, p0 + 9, R.getrandbits(32)]), types)
        if R.random() < 0.1: lyt = b"BRLYX" + lyt[5:]
        pages[p0 + 1] = mkpage(psz, ssz, lyt.ljust(psz, b"\0"))
        cnt = pick([1, 4, 0x7C, 0, 0x7D, R.getrandbits(32)])
        bbt = (b"BRTTBL\0" if R.random() < 0.9 else b"BRTTBX\0") + rb(5) + U32(cnt) + U32(*[R.randrange(8) for _ in range(4)])
        pages[p0 + 2] = mkpage(psz, ssz, bbt.ljust(psz, b"\0"))
        pages[p0 + 3] = mkpage(psz, ssz, rb(psz), pick([0xFF, 0xFF, 0]))
        m = ctx(dev_bytes(psz, ssz, bp)); m.update(sel_mem()); m[0x70005000] = rb(0x804)
        model = nand(psz, ssz, pages, ident=pick([b"\x00\xc8\x21"] * 5 + [b"\x00\x00\x00", b"\x55\x55\x55"]),
                     status=[0], ecc_rows=pick([(), (), (), (p0 + 1,), (p0 + 2,), (p0 + 3,)]))
        check("snHeader", "snand_readHeader", ROM_BASE + 0xB32, True, [0x70005000, pick([CB | 1, CB | 1, 0])], m, R.getrandbits(32),
              hooks=IH, mmio_cb=model, tick=40000, budget=8000000)
    for _ in range(300):
        psz, ssz, bp = geometry()
        nb = 6
        pages = {}
        for b in range(nb):
            mk = pick([0xFF] * 5 + [bad_marker()])
            for p in range(bp):
                if p < 4 or p >= bp - 3: pages[b * bp + p] = mkpage(psz, ssz, rb(psz), mk if p in (0, 1, bp - 3, bp - 1) else 0xFF)
        V["hdr"], V["find"], V["layout"] = HDRV, pick([0, 0, 0, 0x8001]), pick([0, 0, 0xFE, 0x8008])
        start = pick([0, 1, bp, 2 * bp + 1, R.randrange(nb * bp)])
        part = 0x70007700
        m = ctx(dev_bytes(psz, ssz, bp)); m[HDRV] = rb(0x40); m[0x70006800] = rb(0x100)
        m[part] = U32(0x42424242) + bytes([9, 0]) + U16(1) + U32(start, pick([start + 1, start + bp, nb * bp, start + 3 * bp, 0]), 1)
        ln = pick([0, 4, 512, psz, psz + 100, 2 * psz, 3 * psz + 4])
        m[0x70007600] = U32(0x70006800, ln, part, 0, 0)
        model = nand(psz, ssz, pages)
        check("snFind", "snand_findImage", ROM_BASE + 0xD26, True, [R.randrange(8), 0x70007600], m, R.getrandbits(32), hooks=IH, mmio_cb=model, tick=40000, budget=3000000)
        check("snLoad", "snand_load", ROM_BASE + 0xD9C, True, [R.randrange(8), 0x70007600, pick([CB | 1, 0])], m, R.getrandbits(32), hooks=IH, mmio_cb=model, tick=40000, budget=8000000)

    # ---- serial NOR
    def nor_ctx():
        m = {FC_CTL: U32(pick([2, 2, 2, 0x2 | (R.getrandbits(32) & ~3)])), FC + 8: U32(pick([0x100, 0x100, 0, R.getrandbits(32)])),
             FC + 0x18: rb(4), FC_GP: rb(0x40), 0xA0510000: rb(4),
             0xA0010308: rb(2), 0xA0010318: rb(2), 0xA0010328: rb(2), 0xA0010230: rb(2), 0xA0020C80: rb(4), 0xA0020C90: rb(4),
             0x700040A8: rb(12)}
        return m
    def ident_f(): return pick([b"\xc8\x40\x16", b"\xef\x40\x17", b"\x00\x00\x00", b"\xff\xff\xff", rb(3)])
    for _ in range(200):
        m = nor_ctx(); model = nor_model(ident_f()); t, tk = R.getrandbits(32), pick([3000, 40000])
        check("sfCtrl", "sfnorc_setMode", ROM_BASE + 0x31E4, True, [pick([0, 1, 2])], m, t, cmp_ret=False, tick=tk, ticks=True, budget=200000)
        check("sfCtrl", "sfnorc_run", ROM_BASE + 0x3226, True, [], m, 0, cmp_ret=False)
        check("sfCtrl", "sfnorc_stop", ROM_BASE + 0x323E, True, [], m, 0, cmp_ret=False)
        check("sfCtrl", "sfnorc_kick", ROM_BASE + 0x3324, True, [], m, 0, cmp_ret=False)
        check("sfCtrl", "sfnorc_isIdle", ROM_BASE + 0x32DE, True, [], m, 0)
        check("sfCtrl", "sfnorc_miscBit0", ROM_BASE + 0x330A, True, [], m, 0)
        check("sfCtrl", "sfnorc_miscField", ROM_BASE + 0x331A, True, [], m, 0)
        out = 0x70007000; m[out] = rb(32)
        check("sfCmd", "sfnor_cmd", ROM_BASE + 0x324A, True, [pick([0, 1, 3]), out, 0x70007100, pick([0, 1, 2, 4, 5, 9]), pick([0, 1, 3, 8])], m, t, cmp_ret=False, mmio_cb=model, tick=tk, budget=200000)
        check("sfReadId", "sfnor_readId", ROM_BASE + 0x32F0, True, [0x70007100], m, t, cmp_ret=False, mmio_cb=model, tick=tk, budget=200000)
        check("sfDetect", "sfnor_detect", ROM_BASE + 0x310C, True, [], m, t, mmio_cb=model, tick=tk, budget=200000)
        lst = b""
        for _ in range(pick([0, 1, 3])):
            n = pick([0, 1, 4]); lst += bytes([pick([1, 3]), n]) + rb(n)
        m[0x70007200] = lst + bytes([pick([0, 2, 0xFF])])
        check("sfList", "sfnor_sendList", ROM_BASE + 0x32B2, True, [pick([0x70007200, 0x70007200, 0])], m, t, cmp_ret=False, mmio_cb=model, tick=tk, budget=400000)
        check("sfList", "sfnor_sendListAlias", ROM_BASE + 0x32EE, True, [0x70007200], m, t, cmp_ret=False, mmio_cb=model, tick=tk, budget=400000)
        check("sfPins", "sfnor_pinSave", ROM_BASE + 0x3144, True, [], m, 0, cmp_ret=False)
        check("sfPins", "sfnor_pinRestore", ROM_BASE + 0x3196, True, [], m, 0, cmp_ret=False)
        check("sfMap", "sfnor_map", ROM_BASE + 0x2F68, True, [pick([0, 1, R.getrandbits(32)])], m, 0, cmp_ret=False)
        check("sfMap", "sfnor_mapOn", ROM_BASE + 0x3134, True, [], m, 0, cmp_ret=False)
        check("sfMap", "sfnor_mapOff", ROM_BASE + 0x313C, True, [], m, 0, cmp_ret=False)
        check("sfMap", "brom_flashMapOn", ROM_BASE + 0x812C, True, [], m, 0, cmp_ret=False)
        check("sfMap", "brom_flashMapOff", ROM_BASE + 0x8138, True, [], m, 0, cmp_ret=False)
        check("sfPower", "sfnor_waitIdle", ROM_BASE + 0x30CC, True, [], m, t, tick=tk, ticks=True, budget=200000)
        check("sfPower", "sfnor_powerOn", ROM_BASE + 0x30AC, True, [], m, t, cmp_ret=False, tick=tk, ticks=True, budget=200000)
        check("sfPower", "sfnor_powerOff", ROM_BASE + 0x30FC, True, [], m, t, tick=tk, ticks=True, budget=200000)
        check("sfPower", "sfnor_init", ROM_BASE + 0x2F44, True, [], m, t, tick=tk, ticks=True, budget=200000)
        check("sfPower", "sfnor_deinit", ROM_BASE + 0x2F4E, True, [], m, t, tick=tk, ticks=True, budget=200000)
    for _ in range(400):
        m = nor_ctx(); m.update(sel_mem()); model = nor_model(pick([b"\xc8\x40\x16"] * 6 + [b"\x00\x00\x00", b"\xff\x12\x34"]))
        step = pick([0x200, 0x400, 0x1000, 0x1FF, 0, 0x3000, 0x5000])
        flash = bytearray(rb(0x10000))
        tag = pick([b"SF_BOOT\0", b"SF_BOOT\0", b"SF_BOOT\0", b"SF_BOOX\0"])
        flash[0:20] = tag + rb(8) + U32(step)
        if step < 0x5400:
            lyt = brlyt(pick([3 * step, 3 * step + 1, 3 * step + 0x200, 0, R.getrandbits(32)]), [9])
            if R.random() < 0.1: lyt = b"BRLYX" + lyt[5:]
            flash[step:step + 180] = lyt
        m[0] = bytes(flash); m[0x70005000] = rb(0x804)
        check("sfHeader", "sfnor_readHeader", ROM_BASE + 0x2F7A, True, [0x70005000, pick([CB | 1, CB | 1, 0])], m, R.getrandbits(32),
              hooks=IH, mmio_cb=model, tick=40000, budget=1000000)
        V["hdr"], V["find"], V["layout"] = HDRV, pick([0, 0, 0, 0x8001]), pick([0, 0, 0xFE, 0x8008])
        part = 0x70007700
        m[HDRV] = rb(0x40); m[0x70006800] = rb(0x400)
        m[part] = U32(0x42424242) + bytes([1, 0]) + U16(1) + U32(pick([0, 0x200, 0x1234, R.randrange(0xF000)]), 0, 1)
        m[0x70007600] = U32(0x70006800, pick([0, 1, 4, 0x100, 0x3FF, 0x400]), part, 0, 0)
        check("sfFind", "sfnor_findImage", ROM_BASE + 0x303C, True, [R.randrange(8), 0x70007600], m, 0, hooks=IH)
        check("sfLoad", "sfnor_load", ROM_BASE + 0x3068, True, [R.randrange(8), 0x70007600, pick([CB | 1, 0])], m, 0, hooks=IH, budget=200000)


# ---------------------------------------------------------------------------
# Batch 10: SD boot device (descriptor type 9) on the controller at 0xA0270000
# (src/br_sd_flash_msdc.c, 0xFFF016D0 .. 0xFFF02F43).
# ---------------------------------------------------------------------------
MS = 0xA0270000
MS_CTX, MS_REQ, MS_BUF, MS_EXT = 0x70004C38, 0x70004098, 0x70004A38, 0x70007000

def sd_model(card):
    """SD card behind the controller at 0xA0270000.  card: if8 = CMD8 answer (None: timeout); ocr = the
    ACMD41 answers in turn (the last repeats); cid, csd = 4 words; rca; r1 = card status of the R1
    answers (CMD55 adds APP_CMD); scr = 2 words; sw = 16 words (CMD6 status); hc = block addresses;
    sectors = {n: 512 bytes} (others hold a pattern); multi = sectors a CMD18 sends; fail = {k: (what, v)}
    for the k-th command: "cmdsta" / "datsta" / "resp" (RESP0) = v, or "words" = only v data words;
    busy = SDC_STA reads that show busy_bits first; sta15 = MSDC_STA reads with bit 15 (busy) first,
    sta15_per = the same again after every command;
    fifo_stuck = the FIFO reset (MSDC_CFG bit 1) never ends.  Reads of MSDC_DAT pop the FIFO."""
    cache = {}
    def sector(n):
        if n in card["sectors"]: return card["sectors"][n]
        if n not in cache: cache[n] = bytes((n * 29 + i * 7 + (i >> 5)) & 0xFF for i in range(512))
        return cache[n]
    def st(box):
        return box.__dict__.setdefault("sd", {"k": 0, "app": False, "words": [], "sect": 0, "left": 0, "pos": 0,
                                              "ocr": 0, "busy": card.get("busy", 0), "sta15": card.get("sta15", 0)})
    def w32(u, a, v): u.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))
    def cmd(box, val):
        m = st(box); u = box.uc
        arg = struct.unpack("<I", bytes(u.mem_read(MS + 0x28, 4)))[0]
        idx, app = val & 0x3F, m["app"]; m["app"] = False
        k = m["k"]; m["k"] += 1
        r1 = card["r1"]; resp = [r1, 0, 0, 0]; cmdsta, datsta = 1, 0
        words, sect, left = [], 0, 0
        if idx == 0: resp[0] = 0
        elif idx == 8 and not app:
            if card["if8"] is None: cmdsta = 2
            else: resp[0] = card["if8"]
        elif idx == 55: resp[0] = r1 | 0x20; m["app"] = True
        elif idx == 41 and app: resp[0] = card["ocr"][min(m["ocr"], len(card["ocr"]) - 1)]; m["ocr"] += 1
        elif idx == 2: resp = list(card["cid"])
        elif idx == 3: resp[0] = card["rca"] << 16 | (r1 & 0xFFFF)
        elif idx == 9: resp = list(card["csd"])
        elif idx == 51 and app: words, datsta = list(card["scr"]), 1
        elif idx == 6 and not app: words, datsta = list(card["sw"]), 1
        elif idx in (17, 18): sect, left, datsta = (arg if card["hc"] else arg >> 9), (1 if idx == 17 else card["multi"]), 1
        m.pop("limit", None)
        what, v = card["fail"].get(k, (None, 0))
        if what == "cmdsta": cmdsta = v
        elif what == "datsta": datsta = v
        elif what == "resp": resp[0] = v
        elif what == "words": m["limit"] = v
        for i in range(4): w32(u, MS + 0x30 + 4 * i, resp[i])
        w32(u, MS + 0x40, cmdsta); w32(u, MS + 0x44, datsta)
        m["words"], m["sect"], m["left"], m["pos"] = words, sect, left, 0
        if "sta15_per" in card: m["sta15"] = card["sta15_per"]
    def has(m):
        return (m.get("limit", 1) > 0) and (bool(m["words"]) or m["left"] > 0)
    def pop(box):                                       # MSDC_DAT
        m = st(box)
        if not has(m): return None
        if "limit" in m: m["limit"] -= 1
        if m["words"]: return m["words"].pop(0)
        w = struct.unpack_from("<I", sector(m["sect"]), m["pos"])[0]; m["pos"] += 4
        if m["pos"] == 512: m["pos"] = 0; m["sect"] += 1; m["left"] -= 1
        return w
    def sta(box):                                       # MSDC_STA: bit 2 data waiting, bit 15 busy
        m = st(box); v = 4 if has(m) else 0
        if m["sta15"] > 0: m["sta15"] -= 1; v |= 0x8000
        return v
    def sdc_sta(box):                                   # SDC_STA: bits 0, 1, 4 busy
        m = st(box)
        if m["busy"] > 0: m["busy"] -= 1; return card.get("busy_bits", 0x13)
        return 0
    def cfg_rd(box):                                    # MSDC_CFG: the FIFO reset ends at once
        v = struct.unpack("<I", bytes(box.uc.mem_read(MS, 4)))[0]
        return v if card.get("fifo_stuck") else v & ~2
    def cfg_wr(box, val):
        if val & 2: m = st(box); m["words"], m["left"] = [], 0
    return {MS + 0x24: cmd, MS: cfg_wr, "read": {MS + 0x10: pop, MS + 0x04: sta, MS + 0x2C: sdc_sta, MS: cfg_rd}}

def batch10(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    STK = lambda w: STACK_TOP - 0x10000 <= w < STACK_TOP
    def blk(box, p, n):                   # a buffer argument: its content (a stack address is not logged)
        if STK(p) or 0x70000000 <= p <= 0x70008000 - n:
            return (0 if STK(p) else p, bytes(box.uc.mem_read(p, n)))
        return p
    V = {}
    F = 0x41000000
    CB, DL = F, F + 0x40
    def cb(box, args):                    # progress callback (stage, status, buf, len)
        args.append(box.r3); args[2] = blk(box, args[2], min(box.r3, 64)) if box.r3 < 0x10000 else args[2]; return 0
    def dly(box, args): args[1:] = [0, 0]; return 0       # ctx->delay(ms): r1/r2 are scratch
    HD = {DL: ("delay", dly)}
    DMS = s["bl_delayMs"]                 # ctx->delay = bl_delayMs: the C copy's address -> the ROM's
    def to_rom(box):
        v = struct.unpack("<I", bytes(box.uc.mem_read(MS_CTX + 0xC8, 4)))[0]
        if v & ~1 == DMS[0]: box.uc.mem_write(MS_CTX + 0xC8, U32(ROM_BASE + 0xAC04))   # ARM code in the ROM
    HDRV = 0x70007A00
    def find(box, args):                  # brom_imgFindFirst(img, type, &out): *out = HDRV
        if STK(args[2]) or 0x70000000 <= args[2] < 0x70007FFC: box.uc.mem_write(args[2], U32(V["hdr"]))
        args[0] = blk(box, args[0], 56); args[2] = 0 if STK(args[2]) else args[2]; return V["find"]
    def layout(box, args): args[1:] = [0, 0]; return V["layout"]
    IH = {ROM_BASE + 0x9A5A: ("findFirst", find), ROM_BASE + 0x9AF0: ("checkLayout", layout), CB: ("cb", cb)}
    DEVLIST = 0x70007F00
    def sel_mem():
        return {0x70004678: U32(DEVLIST), 0x70004674: U32(R.getrandbits(16)),
                DEVLIST: bytes([1, 0]) + U32(R.getrandbits(16))[:2] + bytes([8, 0]) + U32(R.getrandbits(16))[:2]
                         + bytes([9, 0]) + U32(R.getrandbits(16))[:2] + bytes([10, 0, 0, 0])}
    def ctx_bytes(flags=None):
        c = bytearray(rb(0x308))
        struct.pack_into("<I", c, 0x44, pick([0x20, 0x22, 0x24, 0x26, 0x2E, 0x8020, 0, 0x4, R.getrandbits(16)]) if flags is None else flags)
        c[0x3C] = pick([0, 1, 2, 2, R.getrandbits(8)]); c[0x48] = pick([1, 5, 6, 6, R.getrandbits(8)])
        c[0x91] = pick([0, 1, 1, 2]); c[0x67] = pick([0, 1]); c[0xAE] = pick([5, 1, 4, R.getrandbits(8)])
        c[0x24] = pick([2, 2, 1]); c[0x2C] = pick([1, 1, 0]); c[0xB1] = pick([0, 0, 0, 1])
        c[0xB8] = pick([0, 1, 1, 2]); c[0xB2] = pick([0, 0, 1, 3])
        struct.pack_into("<I", c, 0x08, pick([26000, 98300, R.getrandbits(17) + 1, 0, 30002, 60004]))   # 30002/60004: 15001 kHz
        struct.pack_into("<4I", c, 0x14, *[pick([97000, 91000, 73000, 60600, R.getrandbits(17), 0, 1, 50000, 100000]) for _ in range(4)])
        struct.pack_into("<I", c, 0x60, pick([0, 512, 1024, R.getrandbits(12)]))
        struct.pack_into("<I", c, 0x94, MS_EXT)                           # ext_csd: never a random pointer
        struct.pack_into("<III", c, 0xC8, DL | 1, MS_BUF, 512)            # delay, buf, buf_len
        struct.pack_into("<I", c, 0xE0, pick([49150, 49150, R.getrandbits(17)]))
        return bytes(c)
    def regs():
        return {MS: rb(0x90), 0xA01C0020: rb(4), 0xA0010100: rb(0x10), 0xA0010200: rb(0x40), 0xA0010300: rb(0x30),
                0xA0020C80: rb(4), 0xA0020C90: rb(4)}
    def world(flags=None):
        m = regs(); m[MS_CTX] = ctx_bytes(flags); m[MS_EXT] = rb(0x100); m[MS_BUF] = rb(0x200)
        return m
    def sw_words(ok=True):
        b = bytearray(rb(64))
        if ok:
            b[0] = pick([0, 0, 1]); b[1] = pick([0x64, 0x64, 0])
            b[13] = pick([0x03, 0x03, 0x01, 0x02]); b[16] = pick([0x01, 0x01, 0x0F, 0x00, 0x11])
        return list(struct.unpack("<16I", bytes(b)))
    def make_card(hc=None, fail=None, sectors=None):
        ver = pick(["v2", "v2", "v2", "v1", "bad"])
        hc = (R.random() < 0.5 if ver == "v2" else False) if hc is None else hc
        ready = 0x80FF8000 | (0x40000000 if hc else 0)
        ocr = [pick([0x00FF8000, 0x00FF8000, 0x40FF8000])] * pick([0, 1, 2, 3]) + [ready]
        if R.random() < 0.05: ocr = [pick([0, 0x80000000])]           # no voltage window
        scr0 = pick([0x0502, 0x0102, 0x0500, 0x0402, R.getrandbits(16)]) | R.getrandbits(16) << 16
        return {"if8": {"v2": 0x1AA, "v1": None, "bad": pick([0x1AB, 0x0AA, 0])}[ver], "ocr": ocr,
                "cid": [R.getrandbits(32) for _ in range(4)], "csd": [R.getrandbits(32) for _ in range(4)],
                "rca": pick([R.getrandbits(16), 0x1234, 0]), "r1": pick([0x900, 0x900, 0x900, 0x920, 0xB00, 0x700, 0x800]),
                "scr": [scr0, R.getrandbits(32)], "sw": sw_words(R.random() < 0.9), "hc": hc,
                "sectors": sectors or {}, "multi": pick([1, 2, 4, 64]), "fail": fail if fail is not None else {},
                "busy": pick([0, 0, 0, 1, 3, 0, 0, 0, 1, 3, 450]), "sta15": pick([0, 0, 0, 2, 5]), "busy_bits": pick([0x13, 0x01, 0x10, 0x02]),
                "fifo_stuck": R.random() < 0.05}
    def faults(n_cmds=24, p=0.5):
        f = {}
        while R.random() < p:
            f[R.randrange(n_cmds)] = pick([("cmdsta", pick([2, 4, 0])), ("datsta", pick([2, 4, 0x10, 0, 0x3FC])),
                                           ("resp", pick([0x80000000, 0x02000900, 0x00010900, 0x900, 0])), ("words", pick([0, 1, 5]))])
        return f
    def U16(*v): return struct.pack("<%dH" % len(v), *[x & 0xFFFF for x in v])
    # ---- pure helpers, register set-up
    for _ in range(300):
        m = world()
        check("msPure", "msdc_checkR1", ROM_BASE + 0x1CD8, True, [MS_CTX], m, 0)
        check("msPure", "msdc_isPresent", ROM_BASE + 0x1CF0, True, [MS_CTX], m, 0)
        check("msPure", "msdc_clockOk", ROM_BASE + 0x1FAE, True, [MS_CTX, pick([0, 240, 25000, 26000, 49150, 50000, 52000, 98300, R.getrandbits(17)])], m, 0)
        mask = pick([0xFFF, 0x18, 0xFF00, 1, 0x80000000, R.getrandbits(32) | 1 << R.randrange(32)])
        check("msPure", "msdc_setField", ROM_BASE + 0x1E72, True, [0x70007100, R.getrandbits(32) & pick([0xFF, 0xFFFFFFFF]), mask], {**m, 0x70007100: rb(4)}, 0, cmp_ret=False)
        m[0x70007100] = rb(64)
        check("msPure", "msdc_parseScr", ROM_BASE + 0x22F4, True, [MS_CTX, 0x70007100], m, 0, cmp_ret=False)
        check("msPure", "msdc_parseCid", ROM_BASE + 0x29DE, True, [MS_CTX, 0x70007100], m, 0, cmp_ret=False)
        check("msPure", "msdc_parseCsd", ROM_BASE + 0x27B2, True, [MS_CTX, 0x70007100], m, 0, cmp_ret=False)
        check("msBits", "msdc_getBits", ROM_BASE + 0x274C, True, [0x70007200, 0x70007100, pick([0, 1, 7, 8, 21, 48, 62, 112, 126, R.randrange(120)]),
              pick([0, 1, 2, 3, 4, 7, 8, 9, 12, 16, 22, 24, 32])], {**m, 0x70007200: rb(8)}, 0, cmp_ret=False)
        check("msPins", "msdc_cardInitHook", ROM_BASE + 0x2532, True, [], m, 0, cmp_ret=False)
        check("msPins", "msdc_ioDefault", ROM_BASE + 0x2534, True, [], m, 0, cmp_ret=False)
        check("msPins", "msdc_powerPin", ROM_BASE + 0x24CC, True, [pick([0, 1, R.getrandbits(32)])], m, 0, cmp_ret=False)
        check("msPins", "msdc_pinmux", ROM_BASE + 0x24E8, True, [], m, 0, cmp_ret=False)
        check("msPins", "msdc_pinsOn", ROM_BASE + 0x1C18, True, [MS_CTX], m, 0, cmp_ret=False)
        check("msPins", "msdc_pinsOff", ROM_BASE + 0x1C66, True, [MS_CTX], m, 0, cmp_ret=False)
        check("msPins", "msdc_hwInit", ROM_BASE + 0x253E, True, [MS_CTX], m, 0, cmp_ret=False)
        check("msPins", "brom_efuseSdOpCondMode", ROM_BASE + 0xA96A, True, [], m, 0)
        src = struct.unpack_from("<I", m[MS_CTX], 8)[0]           # src // 0x3FC: only the last divider (0xFF) fits
        check("msClock", "msdc_setClock", ROM_BASE + 0x25D0, True, [MS_CTX, pick([240, 7500, 15000, 25000, 0, 1, 13000, R.getrandbits(17), src // 0x3FC])], m, 0, budget=200000)
        check("msClock", "msdc_resetFifo", ROM_BASE + 0x215C, True, [MS_CTX], m, 0, cmp_ret=False, hooks=HD)
    # ---- status waits (static status registers; delay stubbed)
    for _ in range(300):
        m = world()
        m[MS + 0x40] = U16(pick([0, 1, 2, 4, 6, 7, R.getrandbits(16)])); m[MS + 0x44] = U16(pick([0, 1, 2, 4, 0x200, 0x3FC, 3, R.getrandbits(16)]))
        m[MS + 0x2C] = U16(pick([0, 0, 1, 2, 0x10, 0x13, R.getrandbits(16)])); m[MS + 0x30] = U32(pick([0, 0x900, 0x10000, 0x2000000, R.getrandbits(32)]))
        check("msWait", "msdc_waitData", ROM_BASE + 0x1CF4, True, [MS_CTX], m, 0, hooks=HD, budget=200000)
        check("msWait", "msdc_waitCmd", ROM_BASE + 0x1D5E, True, [MS_CTX], m, 0, hooks=HD, budget=200000)
        check("msWait", "msdc_waitDataBusy", ROM_BASE + 0x2018, True, [MS_CTX], m, 0, hooks=HD, budget=200000)
        check("msWait", "msdc_sendCmd", ROM_BASE + 0x1DC6, True, [MS_CTX, pick([0x438C, 0x438C, 0x891, 0, R.getrandbits(16)]), R.getrandbits(32)], m, 0, hooks=HD, budget=200000)
    # ---- commands with the card model
    for _ in range(500):
        card = make_card(fail=faults(6, 0.3))
        model = sd_model(card)
        m = world()
        m[0x70007100] = rb(64)
        rca = pick([R.getrandbits(16), 0])
        check("msCmd", "msdc_sendCmd", ROM_BASE + 0x1DC6, True, [MS_CTX, pick([0, 0x88, 0x438C, 0x8D, 0xB7]), R.getrandbits(32)], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_getStatus", ROM_BASE + 0x1FF6, True, [MS_CTX, rca, 0x70007100], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_appCmd", ROM_BASE + 0x2326, True, [MS_CTX, rca], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_setBlkLen", ROM_BASE + 0x22A4, True, [MS_CTX, pick([8, 512, 0x800, 0x801, 64, R.getrandbits(13)])], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_select", ROM_BASE + 0x2724, True, [MS_CTX, rca], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_goIdle", ROM_BASE + 0x2D64, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_ifCond", ROM_BASE + 0x2D7A, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_checkStatus", ROM_BASE + 0x2478, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_setCardDetect", ROM_BASE + 0x268C, True, [MS_CTX, pick([0, 1])], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_setBusWidth", ROM_BASE + 0x26BC, True, [MS_CTX, pick([0, 2, 2, 1, 3])], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_readCid", ROM_BASE + 0x2A3A, True, [MS_CTX, 0x70007100], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_readRca", ROM_BASE + 0x29B0, True, [MS_CTX, 0x70007100], m, 0, hooks=HD, mmio_cb=model, budget=400000)
        check("msCmd", "msdc_readCsd", ROM_BASE + 0x297E, True, [MS_CTX, rca, 0x70007100], m, 0, hooks=HD, mmio_cb=model, budget=400000)
    # ---- data transfers
    for _ in range(500):
        card = make_card(fail=faults(6, 0.4))
        model = sd_model(card)
        m = world(); m[0x70005000] = rb(0x1000); m[0x70007100] = rb(64)
        nblk = pick([1, 1, 1, 2, 3, 0])
        check("msData", "msdc_readBlocks", ROM_BASE + 0x2186, True, [MS_CTX, pick([0, 1, 6, 0xC00, R.getrandbits(20)]), pick([0x70005000, 0x70005001, 0x70005000, 0]), nblk],
              m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msData", "msdc_stopTrans", ROM_BASE + 0x209C, True, [MS_CTX, pick([0, 1])], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msData", "msdc_readScr", ROM_BASE + 0x2354, True, [MS_CTX, 0x70007100], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msData", "msdc_switchFunc", ROM_BASE + 0x1E96, True, [MS_CTX, pick([0x00FFFFF1, 0x80FFFFF1]), 0x70007100], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msData", "msdc_sdHighSpeed", ROM_BASE + 0x1F3A, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
    # ---- card start-up
    for _ in range(500):
        card = make_card(fail=faults(24, 0.3))
        model = sd_model(card)
        m = world(); m[MS_REQ] = U32(R.getrandbits(32), 0x70005000, R.getrandbits(12), pick([0, 1, 1, 2]))
        check("msOcr", "msdc_opCondHcs", ROM_BASE + 0x2A70, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msOcr", "msdc_opCondFixed", ROM_BASE + 0x2BDA, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msOcr", "msdc_opCond", ROM_BASE + 0x2D48, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msOcr", "msdc_identify", ROM_BASE + 0x2DB6, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msSetup", "msdc_cardSetup", ROM_BASE + 0x2DD4, True, [MS_CTX, MS_REQ], m, 0, hooks=HD, mmio_cb=model, budget=4000000)
        check("msSetup", "msdc_cardInit", ROM_BASE + 0x1A18, True, [MS_CTX, DL | 1, pick([2000, R.getrandbits(32)]), MS_REQ], m, 0, hooks=HD, mmio_cb=model, budget=4000000)
        check("msSetup", "msdc_cardOff", ROM_BASE + 0x1B08, True, [MS_CTX, DL | 1], m, 0, hooks=HD, mmio_cb=model, budget=400000)
    for _ in range(120):                  # MSDC_STA busy: first loop, second loop, or never ready in time
        card = make_card(fail={})
        k = pick([0, 1, 2])
        if k == 0: card["sta15"] = 600
        elif k == 1: card["sta15"], card["sta15_per"] = 0, 600
        else: card["sta15"], card["sta15_per"], card["ocr"] = 0, pick([0x100, 0x200]), [pick([0x00FF8000, 0x40FF8000])]
        model = sd_model(card)
        m = world()
        check("msOcr", "msdc_opCondHcs", ROM_BASE + 0x2A70, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
        check("msOcr", "msdc_opCondFixed", ROM_BASE + 0x2BDA, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=3000000)
    for _ in range(60):                   # CMD12: data line busy too long; card never ready for data
        card = make_card(fail={})
        if R.random() < 0.5: card["busy"], card["busy_bits"] = 450, 0x10
        else: card["r1"] = pick([0x800, 0x0, 0xA00])
        model = sd_model(card)
        m = world()
        check("msData", "msdc_stopTrans", ROM_BASE + 0x209C, True, [MS_CTX, pick([0, 1])], m, 0, hooks=HD, mmio_cb=model, budget=8000000)
    # ---- clock tuning and its checks
    for _ in range(300):
        card = make_card(fail=faults(40, 0.3))
        model = sd_model(card)
        m = world()
        check("msTune", "msdc_testRead", ROM_BASE + 0x23FE, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=4000000)
        check("msTune", "msdc_verifyClock", ROM_BASE + 0x248A, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=4000000)
        check("msTune", "msdc_tune", ROM_BASE + 0x1B20, True, [MS_CTX], m, 0, hooks=HD, mmio_cb=model, budget=8000000)
    # ---- reads (aligned: straight; unaligned: through ctx->buf)
    for _ in range(400):
        card = make_card(fail=faults(12, 0.3))
        model = sd_model(card)
        m = world(pick([0x20, 0x22, 0x22, 0x26]))
        addr = pick([0, 512, 0x1000, 0x80000, 3, 0x1FF, 0x201, 0x80010, R.getrandbits(20)])
        ln = pick([0, 20, 56, 180, 512, 1024, 1536, 513, 700, 2000])
        m[MS_REQ] = U32(addr, 0x70005000, ln, pick([0, 1, 1, 2])); m[0x70005000] = rb(0x900)
        check("msRead", "msdc_read", ROM_BASE + 0x1A46, True, [MS_CTX, MS_REQ, DL | 1, pick([2000, R.getrandbits(32)])], m, 0, hooks=HD, mmio_cb=model, budget=6000000)
    # ---- descriptor functions: init, header, image lookup, load, deinit
    def brlyt(end):
        b = bytearray(b"BRLYT\0" + rb(6) + U32(end) + rb(4))
        b += U32(0x42424242) + bytes([9]) + rb(3) + U32(R.getrandbits(32), R.getrandbits(32), 1)
        return bytes(b).ljust(512, b"\0")
    for _ in range(400):
        level = pick([0, 0, 1, 3])
        base = level << 19
        step = pick([0x200, 0x400, 0x1000, 0x1FF, 0, 0x3000, 0x201])
        tag = pick([b"MSDC_BOOT\0", b"MSDC_BOOT\0", b"MSDC_BOOT\0", b"MSDC_BOOX\0"])
        sectors = {base >> 9: (tag + rb(6) + U32(step)).ljust(512, b"\0")}
        if step % 512 == 0 and step:
            lyt = brlyt(pick([base + 3 * step, base + 3 * step + 1, base + 4 * step, 0, R.getrandbits(32)]))
            if R.random() < 0.1: lyt = b"BRLYX" + lyt[5:]
            sectors[(base + step) >> 9] = lyt
        card = make_card(fail=faults(pick([12, 40]), 0.5), sectors=sectors)
        model = sd_model(card)
        m = world(); m.update(sel_mem())
        m[0x70004094] = bytes([pick([0, 0, 1, 2])]); m[0x70004668] = U32(level)
        m[MS_REQ] = U32(R.getrandbits(32), 0x70005000, R.getrandbits(12), pick([0, 1]))
        t = R.getrandbits(32)
        check("msDesc", "msdc_init", ROM_BASE + 0x16D0, True, [], m, t, hooks=IH, mmio_cb=model, tick=40000, post=to_rom, canon=[MS_REQ + 4], budget=8000000)
        check("msDesc", "msdc_deinit", ROM_BASE + 0x1752, True, [], m, t, hooks=IH, mmio_cb=model, tick=40000, post=to_rom, canon=[MS_REQ + 4], budget=400000)
        m[0x70005000] = rb(0x804)
        check("msHeader", "msdc_readHeader", ROM_BASE + 0x178C, True, [0x70005000, pick([CB | 1, CB | 1, 0])], m, t, hooks=IH, mmio_cb=model, tick=40000, post=to_rom, canon=[MS_REQ + 4], budget=8000000)
        V["hdr"], V["find"], V["layout"] = HDRV, pick([0, 0, 0, 0x8001]), pick([0, 0, 0xFE, 0x8008])
        part = 0x70007700
        m[HDRV] = rb(0x40); m[0x70006800] = rb(0x800)
        m[part] = U32(0x42424242) + bytes([9, 0]) + U16(1) + U32(pick([0, 512, 0x1000, 0x1234, R.randrange(0x10000)]), 0, 1)
        m[0x70007600] = U32(0x70006800, pick([0, 4, 56, 512, 1024, 1536, 700]), part, 0, 0)
        check("msFind", "msdc_findImage", ROM_BASE + 0x18EC, True, [R.randrange(8), 0x70007600], m, t, hooks=IH, mmio_cb=model, tick=40000, post=to_rom, canon=[MS_REQ + 4], budget=6000000)
        check("msLoad", "msdc_load", ROM_BASE + 0x1964, True, [R.randrange(8), 0x70007600, pick([CB | 1, 0])], m, t, hooks=IH, mmio_cb=model, tick=40000, post=to_rom, canon=[MS_REQ + 4], budget=8000000)


# ---------------------------------------------------------------------------
# Batch 11: boot-device dispatch, image records and load, image checks, boot
# levels, UART host check and small leftovers (0xFFF09880 .. 0xFFF0AA2F).
# ---------------------------------------------------------------------------
def batch11(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    U16 = lambda *v: struct.pack("<%dH" % len(v), *[x & 0xFFFF for x in v])
    STK = lambda w: STACK_TOP - 0x10000 <= w < STACK_TOP
    SRAM_OK = lambda a, n: 0x70000000 <= a and a + n <= 0x70008000
    def rd32(box, a, k=1): return list(struct.unpack("<%dI" % k, bytes(box.uc.mem_read(a, 4 * k))))
    def stk(box, k): return rd32(box, box.uc.reg_read(UC_ARM_REG_SP), k)
    def wr32(box, a, v):
        if SRAM_OK(a, 4) or STK(a): box.uc.mem_write(a, U32(v))
    V = {}
    def nxt(box, name):                   # i-th call of `name` returns V[name][i] (last one repeats)
        v = V[name]; i = sum(1 for e in box.log if e[0] == name); return v[min(i, len(v) - 1)]
    def ret(name, n=3, extra=0):          # plain stub: logs its n register arguments and `extra` stack words
        def f(box, args):                 # (stack addresses as 0) and returns the next V[name]
            args[:] = (args + [box.r3])[:n] + stk(box, extra)
            args[:] = [0 if STK(a) else a for a in args]; return nxt(box, name)
        return f
    F = 0x41000000
    HB, RECS, ENTS, STATE, LEVEL, SEL = 0x70002040, 0x70002848, 0x7000225C, 0x700064D4, 0x70004668, 0x70004674
    DEVLIST, DESC, OUTP = 0x70007F00, 0x70007E00, 0x70007C00
    rets = lambda: [pick([0, 0, 0, 0, 1, 3, 0xFE, 0xFF, 0x100, 0x1006, 0x8001, R.getrandbits(32)]) for _ in range(4)]
    TS = {ROM_BASE + 0x5EC: ("tsMark", ret("tsMark", 2)), ROM_BASE + 0x61C: ("tsInfo", ret("tsInfo", 4))}
    V["tsMark"] = V["tsInfo"] = [0]
    def regs():                           # configuration bits read by the code under test
        return {0xA01C0020: rb(4), 0xA01C0060: rb(4), 0xA01C0120: rb(4), 0xA01C0130: rb(4), 0xA01C0140: rb(8),
                0xA0110000: rb(4), 0x700043B8: rb(4)}
    def devlist(types=None):
        types = types or [pick([1, 8, 9, 1, 8, 9, 0, 5, 12]) for _ in range(R.randrange(0, 4))]
        return b"".join(bytes([t, R.getrandbits(8)]) + U16(R.getrandbits(16)) for t in types) + bytes([10, 0, 0, 0])

    # ---- small helpers: configuration bits, UART host check
    for _ in range(40):
        m = regs()
        check("bdevMask", "brom_efuseDisSdBoot", ROM_BASE + 0xA960, True, [], m, 0)
        check("bdevMask", "brom_efuseDisSpiNandBoot", ROM_BASE + 0xA974, True, [], m, 0)
        check("bdevMask", "brom_efuse120Bit0", ROM_BASE + 0xA97E, True, [], m, 0)
        check("bdevMask", "brom_efuseRead140", ROM_BASE + 0xA9B8, True, [0x70007000], m, 0, cmp_ret=False)
        check("bdevMask", "brom_bdevMask", ROM_BASE + 0xA904, True, [], m, 0)
        check("bdevMask", "brom_bdevList", ROM_BASE + 0xA932, True, [], m, 0)
        m[SEL] = rb(8)
        check("bdevMask", "brom_bdevSetupMask", ROM_BASE + 0xA81C, True, [], m, 0, cmp_ret=False)
    for _ in range(300):                  # host bytes: the start command, noise, partial commands
        cmd = [0xA0, 0x0A, 0x50, 0x05]
        stream = []
        for _ in range(R.randrange(0, 4)):
            stream += pick([cmd, cmd[:R.randrange(1, 4)], [R.getrandbits(8)], [0xA0, 0xA0, 0x0A], cmd])
        gaps = [pick([0, 0, 1, 3, 40, 400]) for _ in stream]
        def host(stream=stream, gaps=gaps):   # per-box state: each side gets the same host
            def S(box):
                if not hasattr(box, "host"): box.host = {"i": 0, "wait": gaps[0] if gaps else 0}
                return box.host
            def lsr(box):
                st = S(box)
                if st["i"] < len(stream) and st["wait"] > 0: st["wait"] -= 1
                return 0x60 | (1 if st["i"] < len(stream) and st["wait"] == 0 else 0)
            def rbr(box):
                st = S(box)
                if st["i"] >= len(stream): return 0
                v = stream[st["i"]]; st["i"] += 1
                st["wait"] = gaps[st["i"]] if st["i"] < len(gaps) else 0
                return v
            return {"read": {0xA0080014: lsr, 0xA0080000: rbr}}
        check("uartHost", "bl_uartWaitHost", ROM_BASE + 0x9880, True, [], {}, R.getrandbits(32),
              hooks=TS, mmio_cb=host(), tick=pick([40000, 200000, 1000000]), ticks=True, budget=400000)   # 150 ms = 3.9M ticks

    # ---- GFH: nth section, area check
    def fsec(box, args):                  # brom_imgFindSection(img, 0, type, out, index): *out = V["sec"]
        wr32(box, box.r3, V["sec"]); args += [0 if STK(box.r3) else box.r3] + stk(box, 1); return nxt(box, "findSec")
    for _ in range(100):
        V["sec"], V["findSec"] = R.getrandbits(32), rets()
        out = pick([0, OUTP, OUTP])
        check("imgFindNth", "brom_imgFindNth", ROM_BASE + 0x9A6C, True,
              [R.getrandbits(32), R.getrandbits(8), out, R.randrange(4)], {OUTP: rb(4)}, 0,
              hooks={ROM_BASE + 0x99D0: ("findSec", fsec)})
    for _ in range(600):
        img, sec = 0x70007000, 0x70007100
        room = pick([0, 0x100, 0x1000, 0x80000, R.getrandbits(32)])
        used, extra = pick([0, 0x10, room // 2, room, R.getrandbits(32)]), pick([0, 0, 0x20, room // 3, R.getrandbits(32)])
        left = (room - used - extra) & 0xFFFFFFFF
        off = pick([0, 1, left // 2, left, left - 1, R.getrandbits(32)]) & 0xFFFFFFFF
        ln = pick([0, 1, left // 2, (left - off) & 0xFFFFFFFF, (left - off - 1) & 0xFFFFFFFF, R.getrandbits(32)])
        m = {img: rb(0x20) + U32(room) + rb(4) + U32(used, extra) + rb(8),
             sec: rb(8) + bytes([pick([0, 0, 1, 7]), pick([0, 0, 1])]) + rb(2) + U32(off, ln)}
        check("imgArea", "brom_imgCheckArea", ROM_BASE + 0x9B68, True, [pick([img] * 8 + [0]), pick([sec] * 8 + [0])], m, 0)

    # ---- records, layout scan, state reset, device lookup and selection
    def entries():
        b = b""
        for _ in range(8):
            magic = pick([0x42424242] * 3 + [0, R.getrandbits(32)])
            b += U32(magic) + bytes([pick([9, 10]), 0]) + U16(pick([1, 1, 3, 9, 10, 0, 2, R.getrandbits(16)])) \
                 + U32(R.getrandbits(32), R.getrandbits(32), pick([1, 1, 0, 3, R.getrandbits(32)]))
        return b
    def recs():
        return b"".join(U32(R.getrandbits(32), R.getrandbits(32), ENTS + 20 * i) + bytes([i, pick([0, 0, 1, 2, 3, 4])])
                        + U16(pick([0, 0xFF, 0x1006, R.getrandbits(16)]), pick([0, 0, R.getrandbits(16)]), 0) for i in range(8))
    def st_mem(rp=None):
        m = {STATE: rb(0xC4), HB: rb(0x8F4)}
        st = bytearray(m[STATE])
        for o in (0x94, 0xAC, 0xC0):
            struct.pack_into("<I", st, o, pick([0, 0, 0, RECS + 20 * R.randrange(8)]) if rp is None else rp)
        st[4] = pick([10, 10, 1, 8, 9]); m[STATE] = bytes(st)
        return m
    for _ in range(300):
        m = st_mem(); m[ENTS] = entries(); m[RECS] = recs()
        check("bdevScan", "brom_bdevScanLayout", ROM_BASE + 0x9E2A, True, [], m, 0)
        check("bdevReset", "brom_bdevResetRecords", ROM_BASE + 0xA728, True, [], m, 0, cmp_ret=False)
        check("bdevReset", "brom_bdevResetState", ROM_BASE + 0xA762, True, [], m, 0, cmp_ret=False)
    for _ in range(60):
        m = st_mem(); m.update(regs()); m[SEL] = rb(8); m[LEVEL] = U32(R.getrandbits(32), pick([0, 1, 2, 3, 4, R.getrandbits(32)]))
        check("bdevReset", "brom_bdevInit", ROM_BASE + 0x9CCA, True, [], m, 0, cmp_ret=False)
        check("bdevReset", "brom_bdevMaxLevel", ROM_BASE + 0x9CA8, True, [], m, 0, cmp_ret=False)
    for k in list(range(16)) + [R.getrandbits(32) for _ in range(10)]:
        check("bdevSel", "brom_bdevFind", ROM_BASE + 0x9EC6, True, [k], {}, 0)
        check("bdevSel", "brom_bdevCountKind", ROM_BASE + 0x9CF0, True, [k, pick([0, OUTP])], {OUTP: rb(4)}, 0, cmp_ret=False)
    for _ in range(200):
        m = {SEL: U16(R.getrandbits(16), R.getrandbits(16)) + U32(DEVLIST), DEVLIST: devlist(), 0x7000408C: rb(4)}
        check("bdevSel", "brom_bdevSelect", ROM_BASE + 0xA842, True, [pick([1, 8, 9, 10, 0, 5, R.getrandbits(32)])], m, 0, cmp_ret=False)
        check("bdevSel", "brom_bdevAllowed", ROM_BASE + 0xA82E, True, [R.randrange(32)], m, 0)
    for v in (0, 0x70007000, R.getrandbits(32)):
        check("bdevSel", "brom_bdevSetCtx", ROM_BASE + 0xAA24, True, [v], {}, 0, cmp_ret=False)
    check("bdevSel", "brom_bdevInitHook", ROM_BASE + 0xA788, True, [], {}, 0, cmp_ret=False)
    check("bdevSel", "brom_bdevMaskHook", ROM_BASE + 0xA86E, True, [], {}, 0, cmp_ret=False)
    check("bdevSel", "brom_secBootHook", ROM_BASE + 0xAA20, True, [], {}, 0, cmp_ret=False)

    # ---- load of one record: lookup, RC data, range checks, load
    FIND, LOAD, LCB = F + 0x10, F + 0x20, F + 0x30
    def find(box, args):                  # dev->find_image(idx, rec): fills in the load address and length
        wr32(box, args[1], V["addr"]); wr32(box, args[1] + 4, V["len"]); args[:] = args[:2]; return nxt(box, "find")
    def addrange(box, args): args[:] = rd32(box, args[0], 5); return 0
    LH = dict(TS)
    LH.update({FIND: ("find", find), LOAD: ("load", ret("load")), ROM_BASE + 0x5E1C: ("rcLocked", ret("rcLocked", 0)),
               ROM_BASE + 0x5E5E: ("rcLen", ret("rcLen", 1)), ROM_BASE + 0x8234: ("range", ret("range")),
               ROM_BASE + 0x9D2E: ("imgRange", ret("imgRange", 2)), ROM_BASE + 0x9D04: ("addRange", addrange)})
    def desc_bytes(**kw):                 # SRAM descriptor: type, init, deinit, map, header, find, load, min_level
        f = dict(type=pick([1, 8, 9, 7]), init=F + 0x90 | 1, deinit=F + 0x50 | 1, map=pick([0, F + 0x40 | 1]),
                 hdr=F + 0xA0 | 1, find=FIND | 1, load=LOAD | 1, level=pick([0, 0, 1, 3, R.getrandbits(32)]))
        f.update(kw)
        return bytes([f["type"]]) + rb(3) + U32(f["init"], f["deinit"], f["map"], f["hdr"], f["find"], f["load"], f["level"])
    for _ in range(500):
        idx = R.randrange(8)
        V["addr"], V["len"] = pick([0x70003640, 0x10000000, R.getrandbits(32)]), pick([0, 0x100, R.getrandbits(32)])
        V["find"], V["load"], V["rcLen"], V["imgRange"] = rets(), rets(), rets(), rets()
        V["rcLocked"] = [pick([0, 0, 1])]
        V["range"] = [pick([1, 1, 1, 3, 0, 0x100]), pick([3, 3, 3, 1, 0x100])]
        m = {ENTS: entries(), RECS: recs(), DESC: desc_bytes(), 0x70004540: rb(4)}
        check("bdevLoadRec", "brom_bdevLoadRec", ROM_BASE + 0x9D4C, True, [idx, RECS + 20 * idx, DESC, pick([0, LCB | 1])], m, 0, hooks=LH)

    # ---- open a device: kept device (SRAM descriptor) or the ROM table (driver entry points stubbed)
    def seq(): return [pick([0, 0, 0, 0x1006, 0xFF, 0x4801, 1]) for _ in range(R.randrange(4))] + [pick([0, 0, 0xFF, 0x4801, 1])]
    DRV = {}
    for a, n in ((0x30AC, "power"), (0x2F4E, "deinit"), (0x2F7A, "hdr"),   # serial NOR (map 0x2F68 runs: register 0xA0510000)
                 (0xAB8, "init"), (0x1662, "power"), (0xB32, "hdr"),                         # SPI-NAND
                 (0x16D0, "init"), (0x1752, "deinit"), (0x178C, "hdr")):                     # SD
        DRV[ROM_BASE + a] = (n, ret(n, 1 if n in ("map",) else 2 if n == "hdr" else 0))
    for a, n in ((0x90, "init"), (0x50, "deinit"), (0x40, "map"), (0xA0, "hdr")):
        DRV[F + a] = (n, ret(n, 1 if n == "map" else 2 if n == "hdr" else 0))
    OH = dict(TS); OH.update(DRV)
    for _ in range(600):
        for k in ("init", "deinit", "hdr", "power", "map"): V[k] = seq()
        m = st_mem(); m.update(regs())
        st = bytearray(m[STATE])
        struct.pack_into("<I", st, 0, pick([0, 0, 0, DESC])); st[4] = pick([10, 10, 1, 8, 9, 7])
        m[STATE] = bytes(st)
        m[DESC] = desc_bytes(); m[0x70004540] = rb(4)
        m[LEVEL] = U32(pick([0, 0, 1, 2, 3, 4]), pick([0, 3, 4]))
        m[SEL] = U16(pick([0x302, 0xFFFF, R.getrandbits(16)]), 0) + U32(DEVLIST); m[DEVLIST] = devlist()
        m[OUTP] = rb(8)
        check("bdevOpen", "brom_bdevOpen", ROM_BASE + 0x9EE4, True, [OUTP, OUTP + 4], m, 0, hooks=OH, budget=400000)

    # ---- load loop: open, layout, every record, deinit
    def opn(box, args):                   # brom_bdevOpen(&dev, &load_cb)
        r = nxt(box, "open")
        if r < 0xFF: wr32(box, args[0], V["dev"]); wr32(box, args[1], V["lcb"])
        args[:] = [0 if STK(a) else a for a in args[:2]]; return r
    def scan(box, args):                  # brom_bdevScanLayout(): marks the records it found
        for i, sv in enumerate(V["states"]): box.uc.mem_write(RECS + 20 * i + 13, bytes([sv]))
        args[:] = []; return nxt(box, "scan")
    def lrec(box, args):                  # brom_bdevLoadRec(idx, rec, dev, cb): also sets the record's status
        r = nxt(box, "loadRec"); box.uc.mem_write(args[1] + 14, U16(r)); args.append(box.r3); return r
    AH = {ROM_BASE + 0x9EE4: ("open", opn), ROM_BASE + 0x9E2A: ("scan", scan), ROM_BASE + 0x9D4C: ("loadRec", lrec),
          F + 0x40: ("map", ret("map", 1)), F + 0x50: ("deinit", ret("deinit", 0))}
    for _ in range(400):
        V["open"] = [pick([0, 0, 0, 0xFF, 0x1005, 0x4801])]   # never 0x1006: brom_bdevOpen cannot return it (gcc knows)
        V["scan"] = [pick([0, 0, 0x1013, 0x1008])]
        V["loadRec"] = [pick([0, 0, 0, 0x1006, 0x1023, 0x100D, 0xFF]) for _ in range(9)] + [0]
        V["states"] = [pick([0, 0, 1, 1]) for _ in range(8)]
        V["dev"], V["lcb"] = DESC, pick([0, LCB | 1])
        V["deinit"], V["map"] = rets(), [0]
        m = st_mem(); m[DESC] = desc_bytes(); m[ENTS] = entries(); m[0x70004540] = rb(4)
        check("bdevLoadAll", "brom_bdevLoadAll", ROM_BASE + 0xA078, True, [], m, 0, hooks=AH, budget=400000)

    # ---- image checks: key, signature type, sections
    SBC = {ROM_BASE + 0x4ED4: ("sbc", ret("sbc", 0)), ROM_BASE + 0x4F40: ("keyA", ret("keyA", 0)),
           ROM_BASE + 0x4F94: ("wrapB", ret("wrapB", 2))}
    FI, S3 = 0x70007000, 0x70007100
    for _ in range(300):
        V["sbc"], V["keyA"], V["wrapB"] = [pick([0, 1, 1])], [R.getrandbits(32)], rets()
        m = {0x70004544: bytes([pick([2, 2, 0, 1, 3])]), OUTP: rb(8), FI: rb(0x40)}
        check("imgKey", "brom_imgPickKey", ROM_BASE + 0xA168, True, [R.getrandbits(32), pick([0, S3, S3]), OUTP, OUTP + 4], m, 0, hooks=SBC)
        fi = bytearray(rb(0x40)); fi[0x1B] = pick([0, 1, 2, 3, 4, R.getrandbits(8)])
        check("imgKey", "brom_imgCheckSigType", ROM_BASE + 0xA1B0, True, [pick([1, 3, 3, 9, 10, 0]), FI], {FI: bytes(fi)}, 0, hooks=SBC)
    def ffirst(box, args):                # brom_imgFindFirst(img, type, &out): *out = V["sec"][type]
        ty = args[1] & 0xFF; wr32(box, args[2], V["sec"].get(ty, 0))
        args[2] = 0 if STK(args[2]) else args[2]; return V["ff"].get(ty, 0x8001)
    SH = dict(SBC); SH.update({ROM_BASE + 0x9A5A: ("findFirst", ffirst), ROM_BASE + 0x9AF0: ("layout", ret("layout", 1))})
    IMGA = 0x70006000
    for _ in range(500):
        V["sbc"], V["layout"] = [pick([0, 1, 1])], [pick([0, 0, 0, 0x8008])]
        V["sec"] = {0: FI, 2: 0x70007200, 7: 0x70007300, 8: 0x70007400, 3: S3}
        V["ff"] = {k: pick([0, 0, 0, 0x8001]) for k in (0, 2, 7, 8, 3)}
        kind = pick([1, 1, 3, 9, 10, 2])
        idx = R.randrange(8)
        m = {ENTS: entries(), RECS: recs(), OUTP: rb(24)}
        e = bytearray(m[ENTS]); struct.pack_into("<H", e, 20 * idx + 6, kind); m[ENTS] = bytes(e)
        r = bytearray(m[RECS]); struct.pack_into("<I", r, 20 * idx, IMGA); m[RECS] = bytes(r)
        fi = bytearray(rb(0x40)); struct.pack_into("<H", fi, 0x18, pick([kind, kind, kind, 1, 3])); m[FI] = bytes(fi)
        check("imgSections", "brom_imgSections", ROM_BASE + 0xA1DE, True,
              [RECS + 20 * idx, OUTP, OUTP + 4, OUTP + 8, OUTP + 12, OUTP + 16], m, 0, hooks=SH)

    # ---- check of one record
    def secs(box, args):                  # brom_imgSections(rec, &fi, &s2, &s7, &s8, &s3)
        outs = [args[1], args[2], box.r3] + stk(box, 2)
        for p, v in zip(outs, V["secs"]): wr32(box, p, v)
        args[:] = [args[0]]; return nxt(box, "sections")
    def imgv(box, args):                  # brom_imgVerify(h, work, &req, opt): the request's words
        args[:] = args[:2] + rd32(box, args[2], 4) + [box.r3]; return nxt(box, "verify")
    VH = dict(TS); VH.update(SBC)
    VH.update({ROM_BASE + 0xA1DE: ("sections", secs), ROM_BASE + 0x6234: ("s6234", ret("s6234")),
               ROM_BASE + 0x6C44: ("verify", imgv), ROM_BASE + 0xA78A: ("clockUp", ret("clockUp", 0))})
    for _ in range(500):
        V["secs"] = [FI, pick([0, 0x70007200]), pick([0, 0x70007300]), pick([0, 0x70007400]), pick([0, S3])]
        V["sections"], V["s6234"], V["verify"] = [pick([0, 0, 0, 0x100F])], [pick([0, 0, 0, 0x7004])], [pick([0, 0, 0x7001, R.getrandbits(32)])]
        V["sbc"], V["keyA"], V["wrapB"], V["clockUp"] = [pick([0, 1, 1])], [R.getrandbits(32)], [pick([0, 0, 0x8001])], [0]
        idx = R.randrange(8)
        m = {ENTS: entries(), RECS: recs(), FI: rb(0x40), 0x70006554: rb(0x30), 0x70004540: rb(4),
             0x70004544: bytes([pick([2, 0, 1])])}
        fi = bytearray(m[FI]); fi[0x1B] = pick([1, 2, 3, 3]); struct.pack_into("<I", fi, 0x30, pick([0, 0x100])); m[FI] = bytes(fi)
        check("imgVerifyRec", "brom_imgVerifyRec", ROM_BASE + 0xA298, True, [idx, RECS + 20 * idx], m, 0, hooks=VH)

    # ---- function table entries 0 / 3 / 7, clock up and down
    FT = 0x70004060
    def ftab():
        return U32(F + 0x60 | 1, 0, 0, F + 0x80 | 1, 0, 0, 0, F + 0x70 | 1)
    CH = {F + 0x60: ("ft0", ret("ft0", 0)), F + 0x80: ("ft3", ret("ft3", 0)), F + 0x70: ("ft7", ret("ft7", 3)),
          ROM_BASE + 0x488: ("uartReinit", ret("uartReinit", 1))}
    V["ft0"] = V["ft7"] = [0]
    check("clock", "brom_ftabCall0", ROM_BASE + 0xA3A6, True, [], {FT: ftab()}, 0, hooks=CH, cmp_ret=False)
    for _ in range(200):
        V["ft3"], V["uartReinit"] = [pick([0, 0, 1, R.getrandbits(32)])], rets()
        m = regs(); m[FT] = ftab()
        check("clock", "brom_clockUp", ROM_BASE + 0xA78A, True, [], m, 0, hooks=CH, cmp_ret=False)
        check("clock", "brom_clockDown", ROM_BASE + 0xA7B2, True, [], m, 0, hooks=CH, cmp_ret=False)

    # ---- check of everything loaded
    def vrec(box, args):                  # brom_imgVerifyRec(idx, rec): state 4 and the status
        r = nxt(box, "verifyRec"); box.uc.mem_write(args[1] + 13, bytes([4]) + U16(r)); args[:] = args[:2]; return r
    AV = dict(CH)
    AV.update({ROM_BASE + 0x5D34: ("s5D34", ret("s5D34", 0)), ROM_BASE + 0x5E1C: ("rcLocked", ret("rcLocked", 0)),
               ROM_BASE + 0xA78A: ("clockUp", ret("clockUp", 0)), ROM_BASE + 0xA7B2: ("clockDown", ret("clockDown", 0)),
               ROM_BASE + 0x5FDC: ("rcLoad", ret("rcLoad", 2)), ROM_BASE + 0x61A8: ("s61A8", ret("s61A8", 0)),
               ROM_BASE + 0x5178: ("cert", ret("cert", 1)), ROM_BASE + 0x55E6: ("agbd", ret("agbd", 1)),
               ROM_BASE + 0xA298: ("verifyRec", vrec)})
    for _ in range(500):
        for k in ("s5D34", "rcLoad", "s61A8", "cert", "agbd"): V[k] = [pick([0, 0, 0, 0x1234, 0xFF, R.getrandbits(32)])]
        V["rcLocked"], V["clockUp"], V["clockDown"] = [pick([0, 1])], [0], [0]
        V["verifyRec"] = [pick([0, 0, 0, 0x7027, 0x100C]) for _ in range(8)]
        m = regs(); m[FT] = ftab(); m[ENTS] = entries(); m[RECS] = recs(); m[0x70004540] = rb(4)
        m[0x700051C8] = pick([U32(0x3B6C243C, 0x0F843E0A)] * 2 + [rb(8)]) + pick([U32(0x51E85825, 0x97588CC0)] * 2 + [rb(8)]) + rb(4)
        bi = bytearray(rb(0x30))
        struct.pack_into("<6I", bi, 0x14, pick([0, RECS + 20 * R.randrange(8)]), 0x70007400, 0x70007500, 0x70007600,
                         0x70007700, R.getrandbits(32))
        m[0x70006554] = bytes(bi); m[HB + 0x8A8] = rb(4)
        check("imgVerifyAll", "brom_imgVerifyAll", ROM_BASE + 0xA3B2, True, [], m, 0, hooks=AV, budget=400000)

    # ---- boot levels, the load loop, boot mode from the image
    def bimg(m, rich=True):               # boot image block: descriptors are records, the rest SRAM blocks
        bi = bytearray(rb(0x30))
        struct.pack_into("<5I", bi, 0x14, pick([0, RECS + 20 * R.randrange(8)]), pick([0, 0x70007400]), pick([0, 0x70007500]),
                         pick([0, 0x70007600, 0x70007600]), pick([0, 0x70007700, 0x70007700]))
        struct.pack_into("<I", bi, 0x2C, pick([0, RECS + 20 * R.randrange(8)]))
        m[0x70006554] = bytes(bi); m[RECS] = recs()
        for a in (0x70007400, 0x70007500, 0x70007600, 0x70007700): m[a] = rb(0x60)
        r7 = bytearray(m[0x70007600]); r7[0x53] = pick([ord("R"), ord("R"), 0]); r7[0x54] = pick([ord("U"), ord("U"), 1])
        m[0x70007600] = bytes(r7)
        r8 = bytearray(m[0x70007700]); struct.pack_into("<I", r8, 0x2C, pick([0xC975E033, 0, R.getrandbits(32)])); m[0x70007700] = bytes(r8)
    for _ in range(400):
        m = regs(); bimg(m)
        m[LEVEL] = U32(pick([0, 1, 2, 3, 4, 0xFFFFFFFF]), pick([0, 1, 3, 4]))
        m[0x7000467C] = U16(pick([0, 1, 2, 3, 0x4003, 0xC003, R.getrandbits(16)]))
        check("bootLevel", "brom_bootNextLevel", ROM_BASE + 0xA57E, True, [], m, 0)
        check("bootLevel", "brom_bootModeFromImage", ROM_BASE + 0xA878, True, [], m, 0)
    LI = {ROM_BASE + 0xA078: ("loadAll", ret("loadAll", 0)), ROM_BASE + 0x1B2: ("mpu1B2", ret("mpu1B2", 0)),
          ROM_BASE + 0xA3B2: ("verifyAll", ret("verifyAll", 0)), ROM_BASE + 0xA57E: ("nextLevel", ret("nextLevel", 0))}
    V["mpu1B2"] = [0]
    for _ in range(300):
        n = R.randrange(1, 5)
        V["loadAll"] = [pick([0, 0, 0x1005, 0x1012]) for _ in range(n)]
        V["verifyAll"] = [pick([0, 0, 0x1017, 0x1007]) for _ in range(n)]
        V["nextLevel"] = [1] * (n - 1) + [pick([0, 1])] + [0]
        check("bootLevel", "brom_bootLoadImage", ROM_BASE + 0xA5C8, True, [], {HB + 0x8A8: rb(4)}, 0, hooks=LI)


# ---------------------------------------------------------------------------
# Batch 12: security-area leftovers: boot set-up and ME ID, the patch image
# (kind 9), RC record and section-2 checks, configuration / control bits.
# ---------------------------------------------------------------------------
def batch12(check, R, edge, s):
    rb = lambda n: bytes(R.getrandbits(8) for _ in range(n))
    pick = R.choice
    U16 = lambda *v: struct.pack("<%dH" % len(v), *[x & 0xFFFF for x in v])
    STK = lambda w: STACK_TOP - 0x10000 <= w < STACK_TOP
    SRAM_OK = lambda a, n: 0x70000000 <= a and a + n <= 0x70008000
    def rd32(box, a, k=1): return list(struct.unpack("<%dI" % k, bytes(box.uc.mem_read(a, 4 * k))))
    def stk(box, k): return rd32(box, box.uc.reg_read(UC_ARM_REG_SP), k)
    def wr32(box, a, v):
        if SRAM_OK(a, 4) or STK(a): box.uc.mem_write(a, U32(v))
    V = {}
    def nxt(box, name):
        v = V[name]; i = sum(1 for e in box.log if e[0] == name); return v[min(i, len(v) - 1)]
    def ret(name, n=3, extra=0):
        def f(box, args):
            args[:] = (args + [box.r3])[:n] + stk(box, extra)
            args[:] = [0 if STK(a) else a for a in args]; return nxt(box, name)
        return f
    # reconstructed code address -> the ROM one (function pointers stored by the code under test)
    rev = {v[0]: k for k, v in s.items() if CODE_BASE <= v[0] < CODE_BASE + 0x10000}
    romof = {n: a for a, n in NAMES.items()}
    def to_rom(v):
        n = rev.get(v & ~1)
        return (romof[n] | (v & 1)) if n in romof else v
    F = 0x41000000
    TS = {ROM_BASE + 0x5EC: ("tsMark", ret("tsMark", 2)), ROM_BASE + 0x61C: ("tsInfo", ret("tsInfo", 4))}
    V["tsMark"] = V["tsInfo"] = [0]
    rets = lambda: [pick([0, 0, 0, 0, 1, 0xF2, 0xFE, 0xFF, 0x100, 0x7001, 0x8001, R.getrandbits(32)]) for _ in range(4)]
    def regs():
        return {0xA01C0060: rb(4), 0xA01C0130: rb(4), 0xA0110000: rb(0x90), 0x700043B8: rb(4), 0x70004544: rb(4)}

    # ---- configuration / control bits, seed registers, reboot flag, size checks
    for _ in range(80):
        m = regs()
        for name, a in (("brom_scBromCmdDis", ROM_BASE + 0x660C), ("brom_scJtagDis", ROM_BASE + 0x6660),
                        ("brom_scClockBoostDis", ROM_BASE + 0x6676), ("brom_secJtagDis", ROM_BASE + 0x657C),
                        ("brom_secJtagSwConGet", ROM_BASE + 0x6590), ("brom_rebootFlag", ROM_BASE + 0x63BC)):
            check("secBits12", name, a, a not in FARM, [], m, 0)
        for name, a in (("brom_secCtlBit6", ROM_BASE + 0x654A), ("brom_secSetSeed", ROM_BASE + 0x6558),
                        ("brom_secJtagSwConOff", ROM_BASE + 0x64C0), ("brom_rebootCancel", ROM_BASE + 0x63A6),
                        ("brom_secNull2", ROM_BASE + 0x500A)):
            check("secBits12", name, a, a not in FARM, [], m, 0, cmp_ret=False)
        check("secBits12", "brom_secSramSum", ROM_BASE + 0x500C, True, [], m, 0)
        m[0x70004544] = bytes([pick([0, 1, 2, 3, 4, 0xFF])]) + rb(3)
        check("secBits12", "brom_secEngineSetup", ROM_BASE + 0x4EBC, True, [], m, 0, cmp_ret=False)
        m[0x70004214] = U32(pick([0, 0, 0x70007800])); m[0x70007800] = rb(0x40) + U32(R.getrandbits(32) & ~pick([0, 8]))
        check("secBits12", "brom_secSbcOff", ROM_BASE + 0x4F2A, True, [], m, 0)
        out = pick([0, 0x70007E00])
        check("secBits12", "brom_secNeedAll", ROM_BASE + 0x6754, True, [out], {0x70007E00: rb(4)}, 0)
    FT = 0x70004060
    for _ in range(20):
        V["ft7"] = [R.getrandbits(32)]
        a = [R.getrandbits(32) for _ in range(3)]
        check("secBits12", "brom_ftabCall7", ROM_BASE + 0x6476, True, a, {FT: U32(0, 0, 0, 0, 0, 0, 0, F + 0x70 | 1)}, 0,
              hooks={F + 0x70: ("ft7", ret("ft7", 3))}, cmp_ret=False)

    # ---- ME ID and the boot set-up
    def wrapc(box, args):                 # brom_hwDecryptLadder(buf, 16, c, d, e, f, g): writes V["id"] to buf
        if V["wrapc"][0] < 0xFF: box.uc.mem_write(args[0], V["id"])
        args[:] = args + [box.r3] + stk(box, 3); return V["wrapc"][0]
    MH = {ROM_BASE + 0x4FB2: ("wrapc", wrapc)}
    def logst(): return {0x70004514: rb(0x30), 0x70004540: rb(4)}
    for _ in range(150):
        V["wrapc"], V["id"] = [pick([0, 0, 1, 0xFE, 0xFF, 0x7001, R.getrandbits(32)])], rb(16)
        m = logst(); m[0x70004230] = rb(0x70); m[0x70004548] = rb(16)
        check("meId", "brom_meIdDerive", ROM_BASE + 0x5014, True, [0x70004548], m, 0, hooks=MH)
    def argi(box, args):                  # brom_secArgInit(arg, buf, len, a3, a4): callbacks mapped to ROM addresses
        args[:] = args + [to_rom(box.r3), to_rom(stk(box, 1)[0])]; return 0
    def rfill(box, args):
        args.append(box.r3); return 0
    BH = {ROM_BASE + 0x505C: ("randFill", rfill), ROM_BASE + 0x5E96: ("rcInit", ret("rcInit", 0)),
          ROM_BASE + 0x66B0: ("argInit", argi), ROM_BASE + 0x5014: ("meId", ret("meId", 1)),
          ROM_BASE + 0x887A: ("logError", ret("logError", 2))}
    V["rcInit"] = V["logError"] = [0]
    for _ in range(100):
        V["meId"] = [pick([0, 0, 1, 0xFE, 0x700C])]   # only values brom_meIdDerive can return (gcc IPA uses that)
        m = logst(); m.update(regs())
        m[0x70004020] = b"".join(U32(R.getrandbits(32)) + bytes([R.getrandbits(8)]) + rb(3) for _ in range(8))
        check("meId", "brom_secBootInit", ROM_BASE + 0x5080, True, [], m, 0, hooks=BH, cmp_ret=False)

    # ---- patch image: section checks, install, sections, whole check, record
    D, MK, FI = 0x70007000, 0x70007100, 0x70007200
    for _ in range(300):
        n = pick([0, 1, 5, 8, 0xFF, 0x100, R.getrandbits(32)])
        m = {D: rb(12) + U32(n, pick([0, F | 1, R.getrandbits(32)])),
             MK: rb(4) + U16(pick([(n + 8) & 0xFFFF, n + 7, 0, 7, R.getrandbits(16)])) + rb(10)}
        check("patchSecs", "brom_patchCheckSecs", ROM_BASE + 0x5AAC, True, [pick([0, D, D, D]), pick([0, MK, MK, MK])], m, 0)
    def getter(box, args):                # image code get(idx, &fn): *fn = V["fn"][idx]
        r = nxt(box, "get")
        wr32(box, args[1], V["fn"][args[0] & 7]); args[:] = [args[0], 0 if STK(args[1]) else args[1]]; return r
    PH = {F + 0x10: ("get", getter), ROM_BASE + 0x896C: ("logT", ret("logT", 3))}
    V["logT"] = [0]
    for _ in range(500):
        if R.random() < 0.8:              # a window that holds the getter at F + 0x10
            load, lst, ln, sig = F - 0x100, pick([0, 0x40, 0x100]), 0x2000, pick([0, 0x100, 0x1000])
        else:
            load = pick([F - 0x100, F - 0x1000, F + 0x20, 0x70000000])
            lst, ln, sig = pick([0, 0x40, 0x100, 0x200]), pick([0x200, 0x1000, 0x40, 0]), pick([0, 0x100, 0xE00])
        m = {FI: rb(0x1C) + U32(load, ln) + rb(4) + U32(lst, sig) + rb(0x10)}
        n = pick([1, 3, 8, 9, 12, R.randrange(1, 40)])
        m[D] = rb(8) + U32(R.getrandbits(32) & ~pick([0, 1]), n, pick([F + 0x10 | 1] * 4 + [F + 0x2000 | 1, 0]))
        m[MK] = rb(8) + bytes(pick([ord("P"), ord("P"), 0, ord("Q")]) for _ in range(n))
        m[FT] = rb(0x20)
        V["get"] = [pick([0, 0, 0, 0, 1, 0xFF, 0x7001]) for _ in range(n + 1)]
        V["fn"] = [pick([0, F + 0x10 | 1, F + 0x800, F + 0x3000, load + lst, R.getrandbits(32)]) for _ in range(8)]
        check("patchApply", "brom_patchApply", ROM_BASE + 0x5AF0, True, [FI, D, MK], m, 0, hooks=PH, budget=100000)
    def ffirst(box, args):                # brom_imgFindFirst(img, type, &out): *out = V["sec"][type]
        ty = args[1] & 0xFF; wr32(box, args[2], V["sec"].get(ty, 0))
        args[2] = 0 if STK(args[2]) else args[2]; return V["ff"].get(ty, 0x8001)
    SH = {ROM_BASE + 0x9A5A: ("findFirst", ffirst), ROM_BASE + 0x9AF0: ("layout", ret("layout", 1)),
          ROM_BASE + 0x5AAC: ("checkSecs", ret("checkSecs", 2))}
    OUTP = 0x70007C00
    for _ in range(300):
        V["sec"] = {0: FI, 14: pick([0, 0x70007300]), 10: D, 15: MK}
        V["ff"] = {k: pick([0, 0, 0, 0x8001]) for k in (0, 14, 10, 15)}
        V["layout"], V["checkSecs"] = [pick([0, 0, 0x8008])], [pick([0, 0, 0x8118, 0x10])]
        check("patchSections", "brom_patchSections", ROM_BASE + 0x5BB0, True,
              [0x70006000, OUTP, OUTP + 4, OUTP + 8, OUTP + 12], {OUTP: rb(16)}, 0, hooks=SH)
    def psecs(box, args):                 # brom_patchSections(img, &fi, &s14, &desc, &marks)
        outs = [args[1], args[2], box.r3] + stk(box, 1)
        for p_, v in zip(outs, V["psecs"]): wr32(box, p_, v)
        args[:] = [args[0]]; return nxt(box, "sections")
    def imgv(box, args):                  # brom_imgVerify(h, work, &req, opt)
        args[:] = args[:2] + rd32(box, args[2], 4) + [box.r3]; return nxt(box, "verify")
    CH = dict(TS)
    CH.update({ROM_BASE + 0x5BB0: ("sections", psecs), ROM_BASE + 0x6C44: ("verify", imgv),
               ROM_BASE + 0x5AF0: ("apply", ret("apply", 3)), ROM_BASE + 0x4F52: ("keyB", ret("keyB", 0))})
    for _ in range(400):
        V["psecs"] = [FI, pick([0, 0x70007300]), D, MK]
        V["sections"], V["verify"], V["apply"] = [pick([0, 0, 0, 0x8114])], [pick([0, 0, 0x7001, 0xFE])], [pick([0, 0, 0x7052])]
        V["keyB"] = [R.getrandbits(32)]
        ln = pick([0x1000, 0x1000, 0x1000, 0x300, 0x100, 0])
        fi = rb(0x18) + U16(pick([9, 9, 9, 1])) + rb(1) + bytes([pick([2, 2, 2, 1])]) + rb(4) + U32(ln) + rb(4) \
             + U32(pick([0x100, 0x200]), pick([0x100, 0x200, 0x1000])) + rb(0x10)
        m = logst(); m[FI] = fi; m[0x700064D4] = rb(0xC4)
        check("patchCheck", "brom_patchCheck", ROM_BASE + 0x5C30, True, [0x70006000], m, 0, hooks=CH)
    RECS, ENTS, STATE = 0x70002848, 0x7000225C, 0x700064D4
    def recs():
        return b"".join(U32(R.getrandbits(32), R.getrandbits(32), ENTS + 20 * i) + bytes([i, pick([0, 1, 2, 3, 3, 4])])
                        + U16(pick([0, 0, 0xFE, 0xFF, R.getrandbits(16)]), pick([0, 0, R.getrandbits(16)]), 0) for i in range(8))
    RH = dict(TS)
    RH.update({ROM_BASE + 0x5C30: ("patchCheck", ret("patchCheck", 1)), ROM_BASE + 0xA78A: ("clockUp", ret("clockUp", 0)),
               ROM_BASE + 0x8274: ("rangeX", ret("rangeX", 2)), ROM_BASE + 0x5FDC: ("rcLoad", ret("rcLoad", 2)),
               ROM_BASE + 0x5E34: ("cfgActive", ret("cfgActive", 0))})
    V["clockUp"] = V["rangeX"] = [0]
    for _ in range(400):
        V["patchCheck"], V["rcLoad"] = [pick([0, 0, 0x704F, 0xFE, R.getrandbits(32)])], [pick([0, 0, 0x7001, 0xFE])]
        V["cfgActive"] = [pick([0, 1])]
        m = logst(); m[RECS] = recs(); m[ENTS] = rb(160)
        st = bytearray(rb(0xC4))
        struct.pack_into("<I", st, 0xAC, pick([0, RECS + 20 * R.randrange(8)]))
        struct.pack_into("<I", st, 0xC0, pick([0, RECS + 20 * R.randrange(8)]))
        m[STATE] = bytes(st)
        check("patchRec", "brom_patchRecCheck", ROM_BASE + 0x5D34, True, [], m, 0, hooks=RH)
        check("patchRec", "brom_rcRecCheck", ROM_BASE + 0x61A8, True, [], m, 0, hooks=RH)

    # ---- section 2: flags against the configuration, area check, decryption
    def hwc(box, args):                   # brom_hwCipher(h, work, &req, encrypt): the request and the key block (not its word 0)
        req = rd32(box, args[2], 8); key = rd32(box, req[2], 4) if STK(req[2]) else [req[2]] * 4
        args[:] = args[:2] + [box.r3] + req[:2] + req[3:] + key[1:]; return nxt(box, "cipher")
    DH = dict(TS)
    DH.update({ROM_BASE + 0x9B68: ("area", ret("area", 2)), ROM_BASE + 0x6DC6: ("cipher", hwc)})
    S2 = 0x70007300
    for _ in range(800):
        V["area"], V["cipher"] = [pick([0, 0, 0, 0x7004])], [pick([0, 0, 0xFE, 0xFF, 0x7001])]
        m = logst(); m.update(regs())
        m[0x70004544] = bytes([pick([0, 1, 2, 3])]) + rb(3)
        m[0x70004214] = U32(pick([0, 0, 0x70007800])); m[0x70007800] = rb(0x40) + U32(R.getrandbits(32) & ~pick([0, 8, 8]))
        m[FI] = rb(0x18) + U16(pick([1, 1, 3])) + rb(0x26)
        m[S2] = rb(8) + bytes([pick([0, 0, 1]), pick([0, 0, 1])]) + rb(10)
        check("decCheck", "brom_imgDecryptCheck", ROM_BASE + 0x6234, True, [R.randrange(8), FI, pick([0, S2, S2, S2])], m, 0, hooks=DH)


if __name__ == "__main__": sys.exit(1 if main() else 0)
