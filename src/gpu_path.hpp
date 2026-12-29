// SPDX-License-Identifier: MIT
#pragma once
#include "gpu_layer.hpp"
#include <QPainterPath>
#include <QPolygonF>

namespace shadcn::detail::gpu {
/// A routed connection is one continuous path. Flatten at higher precision
/// once and share arc lengths between the line instances and the moving marker.
class Path {
public:
    Path() = default;
    explicit Path(const QPainterPath& path) {
        const auto polygons = path.toSubpathPolygons(QTransform::fromScale(4, 4));
        if (polygons.isEmpty()) return;
        points_ = polygons.first();
        lengths_.reserve(points_.size());
        double distance = 0;
        for (qsizetype i = 0; i < points_.size(); ++i) {
            points_[i] /= 4;
            if (i > 0) distance += QLineF(points_.at(i - 1), points_.at(i)).length();
            lengths_.append(distance);
        }
    }
    void draw(cpp3::ui::Frame& frame, QPointF pan, double scale, double width,
              QColor from, QColor to = {}) const {
        if (points_.size() < 2) return;
        const auto axis = points_.last() - points_.first();
        const double norm = QPointF::dotProduct(axis, axis);
        const auto color = [&](QPointF p) {
            auto c = rgba(from);
            if (to.isValid() && norm > 0) {
                const float f = float(std::clamp(QPointF::dotProduct(p - points_.first(), axis) / norm, 0., 1.));
                c.x += (to.redF() - c.x) * f;
                c.y += (to.greenF() - c.y) * f;
                c.z += (to.blueF() - c.z) * f;
                c.w += (to.alphaF() - c.w) * f;
            }
            return c;
        };
        for (qsizetype i = 1; i < points_.size(); ++i) {
            frame.line(segment(i, pan, scale), float(width), color(points_.at(i - 1)), color(points_.at(i)));
        }
    }
    void animate(cpp3::ui::Frame& frame, QPointF pan, double scale, double speed,
                 double radius, QColor color, QColor outline) const {
        if (lengths_.isEmpty() || lengths_.last() <= 0) return;
        const double total = lengths_.last();
        for (qsizetype i = 1; i < points_.size(); ++i) {
            frame.traveler(segment(i, pan, scale), float(lengths_.at(i - 1) / total), float(lengths_.at(i) / total),
                           float(speed * 0.5), float(radius), rgba(color), rgba(outline), 1.25f);
        }
    }
private:
    cpp3::ui::Vec4 segment(qsizetype i, QPointF pan, double scale) const {
        const auto a = points_.at(i - 1) * scale + pan;
        const auto b = points_.at(i) * scale + pan;
        return {float(a.x()), float(a.y()), float(b.x()), float(b.y())};
    }
    QPolygonF points_;
    QList<double> lengths_;
};
} // namespace shadcn::detail::gpu
