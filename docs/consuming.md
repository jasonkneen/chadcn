# Consuming chadcn

The [chadcn repository](https://github.com/jasonkneen/chadcn) retains the `shadcn` include paths, CMake package and C++ namespace.

Use CMake 3.25+, Ninja and C++23. From the library root, choose one command.
Each builds static archives, installs headers, licenses and CMake exports, then
builds separate consumers against that prefix. Native checks also run offscreen.
The script prints the install path. No gallery, agent bridge or compiler service runs.

| Command | Install prefix relative to the checkout | Requirements |
| --- | --- | --- |
| `bash tools/build-sdk.sh core` | `.tmp/sdk/core-OFF/install` | C++23 with std::expected |
| `bash tools/build-sdk.sh native` | `.tmp/sdk/native-OFF/install` | Qt 6.8+ Widgets, optional QT_PREFIX |
| `SHADCN_BUILD_MEDIA=ON bash tools/build-sdk.sh wasm` | `.tmp/sdk/wasm-ON/install` | Qt wasm_singlethread, matching host Qt and Emscripten |

For browser builds set EMSDK to the SDK with emsdk_env.sh, QT_WASM_PREFIX to
the target Qt kit and QT_HOST_PATH to the host Qt prefix. Omit SHADCN_BUILD_MEDIA
for widgets only. Native media also requires Qt Multimedia and matching private
development headers at build time. Keep native and wasm prefixes separate.
Distribute the entire install directory with its notices. Match architecture,
compiler ABI, Qt kit and configuration. Rebuild downstream apps after upgrades.

## Choose a component

Request one or more components in find_package and link the corresponding
targets. CMake resolves dependencies. The widget families share C++ objects
with the compatibility archive, but each has independent Qt meta-object code.

| Component | Target | Includes | Depends on |
| --- | --- | --- | --- |
| core | `shadcn::core` | Themes, colors, easing, transcript, usage | C++23 |
| base | `shadcn::base` | Buttons, forms, navigation, rows, overlays, data, icons | core, Qt Widgets |
| canvas | `shadcn::canvas` | CanvasGraph, Canvas, SketchCanvas | base |
| ai | `shadcn::ai` | Chat, PromptInput, feedback, file and diff views, JSX and artifacts | canvas |
| werk | `shadcn::werk` | Editor, tasks, tools and conversation controls | ai |
| collections | `shadcn::collections` | Business, billing, effects, agent controls and workbench | werk |
| widgets | `shadcn::widgets` | Compatibility archive containing all five widget families | core, Qt Widgets |
| media | `shadcn::media` | Optional VideoPlayer | widgets, native Multimedia on desktop |
| gpu | `shadcn::gpu` | Metal widget rendering and Metal/WebGPU shaders | widgets, 3cpp renderer and matching Qt kit |

For a source build, use `add_subdirectory` and link the same targets.
Building only `shadcn_base` compiles the core and base controls. The SDK
builder produces the full set and tests one consumer per target. Prefer
linking family targets together or using the complete widgets archive alone.

## Host application

Configure the host with `-Dshadcn_DIR=/absolute/install/lib/cmake/shadcn`.
A minimal widget host uses the following after project().

```cmake
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
find_package(shadcn CONFIG REQUIRED COMPONENTS base)
qt_add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE shadcn::base)
```

Use `#include <shadcn/widgets.hpp>` for Button or `<shadcn/shadcn.hpp>`
with shadcn::widgets for the complete collection. To style one panel,
call `shadcn::install(panel, shadcn::Theme::neutral(shadcn::ColorMode::Dark),
shadcn::MotionPolicy::Reduced, 16)` on the GUI thread. Controls inherit the
nearest scoped theme and motion policy. Use `shadcn::install(app)` for
application-wide styling. Qt parents own children. See tests/consumer/widgets.cpp for a complete smoke test.
For video request component media and link shadcn::media with <shadcn/media.hpp>.
For Qt-free code use `find_package(shadcn CONFIG REQUIRED COMPONENTS core)`
and link shadcn::core with <shadcn/core.hpp> or <shadcn/ai_core.hpp>.

For a browser app, configure the host with the same Qt toolchain file
(`$QT_WASM_PREFIX/lib/cmake/Qt6/qt.toolchain.cmake`), QT_HOST_PATH and active
Emscripten environment. Deploy the app's generated HTML, JS, wasm, Qt loader
and assets together over HTTP. To try the smoke app, run
`python3 -m http.server 8090 --bind 127.0.0.1 --directory .tmp/sdk/wasm-ON/check-base`
and open http://127.0.0.1:8090/consumer.html. The archive links into a Qt app.
A JavaScript host can embed the resulting page in an iframe. There is no
per-widget DOM or JavaScript ABI.

For WASI guests, <shadcn/artifact.hpp> is header-only. Call
shadcn::artifact::render once to emit markup for a compatible host.
The host supplies compilation and rendering. A WASI guest cannot link Qt Widgets.


Enable `SHADCN_BUILD_GPU=ON` with `SHADCN_3CPP_DIR` pointing to the 3cpp checkout.
Request component `gpu`, link `shadcn::gpu` and call `shadcn::gpu::install()`
from `<shadcn/gpu.hpp>` before constructing controls. On macOS, call
`shadcn::gpu::attachControls(window)` before showing the [widget window](gpu-controls.md).
See [Metal and WebGPU](gpu.md)
for custom shaders, the native gallery and the WebAssembly build.

## Host behavior

- Call `AgentComposer::setLayoutSettingsKey(workspaceId)` to persist card
  visibility and ordering per workspace. The default is session-only. Use
  an empty key to disable saving. Existing hosts that set the dynamic
  rememberComposerLayout property retain their original settings group.
- With Canvas focused, N cycles nodes and P cycles enabled ports. Shift
  reverses either direction. C picks the output, then N, P and C select
  a destination and connect it. Escape cancels. Keyboard connections use
  the same graph validation, rejection signals and undo history as dragging.
- Tab goes from the canvas into the controls inside its nodes and on to the
  next control after it.
- In the browser, Qt keeps accessibility off until a hidden button is pressed.
  Set `QT_WASM_ENABLE_ACCESSIBILITY=1` before creating QApplication to turn it
  on from the start. Qt then keeps Tab inside the canvas in both directions, so
  the page has to take the focus back at either end. `focusNextPrevChild` in
  `examples/gallery/host.cpp` and `leaveGallery` in `examples/wasm/app.js` show
  how. The library completes what Qt 6.12 leaves out for the browser: the names
  of text fields, states, headings, dialogs, menus, and the contents of lists,
  tables and trees. It does so for every widget in the application, and needs
  nothing from the page. A table with more than 2000 cells gives the rows that
  are in view and the number of all of them.
- Transcript checkpoints retain a message count and token counters. Restore
  truncates subsequent messages and restores the counters. It preserves
  edits to earlier messages. Clear resets all counters and the context limit.
  Tool approval requires a nonempty call ID in the ApprovalRequested state in the current step. Static and dynamic tool parts keep separate identities.
- Recompile hosts against the current headers. The checkpoint record layout
  changed, and the static SDK does not promise binary compatibility.

### Reading Canvas cards

The wheel and two-finger scroll move the body of an overflowing native text node.
The pointer can be anywhere on the card. At either limit the board stays still.
Short cards and empty space pan the board. Ctrl or Command plus wheel zooms.
Page Up and Page Down read a selected card. Reading positions are transient per
node and do not change the graph or its undo history. Use CanvasWheelPolicy
and setWheelPolicy to change overflow, background, modified or boundary routing.
Custom widget and painter nodes own their content and input.
