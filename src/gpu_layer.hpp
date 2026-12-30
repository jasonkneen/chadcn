// SPDX-License-Identifier: MIT
#pragma once
#include <3cpp/renderer.hpp>
#include <QColor>
#include <QPainter>
#include <QWidget>
#include <QElapsedTimer>
#include <QTimer>
#include <functional>
#include <optional>

namespace shadcn::detail::gpu {
using Draw = std::function<void(cpp3::ui::Frame&)>;
using Paint = std::function<void(QPainter&)>;
enum class Kind { Backdrop, Persona, Canvas, Composer, Custom };
using Presented = std::function<void()>;
using Factory = bool (*)(QWidget&, Kind, Draw, Paint, Presented);
// Shared by the separately linked component families. A CPU-only consumer
// never references a symbol from the optional renderer archive.
inline Factory factory = nullptr;
inline bool (*availableLayer)(QWidget&) = nullptr;
inline bool available(QWidget& owner) { return availableLayer && availableLayer(owner); }
using Tick = bool (*)(QWidget&, std::optional<float>);
inline Tick requestFrame = nullptr;
// Only animate the texture. A timestamp by itself leaves the instance list
// intact, e.g. moving markers on a graph whose geometry has not changed.
inline bool tick(QWidget& owner, std::optional<float> seconds = {}) {
    return requestFrame && requestFrame(owner, seconds);
}
inline void add(QWidget& owner, Kind kind, Draw draw, Paint foreground = {}, Presented next = {}) {
    if (factory) factory(owner, kind, std::move(draw), std::move(foreground), std::move(next));
}
// Avoid re-entrant bursts when unrelated controls submit the same window.
// A 120 Hz frame is 8.33 ms. Keep the original timer as a watchdog whenever
// the compositor stops emitting frames or the surface loses its device.
inline bool nextFrame(QTimer& timer, const QElapsedTimer& clock) {
    if (!timer.isActive() || !clock.isValid() || clock.elapsed() < 7) return false;
    timer.start();
    return true;
}
inline cpp3::ui::Color rgba(const QColor& c) {
    return {c.redF(), c.greenF(), c.blueF(), c.alphaF()};
}
inline cpp3::ui::Rect box(const QRectF& r) {
    return {float(r.x()), float(r.y()), float(r.width()), float(r.height())};
}
} // namespace shadcn::detail::gpu
