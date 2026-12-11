import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.lang.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.util.*;

public class DecompAll extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    List<String> lines = java.nio.file.Files.readAllLines(new File(a[0]).toPath());
    currentProgram.getMemory().getBlocks()[0].setWrite(false);
    Register tmode = currentProgram.getLanguage().getRegister("TMode");
    for (String l : lines) {
      String[] p = l.trim().split(" ");
      if (p.length < 2) continue;
      Address ad = toAddr(Long.parseLong(p[0], 16));
      boolean th = p[1].equals("1");
      currentProgram.getProgramContext().setValue(tmode, ad, ad, java.math.BigInteger.valueOf(th ? 1 : 0));
    }
    for (String l : lines) {
      String[] p = l.trim().split(" ");
      if (p.length < 2) continue;
      Address ad = toAddr(Long.parseLong(p[0], 16));
      disassemble(ad);
      if (getFunctionAt(ad) == null) createFunction(ad, null);
    }
    DecompInterface di = new DecompInterface();
    di.openProgram(currentProgram);
    PrintWriter w = new PrintWriter(a[1]);
    int ok = 0, bad = 0;
    for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
      DecompileResults r = di.decompileFunction(f, 60, monitor);
      if (r.decompileCompleted()) { w.println("// ---- " + f.getEntryPoint() + " " + f.getName()); w.println(r.getDecompiledFunction().getC()); ok++; }
      else { w.println("// ---- " + f.getEntryPoint() + " FAILED " + r.getErrorMessage()); bad++; }
    }
    w.println("// ok=" + ok + " bad=" + bad);
    w.close();
  }
}
