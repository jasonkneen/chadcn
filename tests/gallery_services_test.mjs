import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import test from "node:test";

// Load the adapter and the real ACP client with module-local substitutes for all I/O.
const source = (file) => readFile(new URL(`../examples/wasm/${file}`, import.meta.url), "utf8");
const moduleUrl = (code) => `data:text/javascript;base64,${Buffer.from(code).toString("base64")}`;
const client = moduleUrl(`
  export const io = {};
  const location = { href: "http://gallery.invalid/" };
  const fetch = (...args) => io.fetch(...args);
  function WebSocket(url) { return io.connect(url); }
  const setTimeout = (fn) => { io.reconnect = fn; };
  export const compileAndRun = (...args) => io.compile(...args);
  ${await source("acp.js")}
`);
const { io } = await import(client);
const { createServices } = await import(moduleUrl((await source("services.js"))
  .replace("./acp.js", client).replace("./cpp.js", client)));

const agents = { workspace: "/work", agents: [{ id: "mock", name: "Mock", asksFirst: true }] };
const session = { id: "s", workspace: "/work", agent: "Mock", asksFirst: true, configOptions: [], steers: false };
const response = (body, ok = true) => ({ ok, json: async () => body });
const tick = () => new Promise((resolve) => setImmediate(resolve));

function fixture() {
  const calls = [], messages = [], sockets = [];
  io.fetch = async (path, options) => {
    calls.push([path, options.body && JSON.parse(options.body)]);
    if (path === "./api/agents") return response(agents);
    if (path === "./api/sessions") return response(session);
    if (path.endsWith("/steer")) return response({ taken: false });
    if (path.endsWith("/option")) return response({ configOptions: [{ id: "model" }] });
    if (path.includes("/file?")) return response({ text: "hello" });
    return response({});
  };
  io.connect = () => {
    const socket = {
      close() { this.closed = true; this.onclose(); },
      emit(event) { this.onmessage({ data: JSON.stringify(event) }); },
    };
    sockets.push(socket);
    return socket;
  };
  const services = createServices((ticket, json, event) => messages.push([ticket, JSON.parse(json), event]));
  const request = (ticket, method, args = {}) => services.request(ticket, method, JSON.stringify(args));
  const open = () => request(1, "open", { agent: "mock" });
  return { ...services, request, open, calls, messages, sockets };
}

test("explicit ACP dispatch, unchanged stream and no implicit permission answers", async () => {
  const { request, open, messages, calls, sockets, release } = fixture();
  assert.deepEqual(calls, []);
  await request(2, "agents");
  await open();
  const permission = { type: "permission", data: { requestId: "7", options: [{ optionId: "once", kind: "allow_once" }] } };
  sockets[0].emit(permission);
  await tick();
  assert.deepEqual(messages, [[2, agents, false], [1, session, false], [1, permission, true]]);
  assert.deepEqual(calls, [["./api/agents", undefined], ["./api/sessions", { agent: "mock" }]]);

  const actions = [
    ["prompt", { text: "Hi" }, {}],
    ["permission", { requestId: "7", optionId: "once" }, {}],
    ["steer", { text: "again" }, { taken: false }],
    ["option", { optionId: "model", value: "a" }, { configOptions: [{ id: "model" }] }],
    ["file", { path: "a b.cpp" }, { text: "hello" }],
    ["cancel", {}, {}],
    ["close", {}, {}],
  ];
  for (const [i, [method, args, expected]] of actions.entries()) {
    await request(i + 3, method, { id: "s", ...args });
    assert.deepEqual(messages.at(-1), [i + 3, expected, false]);
  }
  release(1);
  sockets[0].emit(permission);
  assert.equal(messages.length, 3 + actions.length);
  assert.deepEqual(calls.slice(2).map(([path, body]) => [path.slice("./api/sessions/s/".length), body]), [
    ["prompt", { text: "Hi" }], ["permission", { requestId: "7", optionId: "once" }],
    ["steer", { text: "again" }], ["option", { id: "model", value: "a" }],
    ["file?path=a%20b.cpp", undefined], ["cancel", {}], ["close", {}],
  ]);
});

test("offline, malformed, unknown and unowned requests fail without invoking actions", async () => {
  const { request, calls, messages } = fixture();
  io.fetch = async () => { throw new Error("offline"); };
  await request(1, "agents");
  await request(2, "open", { agent: "mock" });
  await request(3, "permission", { id: "other", requestId: "7", optionId: "once" });
  await request(4, "constructor");
  await request(5, "open", []);
  const raw = createServices((ticket, json, event) => messages.push([ticket, JSON.parse(json), event]));
  await raw.request(6, "agents", "{");
  assert.equal(messages.length, 6);
  for (const [i, [ticket, value, event]] of messages.entries()) {
    assert.equal(ticket, i + 1);
    assert.equal(event, false);
    assert.deepEqual(Object.keys(value), ["error"]);
    assert.equal(typeof value.error, "string");
  }
  assert.match(messages[0][1].error, /bridge/);
  assert.equal(messages[1][1].error, "offline");
  assert.deepEqual(calls, []);
});

test("release of an open ticket drops in-flight work and prevents reconnect", async () => {
  const { open, release, request, calls, messages, sockets } = fixture();
  await open();
  sockets[0].onopen();
  sockets[0].onclose();
  const fetch = io.fetch;
  let finish;
  io.fetch = (path, options) => path.includes("/file?")
    ? new Promise((resolve) => { finish = resolve; }) : fetch(path, options);
  const reading = request(2, "file", { id: "s", path: "a" });
  await tick();
  release(1);
  release(1);
  io.reconnect();
  finish(response({ text: "late" }));
  await reading;
  sockets[0].emit({ type: "update", data: {} });
  assert.equal(sockets.length, 1);
  assert.equal(messages.length, 1);
  assert.deepEqual(calls.slice(1), [["./api/sessions/s/close", {}]]);
  await request(3, "cancel", { id: "s" });
  assert.match(messages.at(-1)[1].error, /session/);
});

test("dispose closes a late open, ignores teardown errors and rejects further work silently", async () => {
  const { open, dispose, request, messages, sockets } = fixture();
  let finish;
  const paths = [];
  io.fetch = async (path) => {
    paths.push(path);
    if (path.endsWith("/close")) throw new Error("page gone");
    return new Promise((resolve) => { finish = resolve; });
  };
  const opening = open();
  await tick();
  dispose();
  finish(response(session));
  await opening;
  await request(2, "agents");
  assert.equal(sockets[0].closed, true);
  assert.deepEqual(paths, ["./api/sessions", "./api/sessions/s/close"]);
  assert.deepEqual(messages, []);
});

test("remote closed is the last event and removes the owned session", async () => {
  const { open, sockets, messages, request } = fixture();
  await open();
  const closed = { type: "closed", data: { reason: "finished" } };
  sockets[0].emit(closed);
  sockets[0].emit({ type: "update", data: {} });
  assert.equal(sockets[0].closed, true);
  assert.deepEqual(messages, [[1, session, false], [1, closed, true]]);
  await request(2, "prompt", { id: "s", text: "late" });
  assert.match(messages.at(-1)[1].error, /session/);
});

test("compiler stages and raw result; stale callbacks cannot reach a reused ticket", async () => {
  const { request, release, messages } = fixture();
  const result = { id: 4, type: "failed", ok: false, diagnostics: "message", compileMs: 123 };
  let finish, late;
  io.compile = (source, stage) => {
    if (source === "old") {
      late = stage;
      return new Promise((resolve) => { finish = resolve; });
    }
    late("running");
    stage("loading");
    stage("compiling");
    return result;
  };
  const old = request(1, "compile", { source: "old" });
  await tick();
  release(1);
  await request(1, "compile", { source: "new" });
  finish({ ok: true });
  await old;
  assert.deepEqual(messages, [
    [1, { type: "stage", data: { stage: "loading" } }, true],
    [1, { type: "stage", data: { stage: "compiling" } }, true],
    [1, result, false],
  ]);
});
