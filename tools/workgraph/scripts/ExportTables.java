// Exports the tables that build-db.py turns into the SQLite work graph. Read-only.
// Arg 1: output folder. Arg 2 (optional): the TSV that DiscoverFunctions.java wrote.
// Files, all tab-separated with a header row:
//   functions.tsv    address, size, name (with its namespaces), source, thunk, convention,
//                    evidence, kind
//                    (kind: function, or eh-unwind, eh-catch, eh-handler for the pieces the
//                    compiler emits for C++ exception handling, which are not source functions)
//   calls.tsv        caller, callee, count (calls between functions in the image; a thunk is
//                    replaced by the function it jumps to)
//   import_calls.tsv caller, library, name, count (calls that leave the image)
//   classes.tsv      type_descriptor, mangled, name
//   bases.tsv        type_descriptor, position, base_type_descriptor, member_offset
//   vtables.tsv      address, type_descriptor, offset_in_object, slots, kind
//   vtable_slots.tsv vtable, slot, target
// Names come from Ghidra's analysis, the run-time type information in the image and the
// Spore-ModAPI symbol map (source IMPORTED). Nothing else is consulted.
//
// The vtables table holds every run of relocated pointers to functions outside the code. A run
// ends at a slot that something refers to, because that slot starts the next table. Its kind is
//   rtti         preceded by a pointer to a complete-object locator (Microsoft 32-bit run-time
//                type information), which gives the type descriptor (the mangled class name)
//                and the class hierarchy
//   code-loaded  an instruction loads the address of its first slot, as constructors do with a
//                virtual table; plain callback tables look the same
//   data-only    nothing in the code loads it; a table of handlers, or a virtual table Ghidra
//                saw no reference to Exception-handling pieces are
// found from the compiler's function-info records (magic 0x1993052x): their unwind maps list the
// unwind funclets, their try-block maps list the catch blocks, and the code that loads a record's
// address is that function's handler stub.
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

public class ExportTables extends GhidraScript {

    private Memory mem;
    private AddressSpace space;
    private FunctionManager fm;

    private PrintWriter open(Path dir, String name, String header) throws Exception {
        PrintWriter w = new PrintWriter(Files.newBufferedWriter(dir.resolve(name), StandardCharsets.UTF_8));
        w.println(header);
        return w;
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) throw new IllegalArgumentException("usage: ExportTables.java <outDir> [discovered.tsv]");
        Path dir = Paths.get(args[0]);
        Files.createDirectories(dir);
        mem = currentProgram.getMemory();
        space = currentProgram.getAddressFactory().getDefaultAddressSpace();
        fm = currentProgram.getFunctionManager();
        Map<String, String> evidence = new HashMap<>();
        if (args.length > 1) {
            for (String line : Files.readAllLines(Paths.get(args[1]), StandardCharsets.UTF_8)) {
                String[] p = line.split("\t");
                if (p.length == 2) evidence.put(p[0], p[1]);
            }
        }
        Map<Address, String> kinds = exceptionPieces();
        println("functions=" + functions(dir, evidence, kinds));
        println(calls(dir));
        println(rtti(dir));
    }

    private int functions(Path dir, Map<String, String> evidence, Map<Address, String> kinds) throws Exception {
        int n = 0;
        try (PrintWriter w = open(dir, "functions.tsv", "address\tsize\tname\tsource\tthunk\tconvention\tevidence\tkind")) {
            for (Function f : fm.getFunctions(true)) {
                if (f.isExternal()) continue;
                String e = evidence.getOrDefault(f.getEntryPoint().toString(), "analysis");
                w.println(f.getEntryPoint() + "\t" + f.getBody().getNumAddresses() + "\t" + f.getName(true) + "\t"
                    + f.getSymbol().getSource() + "\t"
                    + (f.isThunk() ? 1 : 0) + "\t" + f.getCallingConventionName() + "\t" + e + "\t"
                    + kinds.getOrDefault(f.getEntryPoint(), "function"));
                n++;
            }
        }
        return n;
    }

    /** Entry points of exception-handling pieces, by kind. */
    private Map<Address, String> exceptionPieces() throws Exception {
        Map<Address, String> kinds = new HashMap<>();
        int records = 0;
        for (MemoryBlock block : mem.getBlocks()) {
            if (!block.isInitialized() || block.isExecute()) continue;
            long start = block.getStart().getOffset(), end = block.getEnd().getOffset() - 19;
            for (long at = start; at <= end; at += 4) {
                monitor.checkCancelled();
                long magic = u32(at);
                if (magic < 0x19930520L || magic > 0x19930522L) continue;
                long states = u32(at + 4), unwind = u32(at + 8), tries = u32(at + 12), tryMap = u32(at + 16);
                if (states > 100000 || tries > 10000 || (states > 0 && !inData(unwind)) || (tries > 0 && !inData(tryMap))) continue;
                records++;
                for (long i = 0; i < states && inData(unwind + 8 * i + 4); i++) {
                    mark(kinds, u32(unwind + 8 * i + 4), "eh-unwind");
                }
                for (long i = 0; i < tries && inData(tryMap + 20 * i + 16); i++) {
                    long catches = u32(tryMap + 20 * i + 12), handlers = u32(tryMap + 20 * i + 16);
                    for (long j = 0; j < catches && j < 1000 && inData(handlers + 16 * j + 12); j++) {
                        mark(kinds, u32(handlers + 16 * j + 12), "eh-catch");
                    }
                }
                for (Reference r : currentProgram.getReferenceManager().getReferencesTo(space.getAddress(at))) {
                    Function f = fm.getFunctionContaining(r.getFromAddress());
                    if (f != null) kinds.putIfAbsent(f.getEntryPoint(), "eh-handler");
                }
            }
        }
        println("exceptionRecords=" + records + " pieces=" + kinds.size());
        return kinds;
    }

    private void mark(Map<Address, String> kinds, long target, String kind) {
        if (target == 0) return;
        Function f = fm.getFunctionAt(space.getAddress(target));
        if (f != null) kinds.put(f.getEntryPoint(), kind);
    }

    private String calls(Path dir) throws Exception {
        ReferenceManager rm = currentProgram.getReferenceManager();
        Map<Address, Map<Address, Integer>> edges = new TreeMap<>();
        Map<Address, Map<String, Integer>> imports = new TreeMap<>();
        long sites = 0, noCaller = 0, noCallee = 0, rows = 0, importRows = 0;
        AddressIterator it = rm.getReferenceSourceIterator(mem, true);
        while (it.hasNext()) {
            monitor.checkCancelled();
            Address from = it.next();
            for (Reference r : rm.getReferencesFrom(from)) {
                if (!r.getReferenceType().isCall()) continue;
                sites++;
                Function caller = fm.getFunctionContaining(from);
                if (caller == null) { noCaller++; continue; }
                Function callee = fm.getFunctionAt(r.getToAddress());
                if (callee == null) { noCallee++; continue; }
                if (callee.isThunk()) {
                    Function target = callee.getThunkedFunction(true);
                    if (target != null) callee = target;
                }
                if (callee.isExternal()) {
                    ExternalLocation ext = callee.getExternalLocation();
                    String key = (ext == null ? "" : ext.getLibraryName()) + "\t" + callee.getName();
                    imports.computeIfAbsent(caller.getEntryPoint(), k -> new TreeMap<>()).merge(key, 1, Integer::sum);
                    continue;
                }
                edges.computeIfAbsent(caller.getEntryPoint(), k -> new TreeMap<>())
                    .merge(callee.getEntryPoint(), 1, Integer::sum);
            }
        }
        try (PrintWriter w = open(dir, "calls.tsv", "caller\tcallee\tcount")) {
            for (Map.Entry<Address, Map<Address, Integer>> c : edges.entrySet()) {
                for (Map.Entry<Address, Integer> e : c.getValue().entrySet()) {
                    w.println(c.getKey() + "\t" + e.getKey() + "\t" + e.getValue());
                    rows++;
                }
            }
        }
        try (PrintWriter w = open(dir, "import_calls.tsv", "caller\tlibrary\tname\tcount")) {
            for (Map.Entry<Address, Map<String, Integer>> c : imports.entrySet()) {
                for (Map.Entry<String, Integer> e : c.getValue().entrySet()) {
                    w.println(c.getKey() + "\t" + e.getKey() + "\t" + e.getValue());
                    importRows++;
                }
            }
        }
        return "callSites=" + sites + " edges=" + rows + " importEdges=" + importRows + " sitesOutsideFunctions=" + noCaller
            + " callsToNonFunctions=" + noCallee;
    }

    private long u32(long at) throws Exception {
        return mem.getInt(space.getAddress(at)) & 0xffffffffL;
    }

    private boolean readable(long at) {
        MemoryBlock b = mem.getBlock(space.getAddress(at));
        return b != null && b.isInitialized();
    }

    private boolean inData(long at) {
        MemoryBlock b = mem.getBlock(space.getAddress(at));
        return b != null && b.isInitialized() && !b.isExecute();
    }

    /** The mangled name if at is a type descriptor (".?AV...@@" or ".?AU...@@" after two pointers), else null. */
    private String mangled(long at) throws Exception {
        if (!inData(at) || !inData(at + 8 + 4)) return null;
        StringBuilder s = new StringBuilder();
        for (long p = at + 8; s.length() < 2048 && readable(p); p++) {
            byte b = mem.getByte(space.getAddress(p));
            if (b == 0) break;
            if (b < 0x20 || b > 0x7e) return null;
            s.append((char) b);
        }
        String m = s.toString();
        return (m.startsWith(".?AV") || m.startsWith(".?AU")) && m.endsWith("@@") ? m : null;
    }

    /** Ghidra's name for the class, from the namespace its analyzer gave the type descriptor. */
    private String className(long typeDescriptor, String mangled) {
        Symbol s = currentProgram.getSymbolTable().getPrimarySymbol(space.getAddress(typeDescriptor));
        if (s != null && !s.getParentNamespace().isGlobal()) return s.getParentNamespace().getName(true);
        return mangled;
    }

    private boolean relocated(long at) {
        return currentProgram.getRelocationTable().hasRelocation(space.getAddress(at));
    }

    private boolean loadedByCode(long at) {
        for (Reference r : currentProgram.getReferenceManager().getReferencesTo(space.getAddress(at))) {
            if (currentProgram.getListing().getInstructionContaining(r.getFromAddress()) != null) return true;
        }
        return false;
    }

    private String rtti(Path dir) throws Exception {
        Map<Long, String> classes = new TreeMap<>();
        int tables = 0, slots = 0, baseRows = 0;
        Set<Long> hierarchiesDone = new HashSet<>();
        try (PrintWriter vt = open(dir, "vtables.tsv", "address\ttype_descriptor\toffset_in_object\tslots\tkind");
             PrintWriter vs = open(dir, "vtable_slots.tsv", "vtable\tslot\ttarget");
             PrintWriter bs = open(dir, "bases.tsv", "type_descriptor\tposition\tbase_type_descriptor\tmember_offset")) {
            for (MemoryBlock block : mem.getBlocks()) {
                if (!block.isInitialized() || block.isExecute()) continue;
                long start = block.getStart().getOffset(), end = block.getEnd().getOffset() - 3;
                for (long first = start + 4; first <= end; first += 4) {
                    monitor.checkCancelled();
                    if (fm.getFunctionAt(space.getAddress(u32(first))) == null) continue;
                    // With type information: a complete-object locator (signature 0, offset,
                    // cdOffset, type descriptor, hierarchy) is pointed at from the word before.
                    long locator = u32(first - 4), type = 0, hierarchy = 0;
                    String m = null;
                    if (inData(locator) && inData(locator + 16) && u32(locator) == 0) {
                        type = u32(locator + 12);
                        hierarchy = u32(locator + 16);
                        m = mangled(type);
                        if (m != null && !inData(hierarchy + 12)) m = null;
                    }
                    // Without it: every slot must be a relocated pointer, so a number that
                    // happens to equal a function's address does not start a table.
                    if (m == null && !relocated(first)) continue;
                    String kind = m != null ? "rtti" : loadedByCode(first) ? "code-loaded" : "data-only";
                    if (m != null) classes.put(type, m);
                    int n = 0;
                    for (long slot = first; slot <= end; slot += 4, n++) {
                        Address target = space.getAddress(u32(slot));
                        if (fm.getFunctionAt(target) == null || !relocated(slot)) break;
                        if (n > 0 && currentProgram.getReferenceManager().hasReferencesTo(space.getAddress(slot))) break;
                        vs.println(space.getAddress(first) + "\t" + n + "\t" + target);
                    }
                    vt.println(space.getAddress(first) + "\t" + (m == null ? "" : space.getAddress(type).toString())
                        + "\t" + (m == null ? "" : Long.toString(u32(locator + 4))) + "\t" + n + "\t" + kind);
                    tables++;
                    slots += n;
                    if (n > 1) first += 4L * (n - 1);   // n is 0 when a typed table's first slot is not relocated
                    if (m == null) continue;
                    if (hierarchiesDone.add(type)) {
                        long count = u32(hierarchy + 8), array = u32(hierarchy + 12);
                        for (long i = 0; i < count && i < 256 && inData(array + 4 * i); i++) {
                            long base = u32(array + 4 * i);
                            if (!inData(base + 8)) break;
                            String bm = mangled(u32(base));
                            if (bm == null) break;
                            classes.putIfAbsent(u32(base), bm);
                            bs.println(space.getAddress(type) + "\t" + i + "\t" + space.getAddress(u32(base)) + "\t" + (int) u32(base + 8));
                            baseRows++;
                        }
                    }
                }
            }
        }
        try (PrintWriter w = open(dir, "classes.tsv", "type_descriptor\tmangled\tname")) {
            for (Map.Entry<Long, String> c : classes.entrySet()) {
                w.println(space.getAddress(c.getKey()) + "\t" + c.getValue() + "\t" + className(c.getKey(), c.getValue()));
            }
        }
        return "classes=" + classes.size() + " vtables=" + tables + " vtableSlots=" + slots + " baseRows=" + baseRows;
    }
}
