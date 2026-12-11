import csv, idc, ida_auto, ida_hexrays, ida_name
import os
HERE = os.path.dirname(os.path.abspath(__file__))   # decomp/, wherever the repo lives
ida_auto.auto_wait()
log = open(os.path.join(HERE, "apply.out"), "w")
for r in csv.DictReader(open(os.path.join(HERE, "names.tsv")),delimiter="\t"):
    ea = int(r["addr"], 16)
    idc.set_name(ea, r["name"], ida_name.SN_NOWARN | ida_name.SN_FORCE)
    ok = idc.SetType(ea, r["prototype"] + ";")
    log.write("%x %s settype=%s\n" % (ea, r["name"], ok))
for n in ("usbdl_hostWait", "usbdl_waitStartCmd"):
    ea = idc.get_name_ea_simple(n)
    c = ida_hexrays.decompile(ea)
    log.write("---- %s\n%s\n" % (n, c))
log.close(); idc.eval_idc('save_database("")'); idc.qexit(0)
