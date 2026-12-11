// Create functions at Symbol-map addresses that auto-analysis did not reach.
// ImportSporeSDK.java skips any <FUNCTION> whose address has no symbol ("Symbol is null").
// This script disassembles and creates a function at each such address so a second run of
// ImportSporeSDK.java can apply the name and signature. Arg 1: SporeGhidra_<family>.xml.
//@category Spode

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.regex.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;

public class CreateMissingFunctions extends GhidraScript {

    private static final Pattern FUNC = Pattern.compile("<FUNCTION ADDRESS=\"([0-9a-fA-F]+)\" NAME=\"([^\"]*)\"");

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) throw new IllegalArgumentException("usage: CreateMissingFunctions.java <SporeGhidra.xml>");
        List<String> lines = Files.readAllLines(Paths.get(args[0]), StandardCharsets.UTF_8);

        Listing listing = currentProgram.getListing();
        SymbolTable st = currentProgram.getSymbolTable();
        AddressSpace space = currentProgram.getAddressFactory().getDefaultAddressSpace();
        int seen = 0, present = 0, created = 0, outside = 0, failed = 0;
        Set<Long> done = new HashSet<>();
        for (String line : lines) {
            Matcher m = FUNC.matcher(line);
            if (!m.find()) continue;
            seen++;
            long off = Long.parseLong(m.group(1), 16);
            String name = m.group(2);
            if (!done.add(off)) continue;
            Address addr = space.getAddress(off);
            if (!currentProgram.getMemory().contains(addr)) {
                println("OUTSIDE  " + m.group(1) + " " + name);
                outside++;
                continue;
            }
            if (listing.getFunctionAt(addr) != null || st.getPrimarySymbol(addr) != null) { present++; continue; }
            Function inside = listing.getFunctionContaining(addr);
            String note = inside == null ? "" : " (inside " + inside.getName() + " @ " + inside.getEntryPoint() + ")";
            if (listing.getInstructionAt(addr) == null) disassemble(addr);
            Function f = createFunction(addr, null);
            if (f != null) {
                println("CREATED  " + m.group(1) + " " + name + note);
                created++;
            } else {
                println("FAILED   " + m.group(1) + " " + name + note);
                failed++;
            }
        }
        println("xmlFunctions=" + seen + " alreadyPresent=" + present + " created=" + created
            + " failed=" + failed + " outsideImage=" + outside);
    }
}
