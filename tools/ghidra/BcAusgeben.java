// Nach der Analyse: alle Funktionen dekompiliert in eine Datei schreiben.
// Namen tragen den Offset in S1 (wie in re/notes). Argumente: <Ausgabedatei> <Basis S1 hex>
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import java.io.PrintWriter;

public class BcAusgeben extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        long base = Long.parseLong(args[1], 16);
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        int good = 0, bad = 0;
        try (PrintWriter out = new PrintWriter(args[0], "UTF-8")) {
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                DecompileResults r = decompiler.decompileFunction(f, 20, monitor);
                out.printf("%n// ===== S1+0x%05X  %s%n", f.getEntryPoint().getOffset() - base, f.getName());
                if (r.decompileCompleted()) { out.println(r.getDecompiledFunction().getC()); good++; }
                else { out.println("// nicht dekompiliert: " + r.getErrorMessage()); bad++; }
            }
        }
        decompiler.dispose();
        println("Dekompiliert: " + good + ", gescheitert: " + bad);
    }
}
