// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.lang.*;
import ghidra.program.model.symbol.SourceType;
import java.math.BigInteger;
import java.io.*;
import java.nio.file.*;
import java.util.*;
public class RepairActSerializerThumbV6 extends GhidraScript {
 public void run() throws Exception {
  if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)throw new IllegalStateException("ACT fingerprint mismatch");
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"RepairActSerializerThumbV6-",".txt");
  Register thumb=currentProgram.getRegister("TMode");
  if(thumb==null)throw new IllegalStateException("TMode missing");
  TreeMap<Long,String> serializers=new TreeMap<>();
  TreeSet<Long> boundaries=new TreeSet<>();
  for(long[] t:new long[][]{{0x1267a0,2},{0x12646c,10},{0x12613c,38}}){
   for(int i=0;i<t[1];i++){
    long a=t[0]+20*i,p=Integer.toUnsignedLong(currentProgram.getMemory().getInt(toAddr(a)));
    StringBuilder k=new StringBuilder();for(int j=0;j<128;j++){int b=currentProgram.getMemory().getByte(toAddr(p+j))&255;if(b==0)break;k.append((char)b);}
    for(int j:new int[]{4,12}){
     long v=Integer.toUnsignedLong(currentProgram.getMemory().getInt(toAddr(a+j)));
     int adj=currentProgram.getMemory().getInt(toAddr(a+j+4));
     if((adj&1)!=0||(v&1)==0||v<0x100000||v>=0x126000)continue;
     boundaries.add(v&~1L);if(j==12)serializers.put(v&~1L,"Serialize"+k);
    }
   }
  }
  DecompInterface dec=new DecompInterface();dec.openProgram(currentProgram);
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   for(Map.Entry<Long,String> e:serializers.entrySet()){
    monitor.checkCancelled();Address a=toAddr(e.getKey());Function f=getFunctionAt(a);
    try{
     if(f==null){w.println("SKIP missing function "+a);continue;}
     boolean bad=false;
     InstructionIterator old=currentProgram.getListing().getInstructions(f.getBody(),true);
     while(old.hasNext()){Instruction ins=old.next();if(!BigInteger.ONE.equals(currentProgram.getProgramContext().getValue(thumb,ins.getAddress(),false))){bad=true;break;}}
     if(bad){
      Long next=boundaries.higher(e.getKey());
      FunctionIterator followingFunctions=currentProgram.getFunctionManager().getFunctions(a,true);
      Function following=null;
      while(followingFunctions.hasNext()){
       Function candidate=followingFunctions.next();
       if(candidate.getEntryPoint().compareTo(a)>0){following=candidate;break;}
      }
      long end=f.getBody().getMaxAddress().getOffset();
      if(next!=null)end=Math.min(end,next-1);
      if(following!=null)end=Math.min(end,following.getEntryPoint().getOffset()-1);
      if(end<a.getOffset()+1||end-a.getOffset()>0x400||!f.getBody().contains(a)){w.println("SKIP unsafe extent "+a);continue;}
      Address last=toAddr(end);
      Instruction crossing=getInstructionContaining(last);
      if(crossing!=null&&crossing.getMaxAddress().compareTo(last)>0){w.println("SKIP crossing instruction "+a);continue;}
      Instruction first=getInstructionContaining(a);
      if(first!=null&&!first.getAddress().equals(a)){w.println("SKIP overlapping entry "+a);continue;}
      if(!f.getBody().contains(a,last)){w.println("SKIP noncontiguous body "+a);continue;}
      removeFunctionAt(a);
      clearListing(a,last);
      currentProgram.getProgramContext().setValue(thumb,a,last,BigInteger.ONE);
      AddressSet range=new AddressSet(a,last);
      DisassembleCommand cmd=new DisassembleCommand(a,range,true);
      if(!cmd.applyTo(currentProgram,monitor)){w.println("DISASSEMBLY FAILED "+a+" "+cmd.getStatusMsg());continue;}
      f=createFunction(a,e.getValue());
      w.println("REPAIRED "+a+"-"+last);
     }else w.println("UNCHANGED "+a);
     if(f==null){w.println("MISSING "+a);continue;}
     f.setName(e.getValue(),SourceType.USER_DEFINED);
     dec.flushCache();DecompileResults r=dec.decompileFunction(f,60,monitor);
     w.println("\n"+a+" "+e.getValue());
     if(r.decompileCompleted())w.println(r.getDecompiledFunction().getC());else w.println(r.getErrorMessage());
     InstructionIterator it=currentProgram.getListing().getInstructions(f.getBody(),true);
     while(it.hasNext()){Instruction ins=it.next();w.println(ins.getAddress()+" TMode="+currentProgram.getProgramContext().getValue(thumb,ins.getAddress(),false)+" "+ins);}
    }catch(Exception ex){w.println("FAILED "+a+" "+ex);}
   }
  }finally{dec.dispose();println("Report: "+report);}
 }
}
