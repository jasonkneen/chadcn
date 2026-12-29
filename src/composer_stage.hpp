// SPDX-License-Identifier: MIT
// Drawing primitives for the 1200 × 847 agent-composer-real stage. The native
// effort meter and spark are drawn by ComposerEffort.
#pragma once

#include "composer_art.hpp"
#include <shadcn/agent_composer.hpp>
#include <shadcn/werk_icons.hpp>
#include <QEasingCurve>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace shadcn::detail::composer {

inline constexpr auto ink = "#e9e9e9";
inline constexpr auto muted = "#a1a1a1";
inline constexpr auto cyan = "#91d5d6";
inline constexpr auto field = "#383838";
inline constexpr auto card = "#414141";
inline constexpr auto background = "#292929";

inline double clamp(double t) { return std::clamp(t, 0., 1.); }
inline double wave(double ms, double period) {
    return .5 - .5 * std::cos(ms * 2 * std::numbers::pi / period);
}
inline QEasingCurve curve(QPointF a, QPointF b) {
    QEasingCurve result(QEasingCurve::BezierSpline);
    result.addCubicBezierSegment(a, b, {1, 1});
    return result;
}
inline double appear(double t) {
    static const auto easing = curve({.16, 1}, {.3, 1});
    return easing.valueForProgress(clamp(t));
}
inline double recenter(double t) {
    static const auto easing = curve({.2, .8}, {.2, 1});
    return easing.valueForProgress(clamp(t));
}
inline double slide(double t) {
    static const auto easing = curve({.17, .83}, {.25, 1});
    return easing.valueForProgress(clamp(t));
}
inline QColor mix(const QColor& a, const QColor& b, double t) {
    const auto u = static_cast<float>(clamp(t));
    return QColor::fromRgbF(std::lerp(a.redF(), b.redF(), u), std::lerp(a.greenF(), b.greenF(), u),
                            std::lerp(a.blueF(), b.blueF(), u), std::lerp(a.alphaF(), b.alphaF(), u));
}

// An interruptible transition. Switching hover targets or closing the panel
// before it finishes opening starts at its current interpolated position.
struct Fade {
    double start = 0, end = 0, at = 0, duration = 0;
    double value(double now) const {
        if (duration <= 0) return end;
        const double t = clamp((now - at) / duration);
        return std::lerp(start, end, t * t * (3 - 2 * t));
    }
    void to(double target, double now, double ms) {
        if (end == target && ms > 0) return;
        start = value(now);
        end = target;
        at = now;
        duration = ms;
    }
};

inline void pill(QPainter& p, const QRectF& r, const QColor& fill, double radius = 7,
                 const QColor& border = {}) {
    p.setPen(border.isValid() ? QPen(border, 1) : QPen(Qt::NoPen));
    p.setBrush(fill);
    p.drawRoundedRect(r.adjusted(.5, .5, -.5, -.5), radius, radius);
}
inline void text(QPainter& p, const QRectF& area, const QString& value, int pixels = 12,
                 const QColor& color = QColor(ink), Qt::Alignment align = Qt::AlignLeft,
                 QFont::Weight weight = QFont::Normal) {
    QFont f = p.font();
    f.setPixelSize(pixels);
    f.setWeight(weight);
    p.setFont(f);
    p.setPen(color);
    const QString line = p.fontMetrics().elidedText(value.simplified(), Qt::ElideRight, qRound(area.width()));
    p.drawText(area, static_cast<int>(align | Qt::AlignVCenter) | Qt::TextSingleLine, line);
}
inline void paragraph(QPainter& p, const QRectF& area, const QString& value, int pixels, const QColor& color) {
    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    QFont f = p.font();
    f.setPixelSize(pixels);
    f.setWeight(QFont::Normal);
    p.setFont(f);
    p.setPen(color);
    p.drawText(area, Qt::AlignLeft | Qt::AlignTop | Qt::TextWrapAnywhere | Qt::TextWordWrap, value);
    p.restore();
}
inline void icon(QPainter& p, const QString& name, double x, double y, const QColor& color, double size = 14) {
    composerIcon(p, name, {x, y, size, size}, color);
}
inline void glyph(QPainter& p, const QString& name, const QPointF& center, const QColor& color, int size = 14) {
    const auto r = QRectF(center.x() - size * .5, center.y() - size * .5, size, size);
    werkIcon(name, color).paint(&p, r.toRect());
}
inline void shadow(QPainter& p, QRectF rect, double hover, bool dragging) {
    const int spread = dragging ? 16 : 6 + qRound(4 * hover);
    rect.translate(0, dragging ? 10 : 3 + hover);
    for (int i = 1; i <= spread; ++i) {
        const double extend = i * .9;
        pill(p, rect.adjusted(-extend, -extend, extend, extend), QColor(12, 12, 12, 5 + (spread - i)), 11 + extend);
    }
}
inline void image(QPainter& p, const QRectF& rect, const QImage& source, double hover = 0) {
    if (source.isNull()) return;
    const double side = std::min(source.width(), source.height());
    QPainterPath mask;
    mask.addRoundedRect(rect, 6, 6);
    p.save();
    p.setClipPath(mask, Qt::IntersectClip);
    p.drawImage(rect, source, QRectF((source.width() - side) / 2, (source.height() - side) / 2, side, side));
    if (hover > 0) p.fillRect(rect, QColor(255, 255, 255, qRound(28 * hover)));
    p.restore();
}
inline void header(QPainter& p, const QString& symbol, const QString& title, QColor color, int count = -1) {
    icon(p, symbol, 13, 12, color);
    text(p, {34, 0, 137, 37}, title, 12, QColor("#aaa"));
    if (count >= 0) {
        pill(p, {176, 10, 18, 17}, QColor("#505050"), 5);
        text(p, {176, 10, 18, 17}, QString::number(count), 10, QColor("#bbb"), Qt::AlignHCenter);
    }
}
inline void closeMark(QPainter& p, const QRectF& rect, double hover) {
    pill(p, rect, mix(QColor("#b4b4b4"), Qt::white, hover), 9, QColor("#454545"));
    glyph(p, "x", rect.center(), QColor("#404040"), 10);
}

// Preserve the original soft right angle paths and their slightly asymmetric elbows.
inline QPainterPath wirePath(QPointF a, QPointF b, bool vertical) {
    const double dx = b.x() - a.x(), dy = b.y() - a.y();
    const double sy = dy < 0 ? -1 : 1;
    QPainterPath path(a);
    if (vertical) {
        const double y = (a.y() + b.y()) / 2;
        const double r = std::min({16., std::abs(dx) * .5, std::abs(dy) / 3});
        const double sx = dx < 0 ? -1 : 1;
        path.lineTo(a.x(), y - sy * r);
        path.quadTo(a.x(), y, a.x() + sx * r, y);
        path.lineTo(b.x() - sx * r, y);
        path.quadTo(b.x(), y, b.x(), y + sy * r);
    } else {
        const double x = a.x() + (dx < 30 ? 26 : dx * .51);
        const double r = std::min({dx < 30 ? 13. : 15., std::abs(dy) / 3, std::abs(dx) / 3});
        path.lineTo(x - r, a.y());
        path.quadTo(x, a.y(), x, a.y() + sy * r);
        path.lineTo(x, b.y() - sy * r);
        path.quadTo(x, b.y(), x + r, b.y());
    }
    path.lineTo(b);
    return path;
}
inline QColor wireColor(double activity, double phase) {
    const auto lit = mix(QColor("#4a4f4f"), QColor("#566466"), phase);
    return mix(QColor("#494949"), lit, activity);
}
inline void wire(QPainter& p, QPointF a, QPointF b, bool vertical, double activity, double phase) {
    const auto path = wirePath(a, b, vertical);
    QPen line(QColor("#202020"), 7.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.strokePath(path.translated(0, 1), line);
    line.setColor(wireColor(activity, phase));
    p.strokePath(path, line);
}

// Hues and luminance cycle on the supplied dither texture, not the card below it.
inline QImage lightPixels(const QImage& source, double phase) {
    auto result = source.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < result.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const auto cell = QColor::fromRgba(row[x]);
            const int hue = cell.hsvHue();
            const int v = std::min(255, qRound(cell.value() * (.94 + .29 * phase)));
            row[x] = QColor::fromHsv(hue < 0 ? -1 : (hue + qRound(12 * phase)) % 360,
                                      cell.hsvSaturation(), v, cell.alpha()).rgba();
        }
    }
    return result;
}
inline void progress(QPainter& p, double ms, bool motion, AgentComposer::Status status) {
    using Status = AgentComposer::Status;
    const bool active = status == Status::Active;
    const QColor color(active ? "#a9edf0" : status == Status::Done ? "#7dab9d" :
                       status == Status::Failed ? "#db9d89" : "#656565");
    for (int i = 0; i < 11; ++i) {
        const int nth = i + 1;
        const double delay = nth % 5 == 0 ? 420 : nth % 4 == 0 ? 650 : nth % 3 == 0 ? 250 : 0;
        const double glow = motion && active ? wave(std::max(0., ms - delay), 640) : 0;
        const QRectF bar(19 + i * 15.65, 92, 12.65, 4);
        if (glow > 0) pill(p, bar.adjusted(-1.4, -1.4, 1.4, 1.4), QColor(166, 255, 255, qRound(68 * glow)), 3);
        auto lit = color;
        lit.setAlphaF(static_cast<float>(active ? .65 + glow * .35 : status == Status::Waiting ? .5 : .8));
        pill(p, bar, lit, 2);
    }
}

} // namespace shadcn::detail::composer
