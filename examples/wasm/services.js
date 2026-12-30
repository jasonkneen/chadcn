import { AgentSession, listAgents } from "./acp.js";
import { compileAndRun } from "./cpp.js";

async function closeQuietly(session) {
  try {
    await session.close();
  } catch { /* The bridge may already be gone during teardown. */ }
}

/** One transport per Qt gallery. An open ticket owns its stream beyond the initial reply. */
export function createServices(deliver, { list = listAgents, open = AgentSession.open, compile = compileAndRun } = {}) {
  const tickets = new Map();
  const sessions = new Map();
  let disposed = false;

  // Compare the request itself: a ticket can be reused after release, even during an await.
  const current = (job) => tickets.get(job.ticket) === job;

  function forget(job) {
    tickets.delete(job.ticket);
    if (!job.session) return;
    sessions.delete(job.session.id);
    for (const [ticket, other] of tickets) {
      if (other.owner === job) tickets.delete(ticket);
    }
  }

  function release(ticket) {
    const job = tickets.get(ticket);
    if (!job) return;
    forget(job);
    if (job.session) void closeQuietly(job.session);
  }

  function dispose() {
    disposed = true;
    for (const ticket of tickets.keys()) release(ticket);
  }

  function send(job, value, isEvent = false) {
    if (!current(job)) return;
    if (isEvent ? value.type === "closed" : !job.session) forget(job);
    try {
      deliver(job.ticket, JSON.stringify(value), isEvent);
    } catch {
      // Qt can be torn down before the last worker or socket callback arrives.
      if (current(job)) release(job.ticket);
    }
  }

  async function dispatch(job, method, args) {
    const string = (key) => {
      if (typeof args[key] !== "string") throw new Error(`Expected a string for ${key}.`);
      return args[key];
    };
    switch (method) {
      case "agents": {
        const result = await list();
        if (!result) throw new Error("The agent bridge is unavailable.");
        return result;
      }
      case "open": {
        // A client may emit while opening. Publish the session before forwarding its events.
        job.pending = [];
        const session = await open(string("agent"), (event) => {
          if (!current(job)) return;
          if (job.pending) job.pending.push(event);
          else send(job, event, true);
        }, args.workspace, args.useMcp === true, args.thread, args.generation);
        if (!current(job)) return closeQuietly(session);
        const { id, agent, asksFirst, kind, mode, permissionModes, workspace, configOptions, steers } = session;
        job.session = session;
        sessions.set(id, job);
        return { id, agent, asksFirst, kind, mode, permissionModes, workspace, configOptions, steers };
      }
      case "compile":
        return compile(string("source"), (stage) => send(job, { type: "stage", data: { stage } }, true));
    }

    const owner = sessions.get(string("id"));
    if (!owner) throw new Error("Unknown or closed agent session.");
    const { session } = owner;
    if (method === "close") {
      forget(owner);
      return session.close();
    }
    job.owner = owner;
    switch (method) {
      case "prompt": return session.prompt(string("text"), args.context);
      case "steer": return { taken: await session.steer(string("text")) };
      case "cancel": return session.cancel();
      case "syncPermissions":
        if (!session.syncPermissions) throw new Error("Permissions are controlled by the desktop host.");
        return session.syncPermissions(string("mode"));
      case "option":
        if (args.value === undefined) throw new Error("Missing option value.");
        return { configOptions: await session.setOption(string("optionId"), args.value) };
      case "permission": return session.answer(string("requestId"), string("optionId"));
      case "file": return { text: await session.readFile(string("path")) };
      default: throw new Error("Unknown service method.");
    }
  }

  async function request(ticket, method, rawJson) {
    if (disposed || !Number.isSafeInteger(ticket) || ticket <= 0 || tickets.has(ticket)) return;
    const job = { ticket };
    tickets.set(ticket, job);
    // Never re-enter Qt on the requesting stack, even for malformed input.
    await Promise.resolve();
    if (!current(job)) return;
    try {
      const args = typeof rawJson === "string" && JSON.parse(rawJson);
      if (!args || typeof args !== "object" || Array.isArray(args)) throw new Error("Expected a JSON object.");
      const result = await dispatch(job, method, args);
      send(job, result ?? {});
      if (job.pending) {
        const pending = job.pending;
        job.pending = null;
        for (const event of pending) send(job, event, true);
      }
    } catch (error) {
      send(job, { error: String(error?.message || error || "Service request failed."),
        ...(error?.code === 'ACP_NO_MODE' && {noPermissionMode:true}),
        ...(error?.permissionModes && {permissionModes:error.permissionModes}) });
    }
  }

  return { request, release, dispose };
}
