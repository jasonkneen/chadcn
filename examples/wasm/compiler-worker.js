// Compiles C++23 to WebAssembly and runs it, all inside this worker. The compiler is ftlc
// built for wasm32-wasi; nothing is sent to a server.
import { runWasiModule } from "./wasi.js";

let compiler = null;

// Keep the expensive compiler module warm but refresh the header snapshot on
// every run. Werk serves its live library at the same URL as the static bundle.
const load = async () => {
  compiler ??= WebAssembly.compileStreaming(fetch("./dist/ftlc.wasm"));
  const response = await fetch("./dist/library.json", { cache: "no-store" });
  if (!response.ok) throw new Error("Could not load the C++ artifact library.");
  return { module: await compiler, library: await response.json() };
};

export async function runProgram({ id, source }, post, loadToolchain = load) {
  const reply = (type, detail) => post({ id, type, ...detail });
  try {
    if (!compiler) reply("loading");
    const { module, library } = await loadToolchain();

    reply("compiling");
    const units = Object.keys(library).filter((path) => path.endsWith(".cpp"));
    const build = await runWasiModule(
      module,
      ["-std=c++23", "-O1", "-Wall", "-I", "/include", "/main.cpp", ...units, "-o", "/main.wasm"],
      { name: "ftlc", files: { ...library, "/main.cpp": source } },
    );
    const diagnostics = (build.stderr + build.stdout).trim();
    const binary = build.file("/main.wasm");
    if (build.exitCode !== 0 || !binary) {
      reply("failed", { diagnostics, compileMs: build.durationMs });
      return;
    }

    reply("running", { compileMs: build.durationMs });
    const run = await runWasiModule(await WebAssembly.compile(binary), [], { name: "main", outputLimit: 2_000_000 });
    reply("done", {
      diagnostics,
      compileMs: build.durationMs,
      runMs: run.durationMs,
      size: binary.length,
      exitCode: run.exitCode,
      stdout: run.stdout,
      stderr: run.stderr,
    });
  } catch (error) {
    reply("crashed", { message: error.message });
  }
}

if (typeof self !== 'undefined') self.onmessage = ({ data }) => runProgram(data, result => self.postMessage(result));
