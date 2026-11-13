// Pre-script for the Wii U headless runs: turns off the analyzers that take hours on 50,000 functions
// and are not needed to read the code (the decompiler's parameter-ID and switch passes).
//@category Wiiu
import ghidra.app.script.GhidraScript;

public class WiiuAnalysisOptions extends GhidraScript {
    @Override
    protected void run() throws Exception {
        setAnalysisOption(currentProgram, "Decompiler Parameter ID", "false");
        setAnalysisOption(currentProgram, "Decompiler Switch Analysis", "false");
        println("WiiuAnalysisOptions: decompiler parameter ID and switch analysis off");
    }
}
