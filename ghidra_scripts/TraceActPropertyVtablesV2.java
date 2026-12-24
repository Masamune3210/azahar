// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;
public class TraceActPropertyVtablesV2 extends GhidraScript {
 public void run() throws Exception {
  if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)throw new IllegalStateException("ACT fingerprint mismatch");
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"TraceActPropertyVtablesV2-",".txt");
  DecompInterface dec=new DecompInterface();dec.openProgram(currentProgram);
  Set<Address> seen=new HashSet<>();
  ArrayDeque<Function> queue=new ArrayDeque<>();
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   for(long base:new long[]{0x126fc4,0x127068,0x12712c,0x127304,0x127340}){
    w.printf("TABLE %08x%n",base);
    for(int i=0;i<0x100;i+=4){
     Address a=toAddr(base+i);long v=Integer.toUnsignedLong(currentProgram.getMemory().getInt(a));
     w.printf("%s +%02x %08x%n",a,i,v);
     if(v>=0x100000&&v<0x126000&&(v&1)!=0){
      Address target=toAddr(v&~1L);Function f=getFunctionAt(target);
      if(f==null){try{disassemble(target);f=createFunction(target,null);}catch(Exception e){w.println(e);}}
      if(f!=null)queue.add(f);
     }
    }
   }
   int roots=queue.size();
   for(int i=0;!queue.isEmpty()&&i<300;i++){
    monitor.checkCancelled();Function f=queue.remove();if(!seen.add(f.getEntryPoint()))continue;
    w.println("\nFUNCTION "+f.getEntryPoint()+" "+f.getName());
    DecompileResults r=dec.decompileFunction(f,60,monitor);
    if(r.decompileCompleted())w.println(r.getDecompiledFunction().getC());
    InstructionIterator it=currentProgram.getListing().getInstructions(f.getBody(),true);
    while(it.hasNext()){Instruction ins=it.next();w.println(ins.getAddress()+" "+ins);for(ghidra.program.model.symbol.Reference ref:ins.getReferencesFrom()){if(!ref.getReferenceType().isData())continue;Address a=ref.getToAddress();try{w.printf("DATA %s %08x%n",a,currentProgram.getMemory().getInt(a));}catch(Exception e){}}}
    if(i<roots)queue.addAll(f.getCalledFunctions(monitor));
   }
  }finally{dec.dispose();println("Report: "+report);}
 }
}
