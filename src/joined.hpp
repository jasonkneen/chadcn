// SPDX-License-Identifier: MIT
#pragma once

// The shape of a control inside a ButtonGroup, where neighbours share one border and only the
// outer corners stay round. Internal: include this from src/ only.

#include <QPainter>
#include <QWidget>

#include <algorithm>

namespace shadcn::detail {

/// Edges that touch a neighbour. ButtonGroup sets this property on its children.
inline constexpr auto joinedProperty = "shadcnJoined";

inline Qt::Edges joinedEdges(const QWidget& widget) {
    return Qt::Edges::fromInt(widget.property(joinedProperty).toUInt());
}

/// Paints a rounded box over `shape`, which the widget's own edge clips on each joined side.
/// The left and top neighbours draw the shared border.
inline void paintJoined(QPainter& painter, const QWidget& widget, const QRectF& shape, double radius,
                        const QBrush& fill, const QColor& border, double width = 1) {
    const auto joined = joinedEdges(widget);
    const auto bounded = std::min(radius, std::min(shape.width(), shape.height()) / 2);
    const auto past = bounded + width + 1;
    const auto box = shape.adjusted(joined.testFlag(Qt::LeftEdge) ? -past : 0, joined.testFlag(Qt::TopEdge) ? -past : 0,
                                    joined.testFlag(Qt::RightEdge) ? past : 0, joined.testFlag(Qt::BottomEdge) ? past : 0);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    const bool stroke = width > 0 && border.alpha() != 0;
    painter.setPen(stroke ? QPen(border, width, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin) : QPen(Qt::NoPen));
    painter.drawRoundedRect(box, bounded, bounded);
    if (!stroke) return;
    if (joined.testFlag(Qt::RightEdge)) painter.drawLine(QLineF(shape.right(), shape.top(), shape.right(), shape.bottom()));
    if (joined.testFlag(Qt::BottomEdge)) painter.drawLine(QLineF(shape.left(), shape.bottom(), shape.right(), shape.bottom()));
}

} // namespace shadcn::detail
