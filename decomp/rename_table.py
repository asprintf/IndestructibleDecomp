import ida_auto, idc
ida_auto.auto_wait()
ea = 0xFFF0F800
idc.set_name(ea, "g_sendWordPtrTable", idc.SN_NOWARN | idc.SN_FORCE if hasattr(idc, "SN_FORCE") else idc.SN_NOWARN)
idc.eval_idc('save_database("")'); idc.qexit(0)
