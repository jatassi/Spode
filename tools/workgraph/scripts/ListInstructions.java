// Lists the address of every instruction with a given mnemonic, one hexadecimal address per
// line. Read-only. The shim uses the list for RDTSC (harness/shim/README.md).
// Arg 1: mnemonic, for example RDTSC. Arg 2: output file.
//@category Spode

import java.io.PrintWriter;
import java.nio.file.*;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Instruction;

public class ListInstructions extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 2) throw new IllegalArgumentException("usage: ListInstructions.java <mnemonic> <outFile>");
        int count = 0;
        try (PrintWriter w = new PrintWriter(Files.newBufferedWriter(Paths.get(args[1])))) {
            for (Instruction i : currentProgram.getListing().getInstructions(true)) {
                monitor.checkCancelled();
                if (i.getMnemonicString().equalsIgnoreCase(args[0])) {
                    w.println(i.getAddress());
                    count++;
                }
            }
        }
        println(args[0] + " instructions=" + count);
    }
}
