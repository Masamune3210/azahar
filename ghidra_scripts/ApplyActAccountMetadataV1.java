// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.nio.file.*;
import java.io.*;

public class ApplyActAccountMetadataV1 extends GhidraScript {
 private PrintWriter w;
 private DataType recordPtr;
 private void apply(long addr,String name,DataType ret,String... names) throws Exception {
  Function f=getFunctionAt(toAddr(addr));
  if(f==null){w.printf("Missing %08x %s%n",addr,name);return;}
  f.setName(name,SourceType.USER_DEFINED);
  if(ret!=null) f.setReturnType(ret,SourceType.USER_DEFINED);
  Parameter[] p=f.getParameters();
  for(int i=0;i<names.length && i<p.length;i++)
   if(names[i]!=null) p[i].setName(names[i],SourceType.USER_DEFINED);
  w.println(f.getEntryPoint()+" "+f.getSignature());
 }
 public void run() throws Exception {
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
  Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"ApplyActAccountMetadataV1-",".txt");
  try(PrintWriter out=new PrintWriter(Files.newBufferedWriter(report))){
   w=out;
   if(getFunctionAt(toAddr(0x108fc8))==null || currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)
    throw new IllegalStateException("ACT build fingerprint mismatch");
   DataTypeManager dtm=currentProgram.getDataTypeManager();
   StructureDataType s=new StructureDataType(new CategoryPath("/ACT"),"ConsoleAccountRecord",0x380,dtm);
   s.replaceAtOffset(4,UnsignedIntegerDataType.dataType,4,"persistentId",null);
   s.replaceAtOffset(8,UnsignedLongLongDataType.dataType,8,"identifier64",null);
   s.replaceAtOffset(0x10,new ArrayDataType(Undefined1DataType.dataType,16,1),16,"identifier128",null);
   s.replaceAtOffset(0x379,UnsignedCharDataType.dataType,1,"committed","Inferred from CommitConsoleAccount");
   DataType record=dtm.resolve(s,DataTypeConflictHandler.DEFAULT_HANDLER);
   recordPtr=new PointerDataType(record,dtm);
   w.println("Resolved "+record.getPathName()+" size="+record.getLength());
   apply(0x108fc8,"CreateConsoleAccount",null);
   apply(0x116464,"CreateAccount",null,"accountManager","commitImmediately");
   apply(0x114e9c,"AllocateConsoleAccount",recordPtr,"accountManager");
   apply(0x114fcc,"GetAccountBySlot",recordPtr,"accountManager","slotNo");
   apply(0x114780,"FindAccountByPersistentId",recordPtr,"accountManager","persistentId");
   apply(0x116268,"FindSlotByPersistentId",null,"accountManager","persistentId");
   apply(0x1154c8,"SaveAccountData",UnsignedIntegerDataType.dataType,"storageManager","commitArchive");
   long[] addresses={0x108f38,0x108dc0,0x114dcc,0x114faa,0x102200,0x102870,0x102a68,0x102ab4,0x10281c,0x1029f0,0x11370c,0x114b9e,0x114b8c};
   String[] names={"CommitConsoleAccount","UnbindServerAccount","SynchronizeAccountRecord","RemoveAccountBySlot","CopyAccountToStorageRecord","SaveCommonData","SavePersistentIdData","SaveTransferableIdData","SaveUuidData","SaveAccountRecord","ClearServerAccountFields","AcquireRecursiveLock","ReleaseRecursiveLock"};
   for(int i=0;i<addresses.length;i++){monitor.checkCancelled();apply(addresses[i],names[i],null);}
   w.println("Completed");
  } finally {println("ACT metadata report: "+report);}
 }
}
