// Page-side handle on the in-browser C++ compiler.
let worker = null;
let nextId = 0;
const RUN_LIMIT_MS = 10_000;

function stopWorker() {
  worker?.terminate();
  worker = null;
}

/**
 * Compile and run one C++23 program. `onStage` hears "loading", "compiling" and "running".
 * Resolves with { ok, diagnostics, stdout, stderr, exitCode, compileMs, runMs, size, error }.
 */
export function compileAndRun(source, onStage = () => {}) {
  worker ??= new Worker(new URL("./compiler-worker.js", import.meta.url), { type: "module" });
  const target = worker;
  const id = ++nextId;
  return new Promise((resolve) => {
    let limit = 0;
    const finish = (result) => {
      clearTimeout(limit);
      target.removeEventListener("message", onMessage);
      target.removeEventListener("error", onError);
      resolve(result);
    };
    const onError = (event) => {
      stopWorker();
      finish({ ok: false, error: event.message || "The compiler could not start." });
    };
    const onMessage = ({ data }) => {
      if (data.id !== id) return;
      if (data.type === "done") finish({ ok: data.exitCode === 0, ...data });
      else if (data.type === "failed") finish({ ok: false, ...data });
      else if (data.type === "crashed") finish({ ok: false, error: data.message });
      else {
        onStage(data.type);
        // A program that never returns can only be stopped by ending the worker.
        if (data.type === "running") {
          limit = setTimeout(() => {
            stopWorker();
            finish({ ok: false, compileMs: data.compileMs, error: `Stopped after ${RUN_LIMIT_MS / 1000} seconds. Does the program end?` });
          }, RUN_LIMIT_MS);
        }
      }
    };
    target.addEventListener("message", onMessage);
    target.addEventListener("error", onError);
    target.postMessage({ id, source });
  });
}
