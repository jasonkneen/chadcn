// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/core.hpp>
#include <QtMath>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>

namespace shadcn::detail {
inline QColor surfaceColor(Rgba c) {
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}

// Reserve the shadow inside the widget, including while a button is pressed.
// Never let an offset consume the label of a fixed-height control.
inline QSize shadowSpace(const HardShadow& shadow) {
    if (!shadow.specified || shadow.color.a <= 0) return {0, 0};
    return {qCeil(shadow.x), qCeil(shadow.y)};
}
inline QRectF surfaceFace(const QRectF& bounds, const HardShadow& shadow) {
    const auto space = shadowSpace(shadow);
    return bounds.adjusted(0, 0, -std::min(double(space.width()), bounds.width() / 3),
                                 -std::min(double(space.height()), bounds.height() / 3));
}

// Text, caret, scrollbars and adornments must share the painted face.
// Keep either a recessed or a raised shadow, never both. A card-sized
// offset must not consume the content of a fixed-height field.
struct FieldSurface {
    HardShadow shadow, inset;
    QMargins margins;
};
inline FieldSurface fieldSurface(const SurfaceStyle& style) {
    const auto compact = [](HardShadow value) {
        value.x = std::clamp(value.x, 0., 6.);
        value.y = std::clamp(value.y, 0., 6.);
        return value;
    };
    const auto shadow = compact(style.input);
    const auto inset = shadow.specified ? HardShadow{} : compact(style.inset);
    const auto start = shadowSpace(inset);
    const auto end = shadowSpace(shadow);
    return {shadow, inset, {start.width(), start.height(), end.width(), end.height()}};
}

// Paint within the widget's bounds. A hard shadow is an offset silhouette,
// not an extra outline; subtract the face so translucent fills stay clean.
inline QPainterPath surfacePath(const QRectF& bounds, double radius) {
    QPainterPath path;
    if (bounds.isEmpty()) return path;
    if (radius <= 0) path.addRect(bounds);
    else path.addRoundedRect(bounds, radius, radius);
    return path;
}
inline void paintShadow(QPainter& painter, const QRectF& face, double radius,
                        const HardShadow& shadow, bool inset = false) {
    if (!shadow.specified || (shadow.x == 0 && shadow.y == 0) || face.isEmpty()) return;
    const auto path = surfacePath(face, radius);
    const auto offset = path.translated(shadow.x, shadow.y);
    painter.fillPath(inset ? path.subtracted(offset) : offset.subtracted(path), surfaceColor(shadow.color));
}

// `bounds` is the outer edge. A stroke drawn on that edge loses half its
// width to clipping, so paint a ring between two nested shapes instead.
inline void paintSurface(QPainter& painter, const QRectF& bounds, double radius,
                         const QBrush& fill, const QColor& border, double width,
                         const HardShadow& shadow = {}, const HardShadow& inset = {}) {
    if (bounds.isEmpty()) return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, radius > 0);
    radius = std::clamp(radius, 0., std::min(bounds.width(), bounds.height()) / 2);
    const auto outline = surfacePath(bounds, radius);
    // On opaque faces the overlapping part is covered. Painting an intact
    // silhouette avoids a hairline of background at antialiased corners.
    const bool opaque = fill.isOpaque() && painter.opacity() == 1.;
    if (shadow.specified && (shadow.x != 0 || shadow.y != 0) && opaque)
        painter.fillPath(outline.translated(shadow.x, shadow.y), surfaceColor(shadow.color));
    else
        paintShadow(painter, bounds, radius, shadow);
    const double edge = border.alpha() ? std::max(0., width) : 0.;
    const auto inner = bounds.adjusted(edge, edge, -edge, -edge);
    const auto innerRadius = std::max(0., radius - edge);
    // A fill and a ring antialiased against the same outside edge leave
    // a sliver of fill between two identical border and shadow colours.
    const bool solid = opaque && edge > 0 && border.alpha() == 255;
    if (solid) {
        painter.fillPath(outline, border);
        painter.fillPath(surfacePath(inner, innerRadius), fill);
    } else if (fill.style() != Qt::NoBrush) {
        painter.fillPath(outline, fill);
    }
    paintShadow(painter, inner, innerRadius, inset, true);
    if (edge > 0 && !solid) {
        auto ring = outline;
        ring.setFillRule(Qt::OddEvenFill);
        ring.addPath(surfacePath(inner, innerRadius));
        painter.fillPath(ring, border);
    }
    painter.restore();
}
} // namespace shadcn::detail
