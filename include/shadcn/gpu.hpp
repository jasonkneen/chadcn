// SPDX-License-Identifier: MIT
#pragma once
#include <3cpp/renderer.hpp>
#include <QWidget>
#include <functional>

namespace shadcn::gpu {
enum class Backend { Painter, Metal, WebGPU };
struct Options {
    bool backdrops = true;
    bool personas = true;
    bool canvases = true;
    bool composers = true;
    // Pace Canvas markers and Persona to native Metal presentations. Disable
    // to use only the existing timer cadence on power-constrained devices.
    bool syncToDisplay = true;
};
struct Statistics {
    Backend backend = Backend::Painter;
    quint64 frames = 0;
    qsizetype instances = 0;
    float seconds = 0;  // Shader clock in the submitted frame.
    double gpuMilliseconds = 0;  // Last completed sample when available.
    QString error;
};
/// Call on the GUI thread before constructing controls. Existing widgets keep
/// their renderer. A missing or lost GPU falls back to the original paint event.
[[nodiscard]] bool install(Options options = {});
void uninstall();
[[nodiscard]] Statistics statistics(const QWidget& owner);

#ifdef Q_OS_MACOS
/// Record ordinary widget painting into one Metal surface per top-level window.
/// Call after install() and before show(). Qt continues to own the live widget tree.
struct ControlStatistics {
    Backend backend = Backend::Painter;
    quint64 frames = 0;
    qsizetype widgets = 0;      ///< Visible widgets with drawing commands.
    qsizetype shapes = 0;       ///< Instanced shapes rendered directly by 3cpp.
    qsizetype textRuns = 0;     ///< Text runs shaped by Qt.
    qsizetype glyphs = 0;       ///< Glyph instances rasterized and shaded by Metal.
    qsizetype tiles = 0;        ///< Texture quads for text, paths and images.
    qsizetype paths = 0;        ///< Complex vector paths rasterized by Metal.
    qsizetype rasterTiles = 0;  ///< Individual operations requiring CPU rasterization.
    qsizetype computed = 0;     ///< Newly generated vector masks this frame.
    qsizetype dispatches = 0;   ///< Compute passes filling vector atlas pages.
    qsizetype fallbacks = 0;    ///< Widgets requiring an isolated Qt paint.
    qsizetype surfaces = 0;     ///< Existing native 3cpp textures sampled directly.
    qsizetype draws = 0;
    quint64 atlasBytes = 0;     ///< Allocated bytes for this window's atlas.
    quint64 activeBytes = 0;    ///< Distinct visible texels in bytes.
    double gpuMilliseconds = 0; ///< Latest completed Metal command, if available.
    qsizetype uploads = 0;      ///< New atlas uploads in this frame.
    QString error;
};
[[nodiscard]] bool attachControls(QWidget& window);
/// Pause or resume the control renderer on an attached window. This does not
/// affect independent effect widgets. Also applies to its owned popup windows.
void setControlsEnabled(QWidget& window, bool enabled);
[[nodiscard]] ControlStatistics controlStatistics(const QWidget& window);
/// Synchronous export of the whole widget window after presentation. Reads
/// Metal's color attachment when active, otherwise uses QWidget::grab().
/// Native subviews such as WKWebView are composited separately by macOS.
[[nodiscard]] QImage grabControls(QWidget& window);
#endif

/// Replace a widget's paint event with a 3cpp draw list. Ordinary children keep
/// their Qt input, layout and painting. The owner must implement its CPU fallback.
/// The callback runs on the UI thread with logical coordinates and an empty list.
/// Call owner.update() when both the surface and native content change.
using Draw = std::function<void(cpp3::ui::Frame&)>;
[[nodiscard]] bool attach(QWidget& owner, Draw draw);

/// Redraw just the accelerated surface from the GUI thread, e.g. on a shader
/// timer. On a software widget this schedules the ordinary Qt paint event.
void requestFrame(QWidget& owner);
} // namespace shadcn::gpu
