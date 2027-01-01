# chadcn Upstream Mapping Reference

## Source Libraries Tracked (`upstream/manifest.json`)

| Key | Repository | Upstream Path | C++23 / Qt6 Target |
| --- | --- | --- | --- |
| `shadcn` | `shadcn-ui/ui` | `apps/v4/registry/bases/radix/ui/*.tsx` | `include/shadcn/{widgets,controls,overlays,navigation,data,feedback,rows,ai,ai_elements_ext}.hpp` |
| `shadcn` | `shadcn-ui/ui` | `apps/v4/content/docs/ai-elements/radix/*.mdx` | `include/shadcn/ai.hpp` |
| `shadcn` | `shadcn-ui/ui` | `apps/v4/content/docs/utils/*.mdx` | `ShimmerLabel` (`ai.hpp`), `ScrollFade` (`ai_elements_ext.hpp`) |
| `ai_elements` | `vercel/ai-elements` | `packages/elements/src/*.tsx` | `include/shadcn/ai.hpp` + `include/shadcn/ai_elements_ext.hpp` |
| `ai_sdk` | `vercel/ai` | `packages/ai/src/ui/{ui-messages,chat,process-ui-message-stream}.ts` | `include/shadcn/ai_core.hpp` + `src/ai_core.cpp` |

## Vernacular & Logic Translation Table

| Web / React / Tailwind / AI SDK | Native C++23 / Qt6 (`chadcn`) |
| --- | --- |
| `cva` variants / sizes | Scoped `enum class` + `setVariant(...)` / `set*Size(...)` |
| Radix slot components (`*Header`, `*Content`, `*Footer`) | Direct child `QLayout`s joined on first use (never clipping wrapper hosts) |
| Tailwind semantic tokens (`bg-card`, `text-muted-foreground`, `border-input`, `ring`) | `shadcn::Role::{Card, MutedForeground, Input, Ring}` via `themeFor(*this)` |
| `dark:` CSS variant | Branch on `themeFor(*this).mode() == ColorMode::Dark` and refresh on `QEvent::StyleChange` / `QEvent::PaletteChange` |
| `focus-visible:ring-3` | `detail::FocusRing(*this)` (internal header `src/focus_ring.hpp`) |
| `motion-reduce:` | Check `style->motion() == MotionPolicy::Reduced` and stop timers / animations |
| `dir="rtl"` | Check `layoutDirection() == Qt::RightToLeft` |
| `onClick` / `onChange` / `onSubmit` callbacks | Qt signals (`clicked`, `openChanged`, `submitted`, etc.) |
| `ChatStatus` (`ready` \| `submitted` \| `streaming` \| `error`) | `shadcn::ai::ChatStatus` |
| `UIMessage` / `UIMessagePart` | `shadcn::ai::UIMessage` / `shadcn::ai::UIMessagePart` / `ChatTranscript` |
| `UIToolInvocation["state"]` (7 states) | `shadcn::ai::ToolUIPartState` -> `ToolCall::setPartState(...)` |
| `aria-label` / `sr-only` live region | `setAccessibleName(...)` / `detail::announce(*this, text)` |
| `role` / `aria-expanded` / `aria-current` | `detail::setAccess(widget, detail::Access::...)` (internal header `src/accessibility.hpp`), set before the text. The `gallery_accessibility` test checks every demo for names, roles and keyboard traps |
| Plain user/code text | Always `Qt::PlainText` on `QLabel` to avoid HTML injection |

## Compiler Boundary: `ftlc` vs Qt6

- **`ftlc` (`~/.ftlc/bin/ftlc`):** Compiles, links, and executes all pure-C++23 non-Qt code (`src/core.cpp`, `src/ai_core.cpp`, `tests/core_ftlc_test.cpp`) with `-std=c++23 -Wall -Wextra`. Do not include Qt headers in `core.hpp` or `ai_core.hpp`.
- **CMake + Ninja + Qt6:** Compiles all Qt Widgets targets (`shadcn_widgets`, `shadcn_gallery`, Qt Test targets). Qt 6.12's `qstdlibdetection.h` requires libc++/libstdc++, so Qt targets build via system Clang + Ninja.
- Always run `bash tools/build.sh` to validate both toolchains together.

## Patch Checklist

- [ ] Read the exact upstream file via `--fetch` before modifying code.
- [ ] Keep all `Q_OBJECT` classes in headers listed in `CMakeLists.txt` (Qt AUTOMOC).
- [ ] Mark every overridden virtual method with `override`.
- [ ] Never `delete` an active child `QLayout`; use `deleteLater()`.
- [ ] Ensure zero warnings under BOTH `ftlc -std=c++23 -Wall -Wextra` and Clang `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wsuggest-override`.
- [ ] Keep `VERSION` untouched unless explicitly requested by the maintainer.
