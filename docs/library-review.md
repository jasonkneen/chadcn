# Library integration review and remediation

These results cover the local worktree on main at bebe885, including pending
library changes. A clean checkout of that commit alone lacks some sources,
headers, assets and tests used in the packages. All builds disabled application
examples. The Werk application was outside the change set.

## Packaging results

The [CMake targets](../CMakeLists.txt#L52) compile each family and its Qt
meta-object code separately. The full widgets archive reuses those objects
to preserve existing CMake and direct archive consumers. The SDK contains
both forms, which increases the size of the distribution.

| Button-only Release app | Before | After |
| --- | ---: | ---: |
| macOS arm64, complete widgets target | 6,693,016 bytes | 1,341,944 bytes |
| macOS arm64, base target | — | 1,341,928 bytes |
| Qt WebAssembly, complete widgets target | 18,294,246 bytes | 18,261,570 bytes |
| Qt WebAssembly, base target | — | 18,261,570 bytes |

These figures measure the executable or uncompressed wasm module for the
[consumer](../tests/consumer/widgets.cpp), excluding external libraries and
the JavaScript loader. The macOS base consumer has no AgentComposer,
CrmPipeline, Canvas or PromptInput symbols in `nm -C`. The browser module
still includes the Qt runtime. The figures compare worktree snapshots
and include intervening library changes.

## Findings and changes

1. [Tool updates](../src/ai_core.cpp#L88) used to change an existing tool
   to Text on the second default-kind update and append a duplicate on the
   third. Both paths now normalize kind and preserve explicit DynamicTool.
2. [Approval responses](../src/ai_core.cpp#L103) previously accepted replies
   before a request, empty IDs and repeated decisions. They now require a
   nonempty matching ID and ApprovalRequested. Execution belongs to the host.
3. [Token counts](../src/ai_core.cpp#L12) overflowed at INT_MAX plus one.
   Wider accumulation and saturation preserve the int API. Percent returns
   100 before narrowing an over-limit ratio. The original UBSan probe now
   reports INT_MAX for the sum and 100 for 30 million tokens against limit 1.
4. [Archive dependencies](../CMakeLists.txt#L52) previously pulled in unrelated
   meta-objects. The new family targets and compatibility archive are measured
   above. Use the [component table](consuming.md) to select a target.
5. [Scoped styling](../src/widgets.cpp#L208) now resolves the nearest explicit
   shadcn style. The QWidget install overload applies a palette, motion policy
   and optional font size to a subtree. Existing application-wide installation
   remains available. Tests cover two independent roots and a theme replacement.
6. [Composer preferences](../src/agent_composer.cpp#L1236) already defaulted
   to session-only state. Persistence previously shared one group when enabled.
   A host may now supply a workspace-specific key or disable persistence. The
   legacy opt-in property still works.
7. [Canvas keyboard operations](../src/canvas.cpp#L205) now traverse nodes
   and ports in either direction, announce selection, and connect through
   normal validation. The keyboard test covers rejection, retry and undo.
8. [Checkpoints](../src/ai_core.cpp#L120) restore usage along with message
   count. Clear resets usage. These are truncation markers, so edits to
   earlier messages survive restore. Rebuild consumers because the public
   checkpoint record gained a field.
9. [JSX evaluation](../src/jsx.cpp#L42) previously shared one process-wide
   counter. Each parse now owns its budget on the stack, with a thread-local
   pointer restored at scope exit. A regression test overlaps an over-budget
   evaluation with small independent parses.
10. [Consumer CI](../.github/workflows/consumer.yml) adds pull request checks
    for core, MCP, native and wasm builds. [CTest registration](../CMakeLists.txt#L209)
    now requires the listed sources. The previous conditions silently skipped
    widgets and controls and referenced the wrong core test file. The missing
    suites have been added and local compiler warnings resolved.

The [installed package](../cmake/shadcnConfig.cmake.in#L3) also supports
explicit core imports without Qt, and wasm media imports without desktop
Multimedia. The [MCP catalog](../tools/mcp/README.md) reports the family
for each header and uses a separate read-only stdio server.

## Verification and limits

- macOS arm64, AppleClang 21, Qt 6.12.0, C++23 Release. The strict build
  passed with warnings as errors and 35/35 native tests. The ftlc core
  suite passed separately. Each of the 38 installed native public headers
  compiled in isolation. All seven native consumers built and ran after
  relocation. A separate core-only SDK also built and ran.
- Qt 6.12.0 wasm_singlethread and Emscripten 5.0.5 linked all eight consumers.
  Node ran the core consumer. Chrome displayed the same button in the seven
  Qt smoke pages. Those pages instantiate representative components but
  only display the button. Media playback and screen-reader behavior still
  need manual verification.
- The MCP stdio test and offline audit passed. The original live mapping
  audit passed and the diff reported four shadcn commits and six AI SDK
  commits. No pins were advanced. Mapping coverage does not establish
  behavioral parity.
- The new CI workflow has not run on hosted runners. Native Multimedia,
  Windows and Linux were outside this local run. Before publishing, reproduce
  the SDK from a clean versioned revision and test each supported platform.
