// Apply ACT console account metadata.
// @category Nintendo.3DS.ACT
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.Address;
import java.io.*;
import java.nio.file.*;

public class ApplyActConsoleAccountMetadataV2 extends GhidraScript {
    private PrintWriter log;
    private DataTypeManager dtm;
    private final CategoryPath cat = new CategoryPath("/ACT/Verified");
    private final SourceType src = SourceType.USER_DEFINED;
    private void note(String s) { println(s); log.println(s); }
    private DataType ptr(DataType t) { return new PointerDataType(t, 4, dtm); }
    private DataType arr(DataType t,int n) { return new ArrayDataType(t,n,t.getLength()); }
    private Structure make(String name,int size) { return new StructureDataType(cat,name,size,dtm); }
    private void field(Structure s,int off,DataType t,String name) { s.replaceAtOffset(off,t,t.getLength(),name,null); }
    private DataType save(Structure s) { return dtm.resolve(s,DataTypeConflictHandler.KEEP_HANDLER); }
    private Function at(long a,String name) throws Exception {
        Function f=getFunctionAt(toAddr(a));
        if(f==null) { note("SKIP missing function "+Long.toHexString(a)); return null; }
        if(f.getName().startsWith("FUN_") || f.getName().equals(name)) f.setName(name,src);
        else note("Preserved existing name: "+f.getName());
        return f;
    }
    private Function named(String name) {
        Function found=null;
        for(Function f:currentProgram.getFunctionManager().getFunctions(true)) {
            if(f.getName().equals(name)) { if(found!=null) { note("SKIP ambiguous "+name); return null; } found=f; }
        }
        if(found==null) note("SKIP missing "+name);
        return found;
    }
    private void param(Function f,int i,String name,DataType type) throws Exception {
        if(f==null || i>=f.getParameterCount()) return;
        Parameter p=f.getParameter(i);
        if(type!=null && p.getDataType().getLength()==type.getLength()) p.setDataType(type,src);
        p.setName(name,src);
        note(f.getName()+" parameter "+i+" -> "+name);
    }
    private void label(long a,String name) throws Exception {
        Address addr=toAddr(a);
        if(!currentProgram.getMemory().contains(addr)) { note("SKIP unmapped "+name); return; }
        Symbol s=currentProgram.getSymbolTable().getPrimarySymbol(addr);
        if(s!=null && s.getSource()==src && !s.getName().equals(name)) { note("Preserved label "+s.getName()); return; }
        createLabel(addr,name,true,src); note("Label "+name);
    }
    private void apply() throws Exception {
        DataType u=UnsignedIntegerDataType.dataType, b=ByteDataType.dataType, q=UnsignedLongLongDataType.dataType;
        Structure s=make("PersistentIdGenerator",8); field(s,4,u,"counter"); DataType pid=save(s);
        s=make("TransferableIdGenerator",8); field(s,4,u,"counter"); DataType tid=save(s);
        s=make("AccountUuidGenerator",0x20); field(s,4,arr(Undefined1DataType.dataType,12),"lockStorage"); field(s,0x10,UnsignedShortDataType.dataType,"clockSequence"); field(s,0x18,q,"lastTimestamp"); DataType uuid=save(s);
        DataType record=null;
        java.util.ArrayList<DataType> matches=new java.util.ArrayList<>(); dtm.findDataTypes("ConsoleAccountRecord",matches);
        for(DataType t:matches) if(t instanceof Structure && t.getLength()==0x380) { record=t; break; }
        if(record==null) { s=make("ConsoleAccountRecordPartial",0x380); field(s,4,u,"persistentId"); field(s,8,q,"identifier64"); field(s,0x10,arr(b,16),"identifier128"); field(s,0x20,b,"parentalControlSlotNo"); field(s,0x360,b,"committed"); record=save(s); }
        s=make("ConsoleAccountManagerPartial",0x1c85); field(s,0x18,arr(record,8),"accountRecords"); field(s,0x1c18,arr(b,8),"recordAllocated"); field(s,0x1c20,arr(ptr(record),8),"accountSlots"); field(s,0x1c40,u,"defaultAccountPersistentId"); field(s,0x1c44,ptr(record),"currentAccount"); field(s,0x1c48,q,"commonTransferableIdBase"); field(s,0x1c50,arr(b,16),"commonUuid"); field(s,0x1c61,arr(CharDataType.dataType,33),"defaultAccountString"); field(s,0x1c82,arr(CharDataType.dataType,3),"defaultAccountShortString"); DataType mgr=save(s);
        label(0x128298,"g_persistentIdGenerator"); label(0x1282a8,"g_transferableIdGenerator"); label(0x1282b8,"g_uuidGenerator"); label(0x1282e4,"g_accountStorage");
        Function f=at(0x1148f4,"GetAccountBySlotIndex"); param(f,0,"accountAllocator",null); param(f,1,"slotIndex",u); if(f!=null) f.setReturnType(ptr(record),src);
        f=at(0x114f6c,"IsIgnorableAccountStorageResult"); param(f,0,"result",u);
        f=at(0x115048,"SynchronizeAccountManagerState"); param(f,0,"accountStorage",null); param(f,1,"accountManager",ptr(mgr));
        f=at(0x1147b4,"SetAccountDefaultStrings"); param(f,0,"accountRecord",ptr(record)); param(f,1,"defaultString",null); param(f,2,"defaultShortString",null);
        f=at(0x114e50,"SynchronizePersistentIdGeneratorState"); param(f,0,"accountStorage",null); param(f,1,"generator",ptr(pid));
        f=at(0x115008,"SynchronizeTransferableIdGeneratorState"); param(f,0,"accountStorage",null); param(f,1,"generator",ptr(tid));
        f=at(0x1151fc,"SynchronizeUuidGeneratorState"); param(f,0,"accountStorage",null); param(f,1,"generator",ptr(uuid));
        param(named("AdvancePersistentIdCounter"),0,"generator",ptr(pid)); param(named("GenerateTransferableId"),0,"generator",ptr(tid));
        f=named("GenerateAccountUuid"); param(f,0,"generator",ptr(uuid)); param(f,1,"outUuid",null);
        f=named("CreateAccount"); param(f,0,"accountManager",ptr(mgr)); param(f,1,"commitImmediately",null);
        f=named("CopyAccountManagerState"); param(f,0,"outStoredState",null); param(f,1,"accountManager",ptr(mgr));
        param(named("AllocateUniquePersistentId"),0,"accountManager",ptr(mgr)); param(named("AllocateUniqueTransferableId"),0,"accountManager",ptr(mgr));
        f=named("CreateConsoleAccount"); if(f!=null) f.setComment("ACT 0x0402: CreateAccount(manager, 0, ...); persists uncommitted account. Allocation failure 0xC8A14D92. Return ABI requires separate instruction-level verification.");
    }
    @Override public void run() throws Exception {
        if(currentProgram.getDefaultPointerSize()!=4 || !currentProgram.getLanguageID().toString().startsWith("ARM")) throw new IllegalStateException("Expected 32-bit ARM ACT program");
        Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2"); Files.createDirectories(dir);
        Path out=Files.createTempFile(dir,"ApplyActConsoleAccountMetadataV2-",".txt");
        try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(out))) { log=w; dtm=currentProgram.getDataTypeManager(); int tx=currentProgram.startTransaction("ACT console account metadata"); boolean ok=false; try { apply(); ok=true; note("Completed"); } finally { currentProgram.endTransaction(tx,ok); } }
        println("Report: "+out);
    }
}
