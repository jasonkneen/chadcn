// SPDX-License-Identifier: MIT
#pragma once
#include <QWidget>

// Free of renderer headers, so the base controls can use it too.
namespace shadcn::detail::gpu {
using Repaint = bool (*)(QWidget&);
// Installed by the optional Metal adapter.
inline Repaint repaintControl = nullptr;
// Advance a control that animates by itself (shimmer, pulse, spinner). Its
// size and siblings are unchanged, so a composited window can record just this
// control. QWidget::update() would also repaint and upload the CPU backing store.
inline void repaint(QWidget& control) {
    if (!repaintControl || !repaintControl(control)) control.update();
}
} // namespace shadcn::detail::gpu
