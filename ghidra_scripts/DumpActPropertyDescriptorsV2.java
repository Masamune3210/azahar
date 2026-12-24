// @category Nintendo.3DS.ACT
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class DumpActPropertyDescriptorsV2 extends GhidraScript {
    public void run() throws Exception {
        Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
        Files.createDirectories(dir);
        Path out=Files.createTempFile(dir,"DumpActPropertyDescriptorsV2-",".txt");
        DecompInterface dec=new DecompInterface();
        dec.openProgram(currentProgram);
        try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(out))) {
            for(Function f:currentProgram.getFunctionManager().getFunctions(true)) {
                String n=f.getName().toLowerCase(Locale.ROOT);
                if(!n.matches(".*(property|serializ|formataccountdirectory|initializeaccountrecord|persistentid|transferableid|uuidgenerator).*")) continue;
                if(monitor.isCancelled()) break;
                w.println("\nFUNCTION "+f.getName()+" "+f.getEntryPoint());
                DecompileResults r=dec.decompileFunction(f,20,monitor);
                if(r.decompileCompleted()) w.println(r.getDecompiledFunction().getC());
            }
            // Dump the entire known descriptor/string region, including pointers
            // which Ghidra has not recognized as references.
            for(long v=0x00126000L;v<0x00128298L;v+=16) {
                Address a=toAddr(v);
                byte[] b=new byte[16];
                try { currentProgram.getMemory().getBytes(a,b); } catch(Exception e) { continue; }
                w.printf("%s ",a);
                StringBuilder s=new StringBuilder();
                for(byte x:b) { int u=x&255; w.printf("%02x ",u); s.append(u>=32&&u<127?(char)u:'.'); }
                w.println(s);
                for(int i=0;i<16;i+=4) {
                    long p=(b[i]&255L)|((b[i+1]&255L)<<8)|((b[i+2]&255L)<<16)|((b[i+3]&255L)<<24);
                    if(p<0x100000L||p>=0x128298L) continue;
                    Address t=toAddr(p&~1L);
                    Function f=getFunctionAt(t);
                    if(f!=null) w.println("  +"+i+" -> "+f.getName()+" "+t);
                    else {
                        StringBuilder str=new StringBuilder();
                        try { for(int j=0;j<100;j++) { int c=currentProgram.getMemory().getByte(toAddr(p+j))&255; if(c<32||c>126) break; str.append((char)c); } } catch(Exception e) {}
                        if(str.length()>2) w.println("  +"+i+" -> "+toAddr(p)+" "+str);
                    }
                }
            }
        } finally { dec.dispose(); }
        println("Report: "+out);
    }
}
