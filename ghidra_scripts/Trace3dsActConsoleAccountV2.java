// Trace ACT service registration, callbacks and command dispatch.
// @category Nintendo.CTR.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.scalar.Scalar;
import java.util.*;
import java.io.*;
import java.nio.file.*;
import java.nio.charset.StandardCharsets;

public class Trace3dsActConsoleAccountV2 extends GhidraScript {
    private PrintWriter out;
    private final Set<Function> targets = new LinkedHashSet<>();
    private Address addr(long n) { return currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(n); }
    private void add(Address a) {
        Function f = getFunctionContaining(a);
        if (f != null) targets.add(f);
    }
    private void refs(Address a) {
        for (Reference r : getReferencesTo(a)) {
            out.printf("  XREF %s %s%n", r.getFromAddress(), r.getReferenceType());
            add(r.getFromAddress());
        }
    }
    private void table(String name, long start, int size) throws Exception {
        out.printf("%n=== %s @ %08X ===%n", name, start);
        for (int i=0;i<size;i+=4) {
            monitor.checkCancelled();
            Address a=addr(start+i);
            if (!currentProgram.getMemory().contains(a)) continue;
            try {
                long v=Integer.toUnsignedLong(currentProgram.getMemory().getInt(a));
                Address p=addr(v & ~1L);
                Function f=getFunctionAt(p);
                String extra="";
                if (f!=null) { targets.add(f); extra=" FUNCTION "+f.getName(); }
                else if (currentProgram.getMemory().contains(p)) {
                    Data d=getDataAt(p);
                    if(d!=null) extra=" DATA "+d.getDefaultValueRepresentation();
                    else extra=" mapped pointer candidate";
                }
                out.printf("%s +%04X = %08X%s%n",a,i,v,extra);
                refs(a);
            } catch (ghidra.program.model.mem.MemoryAccessException e) { out.println(a+" unreadable/uninitialized"); }
        }
    }
    @Override public void run() throws Exception {
        Path directory=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
        Files.createDirectories(directory);
        Path file=Files.createTempFile(directory,"Trace3dsActConsoleAccountV2-",".txt");
        targets.clear();
        try (PrintWriter writer=new PrintWriter(Files.newBufferedWriter(file,StandardCharsets.UTF_8))) {
            out=writer;
            out.println("Program: "+currentProgram.getName()+" base="+currentProgram.getImageBase()+" language="+currentProgram.getLanguageID());
            for(long n:new long[]{0x0010010cL,0x001032b8L,0x00104100L,0x001134dcL}) { add(addr(n)); refs(addr(n)); }
            table("Service descriptors",0x00126024L,0x10);
            table("Callback pointer table (inspection window)",0x00128288L,0x80);
            table("Runtime callback descriptors (inspection window)",0x00140978L,0x110);
            table("Runtime service handles (inspection window)",0x00140a88L,0x10);
            out.println("\n=== Command immediate candidates ===");
            InstructionIterator it=currentProgram.getListing().getInstructions(true);
            while(it.hasNext()) {
                monitor.checkCancelled(); Instruction ins=it.next();
                for(int i=0;i<ins.getNumOperands();i++) for(Object o:ins.getOpObjects(i)) if(o instanceof Scalar) {
                    long v=((Scalar)o).getUnsignedValue();
                    if(v==0x402L || v==0x04020000L) { out.println(ins.getAddress()+" "+ins); add(ins.getAddress()); }
                }
            }
            out.println("\n=== Exact command header data matches ===");
            byte[] pattern={0,0,2,4};
            Address cursor=currentProgram.getMinAddress();
            while(cursor!=null) {
                monitor.checkCancelled();
                Address hit=currentProgram.getMemory().findBytes(cursor,pattern,null,true,monitor);
                if(hit==null) break;
                out.println(hit); refs(hit); add(hit);
                cursor=hit.next();
            }
            for(Function f:new ArrayList<>(targets)) {
                for(Function callee:f.getCalledFunctions(monitor)) targets.add(callee);
            }
            DecompInterface dec=new DecompInterface();
            try {
                if(!dec.openProgram(currentProgram)) { out.println("Decompiler initialization failed"); return; }
                for(Function f:targets) {
                    monitor.checkCancelled();
                    out.printf("%n=== %s @ %s ===%n",f.getName(),f.getEntryPoint());
                    DecompileResults result=dec.decompileFunction(f,30,monitor);
                    if(result.decompileCompleted() && result.getDecompiledFunction()!=null) out.println(result.getDecompiledFunction().getC());
                    else out.println("Decompile failed: "+result.getErrorMessage());
                    out.flush();
                }
            } finally { dec.dispose(); }
            if(writer.checkError()) throw new IOException("Report write failed: "+file);
        } finally {
            println("ACT report path: "+file.toAbsolutePath());
        }
    }
}
