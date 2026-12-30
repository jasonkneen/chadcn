// SPDX-License-Identifier: MIT
// Browser gallery only. Demo sessions cannot access the bridge or user files.
import { AgentSession, listAgents } from "./acp.js";

const demo = { id: "chadcn-demo", name: "Simulated agent", asksFirst: true, simulated: true };
let serial = 0;

export async function galleryAgents() {
  const result = await listAgents();
  const available = result?.agents?.filter(a => a.id && !a.problem) ?? [];
  if (available.some(a => a.asksFirst)) return result;
  // Studio accepts only agents that ask before using tools.
  return { workspace: result?.workspace || "Browser demo", agents: [...available, demo] };
}

function example(text) {
  if (/multiplication|times table/i.test(text))
    return '#include <cstdio>\nint main() {\n    for (int i = 1; i <= 12; ++i)\n        std::printf("7 x %d = %d\\n", i, 7 * i);\n}';
  if (/hello world/i.test(text)) return '#include <cstdio>\nint main() { std::puts("Hello, world!"); }';
  const color = /blue/i.test(text) ? "#3478e4" : /green/i.test(text) ? "#15996a" : "#f44d20";
  const graphic = /clock/i.test(text)
    ? '<time></time><script>const tick=()=>document.querySelector("time").textContent=new Date().toLocaleTimeString();tick();setInterval(tick,1000)</script>'
    : /counter|button/i.test(text)
      ? '<button onclick="this.textContent=Number(this.textContent)+1" style="font:inherit;color:inherit;background:none;border:1px solid;padding:16px 48px;border-radius:16px">0</button>'
      : '<svg viewBox="0 0 400 180"><path d="M0 90 Q50 -45 100 90 T200 90 T300 90 T400 90" stroke="currentColor" fill="none" stroke-width="6" stroke-dasharray="14 6"><animate attributeName="stroke-dashoffset" from="20" to="0" dur=".6s" repeatCount="indefinite"/></path></svg>';
  return `#include <cstdio>
int main() {
    std::puts(R"HTML(<!doctype html>
<style>body{margin:0;display:grid;place-items:center;height:100vh;background:#191917;color:${color};font:600 42px system-ui}svg{width:90%}</style>
${graphic})HTML");
}`;
}

function reply(text) {
  const studio = text.indexOf("\n\nThe editor currently holds:");
  const task = studio < 0 ? text : text.slice(0, studio).split("Request: ").pop();
  if (studio < 0 && /folder|workspace/i.test(task))
    return "This is a simulated workspace. No local files were read.\n\n| Example file | Purpose |\n| --- | --- |\n| main.cpp | Entry point |\n| README.md | Build instructions |";
  if (studio < 0 && !/clock|multiplication|counter|button|hello world|wave|code/i.test(task))
    return "This is a local simulation. I can show a sample workspace, write a multiplication table, or demonstrate an animated wave. Try asking for a clock or a counter.";
  return "Here’s a sample program from the local simulation.\n\n```cpp\n" + example(task) + "\n```";
}

export function openGalleryAgent(agent, emit, ...args) {
  if (agent !== demo.id) return AgentSession.open(agent, emit, ...args);
  let timer;
  const turn = (state, stopReason) => emit({ type: "turn", data: { state, stopReason } });
  return {
    id: "demo-" + ++serial, agent: demo.name, workspace: "Browser demo", asksFirst: true,
    prompt(text) {
      if (timer) throw new Error("Demo reply already streaming.");
      let rest = reply(text);
      turn("started");
      timer = setInterval(() => {
        const chunk = rest.slice(0, 24);
        rest = rest.slice(chunk.length);
        emit({ type: "update", data: { sessionUpdate: "agent_message_chunk", content: { type: "text", text: chunk } } });
        if (!rest) {
          clearInterval(timer);
          timer = undefined;
          turn("completed", "end_turn");
        }
      }, 55);
      return {};
    },
    cancel() {
      if (timer) {
        clearInterval(timer);
        timer = undefined;
        turn("completed", "cancelled");
      }
      return {};
    },
    close() { clearInterval(timer); timer = undefined; return {}; },
  };
}
