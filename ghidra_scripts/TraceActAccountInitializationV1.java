// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.nio.file.*;
import java.io.*;
import java.util.*;

public class TraceActAccountInitializationV1 extends GhidraScript {
 public void run() throws Exception {
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
  Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"TraceActAccountInitializationV1-",".txt");
  DecompInterface dec=new DecompInterface();
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))) {
   if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402) throw new IllegalStateException("ACT fingerprint mismatch");
   if(!dec.openProgram(currentProgram)) throw new IllegalStateException("Decompiler open failed");
   Set<Function> roots=new LinkedHashSet<>(), seen=new HashSet<>();
   for(long n:new long[]{0x101e48,0x101e6c,0x101e94,0x1147ec,0x1147b4,0x11509c,0x11508c,0x1027f8,0x114008,0x102050,0x1020b4,0x102524,0x102568,0x103654,0x1029f0,0x1141a4,0x104f04}) {
    Function f=getFunctionAt(toAddr(n));
    if(f!=null) roots.add(f); else w.printf("Missing %08x%n",n);
   }
   for(long n:new long[]{0x116540,0x114f64,0x114f68,0x115640,0x115644,0x114e8c,0x115044,0x115088}) {
    w.printf("Literal %08x = %08x%n",n,currentProgram.getMemory().getInt(toAddr(n)));
   }
   for(int depth=0;depth<3;depth++){
    Set<Function> next=new LinkedHashSet<>();
    for(Function f:roots){
     monitor.checkCancelled();
     if(!seen.add(f))continue;
     w.println("\n=== "+f.getEntryPoint()+" "+f.getName()+" depth="+depth+" ===");
     DecompileResults r=dec.decompileFunction(f,60,monitor);
     w.println(r.decompileCompleted() && r.getDecompiledFunction()!=null?r.getDecompiledFunction().getC():r.getErrorMessage());
     for(Function c:f.getCalledFunctions(monitor)){w.println("CALL "+c.getEntryPoint()+" "+c.getName());if(!seen.contains(c))next.add(c);}
    }
    roots=next;
   }
  } finally {dec.dispose();println("ACT initialization report: "+report);}
 }
}
