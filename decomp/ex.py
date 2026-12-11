import ida_auto, idautils, ida_segregs, ida_idp, idc
ida_auto.auto_wait()
T=ida_idp.str2reg("T")
o=open("/home/mario/git/mt6260a/decomp/funcs.txt","w")
for a in idautils.Functions():
    o.write("%x %d\n"%(a,1 if ida_segregs.get_sreg(a,T)==1 else 0))
o.close(); idc.qexit(0)
