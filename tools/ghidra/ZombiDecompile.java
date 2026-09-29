// Prints decompiled C for functions given by name or address.
//
// Usage (headless): -postScript ZombiDecompile.java <name-or-0xaddress> [...]
//
//@category zombi-decomp

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;

public class ZombiDecompile extends GhidraScript {

    @Override
    protected void run() throws Exception {
        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        try {
            for (String arg : getScriptArgs()) {
                Function f = arg.startsWith("0x")
                        ? getFunctionContaining(toAddr(Long.parseLong(arg.substring(2), 16)))
                        : getFunction(arg);
                if (f == null) {
                    println("// " + arg + ": no function");
                    continue;
                }
                DecompileResults r = decomp.decompileFunction(f, 60, monitor);
                println("// ---- " + f.getName() + " @ " + f.getEntryPoint() + " ----");
                println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// failed: " + r.getErrorMessage());
            }
        } finally {
            decomp.dispose();
        }
    }
}
