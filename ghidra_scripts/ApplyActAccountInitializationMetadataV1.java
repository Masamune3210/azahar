// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.nio.file.*;
import java.io.*;

public class ApplyActAccountInitializationMetadataV1 extends GhidraScript {
 public void run() throws Exception {
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
  Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"ApplyActAccountInitializationMetadataV1-",".txt");
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402) throw new IllegalStateException("ACT fingerprint mismatch");
   long[] a={0x101e48,0x101e6c,0x101e94,0x1034d8,0x1151d4,0x102fba,0x103002,0x1147ec,0x11509c,0x11508c,0x104014,0x102050,0x1020b4,0x1141a4,0x103654,0x104f04};
   String[] n={"AllocateUniquePersistentId","AllocateUniqueTransferableId","AllocateLocalAccountIndex","AdvancePersistentIdCounter","GenerateTransferableId","IsTransferableIdAvailable","IsLocalAccountIndexAvailable","InitializeAccountRecord","GenerateAccountUuid","CopyIdentifier128","EncodeTimeBasedUuid","CopyUuidGeneratorState","CopyAccountManagerState","FormatAccountDirectoryPath","InitializeStoredAccountRecord","InitializeStoredAccountFields"};
   for(int i=0;i<a.length;i++){
    monitor.checkCancelled();
    Function f=getFunctionAt(toAddr(a[i]));
    if(f==null){w.printf("Missing %08x%n",a[i]);continue;}
    f.setName(n[i],SourceType.USER_DEFINED);
    if(a[i]==0x1034d8 || a[i]==0x101e48) f.setReturnType(UnsignedIntegerDataType.dataType,SourceType.USER_DEFINED);
    w.println(f.getEntryPoint()+" "+f.getSignature());
   }
   DataType dt=currentProgram.getDataTypeManager().getDataType(new CategoryPath("/ACT"),"ConsoleAccountRecord");
   if(dt instanceof Structure && dt.getLength()==0x380){
    Structure s=(Structure)dt;
    s.replaceAtOffset(0x20,UnsignedCharDataType.dataType,1,"localAccountIndex",null);
    w.println("Applied localAccountIndex at 0x20");
   }else w.println("Account structure missing or wrong size");
   setPlateComment(toAddr(0x116464),"Allocation failure: 0xC8A14D92. New account is initially uncommitted unless requested otherwise.");
  }finally{println("ACT metadata report: "+report);}
 }
}
