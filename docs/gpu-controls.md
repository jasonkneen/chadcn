# Painting a Qt window with Metal

Call `shadcn::gpu::attachControls` once per independent top-level window. It covers existing children, controls added later, and owned Qt widget popups and dialogs. A child added to a layout uses the same renderer as its window. No component registration or change to its input handlers is needed.

## A small window

Build the optional GPU target as described in [Metal and WebGPU](gpu.md). Link the application with `shadcn::gpu`. This sample uses the normal widget constructors.

```cpp
#include <QApplication>
#include <QVBoxLayout>
#include <shadcn/controls.hpp>
#include <shadcn/gpu.hpp>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    shadcn::install(app);
    const bool available = shadcn::gpu::install();
    QWidget window;
    auto* column = new QVBoxLayout(&window);
    column->addWidget(new shadcn::Input(&window));
    column->addWidget(new shadcn::Switch(&window));
    column->addWidget(new shadcn::Slider(0, 100, &window));
    column->addWidget(new shadcn::Button("Save", &window));
    window.resize(360, 240);
#ifdef Q_OS_MACOS
    if (available && !shadcn::gpu::attachControls(window))
        qWarning("Unable to attach Metal controls");
#else
    Q_UNUSED(available)
#endif
    window.show();
    return app.exec();
}
```

Install the adapter on the UI thread before constructing shader widgets. Attach the window before `show()`. The attach call returns false for an unavailable adapter, a child, a graphics proxy, a native dialog or a duplicate attachment. AppKit owns native open and save panels. A `QFileDialog` configured with `DontUseNativeDialog` uses the Qt widget renderer and can attach to Metal. Metal initialization happens on first paint. Query `gpu::controlStatistics(window)` after exposure. If initialization or rendering fails, the surface hides, the widget tree repaints normally and `error` gives the reason.

Call `gpu::setControlsEnabled(window, false)` to suspend the control renderer and `true` to enable it again. The specialized shader surfaces retain their own configuration. Start the gallery with `--painter` to disable both. Rebuild with the exact Qt kit used for the app. The native adapter uses private Widgets and Gui headers, including widget paint redirection, text runs and the Qt RHI. The checked kit was Qt 6.12.0 on Apple silicon.

## What runs where

- Qt owns event handling, layout, focus, accessibility, theme selection and text shaping. A custom paint engine records the usual widget paint commands in local coordinates. It retains unchanged lists and re-records a complete local list on a partial invalidation.
- 3cpp emits instanced rectangles, ellipses, lines and textured quads. Qt supplies outlines and expands strokes. Metal compute generates glyph and vector coverage, holes, gradient fills and path clips into a per-window atlas. Cached glyphs can change color without a new coverage computation.
- A Metal render pass composites the commands in widget stacking order with scrolling, masks and group opacity. Shader and video layers contribute their existing Qt Metal textures. Normal redraws on a stable surface submit on the compositor's command queue. Qt initializes and resizes the target and handles explicit framebuffer exports.
- Animated shader layers, shimmer labels, spinners and pulses share one window frame. Wallpaper and these controls advance about 30 times a second, a canvas with an edge selected does the same. Other canvas markers and the persona follow the display up to about 80. An inactive window drops to 20. When macOS reports that a window is not visible, its motion holds until it is.
- Source images and bitmap glyphs remain images. Application code can still generate its own images on the CPU. Unsupported individual operations, such as tiled pixmaps or certain transformed image clips, can use a software tile. Unsupported composition modes can isolate a widget. Qt screen grabs, printing and offscreen requests can deliberately use their own paint device. System-owned menus, window decorations and foreign native views are outside this widget tree.
- The browser uses WebGPU for the dedicated effects and scene layers. This whole-window adapter targets macOS Metal.

## Reading the counters

The gallery title updates while the app runs. `--gpu-stats` emits JSON for each export and includes statistics from owned windows that rendered. The API returns a snapshot for the selected widget's window. The counters describe the latest submission except for the frame total and last completed GPU duration.

| Counter | Meaning |
| --- | --- |
| `widgets`, `shapes`, `textRuns`, `glyphs`, `paths` | Contributions to the visible frame, including repeated contributions across mask regions |
| `surfaces`, `draws` | Native texture contributions and instanced render draws in the control compositor. Separate scene rendering and final window presentation have their own work |
| `computed`, `dispatches`, `uploads` | New vector tiles, compute passes and source-image uploads this frame |
| `activeBytes`, `atlasBytes` | Visible tile storage and allocated atlas capacity |
| `rasterTiles`, `fallbacks` | Software operations and isolated widget repaints. JSON names the former `raster` |
| `gpuMilliseconds` | Last completed control command duration, excluding UI-thread work and display latency |

## Reproduce the checks

Use an exposed Cocoa desktop. The catalog script needs Pillow and creates new output directories. The optional media target adds the video player. Its decode test needs FFmpeg to generate the fixture. Configure `-DSHADCN_BUILD_MEDIA=ON -DSHADCN_MEDIA_PLATFORM=cocoa` with a matching Qt Multimedia kit.

```sh
MTL_DEBUG_LAYER=1 ctest --test-dir .tmp/gpu -R 'gpu|media' --output-on-failure
python3 tests/gpu_catalog.py .tmp/gpu/shadcn_gallery .tmp/check-ltr
python3 tests/gpu_catalog.py .tmp/gpu/shadcn_gallery .tmp/check-rtl --rtl
.tmp/gpu/shadcn_gpu_benchmark --controls --frames 120 --trials 5 > controls.csv
```

The catalog check exports actual Metal framebuffers and independent QPainter references in both color modes. It checks the component sets, dimensions, nonblank output, menu labels, Metal activity, both fallback counters and per-image RGB error. It writes individual PNGs, JSON lines, logs and `results.json`. The default per-image mean absolute channel error limit is 1.5% of the channel range. Inspect the worst cases even when the check passes. An image comparison can miss a shared layout problem.

The benchmark forces repaints, waits for new frames and never takes screenshots. Run without Metal validation or other heavy work. The form contains 12 rows of input, checkbox, slider, switch and button controls. The text test contains 132 labels. The third test changes and repaints one slider in the same form. [Control timings](gpu-control-benchmarks.md) and [animated surface measurements](gpu-benchmarks.md) cover different workloads.
