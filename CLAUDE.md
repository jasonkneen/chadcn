# shadcn-cpp

See [AGENTS.md](AGENTS.md) and [.claude/skills/shadcn-cpp-upstream-sync/SKILL.md](.claude/skills/shadcn-cpp-upstream-sync/SKILL.md).

Quick commands:
- Build & test (`ftlc` pure-C++23 core + Qt6 CMake/Ninja + CTest + audit): `bash tools/build.sh`
- Audit live against `shadcn-ui/ui`, `vercel/ai-elements`, and `vercel/ai`: `python3 tools/sync_upstream.py --audit`
- Diff upstream since pinned SHAs: `python3 tools/sync_upstream.py --diff`
