// SPDX-License-Identifier: MIT
// Private desktop pipe only. Never discover configuration in a checkout.
import { randomUUID } from 'node:crypto';
import { lstatSync, mkdirSync, readFileSync, renameSync, unlinkSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { basename, dirname, isAbsolute, join, resolve } from 'node:path';
import { Client } from '@modelcontextprotocol/sdk/client/index.js';
import { StdioClientTransport } from '@modelcontextprotocol/sdk/client/stdio.js';
import { StreamableHTTPClientTransport } from '@modelcontextprotocol/sdk/client/streamableHttp.js';

const registries = new Map();
const reference = /\$\{([A-Za-z_][A-Za-z0-9_]{0,99})\}/g;
const sensitive = /auth|cookie|credential|password|passwd|secret|token|signature|(?:api|private|access)[-_]?key|(?:^|[-_])(?:key|pass|pwd|session|sig)$/i;
const credential = /(?:bearer|basic)\s+[^\s\0]|:\/\/[^\s/]*@|(?:password|passwd|pwd|token|secret|api[-_]?key|authorization|cookie)\s*[:=]\s*[^\s\0]|\b(?:sk-|gh[pousr]_|github_pat_|xox[baprs]-)[\w-]{10,}|-----BEGIN [^-]*PRIVATE KEY/i;
const useSecret = 'Save credentials as MCP secrets and reference them with ${NAME}.';
const record = v => v !== null && typeof v === 'object' && !Array.isArray(v);

class InputError extends Error {}
function check(ok, message) { if (!ok) throw new InputError(message); }

function scopeOf(scope) {
  if (scope === '') return '';
  check(typeof scope === 'string' && isAbsolute(scope) && !scope.includes('\0'), 'Choose an absolute workspace folder.');
  return resolve(scope);
}

function text(value, key = '') {
  check(typeof value === 'string' && value.length <= 16384 && !/[\0\r\n]/.test(value), 'Use single-line string values.');
  const literal = value.replace(reference, '\0');
  check(!literal.includes('${'), 'Secret references must look like ${NAME}.');
  check(!credential.test(literal) && (!sensitive.test(key) || /^(?:(?:Bearer|Basic|Token) +)?\0$/i.test(literal)), useSecret);
  return value;
}

function fields(input = {}, headers = false) {
  check(record(input) && Object.keys(input).length <= 128, 'Expected an object of environment variables or headers.');
  const seen = new Set();
  return Object.fromEntries(Object.entries(input).map(([key, value]) => {
    const id = headers ? key.toLowerCase() : key;
    check((headers ? /^[\w!#$%&'*+.^`|~-]{1,128}$/ : /^[A-Za-z_]\w{0,127}$/).test(key) && id !== '__proto__' && !seen.has(id),
      'Invalid or duplicate environment variable or header name.');
    seen.add(id);
    if (headers) check(!/^(host|connection|content-length|transfer-encoding|mcp-session-id)$/.test(id), 'Reserved HTTP header.');
    return [key, text(value, key)];
  }));
}

function executable(command) {
  check((isAbsolute(command) || /^[\w+][\w.+-]*$/.test(command)) && !/^(?:(?:ba|da|z|fi|k)?sh|cmd|powershell|pwsh)(?:\.exe)?$/i.test(basename(command)),
    'Enter an executable, not a shell or command line. Supply its arguments separately.');
  return command;
}

function endpoint(url) {
  const u = URL.parse(url);
  const local = u && ['localhost', '127.0.0.1', '[::1]'].includes(u.hostname);
  check(u && /^https?:\/\//i.test(url) && !/[\s\\#]/.test(url) && !u.username && !u.password && (u.protocol === 'https:' || local),
    'Use HTTPS or loopback HTTP without credentials or a fragment.');
  return url;
}

function entry(input, scope, enabled) {
  check(record(input) && typeof input.name === 'string' && /^[A-Za-z0-9_-]{1,40}$/.test(input.name),
    'Server names use letters, digits, - and _ (at most 40).');
  const base = {scope, name:input.name, enabled};
  if (input.url !== undefined) {
    check(input.command === undefined && input.args === undefined && input.env === undefined, 'Choose either URL or command.');
    const url = text(input.url);
    endpoint(url.replace(reference, (_, name, index) => index === 0 ? 'https://mcp.invalid' : '1'));
    if (url.includes('?')) for (const [k,v] of new URLSearchParams(url.slice(url.indexOf('?') + 1))) text(v, k);
    return {...base, url, headers:fields(input.headers, true)};
  }
  check(input.command !== undefined && input.headers === undefined, 'Choose either URL or command.');
  const command = text(input.command);
  executable(command.replace(reference, 'exe'));
  const {args = []} = input;
  check(Array.isArray(args) && args.length <= 128, 'Arguments must be a list of strings.');
  for (const [i, arg] of args.entries()) {
    text(arg);
    const flag = /^(--?[^=\s]+)(?:[=\s]+(.*))?$/.exec(arg);
    if (flag && sensitive.test(flag[1])) text(flag[2] ?? args[i + 1], flag[1]);
  }
  return {...base, command, args:[...args], env:fields(input.env)};
}

// Compare actual literal values, not JSON-escaped strings, field names or references.
function containsSecret(s, value) {
  const fields = s.url ? [s.url, ...Object.values(s.headers)] : [s.command, ...s.args, ...Object.values(s.env)];
  return fields.some(field => field.replace(reference, '\0').includes(value));
}

function registry() {
  const file = process.env.WERK_MCP_CONFIG || join(homedir(), '.config', 'shadcn-cpp', 'werk-mcp.json');
  check(isAbsolute(file), 'Use an absolute path for the MCP settings file.');
  if (!registries.has(file)) {
    let servers = [];
    try {
      const stat = lstatSync(file);
      check(stat.isFile() && (process.platform === 'win32' || (stat.uid === process.getuid() && !(stat.mode & 0o077))), 'MCP settings must be private.');
      servers = JSON.parse(readFileSync(file, 'utf8')).map(s => {
        check(typeof s.enabled === 'boolean', 'Invalid MCP settings.');
        return entry(s, scopeOf(s.scope), s.enabled);
      });
    } catch (error) {
      if (error instanceof InputError) throw error;
      if (error.code !== 'ENOENT') throw new Error('Cannot read the MCP settings file.');
    }
    // No native vault binding in this bridge. Secrets are session-only, per settings
    // file; neither values nor discovery results are serialized when saving.
    registries.set(file, {file, servers, secrets:new Map(), reports:new WeakMap()});
  }
  return registries.get(file);
}

function commit(state, servers) {
  const temp = `${state.file}.${randomUUID()}.tmp`;
  try {
    mkdirSync(dirname(state.file), {recursive:true, mode:0o700});
    writeFileSync(temp, JSON.stringify(servers, null, 2) + '\n', {flag:'wx', mode:0o600});
    renameSync(temp, state.file);
    state.servers = servers;
  } catch {
    try { unlinkSync(temp); } catch { /* not created */ }
    throw new Error('Cannot save MCP settings on this host.');
  }
}

function resolved(server, secrets) {
  const fill = value => value.replace(reference, (_, key) => {
    check(secrets.has(key), 'Save the referenced MCP secret for this session before connecting.');
    return secrets.get(key);
  });
  const values = obj => Object.fromEntries(Object.entries(obj).map(([k,v]) => [k,fill(v)]));
  const {name, command, args, env, url, headers} = server;
  return url ? {name, url:endpoint(fill(url)), headers:values(headers)}
    : {name, command:executable(fill(command)), args:args.map(fill), env:values(env)};
}

// Limit streamed and JSON bodies alike, including error responses. The SDK supplies
// a transport signal; our deadline also covers notifications and session cleanup.
async function limitedFetch(url, init, deadline) {
  const signal = AbortSignal.any([deadline, init.signal]);
  const response = await fetch(url, {...init, redirect:'error', signal});
  if (!response.body) return response;
  let remaining = 4 * 1024 * 1024;
  const body = response.body.pipeThrough(new TransformStream({
    transform(chunk, controller) {
      remaining -= chunk.byteLength;
      if (remaining < 0) throw new Error('MCP response too large.');
      controller.enqueue(chunk);
    },
  }));
  return new Response(body, {status:response.status, headers:response.headers});
}

async function discover(server, scope, secrets, signal) {
  const client = new Client({name:'werk', version:'1.0.0'});
  const transport = server.command
    ? new StdioClientTransport({...server, cwd:scope || homedir(), stderr:'ignore', maxBufferSize:4 * 1024 * 1024})
    : new StreamableHTTPClientTransport(new URL(server.url), {
        requestInit:{headers:server.headers},
        fetch:(url, init) => limitedFetch(url, init, signal),
      });
  const display = (value = '', max) => {
    if (credential.test(value) || [...secrets.values()].some(secret => value.includes(secret))) return '[redacted]';
    return value.slice(0, max);
  };
  try {
    await client.connect(transport, {signal});
    const tools = [];
    if (!client.getServerCapabilities()?.tools) return tools;
    let cursor;
    for (let page = 0; page < 5 && tools.length < 128; page++) {
      const result = await client.listTools(cursor ? {cursor} : {}, {signal});
      for (const tool of result.tools.slice(0, 128 - tools.length))
        tools.push({name:display(tool.name, 128), description:display(tool.description, 512)});
      if (!result.nextCursor || result.nextCursor === cursor) break;
      cursor = result.nextCursor;
    }
    return tools;
  } finally {
    if (transport.sessionId) await transport.terminateSession().catch(() => {});
    await client.close().catch(() => {});
  }
}

async function probe(state, server) {
  if (!server.enabled || !state.servers.includes(server)) return;
  // An edit, removal or secret change can invalidate this report during discovery.
  const report = {status:'saved', tools:[]};
  state.reports.set(server, report);
  const signal = AbortSignal.timeout(10000);
  try {
    report.tools = await discover(resolved(server, state.secrets), server.scope, state.secrets, signal);
    report.status = 'connected';
  } catch (error) {
    report.status = 'error';
    // Process, SDK and HTTP errors may echo credentials. Never relay them.
    report.error = error instanceof InputError ? error.message : signal.aborted ? 'MCP discovery timed out.'
      : 'Could not connect or list MCP tools. Check the server settings and credentials.';
  }
}

export async function mcpRequest(method, params = {}) {
  check(record(params), 'Expected MCP settings.');
  const {name, entries, previousName, enabled} = params;
  const scope = scopeOf(params.scope ?? '');
  const state = registry();
  const {servers, secrets, reports} = state;
  const find = key => servers.find(s => s.scope === scope && s.name === key);
  if (method === 'werk.mcp.secret.save' || method === 'werk.mcp.secret.remove') {
    check(typeof name === 'string' && /^[A-Za-z_]\w{0,99}$/.test(name), 'Secret names look like environment variables.');
    if (method === 'werk.mcp.secret.save') {
      const {value} = params;
      check(typeof value === 'string' && value.trim() && value.length <= 10000 && !/[\r\n\0]/.test(value), 'Enter a nonempty single-line secret.');
      check(!servers.some(s => containsSecret(s, value)), 'Remove this value from server settings before saving it as a secret.');
      secrets.set(name, value);
    } else secrets.delete(name);
    for (const s of servers) if (JSON.stringify(s).includes('${' + name + '}')) reports.delete(s);
  } else if (method === 'werk.mcp.save') {
    check(Array.isArray(entries) && entries.length && entries.length <= 16, 'Save between 1 and 16 servers at a time.');
    const old = previousName ? find(previousName) : undefined;
    check(previousName === undefined || previousName === '' || (old && entries.length === 1), 'Choose one existing server to edit.');
    const names = new Set();
    const added = entries.map(input => {
      const s = entry(input, scope, old?.enabled ?? true);
      const taken = find(s.name);
      check(!names.has(s.name) && (!taken || taken === old), 'A server with that name already exists here.');
      names.add(s.name);
      check(![...secrets.values()].some(value => containsSecret(s, value)), useSecret);
      return s;
    });
    // Validate the entire batch and atomically replace the file before any I/O with servers.
    commit(state, [...servers.filter(s => s !== old), ...added]);
    for (let i = 0; i < added.length; i += 4) await Promise.all(added.slice(i, i + 4).map(s => probe(state, s)));
  } else if (method !== 'werk.mcp.list') {
    const server = find(name);
    check(server, 'Choose an existing MCP server.');
    if (method === 'werk.mcp.remove') commit(state, servers.filter(s => s !== server));
    else if (method === 'werk.mcp.toggle') {
      check(typeof enabled === 'boolean', 'Choose whether the server is enabled.');
      const changed = {...server, enabled};
      commit(state, servers.map(s => s === server ? changed : s));
      if (enabled) await probe(state, changed);
    } else if (method === 'werk.mcp.test') await probe(state, server);
    else throw new InputError('Unsupported MCP operation.');
  }
  return {servers:state.servers.filter(s => s.scope === scope).map(server => {
    const {scope:_, ...config} = server;
    return structuredClone({...config, status:server.enabled ? 'saved' : 'disabled', tools:[], ...reports.get(server)});
  }), secrets:[...secrets.keys()].sort()};
}

// Contains resolved secrets. Only for session/new on a trusted local desktop child,
// never for provider discovery, a remote ACP endpoint, or a settings response.
export function acpMcpServers(workspace, capabilities) {
  const {servers, secrets} = registry();
  const selected = new Map();
  for (const scope of new Set(['', scopeOf(workspace)]))
    for (const s of servers) if (s.scope === scope) selected.set(s.name, s);
  const pairs = obj => Object.entries(obj).map(([name,value]) => ({name, value}));
  const result = [];
  for (const s of selected.values()) {
    if (!s.enabled || (s.url && capabilities?.http !== true)) continue;
    try {
      const {name, url, headers, command, args, env} = resolved(s, secrets);
      result.push(url ? {name, type:'http', url, headers:pairs(headers)} : {name, command, args, env:pairs(env)});
    } catch (error) {
      if (!(error instanceof InputError)) throw error; // Don't launch with missing secrets.
    }
  }
  return result;
}
