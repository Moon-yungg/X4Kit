// Decompiles every function into <out>/<rva >> 16>.c. Args: <out> [rva...] (only these, to stdout file sel.c)
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;

public class DecompileAll extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    Path out = Paths.get(a[0]);
    Files.createDirectories(out);
    long base = currentProgram.getImageBase().getOffset();
    TreeMap<Long, List<Function>> blocks = new TreeMap<>();
    if (a.length > 1) {
      List<Function> l = new ArrayList<>();
      for (int i = 1; i < a.length; ++i) {
        Function f = getFunctionContaining(toAddr(base + Long.parseLong(a[i], 16)));
        if (f != null) l.add(f); else println("no function at " + a[i]);
      }
      blocks.put(-1L, l);
    } else for (Function f : currentProgram.getFunctionManager().getFunctions(true))
      if (!f.isThunk() && !f.isExternal()) blocks.computeIfAbsent((f.getEntryPoint().getOffset() - base) >> 16, k -> new ArrayList<>()).add(f);
    AtomicInteger done = new AtomicInteger(), failed = new AtomicInteger();
    ExecutorService pool = Executors.newFixedThreadPool(Runtime.getRuntime().availableProcessors());
    List<java.util.concurrent.Future<?>> all = new ArrayList<>();
    for (Map.Entry<Long, List<Function>> e : blocks.entrySet()) {
      Path file = out.resolve(e.getKey() < 0 ? "sel.c" : String.format("%04x.c", e.getKey()));
      if (e.getKey() >= 0 && Files.exists(file)) continue;  // a run cut short goes on
      all.add(pool.submit(() -> {
        DecompInterface d = new DecompInterface();
        try {
          d.toggleCCode(true); d.toggleSyntaxTree(false); d.setSimplificationStyle("decompile");
          d.openProgram(currentProgram);
          StringBuilder s = new StringBuilder();
          for (Function f : e.getValue()) {
            if (monitor.isCancelled()) return null;
            DecompileResults r = d.decompileFunction(f, 60, monitor);
            s.append("// ==== ").append(Long.toHexString(f.getEntryPoint().getOffset() - base)).append(' ').append(f.getName(true)).append('\n');
            if (r.getDecompiledFunction() != null) s.append(r.getDecompiledFunction().getC());
            else { failed.incrementAndGet(); s.append("// failed: ").append(r.getErrorMessage()).append('\n'); }
            int n = done.incrementAndGet();
            if (n % 5000 == 0) println(n + " functions, " + failed.get() + " failed");
          }
          Path tmp = file.resolveSibling(file.getFileName() + ".part");
          Files.writeString(tmp, s.toString());
          Files.move(tmp, file, StandardCopyOption.REPLACE_EXISTING);
        } finally { d.dispose(); }
        return null;
      }));
    }
    pool.shutdown();
    for (java.util.concurrent.Future<?> f : all) f.get();
    println("DONE " + done.get() + " functions, " + failed.get() + " failed");
  }
}
