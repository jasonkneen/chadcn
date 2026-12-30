# chadcn Agent Guidelines

The product is **chadcn** by Jason Kneen. Use [jasonkneen/chadcn](https://github.com/jasonkneen/chadcn) for the repository link. Keep the public namespace, header paths, CMake package and MCP tool names compatible with `shadcn`.

This repository ports `shadcn-ui/ui`, `vercel/ai-elements`, and `vercel/ai` (AI SDK UI) into native C++23 and Qt 6 Widgets.

- **Library first:** Read [.agents/skills/chadcn-controls/SKILL.md](.agents/skills/chadcn-controls/SKILL.md) for UI, Werk artifacts, graphs and sketches. Search the public headers and gallery before implementing anything. Compose existing controls, including `shadcn::Canvas` for node graphs. If a genuinely missing control is required and the task allows code changes, contribute it to chadcn with a public API and test, not an app-local imitation. Do not assume a missing artifact helper means a native control is missing.
- **Upstream sync skill:** Read [.agents/skills/chadcn-upstream-sync/SKILL.md](.agents/skills/chadcn-upstream-sync/SKILL.md) before adding, auditing, or patching components.
- **Web gallery** — Read [.agents/skills/chadcn-gallery/SKILL.md](.agents/skills/chadcn-gallery/SKILL.md) for the landing page, WebAssembly, agent demos and static packaging.
- **Native build (`ftlc` + CMake/Ninja + CTest + offline audit):** `bash tools/build.sh`
- **Live upstream audit & diff:** `python3 tools/sync_upstream.py --audit` and `python3 tools/sync_upstream.py --diff`
- **Compiler boundary:** Keep `include/shadcn/core.hpp` and `include/shadcn/ai_core.hpp` pure C++23 (no Qt headers) so `ftlc` (`~/.ftlc/bin/ftlc`) compiles and tests them cleanly.
