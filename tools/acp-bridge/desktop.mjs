// SPDX-License-Identifier: MIT
// Node service host for the Qt desktop gallery. The compiler and the program
// both run inside the same bounded in-memory WASI runtime used by the browser.
import { createInterface } from 'node:readline';
import { readFile } from 'node:fs/promises';
import { isMainThread, parentPort, Worker, workerData } from 'node:worker_threads';
import { createServices } from '../../examples/wasm/services.js';
import { runProgram } from '../../examples/wasm/compiler-worker.js';

if (!isMainThread) {
  const asset = name => readFile(new URL(`../../examples/wasm/dist/${name}`, import.meta.url));
  await runProgram(workerData, result => parentPort.postMessage(result), async () => ({
    module: await WebAssembly.compile(await asset('ftlc.wasm')),
    library: workerData.werk ? (await import('../../../rogue/tools/acp-bridge/werk-library.mjs')).artifactLibrary() : JSON.parse(await asset('library.json')),
  }));
}

function compile(source, progress) {
  const worker = new Worker(new URL(import.meta.url), { workerData: { source, werk:process.argv.includes('--werk') } });
  return new Promise(resolve => {
    const finish = result => {
      clearTimeout(timer);
      worker.terminate();
      resolve(result);
    };
    const timeout = () => finish({ ok: false, error: 'Compilation or execution timed out.' });
    let timer = setTimeout(timeout, 30000);
    worker.on('error', error => finish({ ok: false, error: error.message }));
    worker.on('message', result => {
      if (result.type === 'crashed') return finish({ ok: false, error: result.message });
      if (result.type === 'done' || result.type === 'failed') return finish({ ...result, ok: result.exitCode === 0 });
      if (result.type === 'running') {
        clearTimeout(timer);
        timer = setTimeout(timeout, 10000);
      }
      progress(result.type);
    });
  });
}

export function serveDesktop(list, open, manageProfile, mcpRequest, runtime) {
  const services = createServices((ticket, json, event) => {
    process.stdout.write(JSON.stringify({ ticket, event, data: JSON.parse(json) }) + '\n');
  }, { list, open: (id, emit, folder, useMcp, thread, generation) => open(id, emit, undefined, folder, useMcp, thread, generation), compile });
  const input = createInterface({ input: process.stdin });
  input.on('line', async line => {
    const { ticket, method, params, release } = JSON.parse(line);
    if (release) services.release(release);
    else if ((mcpRequest && method?.startsWith('werk.mcp.')) || (runtime && method?.startsWith('werk.runtime.'))) {
      let data;
      try { data = await (method.startsWith('werk.mcp.') ? mcpRequest(method,params) : runtime.request(method,params)); }
      catch (error) { data = {error:error.message}; }
      process.stdout.write(JSON.stringify({ticket,event:false,data}) + '\n');
    } else if (manageProfile && ['werk.addProfile','werk.removeProfile','werk.setProfileMode'].includes(method)) {
      // This control plane is intentionally absent from HTTP and Wasm.
      let data;
      try { data = {...await manageProfile(method,params), ...list()}; }
      catch (error) { data = {error:error.message, noPermissionMode:error.code === 'ACP_NO_MODE', permissionModes:error.permissionModes}; }
      process.stdout.write(JSON.stringify({ticket,event:false,data}) + '\n');
    } else void services.request(ticket, method, JSON.stringify(params));
  });
  input.on('close', () => { services.dispose(); runtime?.stop(); });
}
