// Creates functions that auto-analysis left out. Run with -Write; "dry" as arg 2 only counts.
// Arg 1: output TSV listing every function created (address, evidence).
//
// Auto-analysis creates a function where it sees a call. Code that is only reached through a
// pointer (a virtual table, a callback table, an exception-handling table) is often disassembled
// but left outside any function, or not disassembled at all. This script walks every executable
// block and looks at each start of such code:
//
//   data-ref    a data reference points at it (virtual tables, pointer tables, unwind tables)
//   call-ref    a call points at it
//   jump-ref    only unconditional jumps from other functions point at it (a tail call)
//   boundary    nothing points at it, but it is 16-byte aligned, the instruction before it
//               does not fall through into it, and Ghidra's pseudo-disassembler accepts it as
//               a subroutine. The compiler aligns functions to 16 bytes; unreferenced code that
//               is not aligned is nearly always the rest of a function that follows a call
//               Ghidra took as non-returning, so it is left alone. Aligned code after such a
//               call is still taken, which can be wrong
//
// A data reference here means a pointer to the address: an instruction that reads or writes the
// address is not evidence. A start that a conditional jump, a jump table or a fall-through
// reaches is a piece of another function and is left alone. A call overrides a conditional
// jump or a jump table; a call or a pointer overrides a fall-through. Undefined bytes are only tried when something refers to them, or when they are
// 16-byte aligned, follow padding and pass the pseudo-disassembler. The pass repeats until it
// creates nothing new, because each new function can add references. The totals line gives the
// functions created over all passes and the skips of the last pass. A dry run counts every
// candidate of one pass, so it counts starts that a real run would absorb into a new function.
//@category Spode

import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

import ghidra.app.script.GhidraScript;
import ghidra.app.util.PseudoDisassembler;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.*;

public class DiscoverFunctions extends GhidraScript {

    private Listing listing;
    private FunctionManager fm;
    private ReferenceManager rm;
    private PseudoDisassembler pseudo;

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) throw new IllegalArgumentException("usage: DiscoverFunctions.java <out.tsv> [dry]");
        boolean dry = args.length > 1 && args[1].equals("dry");
        listing = currentProgram.getListing();
        fm = currentProgram.getFunctionManager();
        rm = currentProgram.getReferenceManager();
        pseudo = new PseudoDisassembler(currentProgram);
        Path out = Paths.get(args[0]);
        Files.createDirectories(out.toAbsolutePath().getParent());
        Map<String, Integer> totals = new TreeMap<>();
        try (PrintWriter w = new PrintWriter(Files.newBufferedWriter(out, StandardCharsets.UTF_8))) {
            w.println("address\tevidence");
            boolean settled = false;
            for (int pass = 1; pass <= 20 && !settled; pass++) {
                Map<String, Integer> counts = new TreeMap<>();
                for (MemoryBlock block : currentProgram.getMemory().getBlocks()) {
                    if (block.isExecute() && block.isInitialized()) scan(block, dry, w, counts);
                }
                println("pass " + pass + ": " + counts);
                int created = 0;
                totals.keySet().removeIf(k -> k.startsWith("skip") || k.startsWith("failed"));
                for (Map.Entry<String, Integer> e : counts.entrySet()) {
                    boolean made = !e.getKey().startsWith("skip") && !e.getKey().startsWith("failed");
                    if (made) created += e.getValue();
                    if (made) totals.merge(e.getKey(), e.getValue(), Integer::sum);
                    else totals.put(e.getKey(), e.getValue());   // skips: the last pass only
                }
                settled = created == 0 || dry;
            }
            if (!settled) println("WARNING: still creating functions after 20 passes; run it again");
        }
        int functions = 0;
        for (Function f : fm.getFunctions(true)) if (!f.isExternal()) functions++;
        println((dry ? "dry run " : "") + "totals: " + totals + " functions now: " + functions);
    }

    private void scan(MemoryBlock block, boolean dry, PrintWriter w, Map<String, Integer> counts) throws Exception {
        Address a = block.getStart();
        boolean prevLoose = false;     // the code unit before this one is code outside a function
        while (a != null && block.contains(a)) {
            monitor.checkCancelled();
            CodeUnit cu = listing.getCodeUnitAt(a);
            int len = cu == null ? 1 : cu.getLength();
            boolean loose = false;
            if (cu instanceof Instruction) {
                if (fm.getFunctionContaining(a) == null) {
                    loose = true;
                    Instruction before = ((Instruction) cu).getPrevious();
                    boolean fallsInto = before != null && before.getFallThrough() != null
                        && before.getFallThrough().equals(a);
                    if (!fallsInto || !prevLoose || pointedAt(a)) {
                        String why = evidence(a, true);
                        if (fallsInto && !why.equals("call-ref") && !why.equals("data-ref")) why = "skip-fallthrough";
                        if (!why.startsWith("skip")) why = create(a, why, dry, w);
                        counts.merge(why, 1, Integer::sum);
                        if (!dry && fm.getFunctionContaining(a) != null) loose = false;
                    }
                }
            } else if (!(cu instanceof Data && ((Data) cu).isDefined())) {
                byte b = block.getByte(a);
                boolean pad = b == (byte) 0xCC || b == (byte) 0x90;
                if (!pad && startsUndefinedRun(a, block)) {
                    String why = evidence(a, false);
                    if (!why.startsWith("skip")) why = create(a, why, dry, w);
                    counts.merge(why.startsWith("skip") ? "skip-undefined" : why, 1, Integer::sum);
                    CodeUnit now = listing.getCodeUnitAt(a);
                    if (now != null) len = now.getLength();
                }
            }
            prevLoose = loose;
            try { a = a.addNoWrap(len); } catch (AddressOverflowException e) { a = null; }
        }
    }

    private boolean startsUndefinedRun(Address a, MemoryBlock block) throws Exception {
        Address p = a.previous();
        if (p == null || !block.contains(p)) return true;
        CodeUnit cu = listing.getCodeUnitContaining(p);
        if (cu instanceof Instruction || (cu instanceof Data && ((Data) cu).isDefined())) return true;
        // After padding only an aligned address starts a run; 0xCC and 0x90 also occur inside data.
        byte b = block.getByte(p);
        return (b == (byte) 0xCC || b == (byte) 0x90) && a.getOffset() % 16 == 0;
    }

    /** True if a call or a pointer refers to a. */
    private boolean pointedAt(Address a) {
        for (Reference r : rm.getReferencesTo(a)) {
            RefType t = r.getReferenceType();
            if (t.isCall() || (t.isData() && !t.isRead() && !t.isWrite())) return true;
        }
        return false;
    }

    /** Why the code at a looks like a function start, or a "skip-..." reason. */
    private String evidence(Address a, boolean isInstruction) throws Exception {
        boolean data = false, call = false, jump = false, conditional = false;
        for (Reference r : rm.getReferencesTo(a)) {
            RefType t = r.getReferenceType();
            if (t.isCall()) call = true;
            else if (t.isJump()) {
                if (t.isConditional() || fm.getFunctionContaining(r.getFromAddress()) == null) conditional = true;
                else jump = true;
            }
            else if (t.isData() && !t.isRead() && !t.isWrite()) {
                // A pointer stored inside an executable block is a jump-table entry, so its
                // target is a switch case. A pointer operand of an instruction is not.
                MemoryBlock from = currentProgram.getMemory().getBlock(r.getFromAddress());
                boolean table = from != null && from.isExecute()
                    && listing.getInstructionContaining(r.getFromAddress()) == null;
                if (table) conditional = true; else data = true;
            }
        }
        if (conditional && !call) return "skip-conditional-jump";
        if (!pseudo.isValidSubroutine(a, true)) return "skip-not-valid-code";
        if (call) return "call-ref";
        if (data) return "data-ref";
        if (jump) return "jump-ref";
        if (isInstruction) {
            Instruction before = listing.getInstructionBefore(a);
            if (a.getOffset() % 16 != 0) return "skip-unaligned";
            if (before == null || before.getFallThrough() == null
                || !before.getMaxAddress().next().equals(a)) return "boundary";
            return "skip-no-boundary";
        }
        Address p = a.previous();
        if (p == null || !currentProgram.getMemory().contains(p)) return "skip-no-evidence";
        byte b = currentProgram.getMemory().getByte(p);
        if (a.getOffset() % 16 == 0 && (b == (byte) 0xCC || b == (byte) 0x90)) return "boundary";
        return "skip-no-evidence";
    }

    private String create(Address a, String why, boolean dry, PrintWriter w) throws Exception {
        if (dry) return why;
        if (listing.getInstructionAt(a) == null) disassemble(a);
        if (listing.getInstructionAt(a) == null) return "failed-disassembly";
        Function f = createFunction(a, null);
        if (f == null) return "failed-create";
        w.println(a + "\t" + why);
        return why;
    }
}
