// Dump the ACT creation ABI and native account initialization/serialization.
// @category ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.io.*;
import java.nio.file.*;

public class DumpActCreationContractV3 extends GhidraScript {
    @Override public void run() throws Exception {
        Path dir = Paths.get("G:\\Users\\Johnny\\Downloads\\2");
        Files.createDirectories(dir);
        Path out = Files.createTempFile(dir, "DumpActCreationContractV3-", ".txt");
        DecompInterface dec = new DecompInterface();
        dec.openProgram(currentProgram);
        try (PrintWriter w = new PrintWriter(Files.newBufferedWriter(out))) {
            long[] targets = {0x108fc8L,0x116464L,0x114e9cL,0x114dccL,0x1154c8L,0x102870L,0x102a68L,0x102ab4L,0x108f38L};
            java.util.Set<ghidra.program.model.address.Address> seen = new java.util.HashSet<>();
            java.util.ArrayDeque<Function> queue = new java.util.ArrayDeque<>();
            for(long n: targets) {
                Function f = getFunctionAt(toAddr(n));
                if(f != null) queue.add(f); else w.println("Missing function: "+Long.toHexString(n));
            }
            int count=0;
            while(!queue.isEmpty() && count<90 && !monitor.isCancelled()) {
                Function f=queue.remove();
                if(!seen.add(f.getEntryPoint())) continue;
                count++;
                w.println("\n=== "+f.getEntryPoint()+" "+f.getName()+" ===");
                DecompileResults r=dec.decompileFunction(f,30,monitor);
                if(r.decompileCompleted()) w.println(r.getDecompiledFunction().getC());
                else w.println(r.getErrorMessage());
                InstructionIterator it=currentProgram.getListing().getInstructions(f.getBody(),true);
                while(it.hasNext()) {
                    Instruction ins=it.next();
                    w.println(ins.getAddress()+" "+ins);
                }
                if(count<=targets.length) {
                    for(Function callee:f.getCalledFunctions(monitor)) {
                        if(!callee.isExternal() && !seen.contains(callee.getEntryPoint())) queue.add(callee);
                    }
                }
            }
        } finally { dec.dispose(); }
        println("Wrote "+out);
    }
}
