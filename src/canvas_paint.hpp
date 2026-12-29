// SPDX-License-Identifier: MIT
#pragma once
#include <shadcn/canvas.hpp>

namespace shadcn::detail {
// All points and rectangles are in world units. The canvas installs the transform.
CanvasNodeLayout layoutCanvasNode(const CanvasNodeData& node, const CanvasAppearance& look);
void paintCanvasNode(QPainter& p, const CanvasNodeData& node, const CanvasNodeLayout& layout,
                     const CanvasAppearance& look, bool selected, bool hasWidget);
void paintCanvasPort(QPainter& p, const CanvasPortLayout& port, const CanvasAppearance& look,
                     bool hovered, bool incompatible, double zoom);
QPainterPath routeCanvasEdge(const QPointF& from, CanvasPortSide fromSide, const QPointF& to, CanvasPortSide toSide,
                             CanvasEdgeRoute route, const QList<QPointF>& waypoints);
void paintCanvasEdge(QPainter& p, const CanvasEdgeData& edge, const QPainterPath& path,
                     const CanvasAppearance& look, bool selected, double seconds, double zoom, bool gpuStroke = false);
} // namespace shadcn::detail
