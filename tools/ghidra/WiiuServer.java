// A small read-mostly HTTP server inside a headless Ghidra run, over a COPY of a Wii U program project, so
// the live GhidraMCP project (the PC binaries) is never touched.  It answers on 127.0.0.1 only.
//
//   analyzeHeadless <dir> <project> -process <file> -noanalysis -scriptPath tools/ghidra \
//       -postScript WiiuServer.java <port>
//
//   /decompile?addr=HEX            the decompilation of the function containing HEX
//   /disasm?addr=HEX&n=COUNT       COUNT instructions from HEX (default 40)
//   /xrefs?addr=HEX                the references to HEX (from, type, the function it sits in)
//   /callers?addr=HEX              the functions that call the function at HEX
//   /mkfunc?addr=HEX               disassemble at HEX and create a function there (no analysis seeded it: a
//                                  stripped build, or an exported / never-called function); /decompile and
//                                  /disasm do this themselves when nothing contains HEX
//   /funcs?min=HEX&max=HEX         the functions in a range (address, size)
//   /bytes?addr=HEX&n=COUNT        raw bytes
//   /name?addr=HEX&name=NAME       label an address (in the open copy only)
//   /save                          save the copy (names added with /name)
//   /quit                          stop the server and end the run
//
//@category Wiiu
import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;
import ghidra.program.model.symbol.RefType;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;
import ghidra.program.model.symbol.SourceType;

import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.CountDownLatch;

public class WiiuServer extends GhidraScript {
    private DecompInterface decompiler;
    private final CountDownLatch quit = new CountDownLatch(1);

    @Override
    protected void run() throws Exception {
        int port = Integer.parseInt(getScriptArgs()[0]);
        decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        HttpServer server = HttpServer.create(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), port), 0);
        server.createContext("/", this::handle);
        server.setExecutor(java.util.concurrent.Executors.newSingleThreadExecutor());
        server.start();
        println("WiiuServer: listening on 127.0.0.1:" + port);
        quit.await();
        server.stop(0);
    }

    private Map<String, String> query(HttpExchange ex) throws Exception {
        Map<String, String> q = new HashMap<>();
        String raw = ex.getRequestURI().getRawQuery();
        if (raw != null) {
            for (String kv : raw.split("&")) {
                int i = kv.indexOf('=');
                if (i > 0) {
                    q.put(kv.substring(0, i), URLDecoder.decode(kv.substring(i + 1), "UTF-8"));
                }
            }
        }
        return q;
    }

    private Address addr(String hex) {
        return currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(Long.parseLong(hex.replace("0x", ""), 16));
    }

    // The stripped builds (the demo) have no symbol table, so the function starts are derived (bl targets, data
    // pointers, prologues) and miss some: make one on demand.
    private Function ensureFunction(Address a) throws Exception {
        Function f = getFunctionContaining(a);
        if (f != null) {
            return f;
        }
        int tx = currentProgram.startTransaction("wiiu mkfunc");
        try {
            disassemble(a);
            f = createFunction(a, null);
        } finally {
            currentProgram.endTransaction(tx, true);
        }
        return f;
    }

    private String funcName(Address a) {
        Function f = getFunctionContaining(a);
        return f == null ? "-" : String.format("%08x", f.getEntryPoint().getOffset());
    }

    private void handle(HttpExchange ex) {
        String out;
        try {
            Map<String, String> q = query(ex);
            String path = ex.getRequestURI().getPath();
            StringBuilder sb = new StringBuilder();
            switch (path) {
                case "/decompile": {
                    Function f = ensureFunction(addr(q.get("addr")));
                    if (f == null) {
                        sb.append("no function at ").append(q.get("addr"));
                    } else {
                        DecompileResults r = decompiler.decompileFunction(f, 90, monitor);
                        sb.append("// function ").append(String.format("%08x", f.getEntryPoint().getOffset()))
                          .append(" size ").append(f.getBody().getNumAddresses()).append("\n");
                        sb.append(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "decompile failed: " + r.getErrorMessage());
                    }
                    break;
                }
                case "/mkfunc": {
                    Function f = ensureFunction(addr(q.get("addr")));
                    sb.append(f == null ? "failed" : String.format("%08x %d", f.getEntryPoint().getOffset(), f.getBody().getNumAddresses()));
                    break;
                }
                case "/disasm": {
                    int n = q.containsKey("n") ? Integer.parseInt(q.get("n")) : 40;
                    ensureFunction(addr(q.get("addr")));
                    InstructionIterator it = currentProgram.getListing().getInstructions(addr(q.get("addr")), true);
                    while (it.hasNext() && n-- > 0) {
                        Instruction in = it.next();
                        sb.append(String.format("%08x  %s", in.getAddress().getOffset(), in.toString()));
                        for (Reference r : in.getReferencesFrom()) {
                            sb.append("   ; -> ").append(r.getToAddress());
                            String l = currentProgram.getSymbolTable().getPrimarySymbol(r.getToAddress()) == null ? ""
                                : currentProgram.getSymbolTable().getPrimarySymbol(r.getToAddress()).getName();
                            if (!l.isEmpty()) {
                                sb.append(" ").append(l);
                            }
                        }
                        sb.append("\n");
                    }
                    break;
                }
                case "/xrefs": {
                    ReferenceIterator it = currentProgram.getReferenceManager().getReferencesTo(addr(q.get("addr")));
                    while (it.hasNext()) {
                        Reference r = it.next();
                        sb.append(String.format("%08x %s in %s\n", r.getFromAddress().getOffset(), r.getReferenceType(),
                                funcName(r.getFromAddress())));
                    }
                    break;
                }
                case "/callers": {
                    ReferenceIterator it = currentProgram.getReferenceManager().getReferencesTo(addr(q.get("addr")));
                    while (it.hasNext()) {
                        Reference r = it.next();
                        if (r.getReferenceType().isCall()) {
                            sb.append(String.format("%08x in %s\n", r.getFromAddress().getOffset(), funcName(r.getFromAddress())));
                        }
                    }
                    break;
                }
                case "/funcs": {
                    Address lo = addr(q.get("min"));
                    Address hi = addr(q.get("max"));
                    for (Function f : currentProgram.getFunctionManager().getFunctions(lo, true)) {
                        if (f.getEntryPoint().compareTo(hi) > 0) {
                            break;
                        }
                        sb.append(String.format("%08x %d %s\n", f.getEntryPoint().getOffset(), f.getBody().getNumAddresses(), f.getName()));
                    }
                    break;
                }
                case "/bytes": {
                    int n = Integer.parseInt(q.get("n"));
                    byte[] b = new byte[n];
                    currentProgram.getMemory().getBytes(addr(q.get("addr")), b);
                    for (byte x : b) {
                        sb.append(String.format("%02x", x));
                    }
                    break;
                }
                case "/name": {
                    int tx = currentProgram.startTransaction("wiiu name");
                    try {
                        currentProgram.getSymbolTable().createLabel(addr(q.get("addr")), q.get("name"), SourceType.USER_DEFINED);
                    } finally {
                        currentProgram.endTransaction(tx, true);
                    }
                    sb.append("ok");
                    break;
                }
                case "/save":
                    currentProgram.save("wiiu", monitor);
                    sb.append("saved");
                    break;
                case "/quit":
                    sb.append("bye");
                    quit.countDown();
                    break;
                default:
                    sb.append("unknown");
            }
            out = sb.toString();
        } catch (Exception e) {
            out = "error: " + e;
        }
        try {
            byte[] bytes = out.getBytes(StandardCharsets.UTF_8);
            ex.sendResponseHeaders(200, bytes.length);
            try (OutputStream os = ex.getResponseBody()) {
                os.write(bytes);
            }
        } catch (Exception ignored) {
        }
    }
}
