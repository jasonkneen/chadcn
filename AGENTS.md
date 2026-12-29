# shadcn-cpp Agent Guidelines

This repository ports `shadcn-ui/ui`, `vercel/ai-elements`, and `vercel/ai` (AI SDK UI) into native C++23 and Qt 6 Widgets.

- **Library first:** Read [.agents/skills/shadcn-cpp-controls/SKILL.md](.agents/skills/shadcn-cpp-controls/SKILL.md) for UI, Werk artifacts, graphs and sketches. Search the public headers and gallery before implementing anything. Compose existing controls, including `shadcn::Canvas` for node graphs. If a genuinely missing control is required and the task allows code changes, contribute it to shadcn-cpp with a public API and test, not an app-local imitation. Do not assume a missing artifact helper means a native control is missing.
- **Upstream sync skill:** Read [.agents/skills/shadcn-cpp-upstream-sync/SKILL.md](.agents/skills/shadcn-cpp-upstream-sync/SKILL.md) before adding, auditing, or patching components.
- **Build & verify everything (`ftlc` + CMake/Ninja + CTest + offline audit):** `bash tools/build.sh`
- **Live upstream audit & diff:** `python3 tools/sync_upstream.py --audit` and `python3 tools/sync_upstream.py --diff`
- **Compiler boundary:** Keep `include/shadcn/core.hpp` and `include/shadcn/ai_core.hpp` pure C++23 (no Qt headers) so `ftlc` (`~/.ftlc/bin/ftlc`) compiles and tests them cleanly.
