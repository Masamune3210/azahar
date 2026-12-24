// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class TraceActSerializationDescriptorsV1 extends GhidraScript {
 private final Set<Address> seen=new HashSet<>();
 private final Set<Address> dataSeen=new HashSet<>();
 private PrintWriter out;
 private DecompInterface dec;
 private void dump(Address a,int depth) throws Exception {
  if(depth<0 || !dataSeen.add(a) || !currentProgram.getMemory().contains(a)) return;
  out.println("DATA "+a);
  for(int i=0;i<0x100;i+=16){
   Address p=a.add(i); byte[] b=new byte[16];
   try {currentProgram.getMemory().getBytes(p,b);}catch(Exception e){break;}
   out.print(p+" ");
   for(byte v:b)out.printf("%02x ",v&255);
   out.print(" ");
   for(byte v:b)out.print(v>=32&&v<127?(char)v:'.');
   out.println();
  }
  if(depth==0)return;
  for(int i=0;i<0x100;i+=4){
   try{
    long v=Integer.toUnsignedLong(currentProgram.getMemory().getInt(a.add(i)));
    if(v>=0x100000 && v<0x140000 && (v&1)==0)dump(toAddr(v),depth-1);
   }catch(Exception e){}
  }
 }
 private void trace(Function f,int depth) throws Exception {
  if(f==null||depth<0||!seen.add(f.getEntryPoint()))return;
  monitor.checkCancelled();
  out.println("\nFUNCTION "+f.getEntryPoint()+" "+f.getName());
  DecompileResults r=dec.decompileFunction(f,60,monitor);
  if(r.decompileCompleted())out.println(r.getDecompiledFunction().getC());
  InstructionIterator it=currentProgram.getListing().getInstructions(f.getBody(),true);
  while(it.hasNext()){
   Instruction ins=it.next();
   out.println(ins.getAddress()+" "+ins);
   for(Reference ref:ins.getReferencesFrom()){
    Address target=ref.getToAddress();
    if(ref.getReferenceType().isCall())continue;
    if(ref.getReferenceType().isData()){
     out.println("REF "+ins.getAddress()+" -> "+target);
     dump(target,2);
    }
   }
  }
  for(Function callee:f.getCalledFunctions(monitor))trace(callee,depth-1);
 }
 public void run() throws Exception {
  if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)throw new IllegalStateException("ACT fingerprint mismatch");
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"TraceActSerializationDescriptorsV1-",".txt");
  dec=new DecompInterface();dec.openProgram(currentProgram);
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   out=w;
   for(long a:new long[]{0x114008,0x1029f0,0x102870,0x102a68,0x102ab4,0x10281c,0x104f04,0x103654,0x102200,0x1147ec,0x1147b4})trace(getFunctionAt(toAddr(a)),2);
   out.println("\nDEFINED STRINGS");
   DataIterator it=currentProgram.getListing().getDefinedData(true);
   while(it.hasNext()){
    Data d=it.next();Object v=d.getValue();
    if(v instanceof String)out.println(d.getAddress()+" "+v);
   }
  }finally{dec.dispose();println("Report: "+report);}
 }
}
