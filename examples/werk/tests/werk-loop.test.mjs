// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import test from 'node:test';
import { WerkLoop, werkCore } from '../werk-loop.mjs';

test('real Werk core owns turns, history, and assistant events across model switches', async t => {
  const core = await werkCore();
  const run = t.mock.method(core.Session.prototype, 'run');
  const events = [];
  const loop = new WerkLoop('fixture', 'test', event => events.push(event));
  t.after(() => loop.dispose());
  const prompts = [];
  const invoke = async (prompt, push) => {
    prompts.push(prompt);
    push('sample'); push(' reply');
    return {stopReason:'end_turn', usage:{inputTokens:4, outputTokens:2}};
  };
  await loop.run('First question', 'one', invoke);
  await loop.run('Follow-up', 'two', invoke);
  assert.equal(run.mock.callCount(), 2);
  assert.deepEqual(prompts.map(p => p.map(part => part.role)), [
    ['system', 'user'], ['system', 'user', 'assistant', 'user'],
  ]);
  assert.equal(prompts[1][2].content.map(c => c.text).join(''), 'sample reply');
  assert.equal(prompts[1].at(-1).content.at(-1).text, 'Follow-up');
  assert.deepEqual(events.filter(e => e.type === 'turn.finished').map(e => e.status), ['completed','completed']);
  assert.equal(events.filter(e => e.type === 'assistant.delta').map(e => e.text).join(''), 'sample replysample reply');
});

test('a tool stays between streamed cards when ACP sends the whole turn in one tick', async t => {
  let transcript = '';
  const loop = new WerkLoop('cards', 'test', event => {
    if (event.type === 'assistant.delta') transcript += event.text;
  });
  t.after(() => loop.dispose());
  await loop.run('Render two cards', 'fixture', async (_prompt, push) => {
    push('First'); push(' card');
    loop.afterText(() => { transcript += ' [tool] '; });
    loop.afterText(() => { transcript += '[result] '; });
    push('Second card');
    return {stopReason:'end_turn'};
  });
  assert.equal(transcript, 'First card [tool] [result] Second card');
});

test('a tool-only ACP response completes once without emitting fabricated assistant text', async t => {
  const loopEvents = [], calls = [];
  const loop = new WerkLoop('no-text', 'acp', event => loopEvents.push(event));
  t.after(() => loop.dispose());
  const invoke = async (prompt, push) => {
    calls.push(prompt);
    if (calls.length > 1) push('Next reply');
    return {stopReason:'end_turn'};
  };
  assert.equal((await loop.run('Inspect permissions','fixture',invoke)).stopReason,'end_turn');
  assert.equal(calls.length,1);
  assert.ok(!loopEvents.some(e=>e.type === 'assistant.delta'));
  await loop.run('Next','fixture',invoke);
  assert.equal(calls.length,2);
  assert.equal(loopEvents.filter(e=>e.type === 'assistant.delta').map(e=>e.text).join(''),'Next reply');
});

test('an immediate cancel on an existing session does not dispatch or fail', async t => {
  const loop = new WerkLoop('fast-cancel', 'acp', () => {});
  t.after(() => loop.dispose());
  const invoke = async (_prompt, push) => {
    push('Done');
    return {stopReason:'end_turn'};
  };
  await loop.run('First','fixture',invoke);
  let sent = false;
  const turn = loop.run('Cancel','fixture',async () => {sent = true;});
  loop.cancel();
  assert.equal((await turn).stopReason,'cancelled');
  assert.equal(sent,false);
  assert.equal((await loop.run('Continue','fixture',invoke)).stopReason,'end_turn');
});

test('cancelled turns display pending tool updates once and release their queue', async t => {
  const loop = new WerkLoop('cancel-cards', 'test', () => {});
  t.after(() => loop.dispose());
  const cards = [];
  await loop.run('Cancel', 'fixture', async (_prompt, push) => {
    push('Pending');
    loop.afterText(() => cards.push('first'));
    loop.cancel();
    return {stopReason:'cancelled'};
  });
  assert.deepEqual(cards, ['first']);
  await loop.run('Continue', 'fixture', async (_prompt, push) => {
    loop.afterText(() => cards.push('second'));
    push('Subsequent turn');
    return {stopReason:'end_turn'};
  });
  assert.deepEqual(cards, ['first','second']);
});
