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

public class RecoverActThumbSwitchesV3 extends GhidraScript {
    private int u8(Address a) throws Exception { return Byte.toUnsignedInt(currentProgram.getMemory().getByte(a)); }
    public void run() throws Exception {
        Path dir=Paths.get("G:\\Users\\Johnny\\Downloads\\2");
        Files.createDirectories(dir);
        Path report=Files.createTempFile(dir,"RecoverActThumbSwitchesV3-",".txt");
        Address helper=toAddr(0x114324), start=toAddr(0x10b20c), end=toAddr(0x10fc68);
        Register thumb=currentProgram.getRegister("TMode");
        if(thumb==null) throw new IllegalStateException("ARM TMode missing");
        try(PrintWriter w=new PrintWriter(Files.newBufferedWriter(report))) {
            Set<Address> done=new HashSet<>();
            for(int pass=0;pass<16;pass++) {
                int count=0;
                for(Reference ref:getReferencesTo(helper)) {
                    monitor.checkCancelled();
                    Address site=ref.getFromAddress();
                    if(site.compareTo(start)<0 || site.compareTo(end)>=0 || done.contains(site)) continue;
                    Instruction call=getInstructionAt(site);
                    if(call==null || !call.getFlowType().isCall()) continue;
                    Address base=site.add(call.getLength());
                    int limit=u8(base);
                    Address tableEnd=base.add(limit+1);
                    Map<Address,List<Integer>> cases=new LinkedHashMap<>();
                    boolean valid=tableEnd.compareTo(end)<0;
                    for(int i=0;valid && i<=limit;i++) {
                        Address target=base.add(2L*u8(base.add(1+i)));
                        if(target.compareTo(tableEnd)<=0 || target.compareTo(end)>=0) { valid=false; break; }
                        cases.computeIfAbsent(target,k->new ArrayList<>()).add(i);
                    }
                    done.add(site);
                    w.printf("Switch %s table %s limit %d valid=%s%n",site,base,limit,valid);
                    if(!valid) continue;
                    count++;
                    for(Map.Entry<Address,List<Integer>> e:cases.entrySet()) {
                        Address target=e.getKey();
                        w.println("  "+e.getValue()+" -> "+target+(e.getValue().contains(limit)?" DEFAULT":""));
                        if(getInstructionAt(target)==null && currentProgram.getListing().getDefinedDataAt(target)==null) {
                            currentProgram.getProgramContext().setValue(thumb,target,target,BigInteger.ONE);
                            disassemble(target);
                        }
                        currentProgram.getReferenceManager().addMemoryReference(site,target,RefType.COMPUTED_JUMP,SourceType.USER_DEFINED,-1);
                        Instruction ins=getInstructionAt(target);
                        for(int j=0;j<24 && ins!=null;j++,ins=ins.getNext()) {
                            w.println("    "+ins.getAddress()+" "+ins);
                            if(ins.getFlowType().isTerminal() || ins.getFlowType().isJump()) break;
                        }
                    }
                    setPlateComment(site,"Thumb U8 switch: "+limit+" explicit cases, final entry default; table "+base);
                }
                if(count==0) break;
            }
            Function f=getFunctionAt(start);
            if(f!=null) {
                DecompInterface dec=new DecompInterface();
                try {
                    if(dec.openProgram(currentProgram)) {
                        DecompileResults r=dec.decompileFunction(f,60,monitor);
                        w.println(r.decompileCompleted() && r.getDecompiledFunction()!=null?r.getDecompiledFunction().getC():r.getErrorMessage());
                    }
                } finally {dec.dispose();}
            }
        } finally {println("ACT switch report: "+report);}
    }
}
