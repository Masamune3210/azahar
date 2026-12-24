// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.nio.file.*;
import java.util.*;
public class RecoverActPropertyDescriptorsV3 extends GhidraScript {
 public void run() throws Exception {
  if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)throw new IllegalStateException("ACT fingerprint mismatch");
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"RecoverActPropertyDescriptorsV3-",".txt");
  StructureDataType s=new StructureDataType(new CategoryPath("/ACT"),"PropertyDescriptor",0);
  s.add(new PointerDataType(CharDataType.dataType,4),4,"propertyName",null);
  s.add(DWordDataType.dataType,4,"memberFunction1",null);
  s.add(DWordDataType.dataType,4,"memberAdjustment1",null);
  s.add(DWordDataType.dataType,4,"memberFunction2",null);
  s.add(DWordDataType.dataType,4,"memberAdjustment2",null);
  DataType dt=currentProgram.getDataTypeManager().resolve(s,DataTypeConflictHandler.DEFAULT_HANDLER);
  DecompInterface dec=new DecompInterface();dec.openProgram(currentProgram);
  Set<Long> seen=new HashSet<>();
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   for(long[] table:new long[][]{{0x1267a0,2},{0x12646c,10},{0x12613c,38}}){
    long base=table[0];int count=(int)table[1];
    w.printf("TABLE %08x count=%d%n",base,count);
    for(int i=0;i<count;i++){
     monitor.checkCancelled();long a=base+20*i;
     long[] v=new long[5];for(int j=0;j<5;j++)v[j]=Integer.toUnsignedLong(currentProgram.getMemory().getInt(toAddr(a+4*j)));
     StringBuilder key=new StringBuilder();for(int j=0;j<128;j++){int b=currentProgram.getMemory().getByte(toAddr(v[0]+j))&255;if(b==0)break;key.append((char)b);}
     w.printf("%08x %s %08x %08x %08x %08x%n",a,key,v[1],v[2],v[3],v[4]);
     for(int j:new int[]{1,3}){
      if((v[j+1]&1)!=0){w.println("Virtual member offset "+v[j]);continue;}
      long target=v[j]&~1L;if(target<0x100000||target>=0x126000||!seen.add(target))continue;
      Function f=getFunctionAt(toAddr(target));
      if(f==null){disassemble(toAddr(target));f=createFunction(toAddr(target),null);}
      if(f!=null){DecompileResults r=dec.decompileFunction(f,60,monitor);if(r.decompileCompleted())w.println(r.getDecompiledFunction().getC());}
     }
    }
    clearListing(toAddr(base),toAddr(base+20*count-1));
    createData(toAddr(base),new ArrayDataType(dt,count,20));
    createLabel(toAddr(base),"g_PropertyDescriptors_"+Long.toHexString(base),true,SourceType.USER_DEFINED);
   }
  }finally{dec.dispose();println("Report: "+report);}
 }
}
