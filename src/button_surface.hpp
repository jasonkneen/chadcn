// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/widgets.hpp>
#include "joined.hpp"
#include "surface_paint.hpp"

namespace shadcn::detail {

inline HardShadow buttonShadow(const Button& button, const SurfaceStyle& surfaces) {
    if (button.variant() == Variant::Ghost || button.variant() == Variant::Link || joinedEdges(button)) return {};
    return button.buttonSize() == ButtonSize::Default || button.buttonSize() == ButtonSize::Lg ? surfaces.sm : surfaces.xs;
}

struct ButtonSurface {
    QRect face;
    HardShadow shadow;
};

inline ButtonSurface buttonSurface(const Button& button, const SurfaceStyle& style, bool pressed, bool keyboard) {
    const auto shadow = buttonShadow(button, style);
    if (!shadow.specified) return {button.rect(), {}};

    // Reserve the resting footprint even while pressed. A deeper keyboard
    // shadow needs space for its complete bottom and right corners.
    auto active = pressed && style.pressed.specified ? style.pressed :
                  keyboard && style.focus.specified ? style.focus : shadow;
    auto reserve = shadow;
    reserve.x = std::max(shadow.x, active.x);
    reserve.y = std::max(shadow.y, active.y);
    auto face = surfaceFace(button.rect(), reserve).toRect();
    if (pressed && style.pressed.specified)
        face.translate(std::max(0, button.width() - face.width() - qRound(active.x)),
                       std::max(0, button.height() - face.height() - qRound(active.y)));
    // surfaceFace caps the inset for small controls.
    active.x = std::min(active.x, double(button.rect().right() - face.right()));
    active.y = std::min(active.y, double(button.rect().bottom() - face.bottom()));
    return {face, active};
}

} // namespace shadcn::detail
