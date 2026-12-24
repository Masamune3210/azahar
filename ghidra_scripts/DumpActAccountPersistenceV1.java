// @category Nintendo.3DS.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class DumpActAccountPersistenceV1 extends GhidraScript {
    public void run() throws Exception {
        Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
        Files.createDirectories(dir);
        Path out=Files.createTempFile(dir,"DumpActAccountPersistenceV1-",".txt");
        DecompInterface dec=new DecompInterface();
        dec.openProgram(currentProgram);
        Set<Address> seen=new HashSet<>();
        Set<Address> dataSeen=new HashSet<>();
        ArrayDeque<Function> queue=new ArrayDeque<>();
        Map<Address,Integer> depth=new HashMap<>();
        try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(out))) {
            for(Function f:currentProgram.getFunctionManager().getFunctions(true)) {
                String n=f.getName().toLowerCase(Locale.ROOT);
                if(n.matches(".*(createaccount|createconsoleaccount|saveaccountdata|formataccountdirectory|synchronizeaccount|synchronize.*generator|copyaccountmanager|serializeaccount|deserializeaccount|initializeaccount|initialize.*generator|restore.*generator).*")) {
                    queue.add(f); depth.put(f.getEntryPoint(),0);
                }
            }
            while(!queue.isEmpty() && seen.size()<100 && !monitor.isCancelled()) {
                Function f=queue.remove(); Address entry=f.getEntryPoint();
                if(!seen.add(entry)) continue;
                int d=depth.get(entry);
                w.println("\nFUNCTION "+f.getName()+" "+entry+" depth="+d);
                DecompileResults r=dec.decompileFunction(f,30,monitor);
                if(r.decompileCompleted()) w.println(r.getDecompiledFunction().getC());
                else w.println(r.getErrorMessage());
                InstructionIterator it=currentProgram.getListing().getInstructions(f.getBody(),true);
                while(it.hasNext()) {
                    Instruction ins=it.next();
                    for(Reference ref:ins.getReferencesFrom()) {
                        Address a=ref.getToAddress();
                        if(ref.getReferenceType().isCall() && d<2) {
                            Function target=getFunctionAt(a);
                            if(target!=null && !depth.containsKey(a)) { depth.put(a,d+1); queue.add(target); }
                        }
                        if(!ref.getReferenceType().isData() || !dataSeen.add(a) || !currentProgram.getMemory().contains(a)) continue;
                        w.println("DATA "+ins.getAddress()+" -> "+a);
                        Data item=currentProgram.getListing().getDataContaining(a);
                        if(item!=null) w.println("  "+item.getDataType()+" "+item.getDefaultValueRepresentation());
                        try {
                            byte[] bytes=new byte[128]; int count=currentProgram.getMemory().getBytes(a,bytes);
                            for(int i=0;i<count;i+=16) {
                                w.printf("%s ",a.add(i)); StringBuilder ascii=new StringBuilder();
                                for(int j=i;j<Math.min(i+16,count);j++) { int v=bytes[j]&255; w.printf("%02x ",v); ascii.append(v>=32&&v<127?(char)v:'.'); }
                                w.println(" "+ascii);
                            }
                            for(int i=0;i+3<count;i+=4) {
                                long v=(bytes[i]&255L)|((bytes[i+1]&255L)<<8)|((bytes[i+2]&255L)<<16)|((bytes[i+3]&255L)<<24);
                                Address p=toAddr(v);
                                Data target=currentProgram.getListing().getDataContaining(p);
                                if(target!=null) w.println("  pointer +"+Integer.toHexString(i)+" -> "+p+" "+target.getDefaultValueRepresentation());
                            }
                        } catch(Exception e) { w.println("  unreadable: "+e.getMessage()); }
                    }
                }
            }
            w.println("Functions dumped: "+seen.size()+"; pending: "+queue.size());
        } finally { dec.dispose(); }
        println("Report: "+out);
    }
}
