// Applies zombi-decomp's known names to ZOMBI.exe or Rabbids.win32.f.dll.
//
// Usage (headless): -postScript ZombiApplyNames.java <path to repo data/ dir>
//
// Naming convention:
//   plain names  come from the game itself (AIFunctionsMapping.txt, strings in the binaries)
//   zd_ prefix   names we made up; treat them as educated guesses
//
//@category zombi-decomp

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.CategoryPath;
import ghidra.program.model.data.DataType;
import ghidra.program.model.data.DataTypeConflictHandler;
import ghidra.program.model.data.DataTypeManager;
import ghidra.program.model.data.FunctionDefinitionDataType;
import ghidra.program.model.data.PointerDataType;
import ghidra.program.model.data.StructureDataType;
import ghidra.program.model.data.Undefined4DataType;
import ghidra.program.model.data.VoidDataType;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.SourceType;

public class ZombiApplyNames extends GhidraScript {

    private static final CategoryPath CATEGORY = new CategoryPath("/zombi");
    private static final long DLL_ABI_TABLE_GLOBAL = 0x1035C308L;

    private int named;
    private int created;
    private int failed;

    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            printerr("usage: ZombiApplyNames.java <repo data dir>");
            return;
        }
        Path data = Path.of(args[0]);
        String program = currentProgram.getName().toLowerCase();

        if (program.equals("zombi.exe")) {
            applyExe(data);
        } else if (program.startsWith("rabbids.win32")) {
            applyDll(data);
        } else {
            println("ZombiApplyNames: nothing to do for " + currentProgram.getName());
            return;
        }
        println(String.format("ZombiApplyNames: %d named, %d functions created, %d failed", named, created, failed));
    }

    // ---- ZOMBI.exe ----

    private void applyExe(Path data) throws Exception {
        for (String[] row : readCsv(data.resolve("abi_map.csv"))) {
            String name = row[1];
            if (!row[2].isEmpty()) {
                nameFunction(hexAddress(row[2]), name, "AI native entry, ABI index " + row[0]);
            }
            if (!row[3].isEmpty()) {
                nameFunction(hexAddress(row[3]), "ai_" + name, "AI script wrapper for " + name);
            }
        }
        for (String[] row : readCsv(data.resolve("names_exe.csv"))) {
            Address addr = hexAddress(row[0]);
            if (row[1].equals("function")) {
                nameFunction(addr, row[2], row[3]);
            } else {
                createLabel(addr, row[2], true, SourceType.USER_DEFINED);
                setPlateComment(addr, row[3]);
                named++;
            }
        }
    }

    // ---- Rabbids.win32.f.dll ----

    private void applyDll(Path data) throws Exception {
        List<String[]> rows = readCsv(data.resolve("abi_map.csv"));
        int maxIndex = 0;
        for (String[] row : rows) {
            maxIndex = Math.max(maxIndex, Integer.parseInt(row[0]));
        }

        // Every engine call in the DLL goes through this table, so typing it gives every call site a name.
        DataTypeManager dtm = currentProgram.getDataTypeManager();
        FunctionDefinitionDataType aiFunc = new FunctionDefinitionDataType(CATEGORY, "AIFunc", dtm);
        aiFunc.setReturnType(Undefined4DataType.dataType);
        aiFunc.setVarArgs(true);
        DataType aiFuncPtr = new PointerDataType(dtm.addDataType(aiFunc, DataTypeConflictHandler.REPLACE_HANDLER), dtm);

        StructureDataType table = new StructureDataType(CATEGORY, "AIFunctionTable", 0, dtm);
        table.setDescription("Engine function table built from AIFunctionsMapping.txt; index = offset / 4");
        String[] slotNames = new String[maxIndex + 1];
        for (String[] row : rows) {
            slotNames[Integer.parseInt(row[0])] = row[1];
        }
        for (int i = 0; i <= maxIndex; i++) {
            String field = slotNames[i] != null ? slotNames[i] : String.format("slot_%d", i);
            table.add(aiFuncPtr, 4, field, slotNames[i] != null ? "ABI index " + i : "unused index " + i);
        }
        DataType tableType = dtm.addDataType(table, DataTypeConflictHandler.REPLACE_HANDLER);

        Address global = toAddr(DLL_ABI_TABLE_GLOBAL);
        createLabel(global, "g_AIFunctionTable", true, SourceType.USER_DEFINED);
        clearListing(global, global.add(3));
        createData(global, new PointerDataType(tableType, dtm));
        setPlateComment(global, "Filled in rabbids_Library_start from ai::EngineInterface (vtable +0xC)");
        named++;

        for (String[] row : readCsv(data.resolve("dll_interfaces.csv"))) {
            Address addr = hexAddress(row[0]);
            String label = "g_" + row[1].replace("::", "_");
            createLabel(addr, label, true, SourceType.USER_DEFINED);
            clearListing(addr, addr.add(3));
            createData(addr, new PointerDataType(VoidDataType.dataType, dtm));
            setPlateComment(addr, "Engine interface \"" + row[1] + "\", looked up by name in rabbids_Library_start");
            named++;
        }
    }

    // ---- helpers ----

    private void nameFunction(Address addr, String name, String comment) {
        try {
            Function f = getFunctionAt(addr);
            if (f == null) {
                disassemble(addr);
                f = createFunction(addr, name);
                if (f == null) {
                    printerr("could not create function " + name + " at " + addr);
                    failed++;
                    return;
                }
                created++;
            }
            f.setName(name, SourceType.IMPORTED);
            if (comment != null && !comment.isEmpty()) {
                setPlateComment(addr, comment);
            }
            named++;
        } catch (Exception e) {
            printerr("failed to name " + name + " at " + addr + ": " + e.getMessage());
            failed++;
        }
    }

    private Address hexAddress(String hex) {
        return toAddr(Long.parseLong(hex.substring(2), 16));
    }

    /** Minimal CSV reader: handles quoted fields with "" escapes. Skips the header row. */
    private static List<String[]> readCsv(Path path) throws IOException {
        List<String[]> rows = new ArrayList<>();
        List<String> lines = Files.readAllLines(path);
        for (String line : lines.subList(1, lines.size())) {
            if (line.isBlank()) {
                continue;
            }
            List<String> fields = new ArrayList<>();
            StringBuilder cur = new StringBuilder();
            boolean quoted = false;
            for (int i = 0; i < line.length(); i++) {
                char c = line.charAt(i);
                if (quoted) {
                    if (c == '"' && i + 1 < line.length() && line.charAt(i + 1) == '"') {
                        cur.append('"');
                        i++;
                    } else if (c == '"') {
                        quoted = false;
                    } else {
                        cur.append(c);
                    }
                } else if (c == '"') {
                    quoted = true;
                } else if (c == ',') {
                    fields.add(cur.toString());
                    cur.setLength(0);
                } else {
                    cur.append(c);
                }
            }
            fields.add(cur.toString());
            rows.add(fields.toArray(new String[0]));
        }
        return rows;
    }
}
