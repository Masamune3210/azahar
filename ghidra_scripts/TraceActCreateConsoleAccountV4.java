// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.nio.file.*;
import java.io.*;
import java.util.*;

public class TraceActCreateConsoleAccountV4 extends GhidraScript {
 public void run() throws Exception {
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
  Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"TraceActCreateConsoleAccountV4-",".txt");
  DecompInterface dec=new DecompInterface();
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))) {
   for(long n:new long[]{0x10b620,0x10b624,0x10b628,0x10b62c,0x10be64})
    w.printf("%08x = %08x%n",n,currentProgram.getMemory().getInt(toAddr(n)));
   int base=currentProgram.getMemory().getInt(toAddr(0x10b624));
   long[] candidates={0x108fc8,0x108f38,0x108dc0};
   Set<Function> roots=new LinkedHashSet<>();
   for(int i=0;i<candidates.length;i++) {
    Function f=getFunctionAt(toAddr(candidates[i]));
    w.printf("Command %04x -> %08x%n",base+i,candidates[i]);
    if(f!=null) {
     roots.add(f);
     if(base+i==0x402) f.setName("CreateConsoleAccount",SourceType.USER_DEFINED);
    }
   }
   if(!dec.openProgram(currentProgram)) throw new IllegalStateException("Decompiler open failed");
   Set<Function> seen=new HashSet<>();
   Set<Function> level=roots;
   for(int depth=0;depth<3;depth++) {
    Set<Function> next=new LinkedHashSet<>();
    for(Function f:level) {
     monitor.checkCancelled();
     if(!seen.add(f)) continue;
     w.println("\n=== "+f.getName()+" "+f.getEntryPoint()+" depth="+depth+" ===");
     DecompileResults r=dec.decompileFunction(f,60,monitor);
     w.println(r.decompileCompleted() && r.getDecompiledFunction()!=null?r.getDecompiledFunction().getC():r.getErrorMessage());
     for(Function callee:f.getCalledFunctions(monitor)) {
      w.println("CALL "+callee.getEntryPoint()+" "+callee.getName());
      if(!seen.contains(callee)) next.add(callee);
     }
    }
    level=next;
   }
  } finally {dec.dispose();println("ACT account report: "+report);}
 }
}
