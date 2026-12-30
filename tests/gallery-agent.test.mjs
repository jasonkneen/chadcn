import assert from "node:assert/strict";
import { test } from "node:test";
import { AgentSession } from "../examples/wasm/acp.js";
import { galleryAgents, openGalleryAgent } from "../examples/wasm/demo-agent.js";

test("live agents retain their bridge and failed submissions never change to demo sessions", async t => {
  const live = { workspace: "local", agents: [{ id: "live", asksFirst: true }] };
  t.mock.method(globalThis, "fetch", async () => Response.json(live));
  assert.deepEqual(await galleryAgents(), live);
  const open = t.mock.method(AgentSession, "open", async () => { throw new Error("offline"); });
  await assert.rejects(openGalleryAgent("live", () => {}), /offline/);
  assert.equal(open.mock.callCount(), 1);
});

test("disconnected agent streams locally and stops on cancel or close", async t => {
  const fetch = t.mock.method(globalThis, "fetch", async () => { throw new Error("offline"); });
  const { agents: [agent] } = await galleryAgents();
  assert.equal(agent.simulated, true);
  const events = [];
  const session = openGalleryAgent(agent.id, event => events.push(event));
  session.prompt("hello world");
  session.cancel();
  assert.equal(events.at(-1).data.stopReason, "cancelled");
  session.prompt("What is in this folder?");
  await new Promise(resolve => setTimeout(resolve, 150));
  assert.ok(events.some(event => event.type === "update"));
  session.close();
  const count = events.length;
  await new Promise(resolve => setTimeout(resolve, 150));
  assert.equal(events.length, count);
  assert.equal(fetch.mock.callCount(), 1);
});
