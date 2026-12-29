// Client for tools/acp-bridge, which runs Claude Code, Codex and agent on this machine and speaks the
// Agent Client Protocol to them.
async function request(path, body) {
  const response = await fetch(path, body === undefined ? {} : {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  const result = await response.json();
  if (!response.ok) throw new Error(result.error);
  return result;
}

/** { workspace, agents: [{ id, name, asksFirst, problem }] }, or null when the page is served without the bridge. */
export async function listAgents() {
  try {
    return await request("./api/agents");
  } catch {
    return null;
  }
}

export class AgentSession {
  static async open(agent, onEvent) {
    const session = new AgentSession();
    Object.assign(session, await request("./api/sessions", { agent }));
    session.listen(onEvent);
    return session;
  }
  /** Reconnects after a dropped connection, from the event after the last one seen, but not after a refusal. */
  listen(onEvent, seen = 0) {
    if (this.ended) return;  // Closed while a reconnect was scheduled.
    const url = new URL(`./api/sessions/${this.id}/events?after=${seen}`, location.href);
    url.protocol = url.protocol.replace("http", "ws");
    const stream = this.stream = new WebSocket(url);
    let opened = false;
    stream.onopen = () => { opened = true; };
    stream.onmessage = ({ data }) => {
      seen++;
      const event = JSON.parse(data);
      if (event.type === "closed") {
        this.ended = true;
        stream.close();
      }
      onEvent(event);
    };
    stream.onclose = () => {
      if (this.ended) return;
      if (opened) setTimeout(() => this.listen(onEvent, seen), 1000);
      else onEvent({ type: "closed", data: { reason: "The connection to the agent was lost." } });
    };
  }
  post(action, body = {}) {
    return request(`./api/sessions/${this.id}/${action}`, body);
  }
  prompt(text) { return this.post("prompt", { text }); }
  /** Adds a message to the running turn, for agents whose session says it `steers`. False when it was not taken. */
  async steer(text) { return (await this.post("steer", { text })).taken; }
  answer(requestId, optionId) { return this.post("permission", { requestId, optionId }); }
  cancel() { return this.post("cancel"); }
  async setOption(id, value) { return (await this.post("option", { id, value })).configOptions; }
  async readFile(path) { return (await request(`./api/sessions/${this.id}/file?path=${encodeURIComponent(path)}`)).text; }
  close() {
    this.ended = true;
    this.stream.close();
    return this.post("close");
  }
}
