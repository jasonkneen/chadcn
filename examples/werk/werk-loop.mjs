// SPDX-License-Identifier: MIT
// Host-only: use the same Session and option builder as Werk's thread registry.
// The source location belongs to the host, never to a workspace or browser request.
import { createRequire } from 'node:module';
import { resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = resolve(process.env.WERK_SOURCE_ROOT || fileURLToPath(new URL('../../../werk/', import.meta.url)));
let loaded;
export function werkCore() {
  loaded ??= (async () => {
    try {
      const { tsImport } = createRequire(resolve(root, 'package.json'))('tsx/esm/api');
      const entry = pathToFileURL(resolve(root, 'packages/core/src/index.ts')).href;
      const core = await tsImport(entry, import.meta.url);
      if (typeof core.Session !== 'function' || typeof core.harnessSessionOptions !== 'function')
        throw new Error('Missing Werk core exports');
      return core;
    } catch (cause) {
      throw new Error('Cannot load Werk core. Set WERK_SOURCE_ROOT to a Werk checkout with its pnpm dependencies installed.', {cause});
    }
  })();
  return loaded;
}

// The core never gets local tools. The host negotiates ACP approvals
// separately with the agent. A plain endpoint has no tools.
const unavailable = () => { throw new Error('No filesystem or command access on this transport.'); };
const sandbox = Object.freeze({
  mounts: [], description: 'No local workspace tools.', platform: {os:'none', shell:'none', release:''},
  resolve:unavailable, locate:unavailable, readFile:unavailable, readBytes:unavailable,
  writeFile:unavailable, exec:unavailable, run:unavailable, readDir:unavailable,
  stat:unavailable, readAbsolute:unavailable,
});

function tokens(usage = {}) {
  const input = usage?.inputTokens ?? usage?.prompt_tokens;
  const output = usage?.outputTokens ?? usage?.completion_tokens;
  return {
    inputTokens:{total:input, noCache:input, cacheRead:undefined, cacheWrite:undefined},
    outputTokens:{total:output, text:output, reasoning:undefined},
  };
}

// Supply AI SDK v4 stream parts to the original loop; only its assistant.delta
// events are displayed. This avoids echoing the same stream twice in Qt.
function transportModel(provider, modelId, invoke) {
  return {
    specificationVersion:'v4', provider, modelId, supportedUrls:{},
    async doStream({prompt, abortSignal}) {
      return {stream:new ReadableStream({
        async start(out) {
          const id = 'reply';
          try {
            out.enqueue({type:'stream-start', warnings:[]});
            out.enqueue({type:'text-start', id});
            const result = await invoke(prompt, text => {
              abortSignal?.throwIfAborted();
              out.enqueue({type:'text-delta', id, delta:text});
            }, abortSignal);
            abortSignal?.throwIfAborted();
            out.enqueue({type:'text-end', id});
            const raw = result?.stopReason ?? 'end_turn';
            const unified = raw === 'max_tokens' ? 'length' : raw === 'refusal' ? 'content-filter' : 'stop';
            out.enqueue({type:'finish', finishReason:{unified,raw}, usage:tokens(result?.usage)});
            out.close();
          } catch (error) { out.error(error); }
        },
      })};
    },
  };
}

export class WerkLoop {
  #id;
  #provider;
  #modelId;
  #pending;
  #history = [];
  #closed = false;
  #onEvent;
  #session;

  constructor(id, provider, onEvent) {
    this.#id = id;
    this.#provider = provider;
    this.#onEvent = onEvent;
  }

  // ACP emits tool cards synchronously, while the SDK delivers text through an
  // asynchronous stream. Keep cards at their original position even if the SDK
  // combines two text chunks. Only assistant.delta supplies visible reply text.
  afterText(display) {
    if (this.#closed) return;
    const turn = this.#pending;
    if (!turn || turn.written <= turn.shown) return display();
    turn.cards.push({offset:turn.written, display});
  }

  #forward(event) {
    if (this.#closed) return;
    const turn = this.#pending;
    if (!turn || event.type !== 'assistant.delta') return this.#onEvent(event);
    if (turn.silent) return;
    let text = event.text;
    if (!turn.cards.length) {
      turn.shown += text.length;
      return this.#onEvent(event);
    }
    while (turn.cards.length && turn.cards[0].offset <= turn.shown + text.length) {
      const {offset, display} = turn.cards.shift();
      const count = offset - turn.shown;
      if (count) this.#onEvent({...event, text:text.slice(0, count)});
      turn.shown = offset;
      text = text.slice(count);
      display();
    }
    turn.shown += text.length;
    if (text) this.#onEvent({...event, text});
  }

  async run(text, modelId, invoke) {
    if (this.#closed) throw new Error('The Werk session was closed.');
    if (this.#pending) throw new Error('The agent is still working on the last message.');
    const turn = this.#pending = {controller:new AbortController(), sent:false, written:0, shown:0, cards:[]};
    try {
      const {Session, harnessSessionOptions} = await werkCore();
      if (turn.controller.signal.aborted) return {stopReason:'cancelled'};
      if (!this.#session || this.#modelId !== modelId) {
        this.#session?.dispose();
        this.#modelId = modelId;
        const model = transportModel(this.#provider, modelId, (prompt, push, signal) => {
          const current = this.#pending;
          // A transport may execute an ACP tool. Never replay the request on an SDK retry.
          if (!current || current.sent) throw new Error('The provider turn has already been dispatched.');
          current.sent = true;
          return current.invoke(prompt, push, signal);
        });
        const harness = harnessSessionOptions({model:{model,modelId}, policy:'read-only', memory:false});
        this.#session = new Session({
          ...harness, id:this.#id, history:this.#history, sandbox, tools:{},
          ephemeral:true, watchWorkspace:false, retryBackoffMs:[],
          role:{intro:'You are the assistant in Werk.', howToWork:'Respond directly to the user. No local tools are available through this model.'},
          onEvent:event => this.#forward(event),
        });
      }
      turn.invoke = async (prompt, push, signal) => {
        try {
          const result = await invoke(prompt, chunk => {
            if (typeof chunk !== 'string' || !chunk) return;
            turn.written += chunk.length;
            push(chunk);
          }, signal);
          // ACP can end after a tool or approval with no prose. The core
          // otherwise treats this as an empty model reply and retries it.
          // Keep the status in internal history only. Qt already displays
          // the tool, and ACP receives only the next user message.
          if (this.#provider === 'acp' && !turn.written && result?.stopReason === 'end_turn') {
            turn.silent = true;
            push('[ACP turn ended without a text reply.]');
          }
          turn.response = result;
          return result;
        } catch (error) { turn.error = error; throw error; }
      };
      const result = await this.#session.run(text, turn.controller.signal);
      if (turn.controller.signal.aborted || result.status === 'cancelled') return {stopReason:'cancelled'};
      if (turn.error) throw turn.error;
      if (result.status !== 'completed') throw new Error('The Werk turn did not complete.');
      // Only a successful turn can become input to the next session/model.
      this.#history = [...this.#session.history];
      turn.committed = true;
      return turn.response;
    } finally {
      if (!turn.committed) {
        this.#session?.dispose();
        this.#session = undefined;
      }
      this.#pending = undefined;
      // Aborting the SDK stream can discard queued text. Keep any ACP tool
      // updates that already occurred without carrying them to the next turn.
      if (!this.#closed) for (const {display} of turn.cards) display();
    }
  }
  cancel() { this.#pending?.controller.abort(); }
  dispose() {
    this.#closed = true;
    this.cancel();
    if (!this.#pending) this.#session?.dispose();
    this.#history = [];
  }
}
