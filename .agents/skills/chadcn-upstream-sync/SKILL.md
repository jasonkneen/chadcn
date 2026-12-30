---
name: chadcn-upstream-sync
description: Audit, diff, fetch, and patch chadcn against upstream shadcn-ui/ui, vercel/ai-elements, and vercel/ai (AI SDK UI), mapping React/Tailwind/Radix patterns into native C++23/Qt6 components and compiling pure-C++23 core targets with ftlc. Use when checking for upstream updates, adding or patching components, syncing AI Elements or AI SDK UI types, or verifying upstream parity.
---

# chadcn Upstream Sync & Patch Workflow

## Quick Start

```sh
# 1. Check live parity across shadcn-ui/ui, vercel/ai-elements, and vercel/ai
python3 tools/sync_upstream.py --audit

# 2. See what changed upstream since pinned SHAs
python3 tools/sync_upstream.py --diff

# 3. Build & test (ftlc for pure-C++23 core + CMake/Ninja/Qt6 for widgets)
bash tools/build.sh
```

## Consumer checks

- Use `shadcn_search` and `shadcn_header` or inspect public headers directly. The mapping audit checks symbol and demo names. Compare actual behavior separately. Run `--diff` before advancing pins and only update reviewed upstreams.
- When changing public headers, verify install lists, AUTOMOC inputs and target dependencies. Run `bash tools/build-sdk.sh core` and `bash tools/build-sdk.sh native` to test external consumers. For browser changes also run `bash tools/build-sdk.sh wasm` with matching kits. Use `SHADCN_BUILD_MEDIA=ON` to check the optional media export.
- Check agent discovery with `npm ci --prefix tools/mcp --ignore-scripts` and `npm test --prefix tools/mcp`. See `docs/consuming.md` for host requirements. Keep generated bundles out of SDK checks.

## Patching Workflow

1. **Audit & Diff:** Run `--audit` and `--diff` to locate unmapped or modified upstream files.
2. **Fetch Source:** Pull the exact upstream TSX/TS before writing code:
   ```sh
   python3 tools/sync_upstream.py --fetch shadcn apps/v4/registry/bases/radix/ui/card.tsx
   python3 tools/sync_upstream.py --fetch ai_elements packages/elements/src/canvas.tsx
   python3 tools/sync_upstream.py --fetch ai_sdk packages/ai/src/ui/ui-messages.ts
   ```
3. **Map Logic & Vernacular:** Translate React/Tailwind/Radix/AI-SDK idioms to C++23/Qt6 using [REFERENCE.md](REFERENCE.md).
   - Pure-C++23 protocol types (no Qt) belong in `include/shadcn/ai_core.hpp` + `src/ai_core.cpp`.
   - Core primitives & the 21 official shadcn AI patterns belong in `include/shadcn/ai.hpp`.
   - Extended `vercel/ai-elements`, `ScrollFade`, and `Typography` belong in `include/shadcn/ai_elements_ext.hpp`.
4. **Update Manifest, Gallery & Tests:**
   - Review all upstream changes before running `--update-manifest`, which advances multiple pins in `upstream/manifest.json`.
   - Add or update demos in `examples/gallery/demos.cpp`.
   - Add unit tests in `tests/core_ftlc_test.cpp` (ftlc) and `tests/ai*_test.cpp` (Qt Test).
5. **Verify:** Run `bash tools/build.sh` and `python3 tools/sync_upstream.py --audit`.

## Gallery and protocol checks

Use `chadcn-gallery` for rendered web checks. A successful manifest audit establishes mapping coverage only. For tool stream changes, test repeated IDs across step boundaries, static and dynamic parts, approvals and checkpoint restores. For GPU changes, verify the optional renderer separately using `docs/gpu.md`.

## Reference

See [REFERENCE.md](REFERENCE.md) for the complete vernacular mapping table, `ftlc` vs Qt6 build boundary, theme/accessibility invariants, and patch checklist.
