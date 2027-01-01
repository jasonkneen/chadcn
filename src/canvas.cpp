// SPDX-License-Identifier: MIT
// Native AI Elements workflow editor. All stored geometry is in world coordinates.
#include <shadcn/canvas.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/werk_icons.hpp>

#include "accessibility.hpp"
#include "animation_repaint.hpp"
#include "canvas_paint.hpp"
#ifdef SHADCN_GPU_HOOKS
#include "gpu_path.hpp"
#endif
#include "focus_ring.hpp"

#include <QApplication>
#include <QAccessible>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace shadcn {
namespace {
constexpr double minZoom = .1, maxZoom = 4;
constexpr int historyLimit = 100;

bool finite(const QPointF& point) { return std::isfinite(point.x()) && std::isfinite(point.y()); }

QString uniqueId(const QString& base, const auto& items) {
    QSet<QString> used;
    for (const auto& item : items) used.insert(item.id);
    if (!used.contains(base)) return base;
    for (int i = 2; ; ++i) {
        const auto id = base + '-' + QString::number(i);
        if (!used.contains(id)) return id;
    }
}

// A proxy preserves native focus, text input, shortcuts and painting while the
// scene transform scales the complete control tree, not just its outer rect.
class NodeBody final : public QGraphicsView {
public:
    NodeBody(Canvas* canvas, const QString& id, QWidget* body, bool custom)
        : QGraphicsView(canvas), direct(custom), canvas_(canvas), id_(id), body_(body) {
        detail::setAccess(*this, detail::Access::Group);
        setScene(new QGraphicsScene(this));
        setFrameShape(QFrame::NoFrame);
        setAlignment(Qt::AlignLeft | Qt::AlignTop);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        setBackgroundBrush(Qt::NoBrush);
        setAutoFillBackground(false);
        viewport()->setAutoFillBackground(false);
        const auto parts = body->findChildren<QWidget*>();
        const auto reachable = [](const QWidget* part) { return part->focusPolicy() & Qt::TabFocus; };
        // Qt makes the viewport a stop that passes the focus straight back, so Tab would never leave.
        // This sets the policy of the view too, so it goes first.
        viewport()->setFocusPolicy(Qt::NoFocus);
        setFocusPolicy(reachable(body) || std::ranges::any_of(parts, reachable) ? Qt::StrongFocus : Qt::ClickFocus);
        // Nodes arrive after the rest of the window. Tab still goes on from the canvas to them.
        QWidget* last = canvas;
        for (auto* next = last; next != this && (next == canvas || canvas->isAncestorOf(next)); next = next->nextInFocusChain())
            if (next->focusPolicy() & Qt::TabFocus) last = next; // Qt ignores the others here
        setTabOrder(last, this);
        // A control alone has no way to say which node it is in, so it gets a box that has.
        if (!detail::canBeNodeBody(*body)) {
            box_ = new QWidget;
            box_->setAttribute(Qt::WA_TranslucentBackground);
            box_->resize(body->size());
            body->setParent(box_);
            body->show();
        }
        proxy_ = scene()->addWidget(box_ ? box_ : body);
        const auto* node = canvas->graph().node(id);
        setAccessibleName(body->accessibleName().isEmpty() && node ? node->title : body->accessibleName());
    }
    QWidget* widget() const { return body_; }
    void place(const QRectF& body, double zoom, const QRegion& clip) {
        if (!body_ || !proxy_) { hide(); return; }
        proxy_->setVisible(!body.isEmpty());
        if (body.isEmpty() || clip.isEmpty()) { hide(); return; }
        const QRectF bounds(QPointF(), body.size());
        const auto screen = canvas_->worldToScreen(body.topLeft());
        const QRect box(screen.toPoint(), (body.size() * zoom).toSize());
        if (!clip.intersects(box)) { hide(); return; }
        if (geometry() != box) setGeometry(box);
        const bool moves = sceneRect() != bounds || proxy_->size() != body.size() || transform().m11() != zoom;
        if (sceneRect() != bounds) setSceneRect(bounds);
        if (proxy_->size() != body.size()) proxy_->resize(body.size());
        if (box_) body_->setGeometry(box_->rect());
        if (transform().m11() != zoom) setTransform(QTransform::fromScale(zoom, zoom));
        const auto region = clip.intersected(box);
        if (region == QRegion(box)) clearMask();
        else setMask(region.translated(-box.topLeft()));
        show();
        if (!moves || !QAccessible::isActive()) return;
        // Qt does not say that what is inside has moved on the screen.
        auto parts = body_->findChildren<QWidget*>();
        parts.prepend(body_);
        for (auto* part : std::as_const(parts)) {
            QAccessibleEvent event(part, QAccessible::LocationChanged);
            QAccessible::updateAccessibility(&event);
        }
    }
    const bool direct;
protected:
    void mousePressEvent(QMouseEvent* event) override {
        canvas_->setSelectedNode(id_);
        QGraphicsView::mousePressEvent(event);
    }
    void wheelEvent(QWheelEvent* event) override {
        // Let the parent pan and zoom at the cursor, including over a node.
        event->ignore();
    }
private:
    Canvas* canvas_;
    QString id_;
    QPointer<QWidget> body_;
    QWidget* box_ = nullptr;
    QPointer<QGraphicsProxyWidget> proxy_;
};

class Overlay final : public QWidget {
public:
    explicit Overlay(Canvas* canvas) : QWidget(canvas), row(this), canvas_(canvas) {
        row.setContentsMargins(5, 4, 5, 4);
        row.setSpacing(3);
    }
    QHBoxLayout row;
protected:
    void paintEvent(QPaintEvent*) override {
        const auto& style = canvas_->appearance();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(style.card);
        p.setPen(style.border);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 8, 8);
    }
private:
    Canvas* canvas_;
};

struct Socket {
    QString node, port;
    bool valid() const { return !node.isEmpty(); }
    bool operator==(const Socket&) const = default;
};

const CanvasPortLayout* endpoint(const CanvasNodeLayout& layout, const QString& port, CanvasPortDirection direction) {
    for (const auto& handle : layout.ports)
        if (handle.port.direction == direction && (port.isEmpty() || handle.port.id == port)) return &handle;
    return nullptr;
}

struct Snapshot {
    CanvasGraph graph;
    QStringList selected;
    QString edge;
};

// Routing anchors are ordered along the wire. Use the closest section, not
// just the nearest existing point, when inserting a new one.
int insertionIndex(const QList<QPointF>& points, QPointF from, QPointF to, QPointF hit) {
    double best = std::numeric_limits<double>::max();
    int result = 0;
    for (int i = 0; i <= points.size(); ++i) {
        const QPointF end = i < points.size() ? points.at(i) : to;
        const auto v = end - from;
        const auto length2 = QPointF::dotProduct(v, v);
        const auto t = length2 > 0 ? std::clamp(QPointF::dotProduct(hit - from, v) / length2, 0., 1.) : 0.;
        const auto distance = QLineF(from + t * v, hit).length();
        if (distance < best) { best = distance; result = i; }
        from = end;
    }
    return result;
}
} // namespace

struct Canvas::State {
    explicit State(Canvas& canvas) : q(canvas), look(CanvasAppearance::forPreset(CanvasPreset::Essential, q)) {
        defaults.style = CanvasEdgeStyle::Animated;
    }
    Canvas& q;
    CanvasAppearance look;
    bool customLook = false;
    bool snap = false;
    double gridOverride = 0;
    CanvasEdgeData defaults;
    CanvasEdgeAnimation mode = CanvasEdgeAnimation::Graph;
    QSet<QString> animated;
    CanvasWheelPolicy wheel;
    QHash<QString, detail::CanvasText> reading;
    detail::CanvasText* textFor(const CanvasNodeData& node) {
        if (q.nodeWidget(node.id) || painters.contains(node.kind)) return nullptr;
        auto& text = reading[node.id];
        text.measure(node.content, q.font(), *layouts.constFind(node.id), look);
        return &text;
    }
    detail::CanvasText* textFor(const QString& id) {
        const auto* node = graph().node(id);
        return node ? textFor(*node) : nullptr;
    }
    bool scroll(detail::CanvasText& text, double distance) {
        const double next = std::clamp(text.offset + distance, 0., text.maximum);
        if (next == text.offset) return false;
        text.offset = next;
        q.update();
        return true;
    }

    ConnectionValidator validator;
    QHash<QString, NodePainter> painters;
    QHash<QString, WidgetFactory> factories;
    QHash<QString, NodeBody*> bodies;
    Snapshot state;
    QList<Snapshot> past, future;
    QHash<QString, CanvasNodeLayout> layouts;
    QHash<QString, QPainterPath> paths;
#ifdef SHADCN_GPU_HOOKS
    QHash<QString, detail::gpu::Path> gpuPaths;
    void drawBackground(cpp3::ui::Frame& frame) {
        using detail::gpu::rgba;
        frame.setSeconds(float(seconds));
        const auto area = detail::gpu::box(QRectF(q.rect()).adjusted(.5, .5, -.5, -.5));
        frame.mask(area, 10);
        frame.rectangle({0, 0, float(q.width()), float(q.height())}, 0, rgba(look.background));
        if (look.grid != CanvasGrid::None) {
            double step = look.gridSize * zoom;
            while (step < 12) step *= 2.;
            frame.grid(float(step), float(std::fmod(pan.x(), step)), float(std::fmod(pan.y(), step)),
                       look.grid == CanvasGrid::Dots, rgba(look.gridColor));
        }
        for (const auto& group : graph().groups) {
            const auto rect = groupBounds.value(group.id);
            const auto color = group.color.isValid() ? group.color : look.selection;
            frame.rectangle(detail::gpu::box(QRectF(q.worldToScreen(rect.topLeft()), rect.size() * zoom)),
                            float(10 * zoom), rgba(detail::ringAlpha(color, .06)));
        }
        const auto viewport = QRectF(q.screenToWorld({}), q.screenToWorld({double(q.width()), double(q.height())}));
        for (const auto& edge : graph().edges) {
            // Preserve dashed strokes and the exact selected-edge halo in the foreground.
            if (edge.style == CanvasEdgeStyle::Temporary || state.edge == edge.id) continue;
            const auto& path = *paths.constFind(edge.id);
            if (!path.controlPointRect().adjusted(-32, -32, 32, 32).intersects(viewport)) continue;
            auto it = gpuPaths.constFind(edge.id);
            if (it == gpuPaths.cend()) it = gpuPaths.insert(edge.id, detail::gpu::Path(path));
            const double width = std::max(1., zoom * (edge.width > 0 ? edge.width : look.edgeWidth));
            it->draw(frame, pan, zoom, width, edge.color.isValid() ? edge.color : look.edge, edge.endColor);
            if (animated.contains(edge.id))
                it->animate(frame, pan, zoom, edge.animationSpeed, std::max({3., 4 * zoom, .5 * width + 2}),
                            look.selection, look.card);
        }
    }
#endif
    QHash<QString, QRectF> groupBounds;
    QRectF bounds;
    QPointF pan{24, 24};
    double zoom = 1;
    bool follow = false;
    QTimer animation;
    QElapsedTimer clock;
    double seconds = 0;
    Overlay *controls = nullptr, *panel = nullptr, *toolbar = nullptr;
    class Overview;
    Overview* minimap = nullptr;

    enum class Drag { None, Pan, Connect, Move, Resize, Bend, Marquee };
    Drag drag = Drag::None;
    QPointF start, mouse;
    Socket origin, hover;
    Socket keyboardPort, keyboardSource;
    void resetKeyboard() {
        keyboardPort = {};
        keyboardSource = {};
    }
    void announce(const QString& text) {
        detail::speak(q, text);
        q.update();
    }
    void cycleNode(bool backwards) {
        const auto& nodes = graph().nodes;
        if (nodes.isEmpty()) return;
        qsizetype index = 0;
        while (index < nodes.size() && nodes[index].id != q.selectedNode()) ++index;
        if (index == nodes.size()) index = backwards ? nodes.size() - 1 : 0;
        else index = (index + (backwards ? -1 : 1) + nodes.size()) % nodes.size();
        const auto node = nodes[index];
        keyboardPort = {};
        q.setSelectedNode(node.id);
        const auto center = layouts.value(node.id).rect.center();
        if (!q.rect().contains(q.worldToScreen(center).toPoint()))
            q.setPan(q.rect().center() - center * zoom);
        announce(Canvas::tr("Node %1").arg(node.title.isEmpty() ? node.id : node.title));
    }
    void cyclePort(bool backwards) {
        const auto direction = keyboardSource.valid() ? CanvasPortDirection::Input : CanvasPortDirection::Output;
        const auto id = q.selectedNode();
        QStringList ids;
        for (const auto& item : layouts.value(id).ports)
            if (item.port.enabled && item.port.direction == direction) ids.append(item.port.id);
        if (ids.isEmpty()) {
            keyboardPort = {};
            announce(Canvas::tr("No available ports on selected node"));
            return;
        }
        auto index = keyboardPort.node == id ? ids.indexOf(keyboardPort.port) : -1;
        if (index < 0) index = backwards ? ids.size() - 1 : 0;
        else index = (index + (backwards ? -1 : 1) + ids.size()) % ids.size();
        keyboardPort = {id, ids[index]};
        const auto label = socket(keyboardPort)->port.label;
        announce((keyboardSource.valid() ? Canvas::tr("Input %1") : Canvas::tr("Output %1"))
                 .arg(label.isEmpty() ? keyboardPort.port : label));
    }
    void activatePort() {
        if (!keyboardPort.valid() || keyboardPort.node != q.selectedNode()) {
            announce(Canvas::tr("Press P to select a port"));
            return;
        }
        if (!keyboardSource.valid()) {
            keyboardSource = keyboardPort;
            keyboardPort = {};
            announce(Canvas::tr("Output selected. Choose a node with N and an input with P."));
            return;
        }
        const auto source = keyboardSource;
        const auto target = keyboardPort;
        const bool connected = q.connectPorts(source.node, source.port, target.node, target.port);
        announce(connected ? Canvas::tr("Ports connected") : Canvas::tr("Connection rejected"));
    }
    int bend = -1;
    QString activeNode;
    Snapshot before;

    const CanvasGraph& graph() const { return state.graph; }
    QRectF screenRect(const QRectF& r) const { return {q.worldToScreen(r.topLeft()), r.size() * zoom}; }
    QPointF snapped(const QPointF& p) const {
        if (!snap) return p;
        const auto step = look.gridSize;
        return {std::round(p.x() / step) * step, std::round(p.y() / step) * step};
    }
    bool reduced() const {
        const auto* style = Style::resolve(q);
        return style && style->motion() == MotionPolicy::Reduced;
    }
    void timeAnimation() {
        animated.clear();
        if (!reduced() && mode != CanvasEdgeAnimation::Never) {
            QSet<QString> running;
            if (mode == CanvasEdgeAnimation::Active)
                for (const auto& n : graph().nodes)
                    if (n.status == CanvasNodeStatus::Running || n.status == CanvasNodeStatus::Queued)
                        running.insert(n.id);
            for (const auto& edge : graph().edges) {
                if (edge.style == CanvasEdgeStyle::Temporary || edge.animationSpeed <= 0) continue;
                if (mode == CanvasEdgeAnimation::Always ||
                    (mode == CanvasEdgeAnimation::Graph && edge.style == CanvasEdgeStyle::Animated) ||
                    running.contains(edge.sourceId) || running.contains(edge.targetId))
                    animated.insert(edge.id);
            }
        }
        const bool active = q.isVisible() && !animated.isEmpty();
        if (active && !animation.isActive()) { clock.start(); animation.start(16); }
        if (!active) animation.stop();
    }
    const CanvasPortLayout* socket(const Socket& ref) const {
        const auto it = layouts.constFind(ref.node);
        if (it != layouts.cend())
            for (const auto& port : it->ports) if (port.port.id == ref.port) return &port;
        return nullptr;
    }
    Socket socketAt(QPointF pos, double reach = 10) const {
        const auto point = q.screenToWorld(pos);
        Socket best;
        double distance = std::numeric_limits<double>::max();
        for (auto it = graph().nodes.crbegin(); it != graph().nodes.crend(); ++it) {
            const auto& node = *layouts.constFind(it->id);
            for (const auto& item : node.ports) {
                const auto radius = item.port.radius > 0 ? item.port.radius : look.portRadius;
                const auto dist = QLineF(point, item.center).length() * zoom;
                if (dist <= std::max(reach, radius * zoom) && dist < distance) {
                    best = {it->id, item.port.id};
                    distance = dist;
                }
            }
            if (node.rect.contains(point)) break;
        }
        return best;
    }
    QString nodeAt(QPointF pos) const {
        const auto point = q.screenToWorld(pos);
        for (auto it = graph().nodes.crbegin(); it != graph().nodes.crend(); ++it)
            if (layouts.constFind(it->id)->rect.contains(point)) return it->id;
        return {};
    }
    QString edgeAt(QPointF pos) const {
        const auto point = q.screenToWorld(pos);
        QPainterPathStroker stroker;
        for (auto it = graph().edges.crbegin(); it != graph().edges.crend(); ++it) {
            const auto stroke = std::max(12. / zoom, it->width + 6. / zoom);
            const auto& path = *paths.constFind(it->id);
            if (!path.controlPointRect().adjusted(-stroke, -stroke, stroke, stroke).contains(point)) continue;
            stroker.setWidth(stroke);
            if (stroker.createStroke(path).contains(point)) return it->id;
        }
        return {};
    }
    int bendAt(QPointF point) const {
        if (const auto* edge = graph().edge(state.edge)) {
            for (int i = 0; i < edge->waypoints.size(); ++i)
                if (QLineF(point, q.worldToScreen(edge->waypoints.at(i))).length() <= 8.) return i;
        }
        return -1;
    }
    const CanvasGroupData* groupAt(QPointF point) const {
        for (auto it = graph().groups.crbegin(); it != graph().groups.crend(); ++it) {
            const auto r = groupBounds.value(it->id);
            if (QRectF(r.topLeft(), QSizeF(r.width(), 30)).contains(q.screenToWorld(point))) return &*it;
        }
        return nullptr;
    }
    void rebuild() {
        layouts.clear();
        groupBounds.clear();
        paths.clear();
#ifdef SHADCN_GPU_HOOKS
        gpuPaths.clear();
#endif
        bounds = {};
        for (const auto& n : graph().nodes) {
            auto layout = detail::layoutCanvasNode(n, look);
            bounds |= layout.rect;
            layouts.insert(n.id, std::move(layout));
        }
        reading.removeIf([this](auto it) { return !layouts.contains(it.key()); });
        for (const auto& group : graph().groups) {
            QRectF box;
            for (const auto& id : group.nodeIds) box |= layouts.constFind(id)->rect;
            box.adjust(-16, -38, 16, 16);
            groupBounds.insert(group.id, box);
            bounds |= box;
        }
        for (const auto& e : graph().edges) {
            const auto* from = endpoint(*layouts.constFind(e.sourceId), e.sourcePort, CanvasPortDirection::Output);
            const auto* to = endpoint(*layouts.constFind(e.targetId), e.targetPort, CanvasPortDirection::Input);
            const auto route = e.route == CanvasEdgeRoute::Auto ? look.route : e.route;
            auto path = detail::routeCanvasEdge(from->center, from->port.side, to->center, to->port.side, route, e.waypoints);
            bounds |= path.boundingRect().adjusted(-1, -1, 1, 1);
            paths.insert(e.id, std::move(path));
        }
    }
    void arrange();
    void fit() {
        if (!follow || bounds.isEmpty()) return;
        const auto area = QRectF(q.rect()).adjusted(28, panel->isHidden() ? 28 : 56, -28, -52);
        if (area.isEmpty()) return;
        const auto next = std::clamp(std::min(area.width() / bounds.width(), area.height() / bounds.height()), minZoom, 1.25);
        const bool changed = !qFuzzyCompare(next, zoom);
        zoom = next;
        pan = area.center() - bounds.center() * zoom;
        if (changed) emit q.zoomChanged(zoom);
    }
    void zoomAt(QPointF pos, double scale) {
        if (!std::isfinite(scale)) return;
        scale = std::clamp(scale, minZoom, maxZoom);
        if (qFuzzyCompare(scale, zoom)) return;
        const auto anchor = q.screenToWorld(pos);
        follow = false;
        zoom = scale;
        pan = pos - anchor * zoom;
        arrange();
        emit q.zoomChanged(zoom);
    }
    void refresh() {
        rebuild();
        fit();
        timeAnimation();
        arrange();
    }
    void discard(const QString& id) {
        if (auto* body = bodies.take(id)) {
            body->hide();
            body->deleteLater(); // A button inside this editor may have triggered the change.
        }
    }
    void create(const CanvasNodeData& n) {
        const auto factory = factories.value(n.kind);
        if (!factory) return;
        if (auto* body = factory(n)) {
            if (!body->parentWidget() && body != &q && !body->isAncestorOf(&q))
                bodies.insert(n.id, new NodeBody(&q, n.id, body, false));
        }
    }
    void syncBodies(const CanvasGraph& previous, bool replaceAll, bool keepEditor) {
        const auto installed = bodies.keys();
        for (const auto& id : installed) {
            const auto* old = previous.node(id);
            const auto* n = graph().node(id);
            auto* body = bodies.value(id);
            if (replaceAll || !old || !n || !body->widget() || n->kind != old->kind ||
                (!keepEditor && !body->direct && n->data != old->data)) discard(id);
        }
        for (const auto& n : graph().nodes) if (!bodies.contains(n.id)) create(n);
    }
    void record(const Snapshot& previous) {
        if (past.size() >= historyLimit) past.removeFirst();
        past.append(previous);
        future.clear();
    }
    void notifySelection(const Snapshot& old) {
        if (old.selected == state.selected && old.edge == state.edge) return;
        if (old.selected.value(0) != q.selectedNode()) emit q.nodeSelected(q.selectedNode());
        emit q.selectionChanged();
    }
    void select(const QStringList& ids, const QString& edge = {}) {
        if (ids == state.selected && state.edge == edge) return;
        const auto old = state;
        state.selected = ids;
        state.edge = edge;
        arrange();
        notifySelection(old);
    }
    void apply(Snapshot next, bool replaceAll = false, bool keepEditor = false) {
        cancelDrag();
        const auto old = state;
        resetKeyboard();
        state = std::move(next);
        state.selected.removeIf([this](const auto& id) { return !graph().node(id); });
        if (!graph().edge(state.edge)) state.edge.clear();
        syncBodies(old.graph, replaceAll, keepEditor);
        refresh();
        notifySelection(old);
        for (const auto& e : old.graph.edges) if (!graph().edge(e.id)) emit q.edgeRemoved(e.id);
        for (const auto& n : old.graph.nodes) if (!graph().node(n.id)) emit q.nodeRemoved(n.id);
        emit q.graphChanged();
        emit q.historyChanged();
    }
    bool commit(CanvasGraph next, bool keepEditor = false, bool replaceAll = false, QString* error = nullptr) {
        if (!next.isValid(error)) return false;
        if (validator) {
            for (const auto& e : std::as_const(next.edges)) {
                const auto* prior = graph().edge(e.id);
                if (!replaceAll && prior && *prior == e) continue;
                if (validator(e)) continue;
                if (error) *error = Canvas::tr("Connection rejected by the application.");
                return false;
            }
        }
        if (!replaceAll && next == graph()) return true;
        record(state);
        apply({std::move(next), replaceAll ? QStringList{} : state.selected, replaceAll ? QString{} : state.edge}, replaceAll, keepEditor);
        return true;
    }
    void erase(const QStringList& ids, const QString& edge = {}) {
        auto next = graph();
        const QSet<QString> removing(ids.cbegin(), ids.cend());
        next.nodes.removeIf([&](const auto& n) { return removing.contains(n.id); });
        next.edges.removeIf([&](const auto& e) { return e.id == edge || removing.contains(e.sourceId) || removing.contains(e.targetId); });
        for (auto& group : next.groups) group.nodeIds.removeIf([&](const auto& id) { return removing.contains(id); });
        next.groups.removeIf([](const auto& group) { return group.nodeIds.isEmpty(); });
        commit(std::move(next));
    }
    CanvasEdgeData candidate(const Socket& one, const Socket& two) const {
        auto e = defaults;
        const auto* handle = socket(one);
        const bool reversed = handle && handle->port.direction == CanvasPortDirection::Input;
        const auto& source = reversed ? two : one;
        const auto& target = reversed ? one : two;
        e.sourceId = source.node;
        e.sourcePort = source.port;
        e.targetId = target.node;
        e.targetPort = target.port;
        e.id = uniqueId(source.node + "->" + target.node, graph().edges);
        return e;
    }
    void connectTo(const Socket& from, QPointF pos) {
        const auto* startPort = socket(from);
        if (!startPort) return;
        auto to = socketAt(pos, 18);
        if (!to.valid()) {
            const auto target = nodeAt(pos);
            if (target.isEmpty()) return;
            // Body drops may only choose a unique, compatible port. Never guess
            // which of two same-typed parameters the user intended to bind.
            const auto& handles = layouts.constFind(target)->ports;
            for (const auto& item : handles) {
                if (item.port.direction == startPort->port.direction) continue;
                Socket possible{target, item.port.id};
                if (!q.canConnect(candidate(from, possible))) continue;
                if (to.valid()) { emit q.connectionRejected(Canvas::tr("Choose a specific port.")); return; }
                to = possible;
            }
        }
        if (!to.valid() || socket(to)->port.direction == startPort->port.direction) {
            emit q.connectionRejected(Canvas::tr("Choose a compatible input and output."));
            return;
        }
        const auto e = candidate(from, to);
        q.connectPorts(e.sourceId, e.sourcePort, e.targetId, e.targetPort);
    }
    void cancelDrag() {
        if (drag == Drag::Move || drag == Drag::Resize || drag == Drag::Bend) {
            state = before;
            rebuild();
        }
        drag = Drag::None;
        before = {};
        origin = {};
        hover = {};
        bend = -1;
        activeNode.clear();
        q.unsetCursor();
    }
    void begin(Drag kind, const QString& id = {}) {
        drag = kind;
        start = mouse;
        activeNode = id;
        before = state;
    }
    void moveSelected(QPointF delta, const QString& anchor) {
        if (const auto* n = graph().node(anchor)) delta = snapped(n->position + delta) - n->position;
        const QSet<QString> selected(state.selected.cbegin(), state.selected.cend());
        for (auto& n : state.graph.nodes) if (selected.contains(n.id)) n.position += delta;
        for (auto& e : state.graph.edges) {
            if (selected.contains(e.sourceId) && selected.contains(e.targetId))
                for (auto& point : e.waypoints) point += delta;
        }
    }
    void dragTo(QPointF pos) {
        const auto delta = (pos - start) / zoom;
        follow = false;
        state.graph = before.graph;
        if (drag == Drag::Move) moveSelected(delta, activeNode);
        else if (drag == Drag::Resize) {
            for (auto& n : state.graph.nodes) if (n.id == activeNode) {
                const auto end = snapped(n.position + QPointF(n.size.width(), n.size.height()) + delta);
                n.size = QSizeF(std::max(92., end.x() - n.position.x()), std::max(56., end.y() - n.position.y()));
                break;
            }
        } else if (drag == Drag::Bend) {
            for (auto& e : state.graph.edges) if (e.id == state.edge && bend >= 0 && bend < e.waypoints.size()) {
                e.waypoints[bend] = snapped(q.screenToWorld(pos));
                break;
            }
        }
        rebuild();
        arrange();
        if (drag == Drag::Move) {
            const auto moved = state.selected;
            for (const auto& id : moved) if (const auto* n = graph().node(id)) emit q.nodeMoved(id, QPointF(n->position));
        } else if (drag == Drag::Resize) {
            if (const auto* n = graph().node(activeNode)) emit q.nodeResized(QString(n->id), QSizeF(n->size));
        }
    }
    void editBend(const QString& id, QPointF point, int index) {
        const auto* e = graph().edge(id);
        if (!e) return;
        auto edited = *e;
        if (index >= 0 && index < edited.waypoints.size()) edited.waypoints.removeAt(index);
        else {
            const auto path = paths.value(id);
            const int at = insertionIndex(edited.waypoints, path.pointAtPercent(0), path.pointAtPercent(1), point);
            edited.waypoints.insert(at, snapped(point));
        }
        if (q.updateEdge(edited)) q.setSelectedEdge(id);
    }
};

class Canvas::State::Overview final : public QWidget {
public:
    explicit Overview(State& state) : QWidget(&state.q), s(state) {
        setAccessibleName(tr("Workflow minimap"));
        setCursor(Qt::CrossCursor);
        setToolTip(tr("Click or drag to center the viewport"));
        hide();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(s.look.border);
        p.setBrush(s.look.card);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 7, 7);
        if (s.bounds.isEmpty()) return;
        p.setClipRect(rect().adjusted(3, 3, -3, -3));
        const auto map = transform();
        p.setPen(QPen(s.look.gridColor, 1));
        for (const auto& path : std::as_const(s.paths)) p.drawPath(map.map(path));
        for (const auto& n : s.graph().nodes) {
            const auto color = n.accent.isValid() ? n.accent : s.look.muted;
            p.fillRect(map.mapRect(s.layouts.constFind(n.id)->rect), s.state.selected.contains(n.id) ? s.look.selection : color);
        }
        const QRectF viewport(s.q.screenToWorld({}), s.q.screenToWorld(QPointF(s.q.width(), s.q.height())));
        p.setPen(s.look.selection);
        p.setBrush(detail::ringAlpha(s.look.selection, .12));
        p.drawRect(map.mapRect(viewport));
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) center(event->position());
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (event->buttons().testFlag(Qt::LeftButton)) center(event->position());
    }
private:
    QTransform transform() const {
        const auto factor = std::min((width() - 20) / s.bounds.width(), (height() - 20) / s.bounds.height());
        QTransform matrix;
        matrix.translate(width() * .5, height() * .5);
        matrix.scale(factor, factor);
        matrix.translate(-s.bounds.center().x(), -s.bounds.center().y());
        return matrix;
    }
    void center(QPointF point) {
        if (s.bounds.isEmpty()) return;
        s.q.setPan(QRectF(s.q.rect()).center() - transform().inverted().map(point) * s.zoom);
    }
    State& s;
};

void Canvas::State::arrange() {
    // Native editors are clipped to the visible portion of their card. A later
    // card must occlude both the pixels and input region of an earlier editor.
    if (!bodies.isEmpty()) {
        QRegion visible(q.rect());
        for (auto it = graph().nodes.crbegin(); it != graph().nodes.crend(); ++it) {
            const auto& geometry = *layouts.constFind(it->id);
            if (auto* view = bodies.value(it->id)) view->place(it->collapsed ? QRectF{} : geometry.body, zoom, visible);
            visible -= screenRect(geometry.rect).toAlignedRect();
        }
    }
    controls->adjustSize();
    controls->move(10, q.height() - controls->height() - 10);
    if (!panel->isHidden()) { panel->adjustSize(); panel->move(10, 10); }
    if (!minimap->isHidden()) {
        const int width = std::clamp(q.width() / 5, 90, 168);
        minimap->resize(width, width * 5 / 8);
        minimap->move(q.width() - width - 10, q.height() - minimap->height() - 10);
        minimap->update();
        minimap->raise();
    }
    const auto selected = layouts.constFind(q.selectedNode());
    const bool showToolbar = toolbar->row.count() && selected != layouts.cend() &&
                             screenRect(selected->rect).intersects(q.rect());
    toolbar->setVisible(showToolbar);
    if (showToolbar) {
        toolbar->adjustSize();
        const auto box = screenRect(selected->rect);
        const int x = qRound(box.center().x() - toolbar->width() / 2.);
        const int bottom = q.height() - toolbar->height() - 6;
        int y = qRound(box.bottom()) + 8;
        if (y > bottom) y = qRound(box.top()) - toolbar->height() - 8;
        toolbar->move(std::clamp(x, 4, std::max(4, q.width() - toolbar->width() - 4)), std::clamp(y, 4, std::max(4, bottom)));
        toolbar->raise();
    }
    for (auto* item : {controls, toolbar, panel}) { item->raise(); item->update(); }
    q.update();
}

Canvas::Canvas(QWidget* parent) : QFrame(parent), d(std::make_unique<State>(*this)) {
    setFrameShape(QFrame::NoFrame);
    setMinimumSize(320, 220);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Workflow editor"));
    setAccessibleDescription(tr("N cycles nodes, P cycles ports. Shift reverses. C chooses an output or connects an input. Escape cancels. Delete removes the selection. F fits the graph."));
    d->controls = new Overlay(this);
    d->panel = new Overlay(this);
    d->panel->hide();
    d->toolbar = new Overlay(this);
    d->toolbar->hide();
    d->minimap = new State::Overview(*d);
    const auto control = [this](const QString& name, const QString& glyph, auto callback) {
        auto* button = new Button(glyph.isEmpty() ? name : QString{}, d->controls);
        button->setButtonSize(glyph.isEmpty() ? ButtonSize::Xs : ButtonSize::IconXs);
        button->setVariant(Variant::Ghost);
        if (!glyph.isEmpty()) { button->setIcon(werkIcon(glyph)); button->setIconSize({14, 14}); }
        button->setToolTip(name);
        button->setAccessibleName(name);
        d->controls->row.addWidget(button);
        connect(button, &Button::clicked, this, callback);
    };
    control(tr("Zoom out"), "minus", [this] { setZoom(zoom() / 1.2); });
    control(tr("Zoom in"), "plus", [this] { setZoom(zoom() * 1.2); });
    control(tr("Fit"), {}, &Canvas::fitView);
    const auto advance = [this] {
        d->seconds += double(d->clock.nsecsElapsed()) * 1.e-9;
        d->clock.restart();
#ifdef SHADCN_GPU_HOOKS
        if (d->state.edge.isEmpty() && detail::gpu::tick(*this, float(d->seconds))) return;
#endif
        // Node editors and toolbars are unchanged, so leave them alone.
        detail::gpu::repaint(*this);
    };
    connect(&d->animation, &QTimer::timeout, this, advance);
#ifdef SHADCN_GPU_HOOKS
    detail::gpu::add(*this, detail::gpu::Kind::Canvas,
                     [this](cpp3::ui::Frame& frame) { d->drawBackground(frame); },
                     [this](QPainter& painter) { paintContent(painter, true); },
                     [this, advance] {
                         // For animated markers, let the last presentation request
                         // the next texture. The timer covers the first frame,
                         // selected edges and recovery when submissions pause.
                         if (d->state.edge.isEmpty() && detail::gpu::nextFrame(d->animation, d->clock))
                             advance();
                     });
#endif
}
Canvas::~Canvas() = default;

const CanvasGraph& Canvas::graph() const { return d->graph(); }
int Canvas::nodeCount() const noexcept { return static_cast<int>(graph().nodes.size()); }
int Canvas::edgeCount() const noexcept { return static_cast<int>(graph().edges.size()); }
CanvasNodeLayout Canvas::nodeLayout(const QString& id) const { return d->layouts.value(id); }
QPainterPath Canvas::edgePath(const QString& id) const { return d->paths.value(id); }
QRectF Canvas::groupRect(const QString& id) const { return d->groupBounds.value(id); }
QPointF Canvas::worldToScreen(const QPointF& p) const { return p * d->zoom + d->pan; }
QPointF Canvas::screenToWorld(const QPointF& p) const { return (p - d->pan) / d->zoom; }
double Canvas::zoom() const noexcept { return d->zoom; }
QPointF Canvas::pan() const { return d->pan; }
void Canvas::setZoom(double scale) { d->zoomAt(QRectF(rect()).center(), scale); }
void Canvas::setPan(const QPointF& position) {
    if (!finite(position)) return;
    d->follow = false;
    d->pan = position;
    d->arrange();
}
void Canvas::fitView() { d->follow = true; d->fit(); d->arrange(); }
void Canvas::setPanelWidget(QWidget& widget) { d->panel->row.addWidget(&widget); d->panel->show(); d->fit(); d->arrange(); }
void Canvas::setToolbarWidget(QWidget& widget) { d->toolbar->row.addWidget(&widget); d->arrange(); }
void Canvas::setSnapToGrid(bool enabled) { d->snap = enabled; }
bool Canvas::snapToGrid() const { return d->snap; }
void Canvas::setGridSize(double size) {
    if (!std::isfinite(size) || size < 1) return;
    d->gridOverride = d->look.gridSize = size;
    update();
}
double Canvas::gridSize() const { return d->look.gridSize; }
void Canvas::setMinimapVisible(bool visible) { d->minimap->setVisible(visible); d->arrange(); }
bool Canvas::isMinimapVisible() const { return !d->minimap->isHidden(); }
CanvasPreset Canvas::preset() const { return d->look.preset; }
const CanvasAppearance& Canvas::appearance() const { return d->look; }
void Canvas::setPreset(CanvasPreset preset) {
    const bool changed = preset != d->look.preset;
    d->customLook = false;
    d->look = CanvasAppearance::forPreset(preset, *this);
    if (d->gridOverride > 0) d->look.gridSize = d->gridOverride;
    d->refresh();
    if (changed) emit presetChanged(preset);
}
void Canvas::setAppearance(const CanvasAppearance& style) {
    const bool changed = style.preset != preset();
    d->customLook = true;
    d->look = style;
    const auto base = CanvasAppearance::forPreset(style.preset, *this);
    for (auto member : {&CanvasAppearance::background, &CanvasAppearance::gridColor, &CanvasAppearance::card,
                        &CanvasAppearance::header, &CanvasAppearance::border, &CanvasAppearance::foreground,
                        &CanvasAppearance::muted, &CanvasAppearance::selection, &CanvasAppearance::edge}) {
        if (!(style.*member).isValid()) d->look.*member = base.*member;
    }
    for (auto member : {&CanvasAppearance::gridSize, &CanvasAppearance::portRadius, &CanvasAppearance::edgeWidth,
                        &CanvasAppearance::rowHeight, &CanvasAppearance::headerHeight, &CanvasAppearance::padding,
                        &CanvasAppearance::cornerRadius}) {
        if (!std::isfinite(style.*member) || style.*member < 0) d->look.*member = base.*member;
    }
    d->look.gridSize = std::max(1., d->look.gridSize);
    d->look.titlePixels = std::max(1, d->look.titlePixels);
    d->look.bodyPixels = std::max(1, d->look.bodyPixels);
    d->refresh();
    if (changed) emit presetChanged(style.preset);
}

bool Canvas::canUndo() const { return !d->past.isEmpty(); }
bool Canvas::canRedo() const { return !d->future.isEmpty(); }
void Canvas::clearHistory() { d->past.clear(); d->future.clear(); emit historyChanged(); }
void Canvas::undo() {
    d->cancelDrag();
    if (!canUndo()) return d->refresh();
    d->future.append(d->state);
    d->apply(d->past.takeLast());
}
void Canvas::redo() {
    d->cancelDrag();
    if (!canRedo()) return d->refresh();
    d->past.append(d->state);
    d->apply(d->future.takeLast());
}

bool Canvas::setGraph(const CanvasGraph& graph, QString* error) { return d->commit(graph, false, true, error); }
QByteArray Canvas::exportJson() const { return QJsonDocument(graph().toJson()).toJson(QJsonDocument::Indented); }
bool Canvas::importJson(const QByteArray& json, QString* error) {
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(json, &parse);
    if (!doc.isObject()) {
        if (error) *error = parse.error == QJsonParseError::NoError ? tr("Expected a graph object.") : parse.errorString();
        return false;
    }
    const auto next = CanvasGraph::fromJson(doc.object(), error);
    return next && setGraph(*next, error);
}
void Canvas::addNode(const CanvasNodeData& node) {
    auto next = graph();
    next.nodes.append(node);
    d->commit(std::move(next));
}
bool Canvas::updateNode(const CanvasNodeData& node) {
    auto next = graph();
    for (auto& n : next.nodes) if (n.id == node.id) {
        n = node;
        return d->commit(std::move(next));
    }
    return false;
}
void Canvas::removeNode(const QString& id) { d->erase({id}); }
void Canvas::clearNodes() { d->commit({}); }
bool Canvas::setNodePosition(const QString& id, const QPointF& position) {
    const auto* n = graph().node(id);
    if (!n || !finite(position)) return false;
    auto next = *n;
    next.position = position;
    if (!updateNode(next)) return false;
    emit nodeMoved(next.id, next.position);
    return true;
}
bool Canvas::setNodeSize(const QString& id, const QSizeF& size) {
    const auto* n = graph().node(id);
    if (!n || !n->resizable || size.isEmpty()) return false;
    auto next = *n;
    next.size = size;
    if (!updateNode(next)) return false;
    emit nodeResized(next.id, next.size);
    return true;
}
bool Canvas::setNodeCollapsed(const QString& id, bool collapsed) {
    const auto* n = graph().node(id);
    if (!n) return false;
    auto next = *n;
    next.collapsed = collapsed;
    return updateNode(next);
}
bool Canvas::setNodeData(const QString& id, const QJsonObject& data) {
    auto next = graph();
    for (auto& n : next.nodes) if (n.id == id) {
        n.data = data;
        return d->commit(std::move(next), true);
    }
    return false;
}
void Canvas::setNodePainter(const QString& kind, NodePainter paint) {
    if (!paint) d->painters.remove(kind); else d->painters.insert(kind, std::move(paint));
    update();
}
void Canvas::setNodeWidgetFactory(const QString& kind, WidgetFactory create) {
    if (create) d->factories.insert(kind, std::move(create)); else d->factories.remove(kind);
    for (const auto& n : graph().nodes) {
        if (n.kind != kind) continue;
        if (auto* widget = d->bodies.value(n.id); widget && widget->direct) continue;
        d->discard(n.id);
        d->create(n);
    }
    d->arrange();
}
bool Canvas::setNodeWidget(const QString& id, QWidget* widget) {
    if (!graph().node(id)) return false;
    if (widget && (widget == this || widget->parentWidget() || widget->isAncestorOf(this) || widget->graphicsProxyWidget())) return false;
    d->discard(id);
    if (widget) d->bodies.insert(id, new NodeBody(this, id, widget, true));
    d->arrange();
    return true;
}
QWidget* Canvas::nodeWidget(const QString& id) const {
    if (auto* view = d->bodies.value(id)) return view->widget();
    return nullptr;
}

void Canvas::setWheelPolicy(CanvasWheelPolicy policy) { d->wheel = policy; }
CanvasWheelPolicy Canvas::wheelPolicy() const { return d->wheel; }
double Canvas::nodeScrollOffset(const QString& id) const {
    const auto* text = d->textFor(id);
    return text && text->maximum > 0 ? text->offset : 0;
}
double Canvas::nodeScrollMaximum(const QString& id) const {
    const auto* text = d->textFor(id);
    return text ? text->maximum : 0;
}

void Canvas::setEdgeAnimation(CanvasEdgeAnimation mode) {
    if (mode == d->mode) return;
    d->mode = mode;
    d->timeAnimation();
    update();
}
CanvasEdgeAnimation Canvas::edgeAnimation() const { return d->mode; }
bool Canvas::edgeAnimated(const QString& id) const { return d->animated.contains(id); }

bool Canvas::setNodeOutput(const QString& id, const QString& content, const QString& footer, CanvasNodeStatus status) {
    const auto* current = graph().node(id);
    if (!current) return false;
    const bool transition = current->status != status;
    if (!transition && current->content == content && current->footer == footer) return true;
    const bool resized = current->footer.isEmpty() != footer.isEmpty();
    const auto patch = [&](Snapshot& snapshot) {
        if (!snapshot.graph.node(id)) return;
        for (auto& n : snapshot.graph.nodes) if (n.id == id) {
            n.content = content;
            n.footer = footer;
            n.status = status;
            break;
        }
    };
    patch(d->state);
    patch(d->before);
    if (transition || status != CanvasNodeStatus::Running) {
        for (auto& snapshot : d->past) patch(snapshot);
        for (auto& snapshot : d->future) patch(snapshot);
    }
    if (transition) d->timeAnimation();
    // Streamed text does not change ports, routes or editor bounds.
    if (resized) {
        d->rebuild();
        d->arrange();
    } else {
        update();
    }
    emit graphChanged();
    return true;
}

void Canvas::setDefaultEdge(const CanvasEdgeData& defaults) { d->defaults = defaults; }
void Canvas::setConnectionValidator(ConnectionValidator validator) { d->validator = std::move(validator); }
bool Canvas::canConnect(const CanvasEdgeData& edge, QString* error) const {
    if (!graph().canConnect(edge, error)) return false;
    if (!d->validator || d->validator(edge)) return true;
    if (error) *error = tr("Connection rejected by the application.");
    return false;
}
bool Canvas::connectPorts(const QString& source, const QString& output, const QString& target, const QString& input) {
    auto e = d->defaults;
    e.id = uniqueId(source + "->" + target, graph().edges);
    e.sourceId = source;
    e.targetId = target;
    e.sourcePort = output;
    e.targetPort = input;
    auto next = graph();
    next.edges.append(e);
    QString error;
    if (!d->commit(std::move(next), false, false, &error)) { emit connectionRejected(error); return false; }
    emit nodesConnected(e.sourceId, e.targetId);
    emit portsConnected(e.sourceId, e.sourcePort, e.targetId, e.targetPort);
    return true;
}
void Canvas::addEdge(const CanvasEdgeData& edge) {
    auto next = graph();
    next.edges.append(edge);
    QString error;
    if (!d->commit(std::move(next), false, false, &error)) emit connectionRejected(error);
}
bool Canvas::updateEdge(const CanvasEdgeData& edge) {
    auto next = graph();
    for (auto& e : next.edges) if (e.id == edge.id) {
        e = edge;
        return d->commit(std::move(next));
    }
    return false;
}
void Canvas::removeEdge(const QString& id) { if (!id.isEmpty()) d->erase({}, id); }
void Canvas::clearEdges() {
    auto next = graph();
    next.edges.clear();
    d->commit(std::move(next));
}
bool Canvas::addGroup(const CanvasGroupData& group) {
    auto next = graph();
    next.groups.append(group);
    return d->commit(std::move(next));
}
bool Canvas::groupSelection(const QString& title) {
    if (d->state.selected.size() < 2) return false;
    return addGroup({uniqueId("group", graph().groups), title.isEmpty() ? tr("Group") : title, d->state.selected});
}
void Canvas::ungroup(const QString& id) {
    auto next = graph();
    next.groups.removeIf([&](const auto& item) { return item.id == id; });
    d->commit(std::move(next));
}
void Canvas::setSelectedNode(const QString& id) { setSelectedNodes({id}); }
QString Canvas::selectedNode() const { return d->state.selected.value(0); }
void Canvas::setSelectedNodes(const QStringList& ids) {
    QStringList found;
    for (const auto& id : ids) if (graph().node(id) && !found.contains(id)) found.append(id);
    d->select(found);
}
QStringList Canvas::selectedNodes() const { return d->state.selected; }
void Canvas::setSelectedEdge(const QString& id) { d->select({}, graph().edge(id) ? id : QString{}); }
QString Canvas::selectedEdge() const { return d->state.edge; }
void Canvas::selectAll() {
    QStringList ids;
    for (const auto& n : graph().nodes) ids.append(n.id);
    d->select(ids);
}
void Canvas::deleteSelection() { d->erase(d->state.selected, d->state.edge); }

void Canvas::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    d->fit();
    d->arrange();
}
void Canvas::showEvent(QShowEvent* event) {
    QFrame::showEvent(event);
    d->timeAnimation();
    d->arrange();
}
void Canvas::hideEvent(QHideEvent* event) {
    d->animation.stop();
    d->cancelDrag();
    QFrame::hideEvent(event);
}
void Canvas::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        if (!d->customLook) setPreset(preset());
        else d->refresh();
    }
}
void Canvas::focusInEvent(QFocusEvent* event) {
    setProperty("shadcnFocusVisible", detail::isKeyboardFocus(event->reason()));
    QFrame::focusInEvent(event);
    update();
}
void Canvas::focusOutEvent(QFocusEvent* event) {
    QFrame::focusOutEvent(event);
    update();
}
bool Canvas::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        const auto* gesture = static_cast<QNativeGestureEvent*>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            d->zoomAt(gesture->position(), zoom() * (1. + gesture->value()));
            return true;
        }
    } else if (event->type() == QEvent::ToolTip) {
        const auto* help = static_cast<QHelpEvent*>(event);
        const auto socket = d->socketAt(help->pos());
        if (const auto* item = d->socket(socket)) {
            const auto& port = item->port;
            const auto name = port.label.isEmpty() ? port.id : port.label;
            const auto kind = port.direction == CanvasPortDirection::Input ? tr("Input") : tr("Output");
            QString tip = tr("%1: %2").arg(kind, name);
            if (!port.type.isEmpty()) tip += QStringLiteral(" · ") + port.type;
            if (!port.enabled) tip += tr(" (disabled)");
            QToolTip::showText(help->globalPos(), tip.toHtmlEscaped(), this);
            return true;
        }
    } else if (event->type() == QEvent::Leave && d->drag == State::Drag::None) {
        d->hover = {};
        update();
    }
    return QFrame::event(event);
}

void Canvas::mousePressEvent(QMouseEvent* event) {
    using Drag = State::Drag;
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) {
        QFrame::mousePressEvent(event);
        return;
    }
    d->resetKeyboard();
    setFocus(Qt::MouseFocusReason);
    d->mouse = event->position();
    const auto point = screenToWorld(d->mouse);
    const bool extend = event->modifiers().testFlag(Qt::ShiftModifier);
    const auto handle = d->socketAt(d->mouse);
    const auto node = d->nodeAt(d->mouse);
    if (event->button() == Qt::MiddleButton) {
        d->begin(Drag::Pan);
    } else if (handle.valid()) {
        if (!d->socket(handle)->port.enabled) return;
        d->begin(Drag::Connect);
        d->origin = d->hover = handle;
        setCursor(Qt::CrossCursor);
        update();
        return;
    } else if (!node.isEmpty()) {
        const auto layout = nodeLayout(node);
        if (layout.collapse.contains(point)) {
            setNodeCollapsed(node, !graph().node(node)->collapsed);
            return;
        }
        if (extend) {
            auto ids = selectedNodes();
            if (ids.removeOne(node)) { setSelectedNodes(ids); return; }
            ids.prepend(node);
            setSelectedNodes(ids);
        } else if (!d->state.selected.contains(node)) {
            setSelectedNode(node);
        }
        if (layout.resize.contains(point)) {
            d->begin(Drag::Resize, node);
            setCursor(Qt::SizeFDiagCursor);
            return;
        }
        d->begin(Drag::Move, node);
    } else if (const int index = d->bendAt(d->mouse); index >= 0) {
        d->begin(Drag::Bend);
        d->bend = index;
    } else if (const auto id = d->edgeAt(d->mouse); !id.isEmpty()) {
        setSelectedEdge(id);
        return;
    } else if (const auto* group = d->groupAt(d->mouse)) {
        const auto ids = group->nodeIds;
        setSelectedNodes(ids);
        d->begin(Drag::Move, ids.first());
    } else if (extend) {
        d->begin(Drag::Marquee);
        setCursor(Qt::CrossCursor);
        return;
    } else {
        d->select({});
        d->begin(Drag::Pan);
    }
    setCursor(Qt::ClosedHandCursor);
}

void Canvas::mouseMoveEvent(QMouseEvent* event) {
    using Drag = State::Drag;
    const auto delta = event->position() - d->mouse;
    d->mouse = event->position();
    switch (d->drag) {
    case Drag::Connect:
        d->hover = d->socketAt(d->mouse, 18);
        update();
        return;
    case Drag::Move:
    case Drag::Resize:
    case Drag::Bend:
        d->dragTo(d->mouse);
        return;
    case Drag::Pan: setPan(pan() + delta); return;
    case Drag::Marquee: update(); return;
    case Drag::None: break;
    }
    const auto previous = d->hover;
    d->hover = d->socketAt(d->mouse);
    if (previous != d->hover) update();
    if (const auto* item = d->socket(d->hover)) setCursor(item->port.enabled ? Qt::CrossCursor : Qt::ForbiddenCursor);
    else if (const auto node = d->nodeAt(d->mouse); !node.isEmpty()) {
        const auto& layout = *d->layouts.constFind(node);
        const auto point = screenToWorld(d->mouse);
        setCursor(layout.resize.contains(point) ? Qt::SizeFDiagCursor :
                  layout.collapse.contains(point) ? Qt::PointingHandCursor : Qt::OpenHandCursor);
    } else if (d->bendAt(d->mouse) >= 0 || d->groupAt(d->mouse)) setCursor(Qt::OpenHandCursor);
    else if (!d->edgeAt(d->mouse).isEmpty()) setCursor(Qt::PointingHandCursor);
    else unsetCursor();
}

void Canvas::mouseReleaseEvent(QMouseEvent* event) {
    using Drag = State::Drag;
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) return;
    const auto pos = event->position();
    const auto drag = d->drag;
    if (drag == Drag::Move || drag == Drag::Resize || drag == Drag::Bend) {
        if (pos != d->mouse) d->dragTo(pos);
        // Interactive previews never populate the history. Commit just the final graph.
        const auto result = graph();
        d->cancelDrag();
        if (!d->commit(result)) d->refresh();
    } else if (drag == Drag::Connect) {
        const auto start = d->origin;
        d->cancelDrag();
        d->connectTo(start, pos);
    } else if (drag == Drag::Marquee) {
        const auto area = QRectF(screenToWorld(d->start), screenToWorld(pos)).normalized();
        auto ids = d->before.selected;
        for (const auto& node : graph().nodes)
            if (area.intersects(d->layouts.constFind(node.id)->rect) && !ids.contains(node.id)) ids.append(node.id);
        d->cancelDrag();
        setSelectedNodes(ids);
    } else d->cancelDrag();
    d->mouse = pos;
    update();
}

void Canvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    const auto pos = event->position();
    const auto id = d->nodeAt(pos);
    if (!id.isEmpty()) {
        if (nodeLayout(id).header.contains(screenToWorld(pos))) setNodeCollapsed(id, !graph().node(id)->collapsed);
        return;
    }
    if (const int index = d->bendAt(pos); index >= 0) d->editBend(selectedEdge(), screenToWorld(pos), index);
    else if (const auto edge = d->edgeAt(pos); !edge.isEmpty()) d->editBend(edge, screenToWorld(pos), -1);
}

void Canvas::wheelEvent(QWheelEvent* event) {
    event->accept();
    const auto policy = d->wheel;
    const bool modified = event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
    auto* text = d->textFor(d->nodeAt(event->position()));
    const bool overflow = text && text->maximum > 0;
    auto action = modified ? policy.modified : overflow ? policy.overflow : policy.background;
    const auto pixels = event->pixelDelta();
    const auto angle = event->angleDelta();
    if (action == CanvasWheelAction::Scroll && overflow) {
        // Trackpads report screen pixels, while wheel notches advance logical text lines.
        const double dy = pixels.isNull() ? angle.y() / 120. * QApplication::wheelScrollLines() *
            QFontMetricsF(text->font).lineSpacing() : pixels.y() / zoom();
        if (dy == 0 || d->scroll(*text, -dy) || !policy.chain) return;
        action = policy.background;
    }
    if (action == CanvasWheelAction::Zoom) {
        const auto dy = angle.isNull() ? pixels.y() : angle.y();
        d->zoomAt(event->position(), zoom() * std::exp(dy / 1200.));
    } else if (action == CanvasWheelAction::Pan) {
        setPan(pan() + (pixels.isNull() ? QPointF(angle) / 2. : QPointF(pixels)));
    }
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    if (key == Qt::Key_Escape) {
        d->resetKeyboard();
        update();
        if (d->drag == State::Drag::None) d->select({});
        else { d->cancelDrag(); d->arrange(); }
        return;
    }
    if (d->drag != State::Drag::None) return;
    if (!event->modifiers() && (key == Qt::Key_PageUp || key == Qt::Key_PageDown)) {
        if (auto* text = d->textFor(selectedNode()); text && text->maximum > 0) {
            const auto page = (text->height - text->maximum) * .9;
            d->scroll(*text, key == Qt::Key_PageUp ? -page : page);
            return;
        }
    }
    if (!event->modifiers() || event->modifiers() == Qt::ShiftModifier) {
        const bool backwards = event->modifiers().testFlag(Qt::ShiftModifier);
        if (key == Qt::Key_N) return d->cycleNode(backwards);
        if (key == Qt::Key_P) return d->cyclePort(backwards);
        if (key == Qt::Key_C && !backwards) return d->activatePort();
    }
    if (event->matches(QKeySequence::Undo)) return undo();
    if (event->matches(QKeySequence::Redo)) return redo();
    if (event->matches(QKeySequence::SelectAll)) return selectAll();
    if (key == Qt::Key_Delete || key == Qt::Key_Backspace) return deleteSelection();
    if (key == Qt::Key_G && event->modifiers().testFlag(Qt::ControlModifier)) {
        if (event->modifiers().testFlag(Qt::ShiftModifier)) {
            for (const auto& group : graph().groups) if (group.nodeIds.contains(selectedNode())) {
                ungroup(QString(group.id));
                break;
            }
        } else groupSelection();
        return;
    }
    if (key == Qt::Key_F && !event->modifiers()) return fitView();
    if (key == Qt::Key_M && !event->modifiers()) return setMinimapVisible(!isMinimapVisible());
    if (key == Qt::Key_Plus || key == Qt::Key_Equal) return setZoom(zoom() * 1.2);
    if (key == Qt::Key_Minus) return setZoom(zoom() / 1.2);
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && !selectedNode().isEmpty()) {
        setNodeCollapsed(selectedNode(), !graph().node(selectedNode())->collapsed);
        return;
    }
    if (key >= Qt::Key_Left && key <= Qt::Key_Down) {
        const double distance = snapToGrid() ? gridSize() : event->modifiers().testFlag(Qt::ShiftModifier) ? 10. : 1.;
        const QPointF delta = QPointF((key == Qt::Key_Right) - (key == Qt::Key_Left),
                                      (key == Qt::Key_Down) - (key == Qt::Key_Up)) * distance;
        if (d->state.selected.isEmpty()) setPan(pan() - delta * 10);
        else {
            d->begin(State::Drag::Move, selectedNode());
            d->dragTo(d->start + delta * zoom());
            const auto result = graph();
            d->cancelDrag();
            if (!d->commit(result)) d->refresh();
        }
        return;
    }
    QFrame::keyPressEvent(event);
}

void Canvas::contextMenuEvent(QContextMenuEvent* event) {
    const auto pos = event->reason() == QContextMenuEvent::Keyboard ? rect().center() : event->pos();
    const auto world = screenToWorld(pos);
    const auto nodeId = d->nodeAt(pos);
    const auto edgeId = nodeId.isEmpty() ? d->edgeAt(pos) : QString{};
    if (!nodeId.isEmpty() && !d->state.selected.contains(nodeId)) setSelectedNode(nodeId);
    else if (!edgeId.isEmpty()) setSelectedEdge(edgeId);
    else if (const auto* group = d->groupAt(pos)) setSelectedNodes(group->nodeIds);
    auto* menu = new DropdownMenu(this);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    if (const auto* node = graph().node(selectedNode())) {
        const auto id = node->id;
        menu->addItem(node->collapsed ? tr("Expand node") : tr("Collapse node"), [this, id] {
            if (const auto* n = graph().node(id)) setNodeCollapsed(id, !n->collapsed);
        });
        if (d->state.selected.size() > 1) menu->addItem(tr("Group selection"), [this] { groupSelection(); });
        for (const auto& group : graph().groups) if (group.nodeIds.contains(id)) {
            menu->addItem(tr("Ungroup"), [this, key = group.id] { ungroup(key); });
            break;
        }
    }
    if (const auto* edge = graph().edge(selectedEdge())) {
        const int index = d->bendAt(pos);
        menu->addItem(index < 0 ? tr("Insert routing point") : tr("Remove routing point"),
                      [this, id = edge->id, world, index] { d->editBend(id, world, index); });
        if (!edge->waypoints.isEmpty()) menu->addItem(tr("Reset route"), [this, id = edge->id] {
            if (const auto* item = graph().edge(id)) {
                auto edited = *item;
                edited.waypoints.clear();
                updateEdge(edited);
            }
        });
    }
    if (!selectedNode().isEmpty() || !selectedEdge().isEmpty()) {
        menu->addItem(tr("Delete selection"), [this] { deleteSelection(); });
        menu->addSeparatorLine();
    }
    menu->addItem(tr("Undo"), [this] { undo(); }).setEnabled(canUndo());
    menu->addItem(tr("Redo"), [this] { redo(); }).setEnabled(canRedo());
    menu->addSeparatorLine();
    menu->addItem(tr("Fit graph"), [this] { fitView(); });
    menu->addCheckboxItem(tr("Snap to grid"), snapToGrid(), [this](bool on) { setSnapToGrid(on); });
    menu->addCheckboxItem(tr("Minimap"), isMinimapVisible(), [this](bool on) { setMinimapVisible(on); });
    emit contextMenuRequested(menu, world);
    menu->popup(mapToGlobal(pos));
    event->accept();
}

void Canvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    paintContent(p, false);
}

void Canvas::paintContent(QPainter& p, bool gpu) {
    p.setRenderHint(QPainter::Antialiasing);
    const auto& style = d->look;
    const QRectF frame = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
    QPainterPath clip;
    clip.addRoundedRect(frame, 10, 10);
    if (!gpu) p.fillPath(clip, style.background);
    p.save();
    p.setClipPath(clip);
    if (!gpu && style.grid != CanvasGrid::None) {
        double step = style.gridSize * zoom();
        while (step < 12) step *= 2.;
        p.setPen(QPen(style.gridColor, 1));
        p.setBrush(style.gridColor);
        const double x0 = std::fmod(d->pan.x(), step), y0 = std::fmod(d->pan.y(), step);
        if (style.grid == CanvasGrid::Dots) {
            p.setPen(Qt::NoPen);
            for (double y = y0; y < height(); y += step)
                for (double x = x0; x < width(); x += step) p.drawEllipse(QPointF(x, y), .9, .9);
        } else {
            for (double y = y0; y < height(); y += step) p.drawLine(QLineF(0, y, width(), y));
            for (double x = x0; x < width(); x += step) p.drawLine(QLineF(x, 0, x, height()));
        }
    }
    p.translate(d->pan);
    p.scale(zoom(), zoom());
    const auto viewport = QRectF(screenToWorld({}), screenToWorld({double(width()), double(height())}));
    for (const auto& group : graph().groups) {
        const auto box = d->groupBounds.value(group.id);
        const auto color = group.color.isValid() ? group.color : style.selection;
        p.setPen(QPen(detail::ringAlpha(color, .65), 1. / zoom(), Qt::DashLine));
        p.setBrush(gpu ? QBrush(Qt::NoBrush) : QBrush(detail::ringAlpha(color, .06)));
        p.drawRoundedRect(box, 10, 10);
        auto f = font();
        f.setPixelSize(style.titlePixels);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(style.foreground);
        p.drawText(QRectF(box.left() + 12, box.top(), box.width() - 24, 30), Qt::AlignVCenter | Qt::AlignLeft, group.title);
    }
    for (const auto& edge : graph().edges) {
        const auto& path = *d->paths.constFind(edge.id);
        if (!path.controlPointRect().adjusted(-32, -32, 32, 32).intersects(viewport)) continue;
        const bool selected = d->state.edge == edge.id;
        const bool gpuStroke = gpu && !selected && edge.style != CanvasEdgeStyle::Temporary;
        const auto arrows = edge.arrows == CanvasArrow::Auto ? style.arrows : edge.arrows;
        if (gpuStroke && edge.label.isEmpty() && arrows == CanvasArrow::None) continue;
        auto visible = edge;
        if (visible.style != CanvasEdgeStyle::Temporary)
            visible.style = d->animated.contains(edge.id) ? CanvasEdgeStyle::Animated : CanvasEdgeStyle::Solid;
        detail::paintCanvasEdge(p, visible, path, style, selected, d->seconds, zoom(), gpuStroke);
    }
    const auto* from = d->socket(d->origin);
    const auto* target = d->socket(d->hover);
    const bool rejected = from && target && d->origin != d->hover &&
        (from->port.direction == target->port.direction || !canConnect(d->candidate(d->origin, d->hover)));
    for (const auto& n : graph().nodes) {
        const auto& geometry = *d->layouts.constFind(n.id);
        if (!geometry.rect.adjusted(-20, -20, 20, 20).intersects(viewport)) continue;
        const bool selected = d->state.selected.contains(n.id);
        if (const auto paint = d->painters.value(n.kind)) {
            p.save();
            paint(p, n, geometry, selected);
            p.restore();
        } else detail::paintCanvasNode(p, n, geometry, style, selected, d->textFor(n));
        for (const auto& item : geometry.ports) {
            const Socket handle{n.id, item.port.id};
            detail::paintCanvasPort(p, item, style, handle == d->hover || handle == d->origin ||
                                    handle == d->keyboardPort || handle == d->keyboardSource,
                                    rejected && handle == d->hover, zoom());
        }
    }
    if (d->drag == State::Drag::Connect && from) {
        const bool backwards = from->port.direction == CanvasPortDirection::Input;
        const bool snapped = target && !rejected && d->origin != d->hover;
        const auto point = snapped ? target->center : screenToWorld(d->mouse);
        const auto side = snapped ? target->port.side : (backwards ? CanvasPortSide::Right : CanvasPortSide::Left);
        const auto route = d->defaults.route == CanvasEdgeRoute::Auto ? style.route : d->defaults.route;
        const auto path = backwards ? detail::routeCanvasEdge(point, side, from->center, from->port.side, route, {})
                                    : detail::routeCanvasEdge(from->center, from->port.side, point, side, route, {});
        p.strokePath(path, QPen(rejected ? QColor(203, 62, 74) : style.selection, 1.5 / zoom(), Qt::DashLine));
    }
    p.restore();
    if (d->drag == State::Drag::Marquee) {
        p.setPen(style.selection);
        p.setBrush(detail::ringAlpha(style.selection, .1));
        p.drawRect(QRectF(d->start, d->mouse).normalized());
    }
    p.strokePath(clip, QPen(hasFocus() && property("shadcnFocusVisible").toBool() ? style.selection : style.border));
}
} // namespace shadcn
