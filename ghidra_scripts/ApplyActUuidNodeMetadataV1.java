// @category Nintendo.3DS.ACT
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.data.*;
import java.nio.file.*;
import java.io.*;

public class ApplyActUuidNodeMetadataV1 extends GhidraScript {
    private PrintWriter log;
    private void note(String s) { println(s); log.println(s); }
    private void apply(long address,String name,String comment,String... params) throws Exception {
        Function f=getFunctionAt(toAddr(address));
        if(f==null) { note("Missing function "+Long.toHexString(address)); return; }
        if(f.getName().startsWith("FUN_")) f.setName(name,SourceType.USER_DEFINED);
        for(int i=0;i<params.length && i<f.getParameterCount();i++)
            if(!params[i].isEmpty()) f.getParameter(i).setName(params[i],SourceType.USER_DEFINED);
        f.setComment(comment);
        note("Applied "+f.getName()+" at "+f.getEntryPoint());
    }
    public void run() throws Exception {
        if(currentProgram.getDefaultPointerSize()!=4 || !currentProgram.getLanguageID().toString().startsWith("ARM")) throw new IllegalStateException("Expected ARM ACT");
        Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2"); Files.createDirectories(dir);
        Path report=Files.createTempFile(dir,"ApplyActUuidNodeMetadataV1-",".txt");
        try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))) {
            log=w;
            apply(0x104d60,"EncodeUuidNode","Node bytes: 01, platformId & 1, deviceId in big-endian order. Preserve unresolved return ABI.","","platformId","deviceId","outNode");
            apply(0x113934,"GetPlatformId","Writes zero to output byte in this firmware. Callers interpret return as Result; return ABI unresolved.","outPlatformId");
            apply(0x101858,"InitializeDeviceIdentity","Initializes device identity fields; +0x300 device ID, +0x304 serial string, +0x318 system version.","deviceIdentity");
            apply(0x1018b2,"InitializeDeviceIdentityStorage","Initializes device identity storage.","deviceIdentity");
            for(Function f:currentProgram.getFunctionManager().getFunctions(true)) {
                if(f.getName().equals("EncodeTimeBasedUuid")) {
                    String[] names={"","outUuid","timestampLow","timestampHigh","clockSequence","platformId","deviceId"};
                    for(int i=0;i<names.length && i<f.getParameterCount();i++) if(!names[i].isEmpty()) f.getParameter(i).setName(names[i],SourceType.USER_DEFINED);
                    f.setComment("Version 1 UUID; big-endian timestamp, RFC variant clock sequence, device-derived node.");
                    note("Applied "+f.getName());
                }
            }
            Symbol s=currentProgram.getSymbolTable().getPrimarySymbol(toAddr(0x128300));
            if(s==null || s.getSource()!=SourceType.USER_DEFINED) createLabel(toAddr(0x128300),"g_deviceIdentity",true,SourceType.USER_DEFINED);
            note("Device identity pointer: 0x128300");
            note("Completed");
        }
        println("Report: "+report);
    }
}
