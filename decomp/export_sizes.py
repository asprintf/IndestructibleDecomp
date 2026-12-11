import ida_auto, idautils, ida_segregs, ida_idp, ida_funcs, idc
import os
HERE = os.path.dirname(os.path.abspath(__file__))   # decomp/, wherever the repo lives
ida_auto.auto_wait()
T = ida_idp.str2reg("T")
o = open(os.path.join(HERE, "funcs_rebased.txt"), "w")
for a in idautils.Functions():
    f = ida_funcs.get_func(a)
    o.write("%x %d %d\n" % (a, 1 if ida_segregs.get_sreg(a, T) == 1 else 0, f.end_ea - f.start_ea))
o.close(); idc.qexit(0)
