import ida_auto, ida_hexrays, ida_segment, ida_segregs, ida_idp, ida_funcs, ida_bytes, idautils, idc, ida_ida
import os
HERE = os.path.dirname(os.path.abspath(__file__))   # decomp/, wherever the repo lives
ida_auto.auto_wait()
BASE=0xFFF00000
s=ida_segment.getnseg(0)
rc=ida_segment.rebase_program(BASE-s.start_ea, ida_segment.MSF_FIXONCE)
ida_auto.auto_wait()
o=open(os.path.join(HERE, "rebase.out"),"w")
o.write("rebase rc=%s start=%x\n"%(rc,ida_segment.getnseg(0).start_ea))
T=ida_idp.str2reg("T")
lo=BASE; hi=BASE+0x10000
# seed: reset vectors ARM, thumb pointers from literal data
for v in range(0,0x20,4):
    ida_segregs.split_sreg_range(BASE+v,T,0,ida_segregs.SR_user,True); idc.create_insn(BASE+v)
ida_segregs.split_sreg_range(BASE+0x3c,T,0,ida_segregs.SR_user,True); ida_funcs.add_func(BASE+0x3c)
seen=set()
for off in range(0,0x10000,4):
    v=ida_bytes.get_dword(BASE+off)
    if lo<=v<hi:
        t=v&1; a=v&~1
        if v&1 and a not in seen:
            seen.add(a)
            ida_segregs.split_sreg_range(a,T,1,ida_segregs.SR_user,True)
            idc.create_insn(a); ida_funcs.add_func(a)
ida_auto.auto_wait()
fs=list(idautils.Functions())
ef=open(os.path.join(HERE, "funcs_rebased.txt"),"w")
out=open(os.path.join(HERE, "brom_ida_rebased.c"),"w")
ok=bad=0; reasons={}
for a in fs:
    th=1 if ida_segregs.get_sreg(a,T)==1 else 0
    ef.write("%x %d\n"%(a,th))
    hf=ida_hexrays.hexrays_failure_t()
    c=ida_hexrays.decompile(a,hf)
    if c: out.write("// ---- %08X %s %s\n%s\n\n"%(a,idc.get_func_name(a),"thumb" if th else "arm",c)); ok+=1
    else:
        bad+=1; r=hf.desc(); reasons[r]=reasons.get(r,0)+1; out.write("// ---- %08X FAILED %s\n"%(a,r))
cov=sum(idc.get_item_size(h) for h in idautils.Heads(BASE,BASE+0x10000) if idc.is_code(idc.get_full_flags(h)))
o.write("seeded=%d funcs=%d ok=%d bad=%d code=%d %s\n"%(len(seen),len(fs),ok,bad,cov,reasons))
o.close(); ef.close(); out.close()
idc.eval_idc('save_database("")'); idc.qexit(0)
