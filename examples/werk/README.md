# Werk · C++ workspace

The standalone app uses the same `shadcn::widgets` controls on desktop and in Qt WebAssembly. The UI does not need the gallery or Electron. Model turns use the original Werk core on the Node host. **ACP connections and prompts are live.** A new install starts with the Werk tour, appearance, provider setup and, when needed, a default model picker. The upstream Apps and Import steps only appear with a catalog or import discovery service; neither is supplied by this local host. Skip provider setup to work locally, or reopen Onboarding from Settings. There are no seeded workspaces or transcripts. Without a connected model, messages remain drafts. No prompt is sent when restoring a thread, importing text or opening a bot. Only use trusted agents and approve operations you intend to run.

## Create or edit a theme

The built-in Brutal themes follow Light, Dark or System. Linen, Sage and Fog use softer shadows and thinner borders. Clay, Iris and Tide add more color. Cobalt and Volt use the strongest accents. **Create theme** preserves both color modes, corner radii, borders and shadows when copying one of these presets.

Open **Settings → Editor → Appearance**. **Create theme** starts with a copy of the selected palette. **Edit theme** updates a user theme or starts a copy of a protected built-in. Preview the colors before saving, or import/export a `theme.css` file.

To request an edit, choose **Settings → Models → Default models → Theme model** (otherwise Werk uses the default model). In **Create theme** or **Edit theme**, describe the change and press **Ask AI**. The selected provider receives the request and current CSS. The result is an undoable draft; only **Create theme** or **Save changes** writes it. Manual editing works without a model.

The desktop folder button opens `~/.n8n-werk/themes` and installs Werk's Example and Catppuccin starters the first time the folder is created. Each theme uses `<folder-name>/theme.css`. Saving an external edit refreshes the picker and the active theme. The web build saves themes in local browser storage and offers the same starters. Desktop and web do not sync automatically.

The native renderer reads Werk color variables in `:root` and `:root[data-color-mode='light']` / `:root[data-color-mode='dark']` blocks. A top-level `color-scheme: dark` or `light` locks a theme to that mode without overwriting your preference. Omitted colors inherit n8n.

Set `--radius`, `--radius-sm`, `--radius-lg`, `--border-width` (controls), `--border-width-thick` (frames), and `--divider-width` (0 hides internal rules) in pixels. Hard shadows use non-negative offsets, zero blur and a color, for example `--shadow-hard-xs: 3px 3px 0 var(--color-shadow);`. Use `-xs` and `-sm` for buttons, `--shadow-hard` for cards, `-lg` for the workspace and `-xl` for dialogs. Text fields, search bars and multiline editors use the same lower-right `--shadow-hard-xs` as compact buttons. Override these together with `--shadow-hard-input` (a zero-blur offset, `none`, or `var(--shadow-hard-inset)` for recessed controls). Field offsets are limited to 6px to leave room for text. Themes with only `--shadow-hard-inset` keep their recessed fields. The editor also recognizes `--shadow-hard-pressed` and `--shadow-hard-focus`. Unsupported variables are reported in the editor; arbitrary web CSS, including images and gradients, is preserved but not rendered by Qt.

## Connect a model

Set `WERK_SOURCE_ROOT` on the host to a trusted checkout of n8n Werk (defaults to the sibling `../werk`) with its workspace dependencies installed (`pnpm install --frozen-lockfile` in that checkout). The integration uses `tsx/esm/api` to load `packages/core/src/index.ts` on the first prompt. It was developed against `2aca1a0a`. Both the desktop and browser bridges use `harnessSessionOptions` and `Session.run` from that checkout. Missing core dependencies produce a visible error, not a silent change of engine.

This is the original turn loop with a limited host, not a copy of the entire upstream desktop. The bridge adds no filesystem or command tools to the loop. A connected ACP agent retains its own tools, approvals, and session history. A text endpoint receives the system and turn context prepared by Werk, with no tools. Memory, background jobs, thread restoration into the loop, and the upstream host's workspace tools are not enabled.

Use Node 22.4+ and install the Claude Code and Codex adapters with `npm ci --prefix tools/acp-bridge --omit=optional`. Direct ACP presets use `gemini --acp`, `opencode acp`, `qwen --acp`, `copilot --acp --stdio` and `goose acp`. Install and sign in to the relevant CLI separately. A detected executable alone doesn’t guarantee compatibility: the installed version must expose models and support the selected permission policy. The native app launches the bridge on private pipes; on the web run the localhost host below.

1. Open **Settings → Models** or **Connect a provider** in chat. Click **Connect** beside the provider and confirm. The host starts a temporary session to read the model catalog and verify the configured permission mode. This sends no prompt.
2. On the provider page, test, refresh, enable/disable models, adjust effort or set a context limit. **+** adds a custom ID; the adapter must accept it. Use the row menu to edit or remove a custom model. Return to **Models → Favorite models → Add model** to pin an enabled model and its preferred effort/window. Set the default for new threads below.
3. Send an explicit prompt from a thread. Each conversation owns its ACP session. Only new messages are sent, not the sample history. A native CLI session runs in the selected workspace. The web host and unscoped native threads use `.tmp/werk/agent-workspace` unless configured with `WERK_ACP_CWD` or `--cwd`. Remote ACP uses the profile’s remote directory. The working directory alone does not restrict tool access. Check the permission picker before sending.

Native agents inherit the launching user's CLI environment and local sign-in. For a separate preview, set `WERK_SETTINGS_DIR` to an INI configuration directory alongside the Werk state overrides below. This scopes appearance settings to the preview while leaving `HOME` and `XDG_CONFIG_HOME` available to the CLI tools.

Connection names, model metadata, favorites and defaults persist in `shadcn-acp-models.json` under Qt's app config directory (override with `WERK_MODEL_SETTINGS`) or localStorage per web origin. Setup completion, workspace metadata, threads and drafts, per-thread model choices, task boards, notes, bot instructions and preferences are saved locally in **plain text** (`workspace-state.json` under Qt app data, override `WERK_STATE_FILE`; browser: localStorage per origin). Saved transcripts are for display, not automatically replayed to a fresh session. Avoid entering credentials or confidential data. Usage shows only reported metrics. The context cap doesn't impose a token budget on the agent. Scheduled automation, remote accounts, live billing, app sync and the MCP marketplace aren't available on this host.

In **Settings → Models → Custom provider** on the desktop, choose one of:

- **ACP CLI**: select a trusted executable and enter one argument per line. Commands are not evaluated by a shell. Use the CLI's sign-in, never pass credentials as arguments.
- **Agents without a mode selector** (including `agent acp`): choose **Agent managed** (`agent-managed` in a profile) or confirm **Use agent settings** after discovery reports no modes. This leaves all tool permissions to the agent, which may run tools without asking. Werk never maps Auto, Read only or another explicit mode to this policy automatically.
- **ACP WebSocket**: enter a `wss://` URL and remote working directory. The server must speak ACP JSON-RPC text frames. This transport does not accept authentication tokens in the URL.
- **OpenAI-compatible**, **Ollama** or **LM Studio**: use a Chat Completions base URL including the API prefix, e.g. `http://127.0.0.1:11434/v1`. Use HTTPS off loopback. A key, if needed, is supplied via a host environment variable (name ending in `_API_KEY` or `_TOKEN`); enter the variable name only. These are text-only conversations, not agents. Specify the model ID if discovery isn’t available.

Save, then confirm Connect. Profiles are stored under `~/.config/shadcn-cpp/werk-profiles.json` (`WERK_ACP_CONFIG` overrides the location). A browser served by the same host can refresh and connect by ID, not register new destinations or commands. Disconnect a provider to expose its Remove profile action on desktop. To supply additional read-only profiles set `WERK_ACP_PROFILES` to an absolute path to a JSON file and refresh Models. Example shape: `[{"id":"local","name":"Local agent","command":"/absolute/path/to/agent","args":["acp"],"mode":"read-only"}]`. The command is a local executable, not shell text. Profiles supplied by `WERK_ACP_PROFILES` are managed in that file. The built-in direct `agent acp` profile is omitted because it does not expose a verifiable mode. No command paths or arguments are accepted from browsers.

### Permissions

On desktop, choose **Default permissions** when connecting, in **Settings → Models → provider**, or next to the model on **New thread**. The selection applies after the provider confirms it. Existing threads follow the provider by default. A selection inside an existing thread applies only to that thread and provider. **Use provider default** removes the override.

Werk checks each change without sending a prompt. While **Checking…** is visible, the draft stays in the editor. A rejected change leaves the saved setting intact. A live session must confirm the saved mode before the next turn. Switching between turns keeps the conversation open. Text endpoints have no agent tools. Browser clients display the host setting and cannot change it.

| Provider | Plan | Accept writes | YOLO |
| --- | --- | --- | --- |
| Claude Code | `plan` | `acceptEdits` | `bypassPermissions` |
| Codex | `read-only` with Plan collaboration | `workspace-write` | `agent-full-access` |
| Qwen Code | `plan` | `auto-edit` | `yolo` |
| Gemini CLI, when advertised | `plan` | `autoEdit` | `yolo` |
| GitHub Copilot | Plan with manual approvals | Agent with manual approvals and Werk edit approval | Agent with Allow All |
| OpenCode | Plan | Build with Werk edit approval | Build with Werk one-time approval |

The provider controls which choices it offers and can restrict them by workspace or account. Qwen can reject changes in untrusted folders. Codex restores default collaboration when leaving Plan. Copilot's Assisted and Autopilot modes and OpenCode's own agents stay separate. Use **Test** on the provider page to refresh the advertised menu. Sign-in is separate from permissions. Run `claude auth status` as the user running Werk to check Claude Code login. Goose requires a configured provider and an ACP version that advertises model choices. The last menu is cached for display. Only live agent responses confirm settings.

**YOLO can allow destructive commands, writes and network access without further prompts.** For Copilot and OpenCode, Werk edit approval handles only new ACP requests explicitly classified as file edits. OpenCode's YOLO accepts one-time requests of any tool kind. Both require an unambiguous `allow_once` option during the active turn. The agent's own rules still apply. Changing the picker never answers a pending prompt or makes a permanent tool grant. Bot preferences alone never authorize actions.

## C++ artifacts in the timeline

Choose **… → Write a C++ artifact** or send `/cpp plot a row of colored badges` with a connected model. A completed `cpp`, `c++`, `cc` or `cxx` Markdown fence becomes an editable card where it appeared, including in an ordinary reply. Each card is a separate single-file C++23 program. Press **Run** (Cmd/Ctrl+Enter in the editor) to compile it with `ftlc` and run its WebAssembly output. Source edits and the last output are stored with the turn. Restoring or importing a thread does not run code.

Print plain text or a single JSX-style tree to stdout for a native preview (`<div><h2>Result</h2><Badge>42</Badge></div>`). The preview uses `shadcn::JsxPreview`, not a browser or JavaScript engine. Supported programs use the FTL standard library or bundled Qt-free shadcn core; no Qt linking, native processes, network or workspace files in the in-memory WASI guest. This is separate from the connected agent's own tools.

The Node host and the browser worker use `examples/wasm/dist/{ftlc.wasm,library.json}`. Generate the compiler with `bash tools/build-wasm.sh` if absent, and `python3 tools/bundle_sources.py` for the library. The native build runs the compiler in a worker thread on the host; the web build copies the compiler assets into its own static output.

### Editable canvases and live widget discovery

`/canvas` asks for an interactive workflow. `/sketch` asks for freehand input. `/shadcn` explicitly supplies the current component catalog and skill. New artifacts can use the following directly:

```cpp
#include <shadcn/artifact.hpp>
int main() {
    using namespace shadcn::artifact;
    render(card("Workflow", "Drag nodes or connect ports",
        canvas(node("start", "Input", 0, 0) + node("finish", "Output", 300, 0)
            + edge("start", "finish")) + sketch()));
}
```

Graph and stroke edits are kept with the artifact. **Add to chat** attaches the selected state as a removable JSON snapshot for the next message, not an automatic send. A sketch uses normalized pen coordinates, not a screenshot. The program from an older response stays unchanged; edit and Run or request a new one to use the new API.

- **No host rebuild for new compositions:** add Qt-free helper headers under `include/shadcn/artifacts/`. The bridge rereads these, `artifact.hpp`, the core sources, public widget declarations and `.agents/skills/shadcn-cpp-controls/SKILL.md` on demand. `WERK_SHADCN_ROOT` selects a trusted source installation, not a chat workspace. The live web host serves the fresh header bundle. Regenerate static distributions with `tools/bundle_sources.py`.
- **Native widget plugins:** run `bash tools/build-werk-widget.sh shadcn::WidgetName include/shadcn/widget_name.hpp src/widget_name.cpp` for a trusted widget. Omit the source for a widget already in the library. The command builds only that module, against the existing native archives and matching Qt. The desktop watches `~/.config/shadcn-cpp/widgets` (`WERK_WIDGET_DIR` override) and updates matching open cards. Use `render(widget("WidgetName", "Label"))` or the corresponding JSX tag. For custom parameters implement a `(const QVariantMap&, const QString&)` constructor. Native modules execute with the app’s permissions. Install only reviewed code; never compile a model response as a plugin. The browser cannot load native libraries.

## Build and launch

Run from the repository root with CMake 3.25+, Ninja, Qt Widgets 6.8+ and a C++23 compiler:

```sh
bash examples/werk/build.sh native
open .tmp/werk/native/werk.app                         # macOS
.tmp/werk/native/werk.app/Contents/MacOS/werk --list   # route IDs
.tmp/werk/native/werk.app/Contents/MacOS/werk --page chat --panel files
.tmp/werk/native/werk.app/Contents/MacOS/werk --page browser
# Linux: .tmp/werk/native/werk    Windows: .tmp/werk/native/werk.exe
```

### GPU rendering

The standalone build enables [3cpp](../../docs/gpu.md) on macOS and WebAssembly when it finds the engine. On macOS, Metal paints the Qt window, including text, paths, panels, newly created widgets and Qt dialogs. macOS handles native file and folder pickers. Qt still handles input, layout and text shaping. The operating system composites embedded WebKit views independently. Open **Settings → Updates → UI renderer** to see the native backend. A running Metal window shows **Metal · 3cpp**.

Keep the engine in the sibling `../3cpp` checkout or pass `SHADCN_3CPP_DIR` to `build.sh`. Werk prefers `renderer/CMakeLists.txt` and also recognizes the renderer's installed `.local/metal-sdk` and `.local/web-sdk` packages. The Mac build needs matching Qt Gui and Widgets private headers. Building 3cpp from source also requires Node, `glslc` and `spirv-cross`. Use `SHADCN_BUILD_GPU=ON` to require the renderer or `OFF` to build without it. The default is `AUTO`. Other desktops keep Qt painting.

```sh
SHADCN_BUILD_GPU=ON SHADCN_3CPP_DIR=/path/to/3cpp bash examples/werk/build.sh native
bin=.tmp/werk/native/werk.app/Contents/MacOS/werk
"$bin" --page updates --gpu-stats --screenshot /tmp/werk-metal.png
"$bin" --page updates --painter --gpu-stats --screenshot /tmp/werk-painter.png

# Mac integration checks with Qt Test, a local fixture agent and a temporary profile
cmake --build .tmp/werk/native --target werk_gpu_test werk_artifact_test werk_terminal_test
.tmp/werk/native/werk_gpu_test
.tmp/werk/native/werk_artifact_test --metal
.tmp/werk/native/werk_terminal_test
```

`--painter` disables acceleration for that launch. `--gpu-stats` reports the current page and window renderer at startup or once per exported PNG. `fallbacks` counts widgets painted in software and `rasterTiles` counts individual software raster operations. `gpuMilliseconds` measures the latest completed GPU command. It excludes CPU layout and presentation latency. Metal exports read the widget framebuffer and omit separate native views.

In the browser, WebGPU accelerates supported layers such as the interactive canvas inside a C++ artifact. Qt paints the surrounding shell. Use `?renderer=painter` to compare, or let Werk fall back automatically when the browser lacks WebGPU.

### Platform integration

On macOS Qt owns the AppKit window. `mac.mm` integrates its titlebar with `WindowBar` and embeds `WKWebView` in the Browser tab, with a non-persistent data store and no app scripting bridge. Its desktop user agent keeps the native WebKit platform and engine tokens and includes the local Safari compatibility version and Werk version. The terminal uses its own web view. Browser and chat panes in a horizontal split keep at least 320 logical pixels each and stack below 720 pixels of available width. Other desktops open external addresses with the system browser. The web build uses a sandboxed iframe; sites can prohibit framing. Use the external-open button in that case. New tabs start blank. Enter an HTTP(S) URL to browse a live site.

For the web build use the same matching Qt `wasm_singlethread` and Emscripten kits as the gallery. Set `QT_WASM_PREFIX`, `QT_HOST_PATH` and `EMSDK` if they are not installed in the local defaults in `build.sh`.

```sh
bash examples/werk/build.sh web
node tools/acp-bridge/server.mjs --werk  # 127.0.0.1:8792; optional --port and --cwd
```

Open [Werk](http://127.0.0.1:8792/), [chat + explorer](http://127.0.0.1:8792/?panel=files#chat), [settings](http://127.0.0.1:8792/#settings), [onboarding](http://127.0.0.1:8792/#onboarding), [browser](http://127.0.0.1:8792/#browser) or [dark mode](http://127.0.0.1:8792/?theme=dark#board). The web entry point is `index.html`, not the Qt example loader. The browser URL fragment and `--page` take the same screen IDs. `--dark`, `--reduced-motion`, `--size 390x844`, `--screenshot path.png` and `--capture-all directory` are desktop preview options.

- **Settings → Editor → Appearance** offers n8n, Graphite, Midnight, OLED Black and eight Brutal presets. Search “Theme” in Cmd/Ctrl+K to switch. Dark-only themes remember your preferred mode. Choices persist per desktop user or browser origin. Preview a theme without saving via `--theme brutal-sage` or `?theme=brutal-linen#settings`.
- Use the search button or Cmd/Ctrl+K for all destinations. Cmd/Ctrl+P opens the workspace file picker. Native file saves modify the selected folder; the browser uses local documents, not the host filesystem. The `+` beside the thread opens a browser, explorer, document or terminal. Right-click tabs to move them into a split.
- Toggle the sidebar or inspector in the window bar. Drag their dividers. The inspector's `…` menu changes its dock and tab orientation. Right-click the workspace rail to show names.
- The phone layout uses Inbox, Workspaces, Bots and More. Its header opens action sheets for panel tools and section navigation.
- `navigation.cpp` lists the screens. `shell.cpp` owns history, panes and session state. `conversation.cpp` covers transcript, composer, approvals, spend and context. `studio.cpp` covers document editing and preview, images, real files, the system terminal launcher and read-only Git status. `panels.cpp` supplies inspectors. `projects.cpp`, `productivity.cpp`, `settings.cpp` and `start.cpp` implement workspace/bot, board/task/memory/scratchpad, preferences and first-run surfaces.

`host.mjs` implements a local subset of Werk’s `/api/health`, `/api/capabilities` and `/api/call` contract (`getProviders`, `testCredential`, `discoverCredentialModels`). The shared C++ store handles metadata and thread selection; live ACP updates use the existing session WebSocket. This is not the multi-user Werk cloud server. A plain static HTTP server can still run the offline UI, not the agent bridge.

After a native build, run `cmake --build .tmp/werk/native --target werk_model_test && .tmp/werk/native/werk_model_test` for the model and composer smoke check. Run `node --test examples/werk/tests/permissions.test.mjs` for provider mapping, refusals, restart, thread isolation and one-time permissions. Both use a local fixture agent and temporary profiles.

This is a UI adaptation, not an official build of n8n Werk. See [NOTICE.md](NOTICE.md).
