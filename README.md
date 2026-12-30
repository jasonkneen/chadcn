<h1 align="center">chadcn</h1>
<p align="center">shadcn/ui components for native C++ applications.</p>
<p align="center">
  <a href="LICENSE"><img alt="MIT licence" src="https://img.shields.io/badge/licence-MIT-84cc16?style=flat-square" /></a>
  <img alt="CMake 3.25 or later" src="https://img.shields.io/badge/CMake-3.25%2B-2563eb?logo=cmake&amp;style=flat-square" />
  <img alt="C++23 and C++26" src="https://img.shields.io/badge/C%2B%2B-23%20%2F%2026-2563eb?logo=cplusplus&amp;style=flat-square" />
  <img alt="Qt 6.8 or later" src="https://img.shields.io/badge/Qt-6.8%2B-41cd52?logo=qt&amp;style=flat-square" />
</p>
<p align="center">
  <img alt="Linux tested" src="https://img.shields.io/badge/Linux-tested-22c55e?logo=linux&amp;style=flat-square" />
  <img alt="Windows verification pending" src="https://img.shields.io/badge/Windows-pending-737373?style=flat-square" />
  <img alt="macOS verification pending" src="https://img.shields.io/badge/macOS-pending-737373?logo=apple&amp;style=flat-square" />
</p>
<p align="center"><a href="docs/consuming.md">Consumer guide</a> · <a href="examples/gallery">Gallery</a> · <a href="include/shadcn">C++ API</a></p>

The design and motion of shadcn, built with native C++ and Qt Widgets. Small APIs, shared themes and ordinary Qt ownership. C++26 where supported, with C++23 fallbacks.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/previews/bento-dark.png" />
    <img src="assets/previews/bento-light.png" alt="Native C++ components in a bento grid: calendar, card, buttons, badges, chart, switches, checkbox, slider, progress and inputs" width="1200" />
  </picture>
</p>

Version **0.1.1**. Linux builds and tests pass with Qt 6.11.2. Windows and macOS verification is pending.

## Build

Install a C++23 compiler, CMake 3.25 or later, Ninja and Qt 6.8 or later with Widgets.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/shadcn_gallery
```

## Use

For an installed CMake package, run `bash tools/build-sdk.sh native` or choose `core` or `wasm`. See the [consumer guide](docs/consuming.md) for toolchains and linking, and the [read-only MCP catalog](tools/mcp/README.md) for agent setup.

```cpp
#include <shadcn/shadcn.hpp>

shadcn::install(app);

auto& button = shadcn::make_child<shadcn::Button>(window, "Continue");
button.setVariant(shadcn::Variant::Outline);
layout.addWidget(&button);
```

Link `shadcn::base` for basic controls or `shadcn::widgets` for the full collection. For embedded panels, `shadcn::install(panel, theme)` leaves application defaults intact. Qt parents own their child widgets. See the [CMake consumer examples](tests/consumer). `shadcn::core` is also available without Qt.

`ListView` and `TreeView` read item data from a Qt model instead of allocating a
widget per row. Use `Qt::DisplayRole` for the title and `RowRole::Description`
for secondary text. Call `showProgress()` when the model provides
`RowRole::Progress` values from 0 to 1. Rows without a numeric progress value
keep that space empty. Selection, scrolling and keyboard navigation remain
part of the view's native selection model.

The optional video player uses Qt Multimedia. Build with `SHADCN_BUILD_MEDIA=ON` and link `shadcn::media`. It requires Qt 6.8.2 or later and the matching Gui and Multimedia private development headers. Rebuild the media library when changing Qt versions.

The optional [3cpp renderer](docs/gpu.md) draws [whole Qt widget windows with Metal](docs/gpu-controls.md) on macOS. The shader layers also support browser WebGPU. Build with `SHADCN_BUILD_GPU=ON`, link `shadcn::gpu`, call `gpu::install()` and use `gpu::attachControls(window)` before showing each Mac window. Try **Glass** on the Motion Effects page to adjust blur and refraction.

## AI Elements, Vercel AI SDK UI & Recent Primitives

This library tracks upstream **`shadcn-ui/ui`** (`7d685c2`), **`vercel/ai-elements`** (`3f8282d`, all 49 source files), and **`vercel/ai`** AI SDK UI (`09efe89`):

- **`<shadcn/ai_core.hpp>`** (pure C++23, zero Qt dependency — compiles with `ftlc`): `ChatStatus`, `MessageRole`, `PartStreamState`, `ToolUIPartState` (all 7 states), `UIMessagePartKind`, `UIMessagePart`, `UIMessage`, `TokenUsage`, `CheckpointRecord`, `ChatTranscript`, `format_tokens`, and `extract_hostname`.
- **`<shadcn/ai.hpp>`**: `ShimmerLabel`, `CodeBlock` family, `Trace` family, and all 21 official shadcn/ui AI Elements patterns (`Reasoning`, `ToolCall`, `ChainOfThought`, `AgentPlan`, `AgentQueue`, `AgentTask`, `Subagent`, `Sources`, `TerminalOutput`, `StackTrace`, `TestResults`, `Confirmation`, `ContextUsage`, `Checkpoint`, `PromptInput`, `ModelSelector`, `SuggestionBar`, `InlineCitation`, `FileTree`, `AssistantMessage`, and `Chat`). `MessageQueue` holds messages typed while the agent works; `Chat::setQueueing(true)` turns it on.
- **`<shadcn/ai_elements_ext.hpp>`**: `ScrollFade`, `Typography`, and all 18 extended `vercel/ai-elements` widgets (`Artifact`, `AudioPlayer`, `Canvas` suite, `Commit`, `EnvironmentVariables`, `GeneratedImage`, `JsxPreview`, `MicSelector`, `VoiceSelector`, `OpenInChat`, `PackageInfo`, `Persona`, `Sandbox`, `SchemaDisplay`, `Snippet`, `SpeechInput`, `Transcription`, and `WebPreview`).

## `ftlc` Build & Upstream Sync

Pure-C++23 targets (`shadcn::core` and `tests/core_ftlc_test.cpp`) compile, link, and run natively with `ftlc` (`~/.ftlc/bin/ftlc`). Qt 6 Widgets targets build via CMake + Ninja + Homebrew Qt 6 (`qstdlibdetection.h` requires libc++/libstdc++). Run everything together with:

```sh
bash tools/build.sh
bash tools/build-wasm.sh                 # build the WASI tools and Qt WebAssembly gallery (SDKs below)
python3 tools/serve-wasm.py              # serve browser demo at http://127.0.0.1:8790/ (no agents)
python3 tools/sync_upstream.py --audit   # live audit against all 3 upstream repos
python3 tools/sync_upstream.py --diff    # inspect upstream changes since pinned SHAs
```

## Agent Composer and Collections

[Agent Composer](http://127.0.0.1:3333/#agent-composer) follows `agent-composer-real`. Click the layers button to show or hide individual cards, the image button to choose references, and **Context** to toggle capabilities. Type `/` in the prompt to attach a skill. Click the model name to choose the mode and model. Drag the effort bar or click the effort label. Use **−** and **+** to change the team size. Drag card headers to rearrange them. **F** or **↻** recenters; **Ctrl/Cmd+Enter** submits.

To use the supplied project's own model, files, history, approvals and proposed changes, run the following with Node 20+ and an existing Qt WebAssembly build:

```sh
node tools/serve-composer.mjs "/path/to/agent-composer-real"
```

Open [the connected workspace](http://127.0.0.1:3333/#agent-composer) or run `./build/shadcn_gallery --page agent-composer` with that server running. The launcher imports the supplied `server.js` directly, serving the Qt build instead of the project's HTML. Browser API requests stay on the gallery origin; desktop uses loopback port 3333. The regular gallery on port 8790 does not include this API. The browser uses a labelled local simulation when the Composer API is unavailable or unconfigured. Simulated runs show example team responses without reading files or running commands. Configure the endpoint and workspace in Settings. Only approve changes and commands you intend to apply to that folder.

[Collections](http://127.0.0.1:8790/#collections) contains native examples based on Chadcn and AffectUI, including [schema editing](http://127.0.0.1:8790/#schema-builder), [prompt templates](http://127.0.0.1:8790/#prompt-library), [agent graph inspection](http://127.0.0.1:8790/#agent-inspector), [billing](http://127.0.0.1:8790/#invoice-credit) and [motion effects](http://127.0.0.1:8790/#motion-effects). See the [Chadcn license](LICENSES/chadcn-MIT.txt).

## Workflow editor

Open [Workflow](http://127.0.0.1:8790/#workflow) or run `./build/shadcn_gallery --page workflow`. The Essential, Iris, Blueprint, Studio and Circuit presets are visual treatments of one editable graph. They don’t change the graph’s data or execute an external workflow.

- Drag between compatible ports, drag a corner to resize, or double-click a header to collapse it. Double-click a wire to add a routing point; drag the point or double-click it to remove it.
- Shift-click nodes or Shift-drag a marquee. Ctrl/Cmd+G groups the selection. Drag the group header to move it, or use the context menu to ungroup. `F` fits the graph and `M` toggles the minimap.
- Include `<shadcn/canvas.hpp>`. Register a `setNodeWidgetFactory` by node kind for interactive Qt controls, or a `setNodePainter` for custom rendering. Store values with `setNodeData` so undo and JSON import can recreate the editor. `exportJson()` saves graph data, not widgets, callbacks, viewport or preset. `importJson()` rejects invalid graphs without changing the current one.

## Shared Qt gallery

The [local landing page](http://127.0.0.1:8790/) lists the live demos. Press `/` to search, or filter by category. Opening a demo loads the Qt WebAssembly runtime. The directory is generated by `tools/bundle_sources.py` from the C++ gallery. Existing links such as `/#workflow` still work.

After `bash tools/build-wasm.sh`, run `python3 tools/package-gallery.py` to create `.tmp/chadcn-site.zip`. Extract it on a static server that serves `.wasm` as `application/wasm`. The archive excludes the local agent servers. Without a compatible agent the browser offers a simulated chat and sample programs. Studio compiles those programs locally. Real connections use the separate local setup below.

Netlify publishes chadcn.dev from `main`. After changing the C++ gallery or compiler, run `bash tools/build-wasm.sh` and `python3 tools/package-gallery.py --prepare-netlify`. Include `deploy/runtime.zip` and updated tracked gallery assets in the same commit. HTML, CSS and JavaScript edits deploy directly. Run `python3 tools/package-gallery.py --netlify` in a clean checkout to preview the production files in `deploy/public`.

To verify the routes with Google Chrome, run these commands from the repository root with the local server running.

```sh
npm install --prefix .tmp/site-test playwright --no-save
NODE_PATH="$PWD/.tmp/site-test/node_modules" node tools/verify-gallery.cjs http://127.0.0.1:8790/
```

Open [Werk](http://127.0.0.1:8790/#werk) on the local server. Search the 113 controls by C++ name or choose one of 29 interactive previews, including [the editor](http://127.0.0.1:8790/#werk-editor), [diffs](http://127.0.0.1:8790/#werk-diff) and [Kanban](http://127.0.0.1:8790/#werk-board). The browser and desktop applications use the same Qt Widgets pages, navigation, search, theme controls and preview factories. Select **C++** to see the source bundled in the app. Open `./build/shadcn_gallery --page werk-panes` for the corresponding desktop view, or pass `--page` followed by any browser link’s fragment. The **Components** page includes the rest of the native widget catalog.

Install matching desktop and `wasm_singlethread` Qt kits and the [Emscripten version required by Qt](https://doc.qt.io/qt-6/wasm.html). The local build uses Qt 6.12.0 and Emscripten 5.0.5. Set `QT_WASM_PREFIX` to the `wasm_singlethread` directory, `QT_HOST_PATH` to the desktop Qt prefix and `EMSDK` to the activated SDK directory. Run `bash tools/build-qt-wasm.sh` after changing C++ widgets or gallery demos. This generates the runtime in `examples/wasm/dist/qt/`; it isn't checked in. The full `tools/build-wasm.sh` also runs this step.

## Agent chat, blocks and the in-browser compiler

The browser demo has a working chat with the Claude Code, Codex and `agent` (run as `agent acp`) installed on this machine, over the [Agent Client Protocol](https://agentclientprotocol.com). It needs Node and a small local server in place of `serve-wasm.py`:

```sh
npm install --prefix tools/acp-bridge --omit=optional
node tools/acp-bridge/server.mjs         # http://127.0.0.1:8790/
./build/shadcn_agent_chat --agent codex --cwd <folder>   # the same chat as a native Qt app
```

Agents use your existing logins and plan. They work in `.tmp/agent-workspace`. Claude Code and Codex start in ask-first mode; `agent acp` has no such mode and runs its tools without asking; pass `--cwd` for another folder, and `--user-settings` to load your own Claude Code plugins, MCP servers and hooks. The server listens on 127.0.0.1 only and refuses requests from other sites.

[C++ Studio](http://127.0.0.1:8790/#studio) uses the `ftlc` WebAssembly compiler in a worker. JavaScript provides browser services, not a second UI. Generated HTML and SVG run in a separate sandboxed frame; desktop Studio shows that output as inert source. Desktop Agent Chat and Studio use Node 24+ over private pipes (`tools/acp-bridge/server.mjs --stdio`); they do not need a running HTTP server. Build the WASI compiler once with `tools/build-wasm.sh` to run samples on either platform.

## Agent skills

Codex and Claude share the [project guidelines](AGENTS.md) and three repository skills.

- [chadcn-controls](.agents/skills/chadcn-controls/SKILL.md) covers widget discovery, SDK integration and artifacts.
- [chadcn-upstream-sync](.agents/skills/chadcn-upstream-sync/SKILL.md) covers upstream changes and native tests.
- [chadcn-gallery](.agents/skills/chadcn-gallery/SKILL.md) covers browser demos, verification and static packaging.

Edit the Markdown under `.agents/skills`. The Claude entries link to those files.

## Origins and licensing

This independent edition builds on [WhiteHades/shadcn-cpp](https://github.com/WhiteHades/shadcn-cpp/tree/5cc52a0edfc27a70c1d4e4b8e5586f21fba4860d). It includes additional controls, an installed SDK, WebAssembly demos and the [Werk widget families](LICENSES/werk-notice.txt). The original [MIT licence](LICENSE) and [third-party notices](LICENSES) are retained.

Adapted from [shadcn/ui](https://github.com/shadcn-ui/ui), with its [licence retained](LICENSES/shadcn-MIT.txt). This is an independent port.

Optional button ripple adapted from [UI Components](https://github.com/starc007/ui-components) by Saurabh Chauhan, with its [MIT notice retained](LICENSES/ui-components-MIT.txt).
