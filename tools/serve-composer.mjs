// SPDX-License-Identifier: MIT
// Node 20+: node tools/serve-composer.mjs /path/to/agent-composer-real
import { createReadStream } from "node:fs";
import { mkdir, readFile, realpath } from "node:fs/promises";
import { createServer } from "node:http";
import { dirname, extname, join, resolve } from "node:path";
import { pipeline } from "node:stream/promises";
import { pathToFileURL } from "node:url";

const project = process.argv[2] || process.env.COMPOSER_PROJECT;
if (!project) throw new Error("Pass the agent-composer-real project directory or set COMPOSER_PROJECT.");
const host = "127.0.0.1";
const port = Number(process.env.PORT || 3333);

// Importing server.js skips its main-only workspace setup and listener.
const entry = await realpath(join(project, "server.js"));
const { handle, ensureWorkspace, stepBudget } = await import(pathToFileURL(entry));
if (typeof stepBudget !== "function") {
  throw new Error("Use agent-composer-real with effort, skills and workspace support, not the older prototype.");
}
const workspace = resolve(process.env.AGENT_WORKSPACE || join(dirname(entry), "workspace"));
await mkdir(workspace, { recursive: true });
await ensureWorkspace(workspace);

const gallery = await realpath(new URL("../examples/wasm/", import.meta.url));
const assets = new Set([
  "/3cpp/index.html", "/3cpp/page.css", "/3cpp/player.js", "/3cpp/scene.html", "/3cpp/3cpp.js", "/3cpp/planet.js", "/3cpp/glass.js", "/3cpp/wave.js", "/3cpp/city.js", "/3cpp/ocean.js", "/3cpp/planet.jpg", "/3cpp/licenses.txt",
  "/gallery.html", "/landing.css", "/landing.js", "/layers.svg", "/dist/catalog.json",
  "/index.html", "/app.js", "/demo-agent.js", "/services.js", "/acp.js", "/cpp.js", "/wasi.js", "/compiler-worker.js",
  "/dist/qt/qtloader.js", "/dist/qt/shadcn_gallery.js", "/dist/qt/shadcn_gallery.wasm",
  "/dist/ftlc.wasm", "/dist/library.json", "/dist/shadcn_demo.wasm",
]);
const mime = {
  ".jpg": "image/jpeg",
  ".txt": "text/plain; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".svg": "image/svg+xml",
  ".html": "text/html; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".wasm": "application/wasm",
};

const server = createServer(async (req, res) => {
  const authority = new URL(`http://${host}:${req.socket.localPort}`).host;
  if (req.headers.host !== authority) return res.writeHead(403).end();

  // Only literal API routes: no dot segments that could resolve to upstream HTML.
  const pathname = req.url.split("?", 1)[0];
  const api = /^\/api\/[\w/-]+$/.test(pathname);
  if (req.method !== "GET" && !(api && req.method === "POST")) {
    return res.writeHead(405, { Allow: api ? "GET, POST" : "GET" }).end();
  }
  if (api) return handle(req, res); // Preserve Origin, bodies and SSE streams unchanged.

  const asset = pathname === "/" ? "/index.html" : pathname === "/3cpp/" ? "/3cpp/index.html" : pathname;
  if (!assets.has(asset)) return res.writeHead(404).end();
  const file = join(gallery, asset);
  try {
    if (await realpath(file) !== file) return res.writeHead(404).end();
    res.setHeader("Content-Type", mime[extname(file)]);
    res.setHeader("Cache-Control", "no-store");
    res.setHeader("X-Content-Type-Options", "nosniff");
    if (asset === "/index.html") {
      const html = await readFile(file, "utf8");
      // Fragments stay in the browser. Set the default before app.js reads it.
      const route = '<script>if (!location.hash) history.replaceState(null, "", "#agent-composer");</script>';
      return res.end(html.replace("<head>", `<head>${route}`));
    }
    await pipeline(createReadStream(file), res);
  } catch {
    if (!res.destroyed) res.writeHead(404).end();
  }
});

server.listen(port, host, () => console.log(`http://${host}:${server.address().port}/#agent-composer`));
