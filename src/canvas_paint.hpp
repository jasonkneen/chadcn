// SPDX-License-Identifier: MIT
#pragma once
#include <shadcn/canvas.hpp>
#include <QTextLayout>

namespace shadcn::detail {
// All points and rectangles are in world units. The canvas installs the transform.
CanvasNodeLayout layoutCanvasNode(const CanvasNodeData& node, const CanvasAppearance& look);
struct CanvasText {
    QString source;
    QFont font;
    double width = 0, height = 0, offset = 0, maximum = 0;
    std::shared_ptr<QTextLayout> lines;
    void measure(const QString& text, const QFont& base, const CanvasNodeLayout& layout, const CanvasAppearance& look);
};
void paintCanvasNode(QPainter& p, const CanvasNodeData& node, const CanvasNodeLayout& layout,
                     const CanvasAppearance& look, bool selected, const CanvasText* text);
void paintCanvasPort(QPainter& p, const CanvasPortLayout& port, const CanvasAppearance& look,
                     bool hovered, bool incompatible, double zoom);
QPainterPath routeCanvasEdge(const QPointF& from, CanvasPortSide fromSide, const QPointF& to, CanvasPortSide toSide,
                             CanvasEdgeRoute route, const QList<QPointF>& waypoints);
void paintCanvasEdge(QPainter& p, const CanvasEdgeData& edge, const QPainterPath& path,
                     const CanvasAppearance& look, bool selected, double seconds, double zoom, bool gpuStroke = false);
} // namespace shadcn::detail
