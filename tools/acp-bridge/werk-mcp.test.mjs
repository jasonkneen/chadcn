// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { existsSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { acpMcpServers, mcpRequest } from './werk-mcp.mjs';

const request = (op, params = {}) => mcpRequest('werk.mcp.' + op, {scope:'', ...params});
const value = 'fixture-only-not-a-real-key';

function sandbox(t) {
  const dir = mkdtempSync(join(tmpdir(), 'werk-mcp-'));
  const file = join(dir, 'settings.json');
  const previous = process.env.WERK_MCP_CONFIG;
  process.env.WERK_MCP_CONFIG = file;
  t.after(() => {
    if (previous === undefined) delete process.env.WERK_MCP_CONFIG;
    else process.env.WERK_MCP_CONFIG = previous;
    rmSync(dir, {recursive:true, force:true});
  });
  const fixture = join(dir, 'fixture.mjs');
  const trace = join(dir, 'methods.txt');
  writeFileSync(fixture, String.raw`
    import { appendFileSync } from 'node:fs';
    import { createInterface } from 'node:readline';
    const lines = createInterface({input:process.stdin});
    lines.on('line', line => {
      const {method, id, params} = JSON.parse(line);
      appendFileSync(new URL('methods.txt', import.meta.url), method + '\n');
      if (id === undefined) return;
      let result;
      if (method === 'initialize') result = {protocolVersion:params.protocolVersion,
        capabilities:{tools:{}}, serverInfo:{name:'fixture', version:'1'}};
      else if (method === 'tools/list') result = {
        tools:[{name:params.cursor ? 'second' : 'first', description:params.cursor ? process.argv[2] : process.env.TEST_TOKEN,
          inputSchema:{type:'object'}}], nextCursor:params.cursor ? undefined : 'more'};
      else process.exit(1);
      console.log(JSON.stringify({jsonrpc:'2.0', id, result}));
    });
  `);
  const server = {name:'local', command:process.execPath, args:[fixture, 'two words; $HOME'], env:{TEST_TOKEN:'${TEST_KEY}'}};
  return {dir, file, trace, server};
}

test('real stdio discovery, explicit retry, disabled edit, and private secret expansion', async t => {
  const {dir, file, trace, server} = sandbox(t);
  assert.deepEqual(await request('secret.save', {name:'TEST_KEY', value}), {servers:[], secrets:['TEST_KEY']});
  const saved = await request('save', {entries:[server]});
  assert.equal(saved.servers[0].status, 'connected');
  assert.deepEqual(saved.servers[0].tools, [{name:'first', description:'[redacted]'}, {name:'second', description:'two words; $HOME'}]);
  assert.equal(JSON.stringify(saved).includes(value), false);
  assert.equal(readFileSync(file, 'utf8').includes(value), false);
  if (process.platform !== 'win32') assert.equal(statSync(file).mode & 0o777, 0o600);
  assert.deepEqual(acpMcpServers(dir, {}), [{...server, env:[{name:'TEST_TOKEN', value}]}]);
  assert.deepEqual(await request('list'), saved);
  const fresh = await import('./werk-mcp.mjs?restart');
  const reloaded = await fresh.mcpRequest('werk.mcp.list', {scope:''});
  assert.deepEqual(reloaded, {servers:[{...server, enabled:true, status:'saved', tools:[]}], secrets:[]});
  assert.deepEqual(fresh.acpMcpServers(dir, {}), []);
  const calls = 'initialize\nnotifications/initialized\ntools/list\ntools/list\n';
  assert.equal(readFileSync(trace, 'utf8'), calls);
  const off = await request('toggle', {name:'local', enabled:false});
  assert.equal(off.servers[0].status, 'disabled');
  assert.deepEqual(acpMcpServers(dir, {}), []);
  const edit = await request('save', {previousName:'local', entries:[{...server, name:'renamed'}]});
  assert.equal(edit.servers[0].enabled, false);
  assert.equal(readFileSync(trace, 'utf8'), calls);
  assert.equal((await request('toggle', {name:'renamed', enabled:true})).servers[0].status, 'connected');
  await request('test', {name:'renamed'});
  assert.equal(readFileSync(trace, 'utf8'), calls.repeat(3));
  assert.deepEqual(await request('remove', {name:'renamed'}), {servers:[], secrets:['TEST_KEY']});
});

test('validate whole imports before launching; exact workspace overrides never read repository config', async t => {
  const {dir, file, trace, server} = sandbox(t);
  writeFileSync(join(dir, '.mcp.json'), JSON.stringify({mcpServers:{untrusted:server}}));
  assert.deepEqual(acpMcpServers(dir, {}), []);
  await assert.rejects(request('list', {scope:'relative'}));
  const local = {...server, env:{}};
  for (const bad of [local, {command:'node script'}, {command:'node', args:['--password=' + value]},
    {command:'node', env:{API_KEY:value}}, {url:'http://127.0.0.1:1', headers:{Authorization:'Bearer ' + value}}]) {
    await assert.rejects(request('save', {entries:[local, {name:'bad', ...bad}]}), error => !error.message.includes(value));
  }
  assert.equal(existsSync(file), false);
  assert.equal(existsSync(trace), false);
  await request('save', {entries:[local, {...local, name:'other'}]});
  await assert.rejects(request('save', {previousName:'local', entries:[{...local, name:'other'}]}));
  const scoped = {...local, args:[local.args[0], 'workspace']};
  await request('save', {scope:dir, entries:[scoped]});
  assert.equal((await request('list', {scope:dir})).servers.length, 1);
  assert.deepEqual(acpMcpServers(dir, {}).map(s => s.name), ['local','other']);
  assert.deepEqual(acpMcpServers(dir, {})[0].args, scoped.args);
  assert.deepEqual(acpMcpServers(join(dir, 'child'), {})[0].args, local.args);
  await request('toggle', {scope:dir, name:'local', enabled:false});
  assert.deepEqual(acpMcpServers(dir, {}).map(s => s.name), ['other']);
  await request('remove', {scope:dir, name:'local'});
  assert.deepEqual(acpMcpServers(dir, {})[0].args, local.args);
});

test('loopback streamable HTTP, missing secrets, capability gate and sanitized errors', async t => {
  const {dir, file} = sandbox(t);
  let requests = 0, closed = false, fail = false;
  const http = createServer(async (req, res) => {
    requests++;
    if (req.method === 'DELETE') { closed = true; return res.writeHead(204).end(); }
    if (req.method !== 'POST') return res.writeHead(405).end();
    if (fail || req.headers.authorization !== 'Bearer ' + value) return res.writeHead(403).end(value);
    let body = '';
    for await (const chunk of req) body += chunk;
    const {id, method, params} = JSON.parse(body);
    if (id === undefined) return res.writeHead(202).end();
    const result = method === 'initialize' ? {protocolVersion:params.protocolVersion, capabilities:{tools:{}}, serverInfo:{name:'http', version:'1'}}
      : {tools:[{name:'remote', inputSchema:{type:'object'}}]};
    res.writeHead(200, {'content-type':'application/json', 'mcp-session-id':'fixture'}).end(JSON.stringify({jsonrpc:'2.0', id, result}));
  });
  await new Promise(resolve => http.listen(0, '127.0.0.1', resolve));
  t.after(() => http.close());
  const url = `http://127.0.0.1:${http.address().port}/mcp`;
  const server = {name:'web', url, headers:{Authorization:'Bearer ${PATH}'}};
  const missing = await request('save', {entries:[server]});
  assert.equal(missing.servers[0].status, 'error'); // No fallback to process.env.PATH.
  assert.deepEqual(acpMcpServers(dir, {http:true}), []);
  await request('secret.save', {name:'PATH', value});
  assert.equal(requests, 0);
  const result = await request('test', {name:'web'});
  assert.deepEqual(result.servers[0].tools, [{name:'remote', description:''}]);
  assert.equal(closed, true);
  assert.deepEqual(acpMcpServers(dir, {}), []);
  assert.deepEqual(acpMcpServers(dir, {http:true}), [{name:'web', type:'http', url, headers:[{name:'Authorization', value:'Bearer ' + value}]}]);
  fail = true;
  const error = await request('test', {name:'web'});
  assert.equal(error.servers[0].status, 'error');
  assert.equal((readFileSync(file, 'utf8') + JSON.stringify([result, error])).includes(value), false);
  const removed = await request('secret.remove', {name:'PATH'});
  assert.deepEqual(removed.secrets, []);
  assert.deepEqual(acpMcpServers(dir, {http:true}), []);
});
