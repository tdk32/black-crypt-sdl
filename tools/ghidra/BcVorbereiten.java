// Vor der Analyse: Variablen-Hunk einblenden, A4 festlegen, C-Funktionen (LINK A5) anmelden.
// Argumente: <bcdft_s2.bin> <Basis S2 hex>
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.lang.RegisterValue;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.program.model.listing.Function;
import ghidra.program.model.pcode.JumpTable;
import ghidra.program.model.symbol.RefType;
import ghidra.program.model.symbol.SourceType;
import java.io.File;
import java.math.BigInteger;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

public class BcVorbereiten extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        byte[] data = Files.readAllBytes(new File(args[0]).toPath());
        Address base = toAddr(Long.parseLong(args[1], 16));
        createMemoryBlock("S2", base, data, false).setWrite(true);
        AddressSpace space = base.getAddressSpace();
        Address low = currentProgram.getMinAddress();
        Address high = base.subtract(5);
        Register a4 = currentProgram.getRegister("A4");
        currentProgram.getProgramContext().setRegisterValue(low, high,
            new RegisterValue(a4, BigInteger.valueOf(base.getOffset() + 0x7ffe)));
        // Sprungtabellen des Compilers: cmpi.w #n,d0; bcc; add.w d0,d0; move.w tab(pc,d0),d0; jmp base(pc,d0)
        Map<Address, ArrayList<Address>> tables = new TreeMap<>();
        for (Address p = low.add(8); p.compareTo(high.subtract(10)) < 0; p = p.add(2)) {
            if ((getShort(p) & 0xffff) != 0xd040 || getShort(p.add(2)) != 0x303b
                    || getShort(p.add(6)) != 0x4efb) continue;
            int back = getShort(p.subtract(6)) == 0x0c40 ? 4 : getShort(p.subtract(8)) == 0x0c40 ? 6 : 0;
            if (back == 0) { println("Sprungtabelle ohne Grenze bei " + p); continue; }
            Address table = p.add(4 + getByte(p.add(5))), from = p.add(8 + getByte(p.add(9)));
            ArrayList<Address> targets = new ArrayList<>();
            for (int i = 0; i < getShort(p.subtract(back)); i++)
                targets.add(from.add(getShort(table.add(2 * i))));
            tables.put(p.add(6), targets);
            for (Address t : targets)
                currentProgram.getReferenceManager().addMemoryReference(p.add(6), t,
                    RefType.COMPUTED_JUMP, SourceType.USER_DEFINED, 0);
        }
        int count = 0;
        for (Address p = low; p.compareTo(high) < 0; p = p.add(2)) {
            if ((getShort(p) & 0xffff) != 0x4e55) continue;
            disassemble(p);
            if (createFunction(p, null) != null) count++;
        }
        for (var e : tables.entrySet()) {
            for (Address t : e.getValue()) disassemble(t);
            Function f = getFunctionContaining(e.getKey());
            if (f == null) { println("Sprungtabelle ohne Funktion bei " + e.getKey()); continue; }
            CreateFunctionCmd.fixupFunctionBody(currentProgram, f, monitor);
            new JumpTable(e.getKey(), e.getValue(), true, 0).writeOverride(f);
        }
        println("Sprungtabellen angemeldet: " + tables.size());
        println("LINK-Funktionen angelegt: " + count);
    }
}
