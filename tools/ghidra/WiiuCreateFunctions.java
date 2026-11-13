// Creates a function at every FUNC symbol of a Wii U RPX/RPL converted by tools/wiiu_rpx_to_elf.py.
// The Wii U binaries are not stripped of their symbol table, only of the names: every function keeps its
// address and size (info 0x12 / 0x02 symbols), so a list "ADDRESS SIZE TYPE" (hex, decimal, decimal) from
// `tools/wiiu_rpx_to_elf.py --funclist` is enough to seed Ghidra's analysis with the real function starts.
// Run headless as a pre-script:  -preScript WiiuCreateFunctions.java <list file>
//@category Wiiu
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;

import java.io.BufferedReader;
import java.io.FileReader;

public class WiiuCreateFunctions extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            printerr("usage: WiiuCreateFunctions.java <list file>");
            return;
        }
        int made = 0;
        int failed = 0;
        try (BufferedReader in = new BufferedReader(new FileReader(args[0]))) {
            String line;
            while ((line = in.readLine()) != null) {
                String[] part = line.trim().split("\\s+");
                if (part.length < 3 || !part[2].equals("2")) {
                    continue;
                }
                Address address = toAddr(Long.parseLong(part[0], 16));
                monitor.checkCancelled();
                if (getFunctionAt(address) != null) {
                    continue;
                }
                disassemble(address);
                try {
                    createFunction(address, null);
                    made++;
                } catch (Exception e) {
                    failed++;
                }
            }
        }
        println("WiiuCreateFunctions: " + made + " functions made, " + failed + " failed");
    }
}
