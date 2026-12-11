// Exports what functions point at, other than by calling: strings and other functions. It is
// the evidence tag-libraries.py uses to tell library code from game code. Read-only.
// Arg 1: output folder. Files, tab-separated with a header row:
//   strings.tsv      address, text (printable ASCII or UTF-16 strings of 4 to 300 characters that
//                    a function refers to; tabs and line breaks are replaced by spaces)
//   string_refs.tsv  function, string (one row per function and string it refers to, directly
//                    or through one pointer, as with the first entry of a table of messages)
//   pointer_refs.tsv function, target (one row per function and other function whose address
//                    one of its instructions holds as a value, as when it fills in a callback)
//   table_refs.tsv   function, address (one row per function and address it refers to where a
//                    pointer to a function is stored, as when a constructor sets a virtual table)
// A string is found from the reference, not from Ghidra's data types, so strings that analysis
// left undefined are included.
//@category Spode

import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.*;

public class ExportRefs extends GhidraScript {

    private Memory mem;

    /** The string at a, or null. Tries one-byte characters first, then two-byte. */
    private String read(Address a) {
        for (int width = 1; width <= 2; width++) {
            StringBuilder s = new StringBuilder();
            try {
                for (Address p = a; s.length() <= 300; p = p.add(width)) {
                    int c = width == 1 ? mem.getByte(p) & 0xff : mem.getShort(p) & 0xffff;
                    if (c == 0) break;
                    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
                    if (c < 0x20 || c > 0x7e) { s.setLength(0); break; }
                    s.append((char) c);
                }
            } catch (Exception e) {
                s.setLength(0);
            }
            if (s.length() >= 4 && s.length() <= 300) return s.toString();
        }
        return null;
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) throw new IllegalArgumentException("usage: ExportStrings.java <outDir>");
        Path dir = Paths.get(args[0]);
        Files.createDirectories(dir);
        mem = currentProgram.getMemory();
        FunctionManager fm = currentProgram.getFunctionManager();
        ReferenceManager rm = currentProgram.getReferenceManager();
        Map<Address, String> strings = new TreeMap<>();
        Set<Address> notStrings = new HashSet<>();
        long rows = 0, pointerRows = 0, tableRows = 0;
        try (PrintWriter w = new PrintWriter(Files.newBufferedWriter(dir.resolve("string_refs.tsv"), StandardCharsets.UTF_8));
             PrintWriter pw = new PrintWriter(Files.newBufferedWriter(dir.resolve("pointer_refs.tsv"), StandardCharsets.UTF_8));
             PrintWriter tw = new PrintWriter(Files.newBufferedWriter(dir.resolve("table_refs.tsv"), StandardCharsets.UTF_8))) {
            tw.println("function\taddress");
            w.println("function\tstring");
            pw.println("function\ttarget");
            for (Function f : fm.getFunctions(true)) {
                monitor.checkCancelled();
                Set<Address> seen = new HashSet<>();
                AddressIterator it = rm.getReferenceSourceIterator(f.getBody(), true);
                while (it.hasNext()) {
                    for (Reference r : rm.getReferencesFrom(it.next())) {
                        Address to = r.getToAddress();
                        RefType t = r.getReferenceType();
                        if (!t.isData() || !to.isMemoryAddress() || notStrings.contains(to)) continue;
                        if (!t.isRead() && !t.isWrite() && fm.getFunctionAt(to) != null && !to.equals(f.getEntryPoint())) {
                            if (seen.add(to)) { pw.println(f.getEntryPoint() + "\t" + to); pointerRows++; }
                            continue;
                        }
                        MemoryBlock b = mem.getBlock(to);
                        if (b == null || !b.isInitialized() || b.isExecute()) continue;
                        String s = strings.get(to);
                        if (s == null) s = read(to);
                        if (s == null) {
                            // Not a string: perhaps a pointer to one.
                            Address via = null;
                            try {
                                via = to.getNewAddress(mem.getInt(to) & 0xffffffffL);
                            } catch (Exception e) {
                                // not readable; via stays null
                            }
                            if (via != null && fm.getFunctionAt(via) != null) {
                                if (seen.add(to)) { tw.println(f.getEntryPoint() + "\t" + to); tableRows++; }
                                continue;
                            }
                            MemoryBlock vb = via == null ? null : mem.getBlock(via);
                            if (vb != null && vb.isInitialized() && !vb.isExecute()) {
                                s = strings.get(via);
                                if (s == null) s = read(via);
                            }
                            if (s == null) { notStrings.add(to); continue; }
                            to = via;
                        }
                        strings.put(to, s);
                        if (seen.add(to)) { w.println(f.getEntryPoint() + "\t" + to); rows++; }
                    }
                }
            }
        }
        try (PrintWriter w = new PrintWriter(Files.newBufferedWriter(dir.resolve("strings.tsv"), StandardCharsets.UTF_8))) {
            w.println("address\ttext");
            for (Map.Entry<Address, String> e : strings.entrySet()) w.println(e.getKey() + "\t" + e.getValue());
        }
        println("strings=" + strings.size() + " stringRefs=" + rows + " pointerRefs=" + pointerRows + " tableRefs=" + tableRows);
    }
}
