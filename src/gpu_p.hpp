// SPDX-License-Identifier: MIT
#pragma once
#include "gpu_layer.hpp"
#include <shadcn/gpu.hpp>
#include <QPointer>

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
    detail::gpu::Presented presented;
    std::optional<float> clock;
    bool dirty = true;
    bool pending = false;
    bool active = false;
};
QWidget* makeSurface(Layer& layer);
} // namespace shadcn::gpu
