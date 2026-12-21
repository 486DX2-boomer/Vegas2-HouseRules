// Decompiles the functions at the given addresses without full auto-analysis.
// Headless usage: -postScript DecompileAt.java OUTFILE ADDR [ADDR ...]
// Each address must be a function entry point; the function is created if missing.
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

import java.io.FileWriter;
import java.io.PrintWriter;

public class DecompileAt extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        try (PrintWriter out = new PrintWriter(new FileWriter(args[0]))) {
            for (int i = 1; i < args.length; i++) {
                Address a = toAddr(Long.parseUnsignedLong(args[i], 16));
                disassemble(a);
                Function f = getFunctionAt(a);
                if (f == null) {
                    new CreateFunctionCmd(a).applyTo(currentProgram, monitor);
                    f = getFunctionAt(a);
                }
                out.println("// ===== " + args[i] + " =====");
                if (f == null) {
                    out.println("// could not create function");
                    continue;
                }
                DecompileResults r = decomp.decompileFunction(f, 120, monitor);
                out.println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// failed: " + r.getErrorMessage());
            }
        }
        decomp.dispose();
    }
}
