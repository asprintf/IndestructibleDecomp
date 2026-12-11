import ida_auto, ida_funcs, ida_bytes, idc, idautils, ida_idp, ida_segregs
import os
HERE = os.path.dirname(os.path.abspath(__file__))   # decomp/, wherever the repo lives
ida_auto.auto_wait()
a = 0xFFF0F7FE
f = ida_funcs.get_func(a)
end = f.end_ea if f else a
ida_funcs.del_func(a)
ida_bytes.del_items(a, ida_bytes.DELIT_SIMPLE, end - a)
# the table is 0xF7FE.. : first halfword is a stray tail, then dwords of the same pointer
for ea in range((a + 3) & ~3, end & ~3, 4):
    ida_bytes.create_dword(ea, 4)
idc.set_name((a + 3) & ~3, "g_defaultHandlerTable", idc.SN_NOWARN)
T = ida_idp.str2reg("T")
o = open(os.path.join(HERE, "funcs_rebased.txt"), "w")
for fa in idautils.Functions():
    ff = ida_funcs.get_func(fa)
    o.write("%x %d %d\n" % (fa, 1 if ida_segregs.get_sreg(fa, T) == 1 else 0, ff.end_ea - ff.start_ea))
o.close()
idc.eval_idc('save_database("")'); idc.qexit(0)
