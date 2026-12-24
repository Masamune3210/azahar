// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.symbol.SourceType;
import java.math.BigInteger;
import java.io.*;
import java.nio.file.*;
import java.util.*;
public class RepairActPropertyThumbV4 extends GhidraScript {
 public void run() throws Exception {
  if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)throw new IllegalStateException("ACT fingerprint mismatch");
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"RepairActPropertyThumbV4-",".txt");
  Register thumb=currentProgram.getRegister("TMode");
  if(thumb==null)throw new IllegalStateException("TMode missing");
  Map<Long,String> names=new TreeMap<>();
  for(long[] t:new long[][]{{0x1267a0,2},{0x12646c,10},{0x12613c,38}}){
   for(int i=0;i<t[1];i++){
    long a=t[0]+20*i,p=Integer.toUnsignedLong(currentProgram.getMemory().getInt(toAddr(a)));
    StringBuilder k=new StringBuilder();for(int j=0;j<128;j++){int b=currentProgram.getMemory().getByte(toAddr(p+j))&255;if(b==0)break;k.append((char)b);}
    for(int j:new int[]{4,12}){long v=Integer.toUnsignedLong(currentProgram.getMemory().getInt(toAddr(a+j)));if((v&1)!=0)names.put(v&~1L,(j==4?"Deserialize":"Serialize")+k);}
   }
  }
  names.put(0x10eb54L,"ParsePropertyInteger");names.put(0x10eabcL,"DecodePropertyBinary");names.put(0x10dcc4L,"EncodePropertyBinary");names.put(0x116090L,"ReadPropertyArrayElement");
  DecompInterface dec=new DecompInterface();dec.openProgram(currentProgram);
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   for(Map.Entry<Long,String> e:names.entrySet()){
    monitor.checkCancelled();Address a=toAddr(e.getKey());Function f=getFunctionAt(a);
    try{
     if(e.getKey()>=0x118000&&e.getKey()<0x123000){
      if(f!=null)removeFunctionAt(a);
      Address end=a.add(1);Instruction ins=getInstructionContaining(a);if(ins!=null){a=ins.getMinAddress();end=ins.getMaxAddress();}
      clearListing(a,end);a=toAddr(e.getKey());
      currentProgram.getProgramContext().setValue(thumb,a,a.add(1),BigInteger.ONE);
      disassemble(a);f=getFunctionAt(a);if(f==null)f=createFunction(a,null);
     }
     if(f==null){w.println("MISSING "+a);continue;}
     f.setName(e.getValue(),SourceType.USER_DEFINED);
     dec.flushCache();DecompileResults r=dec.decompileFunction(f,60,monitor);
     w.println("\n"+a+" "+e.getValue());if(r.decompileCompleted())w.println(r.getDecompiledFunction().getC());else w.println(r.getErrorMessage());
     InstructionIterator it=currentProgram.getListing().getInstructions(f.getBody(),true);
     while(it.hasNext()){Instruction i=it.next();w.println(i.getAddress()+" "+i);}
    }catch(Exception ex){w.println("FAILED "+a+" "+ex);}
   }
  }finally{dec.dispose();println("Report: "+report);}
 }
}
