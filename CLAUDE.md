# chadcn

Follow [AGENTS.md](AGENTS.md). Use the project skills for [controls and integration](.claude/skills/chadcn-controls/SKILL.md), [upstream sync](.claude/skills/chadcn-upstream-sync/SKILL.md) and [web gallery verification](.claude/skills/chadcn-gallery/SKILL.md).

- Build & test (`ftlc` pure-C++23 core + Qt6 CMake/Ninja + CTest + audit): `bash tools/build.sh`
- Audit live against `shadcn-ui/ui`, `vercel/ai-elements`, and `vercel/ai`: `python3 tools/sync_upstream.py --audit`
- Diff upstream since pinned SHAs: `python3 tools/sync_upstream.py --diff`
