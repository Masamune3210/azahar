// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.lang.Register;
import ghidra.app.decompiler.*;
import java.math.BigInteger;
import java.nio.file.*;
import java.io.*;
import java.util.*;

public class RecoverActThumbSwitchesV1 extends GhidraScript {
    private Address a(long n) { return toAddr(n); }
    @Override public void run() throws Exception {
        Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
        Files.createDirectories(dir);
        Path report=Files.createTempFile(dir,"RecoverActThumbSwitchesV1-",".txt");
        try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))) {
            Address entry=a(0x10b20c), helper=a(0x114324);
            Register thumb=currentProgram.getRegister("TMode");
            if(thumb==null) throw new IllegalStateException("Not an ARM Thumb program");
            if(getInstructionAt(entry)==null) {
                currentProgram.getProgramContext().setValue(thumb,entry,entry,BigInteger.ONE);
                disassemble(entry);
            }
            Function f=getFunctionAt(entry);
            if(f==null) f=createFunction(entry,"DispatchIpcCommand");
            if(f==null) throw new IllegalStateException("Cannot create dispatcher");
            f.setName("DispatchIpcCommand",SourceType.USER_DEFINED);
            Function h=getFunctionAt(helper);
            if(h!=null) h.setName("ThumbSwitchDispatchU8",SourceType.USER_DEFINED);
            // Export helper instructions first: table interpretation must be checked against actual code.
            w.println("Helper instructions:");
            Instruction hi=getInstructionAt(helper);
            for(int i=0;i<24 && hi!=null;i++,hi=hi.getNext()) w.println(hi.getAddress()+" "+hi);
            Set<Address> seen=new HashSet<>();
            for(int pass=0;pass<12;pass++) {
                int added=0;
                for(Reference ref:getReferencesTo(helper)) {
                    monitor.checkCancelled();
                    Address site=ref.getFromAddress();
                    if(site.compareTo(entry)<0 || site.compareTo(a(0x10fc68))>=0 || seen.contains(site)) continue;
                    Instruction call=getInstructionAt(site);
                    if(call==null || !call.getFlowType().isCall()) continue;
                    seen.add(site);
                    Address lr=site.add(call.getLength());
                    int limit=Byte.toUnsignedInt(currentProgram.getMemory().getByte(lr.subtract(1)));
                    w.printf("%nSwitch %s LR=%s candidate limit=%d%n",site,lr,limit);
                    // Report candidates without rewriting the switch: helper layout is not yet independently verified.
                    for(int i=0;i<=limit;i++) {
                        Address cell=lr.add(i);
                        int offset=Byte.toUnsignedInt(currentProgram.getMemory().getByte(cell));
                        Address target=lr.add(offset*2L);
                        w.printf("index=%d cell=%s offset=%d candidate=%s%n",i,cell,offset,target);
                    }
                    added++;
                }
                if(added==0) break;
            }
            w.println("\nDispatcher listing (including undefined bytes and literal pools):");
            Address end=a(0x10fc68);
            for(Address p=entry;p.compareTo(end)<0;) {
                monitor.checkCancelled();
                Instruction ins=getInstructionAt(p);
                if(ins!=null) {
                    w.println(p+" "+ins);
                    p=p.add(ins.getLength());
                } else {
                    try { w.printf("%s .byte %02x%n",p,Byte.toUnsignedInt(currentProgram.getMemory().getByte(p))); }
                    catch(Exception e) { w.println(p+" unreadable"); }
                    p=p.add(1);
                }
            }
            w.println("\nDispatcher decompilation:");
            DecompInterface dec=new DecompInterface();
            try {
                if(dec.openProgram(currentProgram)) {
                    DecompileResults r=dec.decompileFunction(f,60,monitor);
                    if(r.decompileCompleted() && r.getDecompiledFunction()!=null) w.println(r.getDecompiledFunction().getC());
                    else w.println(r.getErrorMessage());
                }
            } finally { dec.dispose(); }
        } finally { println("ACT switch report: "+report); }
    }
}
