// SPDX-License-Identifier: MIT
#include "canvas_paint.hpp"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace shadcn::detail {
namespace {
QPointF outward(CanvasPortSide side, double automatic) {
    switch (side) {
    case CanvasPortSide::Left: return {-1, 0};
    case CanvasPortSide::Right: return {1, 0};
    case CanvasPortSide::Top: return {0, -1};
    case CanvasPortSide::Bottom: return {0, 1};
    case CanvasPortSide::Auto: return {automatic, 0};
    }
    return {automatic, 0};
}

double length(QPointF v) { return std::hypot(v.x(), v.y()); }
QPointF normal(QPointF v) { return {-v.y(), v.x()}; }
QPointF unit(QPointF v) {
    const double n = length(v);
    return n > 0 ? v / n : QPointF{};
}

// Continue through a waypoint along a shared tangent when possible. At a
// reversal, let each stepped leg use its own axis instead of doubling back.
QPointF tangent(QPointF before, QPointF after, QPointF leg, bool stepped) {
    if (!stepped) return unit(unit(before) + unit(after));
    if (before.x() * after.x() > 0) return {std::copysign(1.0, leg.x()), 0};
    if (before.y() * after.y() > 0) return {0, std::copysign(1.0, leg.y())};
    return std::abs(leg.x()) >= std::abs(leg.y()) ? QPointF(std::copysign(1.0, leg.x()), 0)
                                                 : QPointF(0, std::copysign(1.0, leg.y()));
}

// Only generated corners are trimmed, never either editable end of the leg.
void addSteps(QPainterPath& path, const QList<QPointF>& points, bool smooth) {
    for (qsizetype i = 1; i + 1 < points.size(); ++i) {
        const QPointF corner = points[i];
        const QPointF in = points[i - 1] - corner, out = points[i + 1] - corner;
        const double radius = smooth ? std::min({12.0, length(in) * 0.5, length(out) * 0.5}) : 0;
        if (radius > 0) {
            path.lineTo(corner + unit(in) * radius);
            path.quadTo(corner, corner + unit(out) * radius);
        } else {
            path.lineTo(corner);
        }
    }
    path.lineTo(points.last());
}

// Both u and v point out of their respective sockets, not along the flow.
void addLeg(QPainterPath& path, QPointF a, QPointF b, QPointF u, QPointF v, CanvasEdgeRoute route) {
    const QPointF delta = b - a;
    const double exit = QPointF::dotProduct(delta, u), entry = QPointF::dotProduct(-delta, v);
    const bool parallel = u == v || u == -v;
    const bool returning = parallel && (exit < 0 || entry < 0);
    const bool detour = returning && std::abs(QPointF::dotProduct(delta, normal(u))) < 24.0;
    QPointF middle = (a + b) * 0.5;
    if (detour) middle -= normal(u) * 72.0; // Don't retrace a nearly collinear backwards link.

    const bool smooth = route == CanvasEdgeRoute::SmoothStep;
    if (!smooth && route != CanvasEdgeRoute::Orthogonal) {
        if (detour) {
            const QPointF span = u * (exit * 0.5);
            path.cubicTo(a + u * 48.0, middle - span, middle);
            path.cubicTo(middle + span, b + v * 48.0, b);
        } else {
            const double limit = length(delta) * 0.5;
            const auto reach = [limit](double projection) {
                return std::min(limit, std::clamp(projection * 0.5, 32.0, 160.0));
            };
            path.cubicTo(a + u * reach(exit), b + v * reach(entry), b);
        }
        return;
    }

    constexpr double gap = 24.0;
    if (u == -v && exit > 0) {
        const double run = exit * 0.5;
        addSteps(path, {a, a + u * run, b + v * run, b}, smooth);
    } else if (u == v && !detour) {
        const QPointF bend = a + u * (std::max(0.0, exit) + gap);
        addSteps(path, {a, bend, bend + delta - u * exit, b}, smooth);
    } else if (!parallel && exit > 0 && entry > 0) {
        addSteps(path, {a, a + u * exit, b}, smooth);
    } else {
        const auto stub = [gap](double room) { return room > 0 ? std::min(gap, room * 0.5) : gap; };
        const QPointF s = a + u * stub(exit), t = b + v * stub(entry);
        if (parallel) {
            const QPointF offset = normal(u) * QPointF::dotProduct(middle - a, normal(u));
            addSteps(path, {a, s, s + offset, t + offset - delta + u * exit, t, b}, smooth);
        } else {
            addSteps(path, {a, s, s + v * QPointF::dotProduct(t - s, v), t, b}, smooth);
        }
    }
}

void drawLabel(QPainter& p, const QString& text, QPointF center, const CanvasAppearance& look,
               double pixel, bool offset) {
    p.save();
    p.translate(center);
    p.scale(pixel, pixel);
    auto font = p.font();
    font.setPixelSize(std::max(11, look.bodyPixels - 1));
    p.setFont(font);
    const QFontMetricsF metrics(font, p.device());
    const auto label = metrics.elidedText(text, Qt::ElideRight, 220.0);
    QRectF chip(0, 0, metrics.horizontalAdvance(label) + 12.0, metrics.height() + 5.0);
    chip.moveCenter({0, offset ? -chip.height() * 0.5 - 7.0 : 0});
    p.setPen(look.border);
    p.setBrush(look.card);
    p.drawRoundedRect(chip, 5, 5);
    p.setPen(look.foreground);
    p.drawText(chip, Qt::AlignCenter | Qt::TextSingleLine, label);
    p.restore();
}
} // namespace

QPainterPath routeCanvasEdge(const QPointF& from, CanvasPortSide fromSide, const QPointF& to, CanvasPortSide toSide,
                             CanvasEdgeRoute route, const QList<QPointF>& waypoints) {
    QPainterPath path(from);
    QList<QPointF> points{from};
    for (const auto& point : waypoints)
        if (point != points.last()) points.append(point);
    if (to != points.last()) points.append(to);

    const bool stepped = route == CanvasEdgeRoute::Orthogonal || route == CanvasEdgeRoute::SmoothStep;
    for (qsizetype i = 1; i < points.size(); ++i) {
        const QPointF a = points[i - 1], b = points[i];
        if (route == CanvasEdgeRoute::Straight) {
            path.lineTo(b);
            continue;
        }
        const QPointF u = i == 1 ? outward(fromSide, 1) : tangent(a - points[i - 2], b - a, b - a, stepped);
        const QPointF v = i + 1 == points.size() ? outward(toSide, -1)
                                                : -tangent(b - a, points[i + 1] - b, b - a, stepped);
        addLeg(path, a, b, u, v, route);
    }
    return path;
}

void paintCanvasEdge(QPainter& p, const CanvasEdgeData& edge, const QPainterPath& path,
                     const CanvasAppearance& look, bool selected, double seconds, double zoom, bool gpuStroke) {
    if (path.isEmpty()) return;
    const double pixel = 1.0 / std::max(0.01, zoom);
    const double width = std::max(pixel, edge.width > 0 ? edge.width : look.edgeWidth);
    const QPointF start = path.elementAt(0), end = path.currentPosition();
    const QColor color = edge.color.isValid() ? edge.color : (selected ? look.selection : look.edge);
    QBrush stroke(color);
    if (edge.endColor.isValid() && start != end) {
        QLinearGradient gradient(start, end);
        gradient.setColorAt(0, color);
        gradient.setColorAt(1, edge.endColor);
        stroke = QBrush(gradient);
    }

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (selected) {
        QColor halo = look.selection;
        halo.setAlpha(90);
        p.strokePath(path, QPen(halo, width + 5 * pixel, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    }
    QPen pen(stroke, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (edge.style == CanvasEdgeStyle::Temporary) pen.setDashPattern({4.0, 4.0});
    if (!gpuStroke) p.strokePath(path, pen);

    const auto arrows = edge.arrows == CanvasArrow::Auto ? look.arrows : edge.arrows;
    const bool first = arrows == CanvasArrow::Start || arrows == CanvasArrow::Both;
    const bool last = arrows == CanvasArrow::End || arrows == CanvasArrow::Both;
    const bool animated = edge.style == CanvasEdgeStyle::Animated;
    const double distance = first || last || animated || !edge.label.isEmpty() ? path.length() : 0;
    if (first || last) {
        const double inset = std::max(look.portRadius, 3 * pixel) + pixel;
        const double size = std::min(std::max(8 * pixel, 5 + 2 * width), distance / (first && last ? 2 : 1) - inset);
        const auto arrow = [&](QPointF tip, QPointF neighbor, QColor ink) {
            const QPointF direction = unit(neighbor - tip);
            tip += direction * inset;
            const QPointF base = tip + direction * size, wing = normal(direction) * (0.48 * size);
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawPolygon(QPolygonF{tip, base + wing, base - wing});
        };
        if (first && size >= 3 * pixel) arrow(start, path.elementAt(1), color);
        if (last && size >= 3 * pixel)
            arrow(end, path.elementAt(path.elementCount() - 2), edge.endColor.isValid() ? edge.endColor : color);
    }
    const auto at = [&](double fraction) { return path.pointAtPercent(path.percentAtLength(fraction * distance)); };
    if (!edge.label.isEmpty()) drawLabel(p, edge.label, at(0.5), look, pixel, selected || animated);
    if (animated && !gpuStroke) {
        const double trips = seconds * edge.animationSpeed * 0.5;
        const double radius = std::max({3 * pixel, 4.0, 0.5 * width + 2 * pixel});
        p.setPen(QPen(look.card, 1.25 * pixel));
        p.setBrush(look.selection);
        p.drawEllipse(at(trips - std::floor(trips)), radius, radius);
    }
    if (selected) {
        p.setPen(QPen(look.selection, 2 * pixel));
        p.setBrush(look.card);
        for (const auto& point : edge.waypoints) p.drawEllipse(point, 4.5 * pixel, 4.5 * pixel);
    }
    p.restore();
}
} // namespace shadcn::detail
