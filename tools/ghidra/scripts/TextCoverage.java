// Reports how much of each executable block is covered by functions. Read-only.
// For every executable memory block it counts bytes inside function bodies, bytes that are
// instructions outside any function, bytes that are defined data, padding bytes (0xCC or 0x90
// runs that are undefined), and other undefined bytes. The last number is where missed
// functions hide.
//@category Spode

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;

public class TextCoverage extends GhidraScript {

    @Override
    public void run() throws Exception {
        Listing listing = currentProgram.getListing();
        FunctionManager fm = currentProgram.getFunctionManager();
        int functions = 0, thunks = 0;
        for (Function f : fm.getFunctions(true)) {
            if (f.isExternal()) continue;
            functions++;
            if (f.isThunk()) thunks++;
        }
        println("functions=" + functions + " thunks=" + thunks);
        for (MemoryBlock block : currentProgram.getMemory().getBlocks()) {
            if (!block.isExecute() || !block.isInitialized()) continue;
            long inFunction = 0, looseCode = 0, data = 0, padding = 0, undefined = 0, undefinedRuns = 0;
            boolean inRun = false;
            Address a = block.getStart();
            while (a != null && block.contains(a)) {
                monitor.checkCancelled();
                CodeUnit cu = listing.getCodeUnitAt(a);
                int len = cu == null ? 1 : cu.getLength();
                boolean isUndefined = false;
                if (cu instanceof Instruction) {
                    if (fm.getFunctionContaining(a) != null) inFunction += len; else looseCode += len;
                } else if (cu instanceof Data && ((Data) cu).isDefined()) {
                    if (fm.getFunctionContaining(a) != null) inFunction += len; else data += len;
                } else {
                    byte b = block.getByte(a);
                    if (b == (byte) 0xCC || b == (byte) 0x90) padding += len;
                    else { undefined += len; isUndefined = true; }
                }
                if (isUndefined && !inRun) undefinedRuns++;
                inRun = isUndefined;
                try { a = a.addNoWrap(len); } catch (AddressOverflowException e) { a = null; }
            }
            println(block.getName() + " size=" + block.getSize() + " inFunctions=" + inFunction
                + " codeOutsideFunctions=" + looseCode + " data=" + data + " padding=" + padding
                + " undefined=" + undefined + " undefinedRuns=" + undefinedRuns);
        }
    }
}
