#!/usr/bin/env node
// Serves examples/wasm and connects the page to coding agents on this machine.
//
// A browser cannot start a process, so each chat session here owns one ACP adapter
// (JSON-RPC over stdio). Agent updates go to the page over a WebSocket; prompts, approvals
// and settings come back as POST requests. Server-sent events would not do: a browser allows
// six HTTP connections to a site, so the sixth open chat would block every other request.
//
//   node tools/acp-bridge/server.mjs [--port 8790] [--cwd <folder>] [--user-settings]
//
// The page can drive an agent that edits files and runs commands, so the server listens
// on 127.0.0.1 only, answers only its own host name and origin, and checks each
// Werk session against the mode selected on the trusted host.
import { spawn, spawnSync } from "node:child_process";
import { createHash, randomUUID } from "node:crypto";
import { accessSync, constants, createReadStream, existsSync, mkdirSync, readdirSync, readFileSync, realpathSync, statSync } from "node:fs";
import { createServer } from "node:http";
import { homedir } from "node:os";
import { dirname, delimiter, extname, join, resolve, sep } from "node:path";
import { createInterface } from "node:readline";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

const here = dirname(fileURLToPath(import.meta.url));
const repo = resolve(here, "../..");

const { values: flags } = parseArgs({
  options: {
    port: { type: "string" },
    werk: { type: "boolean", default: false },
    stdio: { type: "boolean", default: false },
    worker: { type: "boolean", default: false },
    cwd: { type: "string" },
    "user-settings": { type: "boolean", default: false },
  },
});
if (flags.worker && (!flags.werk || flags.stdio)) throw new Error('Use --werk --worker to run the background worker.');
// The optional --werk entry point loads the sibling Rogue checkout only
// when explicitly selected. The gallery works without that checkout.
const werk = flags.werk ? await import('../../../rogue/app/host.mjs') : null;
const controls = werk ? await import('../../../rogue/tools/acp-bridge/werk-library.mjs') : null;
// Keep the compiler and general gallery independent of the optional MCP SDK.
const mcpRequest = async (method,params) => (await import('../../../rogue/tools/acp-bridge/werk-mcp.mjs')).mcpRequest(method,params);
const site = werk ? resolve(process.env.WERK_BUILD_ROOT || join(repo, '../rogue/build'), 'web/web') : join(repo, 'examples/wasm');
const port = Number(flags.port ?? (werk ? 8792 : 8790));
const defaultWorkspace = werk && (flags.stdio || flags.worker) ? join(homedir(),'.config','shadcn-cpp','agent-workspace')
  : join(repo,werk ? '.tmp/werk/agent-workspace' : '.tmp/agent-workspace');
const cwd = flags.cwd ?? (werk && process.env.WERK_ACP_CWD || defaultWorkspace);
mkdirSync(cwd, { recursive: true });
const workspace = realpathSync(cwd);
// Auto-initialize only the app-owned default. Never run git init in a folder
// supplied by --cwd or the caller's environment, or in its enclosing repo.
const managedRoot = werk && !flags.stdio && !flags.worker && !flags.cwd && !process.env.WERK_ACP_CWD && workspace === resolve(cwd);
function workspaceGit(args) {
  const env = Object.fromEntries(Object.entries(process.env).filter(([key]) => !/^GIT_/i.test(key)));
  return spawnSync('git', ['--no-optional-locks', '-c', 'core.fsmonitor=false', '-c', 'core.hooksPath=/dev/null', ...args],
    {cwd:workspace, env:{...env, GIT_TERMINAL_PROMPT:'0', GIT_CONFIG_NOSYSTEM:'1', GIT_CONFIG_GLOBAL:'/dev/null', GIT_NO_LAZY_FETCH:'1'},
     shell:false, timeout:4000, encoding:'utf8', stdio:['ignore','pipe','ignore']});
}
if (managedRoot && !existsSync(join(workspace,'.git'))) workspaceGit(['init','--quiet','--template=','.']);
function gitReady() {
  if (!werk || flags.stdio || !existsSync(join(workspace,'.git'))) return false;
  const root=workspaceGit(['rev-parse','--show-toplevel']);
  return root.status===0 && root.stdout.trim()===workspace;
}

const onPath = (name) => {
  for (const folder of (process.env.PATH ?? "").split(delimiter)) {
    try {
      accessSync(join(folder, name), constants.X_OK);
      return join(folder, name);
    } catch { /* not in this folder */ }
  }
  return null;
};
const adapter = (name) => join(here, "node_modules/@agentclientprotocol", name, "dist/index.js");

const claude = onPath("claude");
const codex = onPath("codex");
const agent = onPath("agent");
const agents = {
  claude: {
    name: "Claude Code",
    cli: claude,
    script: adapter("claude-agent-acp"),
    env: { CLAUDE_CODE_EXECUTABLE: claude ?? "" },
    mode: "default",
    // Without --user-settings the session skips personal plugins, MCP servers and hooks,
    // which otherwise add tens of thousands of tokens to every turn.
    meta: {
      claudeCode: {
        options: {
          thinking: { type: "adaptive", display: "summarized" },
          // TaskCreate and TaskUpdate are what the page's plan is drawn from.
          ...(flags["user-settings"] ? {} : {
            settingSources: [],
            strictMcpConfig: true,
            tools: ["Bash", "Read", "Write", "Edit", "Glob", "Grep", "WebFetch", "WebSearch", "TaskCreate", "TaskUpdate", "TaskList"],
          }),
        },
      },
    },
  },
  codex: {
    name: "Codex",
    cli: codex,
    script: adapter("codex-acp"),
    env: { CODEX_PATH: codex ?? "", INITIAL_AGENT_MODE: "read-only", NO_BROWSER: "1" },
    mode: "read-only",
  },
  // Speaks ACP itself, so there is no adapter script. It never asks for permission: its tools
  // run as soon as the model calls them.
  agent: { name: "Agent", cli: agent, args: ["acp"], mode: null },
};
if (werk) {
  // This direct adapter doesn't advertise a verifiable permission mode.
  delete agents.agent;
  Object.assign(agents, werk.cliPresets(onPath));
}
// Lets a test replace the adapters: {"claude": "/path/to/agent.mjs"}.
for (const [id, script] of Object.entries(JSON.parse(process.env.ACP_BRIDGE_SCRIPTS ?? "{}"))) {
  Object.assign(agents[id], { script, cli: agents[id].cli ?? script });
}

const registry = werk?.profileRegistry(agents);
const runtimeModule = werk && (flags.stdio || flags.worker) ? await import('../../../rogue/tools/acp-bridge/werk-runtime.mjs') : null;
const providers = () => {
  const catalog = registry ? registry.catalog() : agents;
  if (werk && !runtimeModule)
    for (const [id,profile] of Object.entries(catalog)) if (profile.kind === 'openai-agent') delete catalog[id];
  return catalog;
};
const runtime = runtimeModule?.desktopRuntime(providers,runBackgroundAcp,retireThread);
// Only for presentation before the next connection. Every new session
// resolves and confirms its own bindings against its live configuration.
const discoveredModes = new Map();
const exists = (path) => {
  try { return statSync(path).isFile(); } catch { return false; }
};
const unavailable = (agent) =>
  agent.endpoint ? (agent.apiKeyEnv && !process.env[agent.apiKeyEnv] ? 'The configured API key is not set on the host.' : null)
    : !agent.cli ? `${agent.name} is not on this machine's PATH.`
    : agent.script && !exists(agent.script) ? "The ACP adapters are not installed. Run: npm install --prefix tools/acp-bridge --omit=optional"
      : null;

// Files written since a turn began. Agents often write through a shell command, which their
// tool calls do not report as an edit.
function changedSince(time) {
  const found = [];
  const folders = [""];
  let seen = 0;
  while (folders.length && seen < 5000) {
    const folder = folders.shift();
    for (const entry of readdirSync(join(workspace, folder), { withFileTypes: true })) {
      seen++;
      if (entry.name.startsWith(".") || ["node_modules", "build", "dist"].includes(entry.name)) continue;
      const path = join(folder, entry.name);
      if (entry.isDirectory()) folders.push(path);
      else if (entry.isFile() && statSync(join(workspace, path)).mtimeMs >= time) found.push(path);
    }
  }
  return found.slice(0, 50);
}

const sessions = new Map();
const activeTurns = new Map();

async function desktopPrompt(session,text,context) {
  const task = session.prompt(text,runtimeModule?.turnContext(context));
  activeTurns.set(task,session);
  try { return await task; }
  finally { activeTurns.delete(task); }
}

// Qt can release the owning page immediately before deleting a thread. Wait
// for the journal's terminal transaction even if the stream was just closed.
async function retireThread(thread) {
  for (const session of [...sessions.values()]) if (session.thread === thread) session.stop();
  await Promise.allSettled([...activeTurns].filter(([,s])=>s.thread===thread).map(([task])=>task));
  registry.manage('forgetThread',{thread});
}

/** One WebSocket text frame. */
function frame(text) {
  const body = Buffer.from(text);
  const head = Buffer.alloc(body.length < 126 ? 2 : body.length < 65536 ? 4 : 10);
  head[0] = 0x81;
  if (head.length === 2) head[1] = body.length;
  else if (head.length === 4) {
    head[1] = 126;
    head.writeUInt16BE(body.length, 2);
  } else {
    head[1] = 127;
    head.writeBigUInt64BE(BigInt(body.length), 2);
  }
  return Buffer.concat([head, body]);
}

class Session {
  constructor(agent) {
    this.id = randomUUID();
    this.agent = agent;
    this.calls = new Map();
    this.permissions = new Map();
    if (werk) this.loop = new werk.WerkLoop(this.id, 'acp', event => {
      if (event.type === 'assistant.delta')
        this.emit('update', {sessionUpdate:'agent_message_chunk', content:{type:'text', text:event.text}});
    },agent.runtime);
    this.nextId = 0;
    this.stderr = "";

    if (agent.kind === 'acp-ws') return; // Open the socket after installing the session event sink.
    const env = { ...process.env, ...agent.env };
    if (werk && agent.env?.INITIAL_AGENT_MODE) {
      const initial = werk.permissionModes(agent.id).find(o => o.value === agent.mode);
      if (initial) env.INITIAL_AGENT_MODE = initial.native;
    }
    // Set when the bridge itself was started from inside Claude Code.
    for (const key of Object.keys(env)) {
      if (/^(CLAUDECODE|CLAUDE_CODE_(ENTRYPOINT|SSE_PORT|SESSION.*))$/.test(key)) delete env[key];
    }
    const [command, args] = agent.script ? [process.execPath, [agent.script]] : [agent.cli, agent.args];
    this.child = spawn(command, args, { cwd: agent.cwd ?? workspace, env, stdio: "pipe" });
    this.child.stderr.on("data", (data) => { this.stderr = (this.stderr + data).slice(-4000); });
    this.child.stdin.on("error", () => { /* reported by the exit handler */ });
    this.child.on("error", (error) => this.closed(error.message));
    this.child.on("exit", (code) => this.closed(code ? `${agent.name} stopped (exit ${code}).` : `${agent.name} stopped.`));
    createInterface({ input: this.child.stdout }).on("line", (line) => this.receive(line));
  }

  async start() {
    if (this.agent.kind === 'acp-ws') {
      const socket = this.socket = new WebSocket(this.agent.endpoint);
      socket.addEventListener('message', event => {
        if (typeof event.data === 'string') this.receive(event.data);
      });
      socket.addEventListener('close', () => this.closed('ACP endpoint disconnected.'));
      await new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error('Timed out opening the ACP endpoint.')), 15000);
        const failed = () => { clearTimeout(timer); reject(new Error('Could not open the ACP endpoint.')); };
        socket.addEventListener('error', failed, {once:true});
        socket.addEventListener('close', failed, {once:true});
        socket.addEventListener('open', () => { clearTimeout(timer); resolve(); }, {once:true});
      });
    }
    const about = await this.call("initialize", {
      protocolVersion: 1,
      clientInfo: { name: "shadcn-cpp", title: "shadcn-cpp", version: "1.0.0" },
      clientCapabilities: {
        fs: { readTextFile: false, writeTextFile: false },
        terminal: false,
        _meta: { terminal_output: true },
      },
    });
    const cwd = this.agent.cwd ?? workspace;
    // Registration and secrets stay on the trusted desktop. A catalog probe,
    // browser request, remote agent or text endpoint never inherits tools.
    const mcpServers = werk && this.agent.useMcp && flags.stdio && !this.socket
      ? (await import('../../../rogue/tools/acp-bridge/werk-mcp.mjs')).acpMcpServers(cwd,about.agentCapabilities?.mcpCapabilities)
      : [];
    const created = await this.call("session/new", {
      cwd,
      mcpServers,
      ...(this.agent.meta && { _meta: this.agent.meta }),
    });
    this.acpId = created.sessionId;
    this.options = werk ? werk.sessionOptions(created) : created.configOptions ?? [];
    if (werk && !this.options.some(o => o.category === 'model'))
      throw new Error(`${this.agent.name} did not advertise an ACP model catalog. Check the provider configuration.`);
    const mode = this.options.find(o => o.category === 'mode');
    const permissions = werk && await this.configurePermission(this.agent.mode);
    if (!werk && this.agent.mode && mode && mode.currentValue !== this.agent.mode) {
      this.options = (await this.setOption(mode.id,this.agent.mode)).configOptions;
    }
    if (this.agent.mode && !this.modeMatches())
      throw new Error(`${this.agent.name} did not confirm permission mode “${this.agent.mode}”.`);
    return { id: this.id, agent: this.agent.name,
      ...(werk ? {...permissions,kind:this.agent.kind ?? 'cli'} : {asksFirst:Boolean(this.agent.mode)}),
      steers: Boolean(about._meta?.steering?.supported), workspace: cwd, configOptions: this.options };
  }

  // A thread can change permissions between turns without losing the adapter's
  // conversation. Resolve against this session, never a cached or UI-supplied ID.
  async configurePermission(requested) {
    if (this.running || this.configuring || this.permissions.size)
      throw new Error('Finish the current turn before changing permissions.');
    const {id,name} = this.agent;
    this.configuring = true;
    try {
      const binding = werk.resolvePermission(id,requested,this.options);
      const mode = this.options.find(o => o.category === 'mode');
      if (mode && mode.currentValue !== binding.native) await this.applyOption(mode,binding.native);
      if (binding.collaboration) {
        const collaboration = this.options.find(o => o.category === 'collaboration_mode');
        if (!collaboration) throw new Error('The provider removed its planning setting.');
        if (collaboration.currentValue !== binding.collaboration)
          await this.applyOption(collaboration,binding.collaboration);
      }
      if (binding.allowAll) {
        const approvals = this.options.find(o => o.id === 'allow_all' && o.category === 'permissions');
        if (!approvals) throw new Error('Copilot removed its approval setting.');
        if (approvals.currentValue !== binding.allowAll) await this.applyOption(approvals,binding.allowAll);
      }
      if (!werk.confirmed(this.options,binding))
        throw new Error(`${name} did not confirm permission mode “${requested}”.`);
      this.permission = binding;
      this.agent.mode = requested;
      return {mode:requested,permissionModes:werk.permissionModes(id,this.options),configOptions:this.options};
    } catch (error) {
      if (id === 'qwen' && error.message === 'Internal error')
        error.message = 'Qwen rejected this permission. Check that Qwen trusts the selected workspace.';
      error.permissionModes = werk.permissionModes(id,this.options);
      throw error;
    } finally {
      discoveredModes.set(id,werk.permissionModes(id,this.options));
      this.configuring = false;
    }
  }

  savedMode() {
    const profile = providers()[this.agent.id];
    return profile?.threadModes?.[this.thread] ?? profile?.mode;
  }

  checkPermission() {
    if (!werk) return;
    if (this.configuring || (this.agent.background ? this.agent.mode !== 'plan' : this.savedMode() !== this.agent.mode))
      throw new Error('The saved permission changed. Refresh providers before sending.');
    if (!this.modeMatches())
      throw new Error(`The agent is no longer in the configured “${this.agent.mode}” mode.`);
  }

  modeMatches() {
    if (werk) return werk.confirmed(this.options,this.permission);
    return this.options.find(o => o.category === 'mode')?.currentValue === this.agent.mode;
  }

  send(message) {
    const json = JSON.stringify({ jsonrpc: '2.0', ...message });
    if (this.socket) this.socket.send(json);
    else this.child.stdin.write(`${json}\n`);
  }

  call(method, params) {
    if (this.dead) return Promise.reject(new Error(this.dead));
    const id = ++this.nextId;
    return new Promise((done, fail) => {
      let timer;
      if (werk && method !== 'session/prompt') {
        timer = setTimeout(() => {
          this.calls.delete(id);
          fail(new Error(`Timed out waiting for ${this.agent.name} (${method}).`));
          this.stop();
        }, 45000);
        timer.unref();
      }
      this.calls.set(id, {
        done: value => { clearTimeout(timer); done(value); },
        fail: error => { clearTimeout(timer); fail(error); },
      });
      this.send({ id, method, params });
    });
  }

  receive(line) {
    let message;
    try { message = JSON.parse(line); } catch { return; }
    if (!message || typeof message !== 'object') return;
    if (!message.method) {
      const call = this.calls.get(message.id);
      this.calls.delete(message.id);
      if (message.error) {
        const detail = message.error.data?.message ?? message.error.message;
        const login = werk && this.agent.id === 'claude' && detail === 'Authentication required';
        call?.fail(new Error(login ? 'Claude Code needs sign-in. Check claude auth status in the account running Rogue.' : detail));
      } else call?.done(message.result);
    } else if (message.method === "session/update" && message.params?.update) {
      const update = message.params.update;
      if (werk && this.options && update.sessionUpdate === 'config_option_update') {
        this.options = werk.updatedOptions(this.options,update.configOptions);
        update.configOptions = this.options;
      }
      if (werk && this.options && update.sessionUpdate === 'current_mode_update') {
        const mode = this.options.find(o => o.category === 'mode');
        if (mode) {
          this.modeUpdates = (this.modeUpdates ?? 0) + 1;
          mode.currentValue = update.currentModeId;
        }
      }
      if (this.replyStream && update.sessionUpdate === 'agent_message_chunk' && update.content?.type === 'text') {
        this.replyStream(update.content.text);
      } else if (this.replyStream && ['tool_call','tool_call_update','agent_thought_chunk'].includes(update.sessionUpdate)) {
        this.loop.afterText(() => this.emit("update", update));
      } else this.emit("update", update);
    } else if (message.method === "session/request_permission" && Array.isArray(message.params?.options)) {
      const requestId = String(message.id);
      this.permissions.set(requestId, {id: message.id, options: message.params.options});
      if (werk && this.running && this.replyStream && !this.stopping && !this.cancelling &&
          message.params.sessionId === this.acpId) {
        const once = werk.oneTimeApproval(this.permission,message.params);
        if (once) {
          // answer() rechecks both the saved setting and current agent config.
          // If either changed during this turn, cancel the request.
          try { this.answer(requestId,once); }
          catch { this.answer(requestId,null); }
          return;
        }
      }
      this.emit("permission", { requestId, toolCall: message.params.toolCall, options: message.params.options });
    } else if (message.id !== undefined) {
      this.send({ id: message.id, error: { code: -32601, message: "Not supported by this client" } });
    }
    // Other notifications carry account details and quotas, which the page has no use for.
  }

  async applyOption(option,value) {
    const configId = option.id;
    if (configId === 'werk-legacy-model' || configId === 'werk-legacy-mode') {
      const model = configId === 'werk-legacy-model';
      const before = this.modeUpdates;
      await this.call(model ? 'session/set_model' : 'session/set_mode', {
        sessionId:this.acpId, [model ? 'modelId' : 'modeId']:value,
      });
      // A legacy setter returns an empty success. Never overwrite a
      // contradictory current_mode_update with the value we requested.
      if (model || this.modeUpdates === before) option.currentValue = value;
    } else {
      const reply = await this.call('session/set_config_option', {sessionId:this.acpId, configId, value});
      this.options = werk.updatedOptions(this.options,reply.configOptions);
    }
    if (this.options.find(o => o.id === configId)?.currentValue !== value)
      throw new Error(`${this.agent.name} did not confirm the requested ${option.category}.`);
  }

  async setOption(configId, value) {
    if (!werk) return this.call('session/set_config_option', {sessionId:this.acpId,configId,value});
    const option = this.options.find(o => o.id === configId);
    // External option requests cannot change permissions or collaboration.
    if (!option || typeof value !== 'string' || !value || value.length > 200 ||
        !['model','thought_level'].includes(option.category))
      throw new Error('Unsupported Rogue configuration option.');
    await this.applyOption(option,value);
    if (!this.modeMatches()) throw new Error('The agent changed its permission mode.');
    return {configOptions:this.options};
  }

  async prompt(text,context) {
    if (this.running) throw new Error("The agent is still working on the last message.");
    this.checkPermission();
    this.cancelling = false;
    this.running = true;
    const began = Date.now();
    this.emit("turn", { state: "started" });
    try {
      const send = value => this.call('session/prompt', {sessionId:this.acpId, prompt:[{type:'text', text:value}]});
      // Live adapters already hold context. Only a new adapter receives quoted
      // excerpts with its first explicit prompt. Historical RPCs never run again.
      const model = this.options?.find(option => option.category === 'model')?.currentValue ?? this.agent.name;
      const result = this.loop ? await this.loop.run(text, model, async (prompt, push, signal, {restored}) => {
        const user = prompt.findLast(message => message.role === 'user');
        const value = user.content;
        if (!value) throw new Error('Expected a text request.');
        signal?.throwIfAborted();
        this.replyStream = chunk => { if (!signal?.aborted) push(chunk); };
        try { return await send(restored+value); }
        finally { this.replyStream = undefined; }
      },{...context,prepare:this.agent.prepare}) : await send(text);
      this.emit("turn", { state: "ended", stopReason: result.stopReason, usage: result.usage, files: werk ? [] : changedSince(began) });
    } catch (error) {
      this.emit("turn", { state: "failed", message: error.message });
    } finally {
      this.running = false;
    }
  }

  /** Adds a message to the running turn. When it is not taken, it is still the page's to send. */
  async steer(text) {
    this.checkPermission();
    const { outcome } = await this.call("_session/steering", {
      sessionId: this.acpId, prompt: [{ type: "text", text }], _meta: { steering: { idleBehavior: "promptRequired" } },
    });
    return { taken: outcome === "injected" };
  }

  answer(requestId, optionId) {
    const pending = this.permissions.get(requestId);
    if (!pending) throw new Error("That request was already answered.");
    const {id, options} = pending;
    if (werk && optionId && !options.some(o => o.optionId === optionId && ['allow_once','reject_once'].includes(o.kind)))
      throw new Error('Select a one-time permission offered by the agent.');
    if (optionId) this.checkPermission();
    this.permissions.delete(requestId);
    const outcome = optionId ? { outcome: "selected", optionId } : { outcome: "cancelled" };
    this.send({ id, result: { outcome } });
    this.emit("permission-answered", { requestId, optionId });
  }

  cancel() {
    this.cancelling = true;
    this.loop?.cancel();
    if (!this.loop || this.replyStream)
      this.send({ method: "session/cancel", params: { sessionId: this.acpId } });
    for (const requestId of [...this.permissions.keys()]) this.answer(requestId, null);
  }

  closed(reason) {
    if (this.dead) return;
    // Stderr can contain credentials. Translate known failures without
    // exposing raw output or reporting them as permission mismatches.
    if (werk && this.agent.id === 'goose' && /No provider configured: .*GOOSE_PROVIDER/.test(this.stderr))
      reason = 'Goose has no provider configured. Run goose configure before connecting.';
    this.dead = reason;
    this.loop?.dispose();
    const detail = this.stopping || werk ? "" : this.stderr.trim().split("\n").at(-1);
    for (const { fail } of this.calls.values()) fail(new Error(detail ? `${reason} ${detail}` : reason));
    this.calls.clear();
    this.emit("closed", { reason });
    sessions.delete(this.id);
  }

  stop() {
    if (this.stopping || this.dead) return;
    this.stopping = true;
    this.loop?.dispose();
    clearTimeout(this.idle);
    if (this.socket) {
      this.socket.close();
      this.closed('Session closed.');
      return;
    }
    this.child.kill();
    if (werk) setTimeout(() => { if (!this.dead) this.child.kill('SIGKILL'); }, 1500).unref();
  }
}

// Keep the two transports on one event protocol, whether the provider is a
// stdio ACP agent, a remote ACP socket, or a text-only HTTP model endpoint.
function createSession(agent, onEvent) {
  const session = ['openai','openai-agent'].includes(agent.kind) ? new werk.EndpointSession(agent, id => sessions.delete(id)) : new Session(agent);
  if (onEvent) session.emit = (type,data) => onEvent({type,data});
  else {
    const events = [], listeners = new Set();
    session.emit = (type,data) => {
      const event = frame(JSON.stringify({type,data}));
      events.push(event);
      for (const listener of listeners) listener.write(event);
    };
    session.listen = (socket, after) => {
      clearTimeout(session.idle);
      for (const event of events.slice(after)) socket.write(event);
      listeners.add(socket);
      socket.on('close', () => {
        listeners.delete(socket);
        if (!listeners.size) session.idle = setTimeout(() => session.stop(), 30000);
      });
    };
  }
  sessions.set(session.id,session);
  return session;
}

// Only the trusted scheduler constructs a background session. The provider must
// confirm its native plan mode. Never grant a permission request unattended.
async function runBackgroundAcp(agent,model,prompt,signal,guard) {
  const problem = unavailable(agent);
  if (problem) throw new Error(problem);
  let text = '', terminal;
  const session = createSession(agent,({type,data}) => {
    if (type === 'permission') session.answer(data.requestId,null);
    if (type === 'update' && data.sessionUpdate === 'agent_message_chunk')
      text += (data.content?.text || '').slice(0,64000-text.length);
    if (type === 'turn') terminal = data;
  });
  const stop = () => session.stop();
  signal.addEventListener('abort',stop,{once:true});
  try {
    signal.throwIfAborted();
    const info = await session.start();
    const option = info.configOptions.find(o => o.category === 'model');
    if (option.currentValue !== model) await session.setOption(option.id,model);
    if (info.mode !== 'plan' || !session.modeMatches()) throw new Error('The adapter did not confirm Plan.');
    guard();
    signal.throwIfAborted();
    await session.prompt(prompt);
    if (terminal?.state !== 'ended') throw new Error(terminal?.message || 'Background agent stopped.');
    return {text,usage:terminal.usage,stopReason:terminal.stopReason};
  } finally {
    signal.removeEventListener('abort',stop);
    session.stop();
  }
}

const types = {
  ".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".mjs": "text/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8", ".json": "application/json", ".wasm": "application/wasm", ".svg": "image/svg+xml", ".png": "image/png",
};

// Resolves links, so nothing outside the folder can be reached through one.
function inside(folder, path) {
  const real = realpathSync(resolve(folder, path));
  if (real !== folder && !real.startsWith(folder + sep)) throw Object.assign(new Error("Outside the folder"), { status: 403 });
  return real;
}

function json(response, status, body) {
  response.writeHead(status, { "Content-Type": "application/json", "Cache-Control": "no-store" });
  response.end(JSON.stringify(body));
}

async function readBody(request) {
  let text = "";
  for await (const chunk of request) {
    text += chunk;
    if (text.length > 1_000_000) throw Object.assign(new Error("Too large"), { status: 413 });
  }
  return JSON.parse(text || "{}");
}

function availableAgents() {
  return { workspace, ...(werk && !flags.stdio && {gitReady:gitReady()}), agents: Object.entries(providers()).map(([id, agent]) => ({
    id, name: agent.name, problem: unavailable(agent),
    ...(werk ? {kind:agent.kind ?? 'cli', mode:agent.mode, managed:Boolean(agent.managed), preset:Boolean(agent.preset),
      ...(agent.kind !== 'openai' && {permissionModes:agent.kind === 'openai-agent' ? werk.localPermissions() : discoveredModes.get(id) ?? werk.permissionModes(id),
        permissionHints:agent.kind !== 'openai-agent' && !discoveredModes.has(id)}),
      ...(flags.stdio && agent.threadModes && {threadModes:agent.threadModes})}
             : {asksFirst:Boolean(agent.mode)}),
  })) };
}

function fileContents(name) {
  const path = inside(workspace, name);
  if (statSync(path).size > 1_000_000) throw Object.assign(new Error("File is too large to show"), { status: 413 });
  return readFileSync(path, "utf8");
}

// The desktop gallery speaks the same protocol on private pipes, without
// binding a second port or using a browser session's credentials.
async function openDesktopSession(id, onEvent, requestedMode, folder, useMcp = false, thread, generation) {
  const catalog = providers();
  let agent = Object.hasOwn(catalog, id) && catalog[id];
  if (!agent) throw new Error("Unknown agent");
  const problem = unavailable(agent);
  if (problem) throw new Error(problem);
  const editable = runtime && !requestedMode && agent.kind !== 'openai';
  const threadId = runtime && !requestedMode && thread ? werk.checkedThread(thread) : undefined;
  const mode = requestedMode ?? agent.threadModes?.[threadId] ?? agent.mode;
  agent = {...agent,mode};
  runtime?.bind(agent,folder,useMcp,threadId,generation);
  if (controls) agent.prepare = text => controls.withLibraryGuide(text,true);
  const session = createSession(agent,onEvent);
  session.thread = threadId;
  try {
    return {
      ...await session.start(),
      ...(editable && {syncPermissions: expected => {
        const saved = session.savedMode();
        if (!saved || expected !== saved) throw new Error('Refresh providers before changing permissions.');
        return session.configurePermission(saved);
      }}),
      prompt: (text,context) => desktopPrompt(session,text,context),
      steer: async text => (await session.steer(text)).taken,
      answer: (requestId, optionId) => session.answer(requestId, optionId),
      cancel: () => session.cancel(),
      setOption: async (key, value) => (await session.setOption(key, value)).configOptions,
      readFile: fileContents,
      close: () => session.stop(),
    };
  } catch (error) {
    session.stop();
    throw error;
  }
}

const hosts = new Set();

async function handle(request, response) {
  // The host check stops DNS rebinding; the origin check stops other sites' requests.
  const { host, origin } = request.headers;
  if (!hosts.has(host)) return json(response, 403, { error: "Unknown host" });
  if (origin ? !hosts.has(origin.replace(/^http:\/\//, "")) : request.method !== "GET") {
    return json(response, 403, { error: "Unknown origin" });
  }

  const url = new URL(request.url, `http://${host}`);
  const [, api, resource, id, action] = url.pathname.split("/");
  if (werk) {
    response.setHeader('X-Frame-Options', 'DENY');
    response.setHeader('Cross-Origin-Resource-Policy', 'same-origin');
    if (origin && origin !== `http://${host}`) return json(response,403,{error:'Expected same origin.'});
    if (request.method === 'GET' && url.pathname === '/dist/library.json')
      return json(response,200,controls.artifactLibrary());
    if (request.method === 'GET' && ['/healthz','/api/health'].includes(url.pathname)) return json(response,200,{ok:true});
    if (request.method === 'GET' && url.pathname === '/api/capabilities')
      return json(response,200,{local:true,acp:true,telemetryDisabled:true});
    if (request.method === 'POST' && url.pathname === '/api/call')
      return json(response,200,await werk.dispatch(await readBody(request),availableAgents,openDesktopSession));
    if (api === 'api' && resource === 'sessions' &&
        (request.method !== 'POST' || (action && !['prompt','option','cancel','permission','close'].includes(action))))
      return json(response,405,{error:'Not allowed'});
  }
  if (api !== "api") {
    if (request.method !== "GET") return json(response, 405, { error: "Not allowed" });
    const path = inside(realpathSync(site), `.${decodeURIComponent(url.pathname === "/" ? "/index.html" : url.pathname)}`);
    if (!statSync(path).isFile()) return json(response, 404, { error: "Not found" });
    response.writeHead(200, { "Content-Type": types[extname(path)] ?? "application/octet-stream", "Cache-Control": "no-store" });
    return createReadStream(path).pipe(response);
  }

  if (resource === "agents") {
    return json(response, 200, availableAgents());
  }
  if (resource !== "sessions") return json(response, 404, { error: "Not found" });

  if (!id) {
    const profile = (await readBody(request)).agent;
    const catalog = providers();
    const agent = typeof profile === 'string' && Object.hasOwn(catalog, profile) && catalog[profile];
    if (!agent) return json(response, 400, { error: "Unknown agent" });
    const problem = unavailable(agent);
    if (problem) return json(response, 409, { error: problem });
    const session = createSession(agent);
    try {
      const info = await session.start();
      if (werk) {
        if (response.destroyed) return session.stop();
        session.idle = setTimeout(() => session.stop(), 30000);
      }
      return json(response, 200, info);
    } catch (error) {
      session.stop();
      throw error;
    }
  }

  const session = sessions.get(id);
  if (!session) return json(response, 404, { error: "This session has ended." });
  if (request.method === "GET" && action === "file") {
    return json(response, 200, { text: fileContents(url.searchParams.get("path") ?? "") });
  }
  if (request.method !== "POST") return json(response, 405, { error: "Not allowed" });
  const body = await readBody(request);
  switch (action) {
    case "prompt": void session.prompt(controls ? controls.withLibraryGuide(String(body.text), false) : String(body.text)).catch(error => session.emit('turn',{state:'failed',message:error.message})); break;
    case "permission": session.answer(String(body.requestId), body.optionId); break;
    case "option": return json(response, 200, await session.setOption(body.id, body.value));
    case "steer": return json(response, 200, await session.steer(String(body.text)));
    case "cancel": session.cancel(); break;
    case "close": session.stop(); break;
    default: return json(response, 404, { error: "Not found" });
  }
  return json(response, 200, {});
}

const server = createServer((request, response) => {
  handle(request, response).catch((error) => {
    if (response.headersSent) return response.destroy();
    json(response, error.status ?? (error.code === "ENOENT" ? 404 : 500), { error: error.message });
  });
});
server.on("upgrade", (request, socket) => {
  socket.on("error", () => socket.destroy());
  const { host, origin, "sec-websocket-key": key } = request.headers;
  const [path, after] = request.url.split("?after=");
  const session = sessions.get(path.match(/^\/api\/sessions\/([^/]+)\/events$/)?.[1]);
  // The same-origin policy does not cover WebSockets, so the origin check here is the only one.
  if (!hosts.has(host) || !hosts.has(origin?.replace(/^http:\/\//, "")) || (werk && origin !== `http://${host}`) || !session || !key) {
    return socket.end("HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n");
  }
  const accept = createHash("sha1").update(`${key}258EAFA5-E914-47DA-95CA-C5AB0DC85B11`).digest("base64");
  socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
  // The page only listens, so the one thing it ever sends is the request to close.
  socket.on("data", () => socket.end(Buffer.from([0x88, 0])));
  socket.on("end", () => socket.end());
  session.listen(socket, Number(after));
});
if (flags.worker) {
  runtime.start(true);
} else if (flags.stdio) {
  runtime?.start();
  const { serveDesktop } = await import("./desktop.mjs");
  serveDesktop(availableAgents, openDesktopSession, registry && (async (method,input) => {
    if (method !== 'werk.setProfileMode') return {profileId:registry.manage(method,input)};
    const {id,mode} = input;
    const agent = providers()[id];
    if (!agent || agent.kind === 'openai' || !(agent.managed || agent.preset))
      throw new Error('This profile does not allow permission changes.');
    // Probe on a temporary session first. A failed selection must not replace
    // a working saved mode or leave existing threads using a stale mode.
    const thread = input.thread === undefined ? undefined : werk.checkedThread(input.thread);
    const requested = thread && mode === '' ? agent.mode : werk.checkedMode(mode);
    if (thread && requested === 'agent-managed' && agent.mode !== requested)
      throw new Error('Agent-managed access must be configured on the provider.');
    const probe = await openDesktopSession(id, () => {}, requested, input.workspace);
    try {
      const profileId = registry.manage(method,input);
      return {profileId,mode:probe.mode,permissionModes:probe.permissionModes,configOptions:probe.configOptions};
    } finally { probe.close(); }
  }), werk && mcpRequest,runtime);
} else {
  server.listen(port, "127.0.0.1", () => {
    const assigned = server.address().port;
    hosts.add('127.0.0.1:'+assigned);
    hosts.add('localhost:'+assigned);
    console.log(`${werk ? 'Rogue' : 'shadcn-cpp demo'}: http://127.0.0.1:${assigned}/`);
    console.log(`Agents work in:  ${workspace}`);
  });
}

for (const signal of ["SIGINT", "SIGTERM"]) {
  process.on(signal, async () => {
    for (const session of sessions.values()) session.stop();
    await runtime?.stop();
    process.exit(0);
  });
}
