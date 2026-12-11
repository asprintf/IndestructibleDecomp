# Decompile every function in the current IDA database to brom_ida_rebased.c (names from names.tsv
# must be applied first: apply_names.py).  Output is derived from the ROM: gitignored, keep local.
import ida_auto, ida_hexrays, idautils, idc, ida_segregs, ida_idp
import os
HERE = os.path.dirname(os.path.abspath(__file__))   # decomp/, wherever the repo lives
ida_auto.auto_wait()
T = ida_idp.str2reg("T")
out = open(os.path.join(HERE, "brom_ida_rebased.c"), "w")
ok = bad = 0
for a in idautils.Functions():
    hf = ida_hexrays.hexrays_failure_t()
    c = ida_hexrays.decompile(a, hf)
    th = "thumb" if ida_segregs.get_sreg(a, T) == 1 else "arm"
    if c: out.write("// ---- %08X %s %s\n%s\n\n" % (a, idc.get_func_name(a), th, c)); ok += 1
    else: out.write("// ---- %08X FAILED %s\n" % (a, hf.desc())); bad += 1
out.write("// ok=%d bad=%d\n" % (ok, bad)); out.close(); idc.qexit(0)
