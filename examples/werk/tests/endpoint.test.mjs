// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { createServer } from 'node:http';
import test from 'node:test';
import { EndpointSession } from '../endpoint.mjs';

const catalog = {data:[{id:'local:1'}, {id:'local:1'}, {id:null}, {id:'second'}]};
const chat = content => ({choices:[{message:{role:'assistant', content}, finish_reason:'stop'}]});
const delta = content => `data: ${JSON.stringify({choices:[{delta:{content}}]})}\r\n\r\n`;

async function fixture(t, replies, profile = {}) {
  const requests = [], events = [], closed = [];
  const server = createServer(async (req, res) => {
    let body = '';
    req.setEncoding('utf8');
    for await (const chunk of req) body += chunk;
    const reply = replies[requests.length];
    requests.push({method:req.method, path:req.url, auth:!!req.headers.authorization,
      body:body ? JSON.parse(body) : null});
    if (typeof reply === 'function') return reply(res);
    res.writeHead(200, {'Content-Type':'application/json'});
    res.end(JSON.stringify(reply));
  });
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const endpoint = `http://127.0.0.1:${server.address().port}/local/v1`;
  const session = new EndpointSession({name:'Local', kind:'openai', endpoint, ...profile}, id => closed.push(id));
  session.emit = (type, data) => events.push({type, data});
  t.after(() => {
    session.stop();
    server.close();
    server.closeAllConnections();
  });
  return {session, requests, events, closed};
}

test('catalog, custom model and JSON/SSE turns share only the session conversation', async t => {
  const {session, requests, events, closed} = await fixture(t, [catalog, chat('Hello'), res => {
    res.writeHead(200, {'Content-Type':'text/event-stream; charset=utf-8'});
    const bytes = Buffer.from(': ping\r\n\r\n' + delta('Café') + delta('!') + 'data: [DONE]\r\n\r\n');
    const split = bytes.indexOf('é') + 1;
    res.write(bytes.subarray(0, split));
    setImmediate(() => res.end(bytes.subarray(split)));
  }]);
  const model = value => ({name:value, value, capabilities:{tools:false}});
  assert.deepEqual(await session.start(), {id:session.id, agent:'Local', kind:'openai', steers:false, workspace:'',
    configOptions:[{id:'model', category:'model', type:'select', name:'Model', currentValue:'local:1',
      options:[model('local:1'), model('second')]}]});
  assert.deepEqual(requests, [{method:'GET', path:'/local/v1/models', auth:false, body:null}]);
  await assert.rejects(session.setOption('mode', 'second'));
  await assert.rejects(session.setOption('model', '  '));
  const {configOptions} = await session.setOption('model', 'custom/id');
  assert.equal(configOptions[0].currentValue, 'custom/id');
  assert.deepEqual(configOptions[0].options.at(-1), model('custom/id'));
  await session.prompt('Hi');
  await session.setOption('model', 'second');
  await session.prompt('Next');
  // The actual Werk loop adds its system prompt and first-turn context.
  const [first, second] = requests.slice(1);
  for (const [request, modelId] of [[first,'custom/id'], [second,'second']]) {
    assert.equal(request.method, 'POST');
    assert.equal(request.path, '/local/v1/chat/completions');
    assert.equal(request.auth, false);
    assert.equal(request.body.model, modelId);
    assert.equal(request.body.stream, true);
    assert.equal(request.body.tools, undefined);
    assert.equal(request.body.messages[0].role, 'system');
    assert.ok(request.body.messages[0].content.length > 0);
    assert.equal(request.body.messages[1].role, 'user');
    assert.match(request.body.messages[1].content, /<context>[\s\S]*<\/context>\s+Hi$/);
  }
  assert.equal(first.body.messages.length, 2);
  assert.deepEqual(second.body.messages.slice(1), [first.body.messages[1],
    {role:'assistant',content:'Hello'}, {role:'user',content:'Next'}]);
  const started = {type:'turn', data:{state:'started'}};
  const ended = {type:'turn', data:{state:'ended', stopReason:'end_turn', files:[]}};
  const chunk = text => ({type:'update', data:{sessionUpdate:'agent_message_chunk', content:{type:'text', text}}});
  // Werk's ToolTextGuard may hold a word until the next token disambiguates it.
  // The UTF-8 text and turn boundaries, not the transport chunk sizes, must survive.
  assert.deepEqual(events.slice(0, 4), [started, chunk('Hello'), ended, started]);
  const reply = events.slice(4, -1);
  for (const event of reply) assert.deepEqual(event, chunk(event.data.content.text));
  assert.equal(reply.map(event => event.data.content.text).join(''), 'Café!');
  assert.deepEqual(events.at(-1), ended);
  session.stop();
  session.stop();
  assert.deepEqual(closed, [session.id]);
  assert.equal(events.at(-1).type, 'closed');
  await assert.rejects(session.prompt('After close'));
});

test('missing catalog permits a manual model but discovery still rejects invalid responses', async t => {
  const {session, requests} = await fixture(t, [res => res.writeHead(404).end(), chat('OK')], {modelId:'manual'});
  assert.equal((await session.start()).configOptions[0].currentValue, 'manual');
  await session.prompt('Test');
  assert.equal(requests[1].body.model, 'manual');
  const bad = await fixture(t, [{data:[{}, {id:''}]}]);
  await assert.rejects(bad.session.start(), /no models/);
});

test('neither discovery nor prompts follow redirects or expose error bodies', async t => {
  const redirect = res => res.writeHead(307, {Location:'/other'}).end('untrusted detail');
  const probe = await fixture(t, [redirect], {modelId:'manual'});
  await assert.rejects(probe.session.start(), {message:'The endpoint returned HTTP 307.'});
  assert.equal(probe.requests.length, 1);
  const {session, requests, events} = await fixture(t, [catalog, redirect,
    res => res.end('untrusted detail'), {error:{message:'untrusted detail'}}, chat('OK')]);
  await session.start();
  for (const text of ['redirect', 'bad JSON', 'API error']) {
    await session.prompt(text);
    assert.equal(events.at(-1).data.state, 'failed');
  }
  assert.equal(requests.length, 4);
  assert.doesNotMatch(JSON.stringify(events), /untrusted detail/);
  await session.prompt('Retry');
  assert.deepEqual(requests.at(-1).body.messages.map(m => m.role), ['system','user']);
  assert.match(requests.at(-1).body.messages[1].content, /<\/context>\s+Retry$/);
});

test('cancel aborts a live stream and discards the partial turn', {timeout:5000}, async t => {
  const {session, events, requests} = await fixture(t, [catalog, res => {
    res.writeHead(200, {'Content-Type':'text/event-stream'});
    // A complete line is unambiguous to Werk. Keep the connection open so
    // the client must actually cancel before the next request can proceed.
    res.write(delta('Partial reply.\n'));
  }, chat('OK')]);
  await session.start();
  const record = session.emit;
  session.emit = (type, data) => {
    record(type, data);
    if (type === 'update' && data.content.text.includes('Partial reply.')) session.cancel();
  };
  const pending = session.prompt('Wait');
  assert.equal(session.running, true);
  await assert.rejects(session.prompt('Overlapping prompt'));
  await pending;
  assert.equal(session.running, false);
  assert.deepEqual(events.at(-1).data, {state:'ended', stopReason:'cancelled', files:[]});
  await session.prompt('Again');
  assert.deepEqual(requests.at(-1).body.messages.map(m => m.role), ['system','user']);
  assert.match(requests.at(-1).body.messages[1].content, /<\/context>\s+Again$/);
  assert.equal(events.at(-1).data.stopReason, 'end_turn');
});
