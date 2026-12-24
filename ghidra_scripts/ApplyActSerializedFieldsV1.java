// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.nio.file.*;
import java.io.*;
public class ApplyActSerializedFieldsV1 extends GhidraScript {
 private void field(Structure s,int off,DataType t,String name){s.replaceAtOffset(off,t,t.getLength(),name,null);}
 private DataType bytes(int n){return new ArrayDataType(ByteDataType.dataType,n,1);}
 private DataType chars(int n){return new ArrayDataType(CharDataType.dataType,n,1);}
 public void run() throws Exception {
  if(currentProgram.getMemory().getInt(toAddr(0x10b624))!=0x402)throw new IllegalStateException("ACT fingerprint mismatch");
  Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");Files.createDirectories(dir);
  Path report=Files.createTempFile(dir,"ApplyActSerializedFieldsV1-",".txt");
  DataTypeManager dm=currentProgram.getDataTypeManager();
  CategoryPath cat=new CategoryPath("/ACT");
  try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))){
   Structure s=new StructureDataType(cat,"StoredAccountInstance",0x308);
   DataType u8=ByteDataType.dataType,u16=WordDataType.dataType,u32=DWordDataType.dataType,u64=QWordDataType.dataType,b=BooleanDataType.dataType;
   field(s,8,u32,"persistentId");field(s,0x10,u64,"transferableIdBase");field(s,0x18,bytes(16),"uuid");
   field(s,0x28,u8,"parentalControlSlotNo");field(s,0x2c,bytes(96),"miiData");field(s,0x8c,new ArrayDataType(u16,11,2),"miiName");
   field(s,0xa2,b,"isMiiUpdated");field(s,0xb4,u16,"birthYear");field(s,0xb6,u8,"birthMonth");field(s,0xb7,u8,"birthDay");field(s,0xb8,u8,"gender");field(s,0xb9,b,"isMailAddressValidated");
   field(s,0xbc,u32,"country");field(s,0xc0,u32,"simpleAddressId");field(s,0xc4,chars(65),"timeZoneId");field(s,0x108,SignedQWordDataType.dataType,"utcOffset");field(s,0x110,u32,"principalId");
   field(s,0x145,b,"needsToDownloadMiiImage");field(s,0x146,chars(257),"miiImageUrl");field(s,0x248,bytes(32),"accountPasswordHash");field(s,0x268,b,"isPasswordCacheEnabled");field(s,0x26c,bytes(32),"accountPasswordCache");
   field(s,0x28c,u8,"nnasType");field(s,0x28d,u8,"nfsType");field(s,0x28e,u8,"nfsNo");field(s,0x2b0,chars(3),"nnasNfsEnv");field(s,0x2b4,u32,"uploadedAccountInfoVersion");field(s,0x2b8,u8,"fpLocalAccountId");field(s,0x2bc,u32,"lastAuthenticationResult");field(s,0x2d4,u32,"assignedPrincipalId");field(s,0x2d8,b,"isServerAccountDeleted");field(s,0x2f7,b,"isCommitted");
   DataType stored=dm.resolve(s,DataTypeConflictHandler.DEFAULT_HANDLER);w.println(stored.getPathName()+" "+stored.getLength());
   DataType runtime=dm.getDataType(cat,"ConsoleAccountRecord");
   if(runtime instanceof Structure){field((Structure)runtime,0x20,u8,"parentalControlSlotNo");w.println("Corrected runtime offset 0x20");}
   Structure common=new StructureDataType(cat,"StoredAccountManagerFields",0x70);
   field(common,8,new ArrayDataType(u32,8,4),"persistentIdList");field(common,0x28,u32,"defaultAccountPersistentId");field(common,0x30,u64,"commonTransferableIdBase");field(common,0x38,bytes(16),"commonUuid");field(common,0x48,b,"isApplicationUpdateRequired");field(common,0x49,u8,"defaultNnasType");field(common,0x4a,u8,"defaultNfsType");field(common,0x4b,u8,"defaultNfsNo");field(common,0x4c,chars(33),"defaultNnasSubDomain");field(common,0x6d,chars(3),"defaultNnasNfsEnv");
   DataType c=dm.resolve(common,DataTypeConflictHandler.DEFAULT_HANDLER);w.println(c.getPathName());
   Structure uuid=new StructureDataType(cat,"StoredUuidManagerFields",0x18);field(uuid,8,u16,"clockSequence");field(uuid,0x10,u64,"lastTime");DataType u=dm.resolve(uuid,DataTypeConflictHandler.DEFAULT_HANDLER);w.println(u.getPathName());
   for(long[] table:new long[][]{{0x1267a0,2,0},{0x12646c,10,1},{0x12613c,38,2}}){
    DataType obj=table[2]==0?u:table[2]==1?c:stored;
    for(int i=0;i<table[1];i++)for(int j:new int[]{4,12}){
     long a=table[0]+20*i+j;long v=Integer.toUnsignedLong(currentProgram.getMemory().getInt(toAddr(a)));int adj=currentProgram.getMemory().getInt(toAddr(a+4));
     if((adj&1)!=0||(v&1)==0||adj!=0)continue;
     Function f=getFunctionAt(toAddr(v&~1L));if(f==null||f.getParameterCount()==0)continue;
     try{Parameter p=f.getParameter(0);p.setDataType(new PointerDataType(obj,4),SourceType.USER_DEFINED);p.setName("object",SourceType.USER_DEFINED);w.println(f.getEntryPoint()+" "+f.getSignature());}catch(Exception ex){w.println("SKIP "+f.getEntryPoint()+" "+ex);}
    }
   }
  }finally{println("Report: "+report);}
 }
}
