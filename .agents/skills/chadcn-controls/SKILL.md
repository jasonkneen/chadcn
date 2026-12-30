---
name: chadcn-controls
description: Find and integrate chadcn controls through MCP, native Qt, compiled CMake packages, Qt WebAssembly or WASI timeline artifacts, including node graphs and sketches.
---

# chadcn controls

The repository is [jasonkneen/chadcn](https://github.com/jasonkneen/chadcn). The public C++ namespace, include paths, CMake package and MCP tool names retain `shadcn`. Run commands in the checkout root.

## Discover the API

With the chadcn MCP server, call `shadcn_search` by type or intent, then `shadcn_header` with the returned file and line. Read platform guards and ownership comments. Call `shadcn_integration` for the host build. Without MCP, search `include/shadcn` directly and read `docs/consuming.md` in the library checkout. Setup is in `tools/mcp/README.md`. Check that the installed package contains the requested component.

## Choose the host

- Qt-free C++23 uses `find_package(shadcn CONFIG REQUIRED COMPONENTS core)` and `shadcn::core`.
- Use the target returned by MCP. Choose `shadcn::base` for basic controls, `shadcn::canvas` for graphs and sketches, `shadcn::ai` for chat and artifacts, `shadcn::werk` for workspace controls, `shadcn::collections` for business and agent blocks, and `shadcn::media` for VideoPlayer. All targets use the shadcn namespace. Qt parents own child widgets. Use `shadcn::install(panel, theme)` for a subtree and `shadcn::install(app)` for global styling.
- Build the SDK with `bash tools/build-sdk.sh native`, `core` or `wasm`. The script prints the prefix for the consuming project. See `tests/consumer` for executable checks. Browser widgets require a Qt WebAssembly host built with the matching toolchain. Keep WASI markup guests separate.

Use chadcn first. Check the live public header catalog and the examples in `examples/gallery` before writing UI. For the complete collection use `<shadcn/shadcn.hpp>` and `shadcn::widgets`. Search by intent: `Canvas` / `CanvasGraph` for a workflow, `SketchCanvas` for freehand input, `CodeEditor` / `FileViewer` for code, `KanbanBoard` for tasks, `SpendChart` for usage, `PromptInput` / `AssistantMessage` / `InlineArtifact` for chat. Use the actual shared control, not an imitation, static picture, or unavailable badge.

## Canvas and rendering

Use `CanvasPreset::Essential`, `Iris`, `Blueprint`, `Studio` or `Circuit` for workflow styling. Pass the corresponding lowercase name to the artifact helper. Changing presentation must preserve graph data. The gallery uses `./build/shadcn_gallery --page workflow` and `gallery.html#workflow` on the web.

GPU rendering is optional. Inspect `docs/gpu.md` and the kit before enabling `SHADCN_BUILD_GPU=ON` and linking `shadcn::gpu`. Verify the active renderer separately from standard widget tests. See `chadcn-gallery` for browser verification.

## WASI artifacts

For a Werk timeline artifact, use a single closed `cpp filename.cpp` fence with a complete C++23 program. Include `<shadcn/artifact.hpp>` and call `shadcn::artifact::render` once. FTL runs the guest in WASI, not as a native Qt binary. The host turns its declarative output into the actual controls. No shell, filesystem writes, Qt linking or handlers in generated artifacts.

```cpp workflow.cpp
#include <shadcn/artifact.hpp>
int main() {
    using namespace shadcn::artifact;
    render(canvas(node("source", "Read", 0, 0, "Input") +
                  node("result", "Summarize", 300, 0, "Output") +
                  edge("source", "result", "text"), 360));
}
```

Use `canvas(children, height, preset)` for editable nodes, edges and pan/zoom. Give every node a unique id. Edges reference those ids. Use `sketch(280)` for a blank freehand drawing surface, not a node graph. Both support explicit capture to chat. They compose inside `card(title, description, children)` and with other controls. Use the available control catalog; the short examples are not an exhaustive list.

Check which tags the consuming host supports before using `widget()`. Native plugin builds require trusted source, a compatible host and built archives. See `tools/build-werk-widget.sh` for its inputs. Never compile native plugins from chat output.

For a missing primitive, follow `chadcn-upstream-sync` and contribute a public control with keyboard, theme and regression coverage when authorized. For artifact-only work, compose the installed controls without editing the checkout.
