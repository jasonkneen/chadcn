# Metal and WebGPU with 3cpp

The optional `shadcn::gpu` target renders a [whole Qt widget window through Metal](gpu-controls.md) on macOS. Buttons, editors, text, icons, charts and other custom widgets share one window surface. Dedicated shader layers also run on WebGPU in the browser. Applications that only link `shadcn::widgets` keep the standard Qt drawing path.

## Run the native gallery

Use a checkout of 3cpp containing `renderer/CMakeLists.txt`. The default source directory is the sibling `../3cpp`. Override it when the renderer is in a separate worktree. The Mac build needs Qt with private Gui and Widgets headers, Apple Clang, CMake 3.25+, Ninja, Node, `glslc` and `spirv-cross`. The integration was tested with Qt 6.12.0. Rebuild the SDK when changing the Qt kit.

```sh
export SHADCN_3CPP_DIR=/absolute/path/to/3cpp
cmake -S . -B .tmp/gpu -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=23 \
  -DSHADCN_BUILD_GPU=ON -DSHADCN_BUILD_TESTS=ON -DSHADCN_BUILD_EXAMPLES=ON \
  -DSHADCN_3CPP_DIR="$SHADCN_3CPP_DIR"
cmake --build .tmp/gpu
.tmp/gpu/shadcn_gallery --page workflow --dark
.tmp/gpu/shadcn_gallery --page motion-effects
```

The Mac gallery attaches the Metal control renderer automatically. Open **Components** to choose an individual demo or **Blocks** for a dashboard. The title reports drawing activity and software fallbacks. Capture the Metal window and counters with `.tmp/gpu/shadcn_gallery --page workflow --dark --screenshot workflow.png --gpu-stats`.

Open `.tmp/gpu/3cpp Effects.app` for a standalone preview. Use the Metal switch to compare with QPainter, select a pattern, pause playback or change the theme. The timing label shows the last effect command duration when available. For a clear view of the lens, enable **Grid**, select **Clear**, then move **Refraction** while paused. **Frosted** increases blur. **Reset** restores all six settings and the grid. Blur spans 0–12 px, refraction 0–40 px and corner radius 0–64 px. Tint, edge highlight and shadow are percentages.

In the gallery, select **Glass** to see refraction and blur behind native text and buttons. Toggle the theme, **Pause** and **Play**. Try `--component ai-persona`, `--component ai-canvas` and `--page agent-composer`. Add `--painter` to compare the regular Qt drawing path. `--reduced-motion` disables automatic playback.

## Use the installed library

```sh
SHADCN_BUILD_GPU=ON bash tools/build-sdk.sh native
```

Pass the printed prefix to CMake with `-DCMAKE_PREFIX_PATH=...`. For WebAssembly, pass the installed shadcn config directory directly via `-Dshadcn_DIR=<prefix>/lib/cmake/shadcn`. The SDK includes the matching renderer when built from 3cpp source. With a separately installed renderer, supply its package via `3cpp_DIR`.

```cmake
find_package(shadcn CONFIG REQUIRED COMPONENTS gpu)
target_link_libraries(my_app PRIVATE shadcn::gpu)
```

```cpp
#include <QApplication>
#include <shadcn/effects.hpp>
#include <shadcn/gpu.hpp>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    shadcn::install(app);
    if (!shadcn::gpu::install()) qInfo("Using QPainter");
    shadcn::AnimatedBackdrop scene;
    scene.setPattern(shadcn::AnimatedBackdrop::Pattern::Glass);
    auto settings = scene.glassSettings();
    settings.blur = 0;
    settings.refraction = 18;
    settings.grid = true;
    scene.setGlassSettings(settings);
    scene.resize(720, 240);
#ifdef Q_OS_MACOS
    (void)shadcn::gpu::attachControls(scene);
#endif
    scene.show();
    return app.exec();
}
```

Call `install` on the GUI thread. A true return value means the adapter is installed. Actual device initialization happens later. Read `gpu::statistics(widget)` after a paint to inspect the backend, frame count, number of instances, last available GPU time and failure reason. `gpu::install({.composers = false})` disables the specialized composer layer. For a Metal window, `gpu::controlStatistics(window)` reports the control compositor separately. `uninstall()` affects future widgets. Keep the application and each surface on the GUI thread.

The following table describes the specialized layers. Qt produces the remaining widget commands. On a Mac with the window renderer attached, Metal draws those commands too.

| Widget | Dedicated shader layer | Qt responsibilities |
| --- | --- | --- |
| AnimatedBackdrop | Ripple, Beams, Glass, rounded clipping, tint and refraction | Layout, buttons, text, pause and motion policy |
| Persona | Orb, highlights, rim, speaking, thinking and listening effects | State transitions and animation clock |
| Canvas | Grid, group fills, routed solid strokes, gradients, animated markers | Nodes, labels, controls, selection, dashed edges and interaction |
| AgentComposer | Background, links, shadows and separated card bodies | Controls, editors, text, hit regions and overlapping or revealing cards |

On Metal, Canvas and Persona normally request the next animated frame after Qt submits the previous one. They still advance in real elapsed time. Set `gpu::install({.syncToDisplay = false})` to use only the regular Qt timers. The backdrop keeps its 33 ms clock in both modes.

Canvas keeps a flattened path cache and its instance list. Animation updates just the clock when the graph is unchanged and no edge is selected. Qt paints selected edges in front with their precise halo.

## Animated backgrounds

Use `shadcn::AnimatedBackdrop` from `<shadcn/effects.hpp>` with a Metal or WebGPU renderer. The four single-pass patterns are `Aurora`, `LiquidGlass`, `Contour` and `Halftone`. Build with a 3cpp renderer that defines `CPP3_UI_WALLPAPER`. Reinstall the renderer SDK if you use a binary package from before this API.

```cpp
void configureBackground(shadcn::AnimatedBackdrop& scene) {
    auto s = scene.wallpaperSettings();
    s.intensity = .35;
    s.quietCenter = .85;
    s.rate = .6;
    scene.setWallpaperSettings(s);
    scene.setPattern(shadcn::AnimatedBackdrop::Pattern::Contour);
}
```

Unset colors follow the active theme. Set `background`, `first`, `second` and `third` to supply a palette. Increase `quietCenter` toward 1 to keep text legible in the middle. `scale` adjusts feature size, `grain` controls dithering and `radius` rounds the outer corners. LiquidGlass draws a ribbed pattern. Use `Pattern::Glass` and `GlassSettings` for a lens that refracts a scene.

At rate 1 the loop lasts 36 seconds. The shader reads the frame clock, so playback can advance without rebuilding the pattern geometry. Set `scene.setPaused(true)` followed by `scene.setProgress(.25)` for a repeatable quarter-cycle still. Hidden widgets, zero intensity, zero rate and reduced motion stop automatic playback. The Qt software path draws a still gradient. The background editor lives in the separate Rogue checkout at `../rogue/app/backgrounds.cpp`.

## Add a shader to a widget

Give the owner its normal Qt `paintEvent` for software rendering. Attach once after installing the adapter. Ordinary child widgets remain interactive. Supply an opaque background if a transparent element would otherwise expose an arbitrary sibling in the browser.

```cpp
bool addEffect(QWidget& panel) {
    return shadcn::gpu::attach(panel, [&panel](cpp3::ui::Frame& frame) {
        const float w = float(panel.width()), h = float(panel.height());
        frame.setSeconds(float(panel.property("seconds").toDouble()));
        frame.mask({0, 0, w, h}, 16);
        frame.shader({0,0,w,h}, 0, 1, {.08f,.19f,.34f,1}, {.06f,.62f,.8f,1}, {4,.35f});
        frame.glass({w*.2f,h*.15f,w*.6f,h*.7f}, 20, {1,1,1,.2f}, {1,1,1,.7f}, 4, 9);
    });
}
```

Update the property from the application's animation timer and call `shadcn::gpu::requestFrame(panel)` to refresh just the texture. Use `panel.update()` when the rest of the widget changes too. The frame is reset before each callback. Keep the callback valid for the lifetime of the widget and stop any application timer for hidden widgets and reduced motion.

For a custom brush, point `-DCPP3_UI_SHADER=/absolute/path/to/effects.glsl` at a file implementing the following function when building from source. All positive IDs use this function. ID zero is reserved for the built-in ribbon background. The renderer translates the same GLSL to Metal and WGSL at build time. Change the parameters or clock at runtime.

```glsl
vec4 cpp3Effect(int id, vec2 uv, vec2 size, float seconds,
                vec4 fromColor, vec4 toColor, vec4 params, vec4 extra) {
    float wave = sin(6.2831853 * (uv.x * params.x - seconds * params.y));
    return mix(fromColor, toColor, 0.5 + 0.5 * wave);
}
```

## Browser

Use the Qt wasm_singlethread kit and matching Emscripten SDK configured for the regular gallery. The build also needs the emdawnwebgpu port and Cargo with the `wasm32-unknown-unknown` target for the 3cpp shader translator. Serve the gallery over localhost or HTTPS.

```sh
SHADCN_BUILD_GPU=ON bash tools/build-qt-wasm.sh
SHADCN_BUILD_GPU=ON bash tools/build-sdk.sh wasm
node tests/gpu_web.mjs .tmp/qt-web-gpu
```

The test uses `playwright-core` from `SHADCN_3CPP_DIR` and a local Chrome installation. Set `CHROME` for a different executable. It starts a temporary loopback server and provides an offline health response for the Agent Composer example. Set `SHADCN_GPU_CAPTURES` to save native or browser captures.

On macOS each surface is a `QRhiWidget`. Qt owns the device, texture and presentation. For ordinary repaints, 3cpp submits a command buffer on the same Metal queue as Qt’s compositor. Queue ordering keeps the texture ready for compositing while the UI thread continues processing events. Qt handles initialization, resizing, device changes and framebuffer grabs. The reported GPU duration comes from a completed submission and may lag the current frame. The adapter uses the Qt private native handles and marks the texture dirty in the same backing-store pass as foreground changes. It needs a Metal-compatible Qt window. On the web, a separate WebGPU canvas sits under the transparent portion of the Qt window. Geometry follows the widget, including clipping and device pixel ratio. A paint failure, unavailable adapter or lost device restores the original paint events. The browser adapter infers a solid backing color for transparent corners. It cannot sample arbitrary Qt content beneath the canvas.

Glass samples the shapes recorded before the first lens in the same frame. Later lenses share that source. Native text and child controls remain sharp on top. The QPainter fallback uses a tinted approximation of the glass panel. It omits the refractive blur.

## Verify and measure

```sh
MTL_DEBUG_LAYER=1 ctest --test-dir .tmp/gpu --output-on-failure
.tmp/gpu/shadcn_gpu_benchmark --controls --frames 120 --trials 5 > controls.csv
.tmp/gpu/shadcn_gpu_benchmark --live > live.csv
.tmp/gpu/shadcn_gpu_benchmark > redraw.csv
```

Use a visible macOS desktop with validation off for timing runs. Live trials exercise the existing control clocks and drive zoom on the composer. Forced trials request full repaints with motion reduced. Both wait for actual frames and report GUI thread CPU, process CPU, elapsed time, Metal command time when available and completed draws. A completed redraw does not measure photon latency. See the [control measurements](gpu-control-benchmarks.md) and [shader layer measurements](gpu-benchmarks.md).
