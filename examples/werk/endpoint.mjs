// SPDX-License-Identifier: MIT
// Text-only OpenAI-compatible chat. The bridge supplies emit() for either transport.
import { randomUUID } from 'node:crypto';
import { WerkLoop } from './werk-loop.mjs';

function validId(id) {
  return typeof id === 'string' && id.length > 0 && id.length <= 200 &&
    id === id.trim() && !/[\x00-\x1f\x7f]/.test(id);
}

async function* chunks(response) {
  let size = 0;
  const decoder = new TextDecoderStream('utf-8', {fatal:true});
  for await (const text of response.body.pipeThrough(decoder)) {
    size += text.length;
    if (size > 8_000_000) throw new Error('Response too large.');
    yield text;
  }
}

async function json(response) {
  let text = '';
  for await (const chunk of chunks(response)) text += chunk;
  return JSON.parse(text);
}

// SSE records, UTF-8 characters and even CRLF pairs can span network reads.
async function* records(response) {
  let pending = '';
  for await (const text of chunks(response)) {
    const frames = (pending + text).split(/\r?\n\r?\n/);
    pending = frames.pop();
    yield* frames;
  }
  if (pending) yield pending;
}

async function* completions(response) {
  if (!/^text\/event-stream\b/i.test(response.headers.get('content-type'))) {
    yield await json(response);
    return;
  }
  for await (const record of records(response)) {
    const data = record.split(/\r?\n/).filter(line => line.startsWith('data:'))
      .map(line => line.slice(5)).join('\n').trim();
    if (data === '[DONE]') return;
    if (data) yield JSON.parse(data);
  }
  throw new Error('Incomplete chat stream.');
}

export class EndpointSession {
  constructor(agent, onClosed) {
    this.id = randomUUID();
    this.agent = agent;
    this.onClosed = onClosed;
    this.dead = false;
    this.running = false;
    this.controller = new AbortController();
    this.loop = new WerkLoop(this.id, 'openai-compatible', event => {
      if (event.type === 'assistant.delta')
        this.emit('update', {sessionUpdate:'agent_message_chunk', content:{type:'text', text:event.text}});
    });
  }

  async #request(payload, read, turnSignal) {
    const {endpoint, apiKeyEnv} = this.agent;
    const headers = {Accept: payload ? 'text/event-stream, application/json' : 'application/json'};
    if (payload) headers['Content-Type'] = 'application/json';
    if (apiKeyEnv) {
      const key = process.env[apiKeyEnv];
      if (!key?.trim()) throw new Error('The configured endpoint API key is missing.');
      headers.Authorization = `Bearer ${key}`;
    }
    const signal = AbortSignal.any([this.controller.signal, AbortSignal.timeout(payload ? 180_000 : 15_000),
      ...(turnSignal ? [turnSignal] : [])]);
    let response;
    try {
      response = await fetch(endpoint + (payload ? '/chat/completions' : '/models'), {
        method: payload ? 'POST' : 'GET', headers, signal, redirect:'manual',
        body: payload ? JSON.stringify(payload) : undefined,
      });
      if (response.ok) {
        const result = await read(response, signal);
        signal.throwIfAborted();
        return result;
      }
      await response.body?.cancel();
    } catch {
      // Fetch and JSON errors can quote headers, URLs or response bodies.
      if (signal.reason?.name === 'TimeoutError') throw new Error('The endpoint request timed out.');
      throw new Error(response ? 'Invalid or incomplete endpoint response.' : 'Could not reach the endpoint.');
    }
    // Some chat servers don't implement the optional catalog. Don't hide auth or redirect failures.
    if (!payload && this.agent.modelId && [404, 405, 501].includes(response.status)) return [];
    throw new Error(`The endpoint returned HTTP ${response.status}.`);
  }

  get options() {
    return [{id:'model', category:'model', type:'select', name:'Model', currentValue:this.model,
      options:[...this.models].map(value => ({value, name:value, capabilities:{tools:false}}))}];
  }

  async start() {
    if (this.dead) throw new Error(this.dead);
    const ids = await this.#request(null, async response => {
      const catalog = await json(response);
      if (catalog?.error || !Array.isArray(catalog?.data)) throw new Error('Invalid catalog.');
      return catalog.data.map(entry => entry?.id).filter(validId);
    });
    if (!ids.length && validId(this.agent.modelId)) ids.push(this.agent.modelId);
    if (!ids.length) throw new Error('The endpoint listed no models. Configure a model ID.');
    this.models = new Set(ids);
    this.model = ids[0];
    return {id:this.id, agent:this.agent.name, kind:'openai', steers:false, workspace:'', configOptions:this.options};
  }

  #ready() {
    if (this.dead) throw new Error(this.dead);
    if (this.running) throw new Error('The agent is still working on the last message.');
    if (!this.model) throw new Error('Start the endpoint session first.');
  }

  async setOption(configId, value) {
    this.#ready();
    if (configId !== 'model' || !validId(value)) throw new Error('Expected a valid model ID.');
    this.models.add(value); // Werk also allows manually entered IDs.
    this.model = value;
    return {configOptions:this.options};
  }

  async prompt(text) {
    this.#ready();
    if (typeof text !== 'string' || !text.trim()) throw new Error('Expected a text prompt.');
    this.running = true;
    this.controller = new AbortController();
    this.emit('turn', {state:'started'});
    try {
      const result = await this.loop.run(text, this.model, (prompt, push, signal) => this.#complete(prompt, push, signal));
      if (!this.dead) this.emit('turn', {state:'ended', files:[], ...result});
    } catch (error) {
      if (this.dead) return;
      if (this.controller.signal.aborted) this.emit('turn', {state:'ended', stopReason:'cancelled', files:[]});
      else this.emit('turn', {state:'failed', message:error.message});
    } finally {
      this.running = false;
    }
  }

  async #complete(prompt, push, turnSignal) {
    // Werk owns history, including the system prompt and environment context.
    const messages = prompt.map(({role, content}) => {
      if (!['user','assistant','system'].includes(role)) throw new Error('Expected a text-only turn.');
      if (typeof content === 'string') return {role, content};
      if (!content.every(part => part.type === 'text')) throw new Error('Expected a text-only message.');
      return {role, content:content.map(part => part.text).join('\n\n')};
    });
    const payload = {model:this.model, messages, stream:true};
    let received = false, stopReason = 'end_turn', usage;
    await this.#request(payload, async (response, signal) => {
        for await (const reply of completions(response)) {
          signal.throwIfAborted();
          if (reply?.error || !Array.isArray(reply?.choices)) throw new Error('Invalid completion.');
          if (reply.usage && typeof reply.usage === 'object') usage=reply.usage;
          if (!reply.choices.length && reply.usage) continue;
          const choice = reply.choices[0];
          const part = choice?.delta ?? choice?.message;
          if (!part || part.tool_calls || part.function_call || (part.role && part.role !== 'assistant') ||
              (part.content != null && typeof part.content !== 'string')) throw new Error('Expected text.');
          if (part.content) {
            received = true;
            push(part.content);
          }
          if (choice.finish_reason) {
            if (choice.finish_reason === 'length') stopReason = 'max_tokens';
            // Some servers send a usage-only chunk before the [DONE] marker.
          }
        }
        if (!received) throw new Error('Empty completion.');
    }, turnSignal);
    return {stopReason, ...(usage && {usage})};
  }

  answer() { throw new Error('Endpoint sessions do not request permissions.'); }
  async steer() { throw new Error('Endpoint sessions do not support steering.'); }
  cancel() { this.loop.cancel(); this.controller.abort(); }

  stop() {
    if (this.dead) return;
    this.dead = 'Endpoint session closed.';
    clearTimeout(this.idle);
    this.cancel();
    this.loop.dispose();
    this.emit('closed', {reason:this.dead});
    this.onClosed(this.id);
  }
}
