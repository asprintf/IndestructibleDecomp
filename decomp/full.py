import ida_auto, ida_hexrays, idautils, idc, ida_segregs, ida_idp
import os
HERE = os.path.dirname(os.path.abspath(__file__))   # decomp/, wherever the repo lives
ida_auto.auto_wait()
T=ida_idp.str2reg("T")
fs=list(idautils.Functions())
ef=open(os.path.join(HERE, "funcs.txt"),"w")
o=open(os.path.join(HERE, "brom_ida.c"),"w")
ok=bad=0; reasons={}
o.write("// hexrays=%s\n"%ida_hexrays.init_hexrays_plugin())
for a in fs:
    th=1 if ida_segregs.get_sreg(a,T)==1 else 0
    ef.write("%x %d\n"%(a,th))
    hf=ida_hexrays.hexrays_failure_t()
    c=ida_hexrays.decompile(a,hf)
    if c: o.write("// ---- %08X %s %s\n%s\n\n"%(a,idc.get_func_name(a),"thumb" if th else "arm",c)); ok+=1
    else:
        bad+=1; r=hf.desc(); reasons[r]=reasons.get(r,0)+1
        o.write("// ---- %08X FAILED %s\n"%(a,r))
cov=sum(idc.get_item_size(h) for h in idautils.Heads(0,0x10000) if idc.is_code(idc.get_full_flags(h)))
o.write("// funcs=%d ok=%d bad=%d code=%d\n// %s\n"%(len(fs),ok,bad,cov,reasons))
o.close(); ef.close(); idc.qexit(0)
