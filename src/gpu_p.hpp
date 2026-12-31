// SPDX-License-Identifier: MIT
#pragma once
#include "gpu_layer.hpp"
#include <shadcn/gpu.hpp>
#include <QPointer>
#include <chrono>

namespace shadcn::gpu {
class Layer final : public QObject {
public:
    Layer(QWidget& owner, Draw draw, detail::gpu::Paint foreground, detail::gpu::Presented next);
    bool eventFilter(QObject*, QEvent*) override;
    void begin(const QSize& pixels);
    void rendered(Backend backend);
    void fail(const QString& message);

    QWidget& owner;
    Draw draw;
    cpp3::ui::Frame frame;
    Statistics stats;
    QPointer<QWidget> surface, overlay;
    std::function<void()> schedule;
    // Draw the texture now, outside a Qt paint event. False if Qt must first
    // allocate or resize it.
    std::function<bool()> refresh;
    detail::gpu::Presented presented;
    std::optional<float> clock;
    bool dirty = true;
    bool pending = false;
    bool active = false;
    // Shortest time between composited frames of this layer's own motion.
    std::chrono::milliseconds beat{0};
};
QWidget* makeSurface(Layer& layer);
#ifndef Q_OS_WASM
// Queue a layer with the window compositor. False without one.
bool composeLayer(Layer& layer);
// Queue one self-animating control the same way.
bool composeControl(QWidget& control);
#endif
} // namespace shadcn::gpu
