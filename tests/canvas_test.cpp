// SPDX-License-Identifier: MIT
#include <QApplication>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPainterPathStroker>
#include <QPointer>
#include <QSignalSpy>
#include <QTest>
#include <QWheelEvent>
#include <shadcn/canvas.hpp>
#include <shadcn/widgets.hpp>

using namespace shadcn;
using namespace Qt::StringLiterals;

namespace {

CanvasGraph portGraph() {
    CanvasNodeData source{u"a"_s, u"Source"_s, {}, {}, {}, {40, 60}};
    source.ports = {
        {u"text"_s, CanvasPortDirection::Output, {}, u"text"_s, CanvasPortSide::Right, 0.25},
        {u"image"_s, CanvasPortDirection::Output, {}, u"image"_s, CanvasPortSide::Right, 0.75},
    };
    CanvasNodeData target{u"b"_s, u"Target"_s, {}, {}, {}, {400, 60}};
    target.ports = {
        {u"prompt"_s, CanvasPortDirection::Input, {}, u"text"_s, CanvasPortSide::Left, 0.75},
        {u"picture"_s, CanvasPortDirection::Input, {}, u"image"_s, CanvasPortSide::Left, 0.25},
    };
    target.ports.last().maxConnections = 1;
    return {{source, target}, {}, {}};
}

void showCanvas(Canvas& canvas) {
    canvas.resize(840, 480);
    canvas.show();
    QApplication::processEvents();
}

QPoint screen(const Canvas& canvas, QPointF world) {
    return canvas.worldToScreen(world).toPoint();
}

void drag(Canvas& canvas, QPoint from, QPoint to) {
    QTest::mousePress(&canvas, Qt::LeftButton, {}, from);
    QTest::mouseMove(&canvas, (from + to) / 2);
    QTest::mouseMove(&canvas, to);
    QTest::mouseRelease(&canvas, Qt::LeftButton, {}, to);
}

} // namespace

class CanvasTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void scrollOverflowWithinCard() {
        Canvas canvas;
        auto graph = portGraph();
        for (int i = 0; i < 80; ++i) graph.nodes[0].content += QString::number(i) + " row\n";
        graph.nodes[1].content = "short";
        QVERIFY(canvas.setGraph(graph));
        canvas.clearHistory();
        showCanvas(canvas);
        const auto a = screen(canvas, canvas.nodeLayout("a").header.center());
        const auto b = screen(canvas, canvas.nodeLayout("b").header.center());
        const auto pan = canvas.pan();
        const auto zoom = canvas.zoom();
        const auto wheel = [&](QPoint pos, int pixels, int notch = 0, Qt::KeyboardModifiers keys = {}) {
            QWheelEvent e(pos, canvas.mapToGlobal(pos), {0,pixels}, {0,notch}, {}, keys, Qt::ScrollUpdate, false);
            QApplication::sendEvent(&canvas, &e);
            QVERIFY(e.isAccepted());
        };
        QVERIFY(canvas.nodeScrollMaximum("a") > 500);
        QCOMPARE(canvas.nodeScrollMaximum("b"), 0.);
        wheel(a, 100);
        const auto initial = canvas.grab().toImage();
        wheel(a, -36);
        QCOMPARE(canvas.nodeScrollOffset("a"), 36. / zoom);
        QVERIFY(initial != canvas.grab().toImage());
        wheel(a, 0, -120);
        QVERIFY(canvas.nodeScrollOffset("a") > 36. / zoom);
        wheel(a, -50000);
        wheel(a, -30);
        QCOMPARE(canvas.nodeScrollOffset("a"), canvas.nodeScrollMaximum("a"));
        QCOMPARE(canvas.pan(), pan);
        QCOMPARE(canvas.zoom(), zoom);
        QVERIFY(!canvas.canUndo());
        auto policy = canvas.wheelPolicy();
        policy.chain = true;
        canvas.setWheelPolicy(policy);
        wheel(a, -10);
        QCOMPARE(canvas.pan(), pan + QPointF(0,-10));
        canvas.setPan(pan);
        wheel(b, -22);
        QCOMPARE(canvas.pan(), pan + QPointF(0,-22));
        canvas.setPan(pan);
        wheel(a, 0, 120, Qt::ControlModifier);
        QVERIFY(canvas.zoom() > zoom);
        QVERIFY(canvas.setNodeOutput("a", "done", {}, CanvasNodeStatus::Succeeded));
        QCOMPARE(canvas.nodeScrollMaximum("a"), 0.);
        QCOMPARE(canvas.nodeScrollOffset("a"), 0.);
    }

    void activityIsPresentationOnly() {
        Canvas canvas;
        auto graph = portGraph();
        graph.edges = {{"edge", "a", "b", {}, CanvasEdgeStyle::Animated, "text", "prompt"}};
        QVERIFY(canvas.setGraph(graph));
        canvas.clearHistory();
        showCanvas(canvas);
        canvas.setEdgeAnimation(CanvasEdgeAnimation::Always);
        QVERIFY(!canvas.edgeAnimated("edge")); // reduced motion
        install(canvas, Theme::neutral(ColorMode::Light), MotionPolicy::Full);
        canvas.setEdgeAnimation(CanvasEdgeAnimation::Active);
        QVERIFY(!canvas.edgeAnimated("edge"));
        const auto pan = canvas.pan();
        QVERIFY(canvas.setNodeOutput("b", "partial", "Receiving", CanvasNodeStatus::Running));
        QVERIFY(canvas.edgeAnimated("edge"));
        QSignalSpy changes(&canvas, &Canvas::graphChanged);
        QVERIFY(canvas.setNodeOutput("b", "partial", "Receiving", CanvasNodeStatus::Running));
        QCOMPARE(changes.count(), 0);
        QVERIFY(canvas.setNodeOutput("b", "more", "Receiving", CanvasNodeStatus::Running));
        QCOMPARE(changes.count(), 1);
        QCOMPARE(canvas.graph().node("b")->content, QString("more"));
        canvas.setEdgeAnimation(CanvasEdgeAnimation::Never);
        QVERIFY(!canvas.edgeAnimated("edge"));
        canvas.setEdgeAnimation(CanvasEdgeAnimation::Active);
        QVERIFY(canvas.setNodeOutput("b", "final", "Done", CanvasNodeStatus::Succeeded));
        QVERIFY(!canvas.edgeAnimated("edge"));
        QCOMPARE(canvas.graph().node("b")->content, QString("final"));
        QCOMPARE(canvas.pan(), pan);
        QCOMPARE(graph.edges, canvas.graph().edges);
        QVERIFY(!canvas.canUndo());
    }

    void keyboardConnectsNamedPorts() {
        Canvas canvas;
        QVERIFY(canvas.setGraph(portGraph()));
        showCanvas(canvas);
        QTest::keyClick(&canvas, Qt::Key_N, Qt::ShiftModifier);
        QCOMPARE(canvas.selectedNode(), u"b"_s);
        QTest::keyClick(&canvas, Qt::Key_N);
        QCOMPARE(canvas.selectedNode(), u"a"_s);
        QTest::keyClick(&canvas, Qt::Key_P);
        QTest::keyClick(&canvas, Qt::Key_C);
        QTest::keyClick(&canvas, Qt::Key_N);
        QTest::keyClick(&canvas, Qt::Key_P, Qt::ShiftModifier);
        QSignalSpy rejected(&canvas, &Canvas::connectionRejected);
        QTest::keyClick(&canvas, Qt::Key_C);
        QCOMPARE(rejected.size(), 1);
        QVERIFY(canvas.graph().edges.isEmpty());
        QTest::keyClick(&canvas, Qt::Key_P);
        QTest::keyClick(&canvas, Qt::Key_C);
        QCOMPARE(canvas.graph().edges.size(), 1);
        QCOMPARE(canvas.graph().edges.first().sourcePort, u"text"_s);
        QCOMPARE(canvas.graph().edges.first().targetPort, u"prompt"_s);
        canvas.undo();
        QVERIFY(canvas.graph().edges.isEmpty());
    }

    void dragConnectsNamedPortsUnderZoomAndPan() {
        Canvas canvas;
        const auto graph = portGraph();
        QVERIFY(canvas.setGraph(graph));
        showCanvas(canvas);
        canvas.setZoom(1.25);
        canvas.setPan({32, 16});
        const auto source = canvas.nodeLayout(u"a"_s);
        const auto target = canvas.nodeLayout(u"b"_s);
        QCOMPARE(source.ports.size(), 2);
        QCOMPARE(target.ports.size(), 2);
        QSignalSpy connected(&canvas, &Canvas::portsConnected);
        drag(canvas, screen(canvas, source.ports[1].center), screen(canvas, target.ports[1].center));

        QCOMPARE(connected.count(), 1);
        QCOMPARE(canvas.edgeCount(), 1);
        const auto& edge = canvas.graph().edges.first();
        QCOMPARE(edge.sourceId, u"a"_s);
        QCOMPARE(edge.sourcePort, u"image"_s);
        QCOMPARE(edge.targetId, u"b"_s);
        QCOMPARE(edge.targetPort, u"picture"_s);
        QVERIFY(canvas.graph().nodes == graph.nodes);
    }

    void namedPortsEnforceTypesDuplicatesCapacityAndHostPolicy() {
        Canvas canvas;
        auto graph = portGraph();
        auto other = graph.nodes.first();
        other.id = u"c"_s;
        other.position = {40, 240};
        graph.nodes.append(other);
        QVERIFY(canvas.setGraph(graph));
        QSignalSpy connected(&canvas, &Canvas::portsConnected);
        QVERIFY(!canvas.connectPorts(u"a"_s, u"text"_s, u"b"_s, u"picture"_s));
        QVERIFY(canvas.connectPorts(u"a"_s, u"text"_s, u"b"_s, u"prompt"_s));
        // Neither text port has a capacity limit; only the identical link is forbidden.
        QVERIFY(!canvas.connectPorts(u"a"_s, u"text"_s, u"b"_s, u"prompt"_s));
        QVERIFY(canvas.connectPorts(u"a"_s, u"image"_s, u"b"_s, u"picture"_s));
        QVERIFY(!canvas.connectPorts(u"c"_s, u"image"_s, u"b"_s, u"picture"_s));

        CanvasEdgeData valid{u"candidate"_s, u"c"_s, u"b"_s};
        valid.sourcePort = u"text"_s;
        valid.targetPort = u"prompt"_s;
        QVERIFY(canvas.canConnect(valid));
        canvas.setConnectionValidator([](const CanvasEdgeData& edge) { return edge.sourceId != u"c"_s; });
        QVERIFY(!canvas.canConnect(valid));
        QVERIFY(!canvas.connectPorts(valid.sourceId, valid.sourcePort, valid.targetId, valid.targetPort));
        QCOMPARE(canvas.edgeCount(), 2);
        QCOMPARE(connected.count(), 2);
    }

    void resizeAndCollapseRelayoutDefaultPorts() {
        Canvas canvas;
        const CanvasNodeData node{u"n"_s, u"Node"_s, {}, {}, {}, {60, 80}};
        canvas.addNode(node);
        const auto ports = node.effectivePorts();
        QCOMPARE(ports.size(), 2);
        QCOMPARE(ports[0].id, u"in"_s);
        QCOMPARE(ports[1].id, u"out"_s);
        const auto initial = canvas.nodeLayout(node.id);
        QCOMPARE(initial.rect, QRectF(node.position, node.size));
        QCOMPARE(initial.ports.size(), 2);
        const QSizeF size(300, 200);
        QVERIFY(canvas.setNodeSize(node.id, size));
        const auto resized = canvas.nodeLayout(node.id);
        QCOMPARE(resized.rect, QRectF(node.position, size));
        QCOMPARE(resized.ports.size(), 2);
        QVERIFY(resized.ports[1].center.x() > initial.ports[1].center.x());
        QVERIFY(resized.ports[0].center.y() > initial.ports[0].center.y());
        QVERIFY(canvas.setNodeCollapsed(node.id, true));
        const auto collapsed = canvas.nodeLayout(node.id);
        QVERIFY(collapsed.rect.height() < resized.rect.height());
        QCOMPARE(collapsed.ports.size(), 2);
        QVERIFY(collapsed.ports[1].center.y() < resized.ports[1].center.y());
        QVERIFY(canvas.setNodeCollapsed(node.id, false));
        QCOMPARE(canvas.nodeLayout(node.id).ports[1].center, resized.ports[1].center);
    }

    void edgePathAndHitTestingUseWorldWaypoints() {
        Canvas canvas;
        auto graph = portGraph();
        CanvasEdgeData edge{u"e"_s, u"a"_s, u"b"_s};
        edge.sourcePort = u"image"_s;
        edge.targetPort = u"picture"_s;
        edge.route = CanvasEdgeRoute::Straight;
        edge.waypoints = {{280, 280}, {360, 280}};
        graph.edges.append(edge);
        QVERIFY(canvas.setGraph(graph));
        showCanvas(canvas);
        canvas.setZoom(1.25);
        canvas.setPan({32, 16});
        const auto path = canvas.edgePath(edge.id);
        QVERIFY(!path.isEmpty());
        QCOMPARE(path.pointAtPercent(0), canvas.nodeLayout(edge.sourceId).ports[1].center);
        QCOMPARE(path.currentPosition(), canvas.nodeLayout(edge.targetId).ports[1].center);
        const auto stroke = QPainterPathStroker().createStroke(path);
        for (const auto& waypoint : edge.waypoints) QVERIFY(stroke.contains(waypoint));
        const auto middle = (edge.waypoints.first() + edge.waypoints.last()) / 2;
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, screen(canvas, middle));
        QCOMPARE(canvas.selectedEdge(), edge.id);
    }

    void shiftSelectionAndSnappedDragAreOneEdit() {
        Canvas canvas;
        const auto before = portGraph();
        QVERIFY(canvas.setGraph(before));
        canvas.setGridSize(20);
        canvas.setSnapToGrid(true);
        showCanvas(canvas);
        const auto a = screen(canvas, canvas.nodeLayout(u"a"_s).header.center());
        const auto b = screen(canvas, canvas.nodeLayout(u"b"_s).header.center());
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, a);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, b);
        QCOMPARE(canvas.selectedNodes().size(), 2);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, b);
        QCOMPARE(canvas.selectedNodes(), QStringList{u"a"_s});
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, b);
        canvas.clearHistory();
        drag(canvas, a, a + QPoint(43, 24));
        const auto moved = canvas.graph();
        for (const auto& node : before.nodes) {
            QVERIFY(moved.node(node.id));
            QCOMPARE(moved.node(node.id)->position, node.position + QPointF(40, 20));
        }
        QVERIFY(canvas.canUndo());
        canvas.undo();
        QVERIFY(canvas.graph() == before);
        QVERIFY(!canvas.canUndo());
        QVERIFY(canvas.canRedo());
        canvas.redo();
        QVERIFY(canvas.graph() == moved);
    }

    void groupDeleteUndoAndClear() {
        Canvas canvas;
        QVERIFY(canvas.setGraph(portGraph()));
        QVERIFY(canvas.connectPorts(u"a"_s, u"text"_s, u"b"_s, u"prompt"_s));
        QVERIFY(canvas.connectPorts(u"a"_s, u"image"_s, u"b"_s, u"picture"_s));
        canvas.setSelectedNodes({u"a"_s, u"b"_s});
        QVERIFY(canvas.groupSelection(u"Pair"_s));
        const auto grouped = canvas.graph();
        QCOMPARE(grouped.groups.size(), 1);
        const auto& group = grouped.groups.first();
        QCOMPARE(group.title, u"Pair"_s);
        const auto bounds = canvas.groupRect(group.id);
        for (const auto& node : grouped.nodes) {
            QVERIFY(group.nodeIds.contains(node.id));
            QVERIFY(bounds.contains(canvas.nodeLayout(node.id).rect));
        }
        canvas.ungroup(group.id);
        QVERIFY(canvas.graph().groups.isEmpty());
        canvas.undo();
        QVERIFY(canvas.graph() == grouped);
        showCanvas(canvas);
        canvas.setSelectedNode(u"a"_s);
        QTest::keyClick(&canvas, Qt::Key_Delete);
        QCOMPARE(canvas.nodeCount(), 1);
        QVERIFY(!canvas.graph().node(u"a"_s));
        QCOMPARE(canvas.edgeCount(), 0);
        canvas.undo();
        QVERIFY(canvas.graph() == grouped);
        canvas.clearNodes();
        QVERIFY(canvas.graph() == CanvasGraph{});
    }

    void jsonRoundTripFailedImportAndPresentation() {
        Canvas canvas;
        auto graph = portGraph();
        graph.nodes.first().data = {{u"seed"_s, 42}};
        QVERIFY(canvas.setGraph(graph));
        QVERIFY(canvas.connectPorts(u"a"_s, u"image"_s, u"b"_s, u"picture"_s));
        QVERIFY(canvas.addGroup({u"g"_s, u"Pair"_s, {u"a"_s, u"b"_s}}));
        const auto saved = canvas.graph();
        Canvas restored;
        QVERIFY(restored.importJson(canvas.exportJson()));
        QVERIFY(restored.graph() == saved);
        auto broken = saved;
        broken.edges.first().targetId = u"missing"_s;
        QVERIFY(!restored.importJson(QJsonDocument(broken.toJson()).toJson()));
        QVERIFY(restored.graph() == saved);
        QVERIFY(!restored.importJson("{"));
        QVERIFY(restored.graph() == saved);

        restored.setMinimapVisible(true);
        showCanvas(restored);
        QVERIFY(restored.isMinimapVisible());
        for (auto preset : {CanvasPreset::Iris, CanvasPreset::Blueprint, CanvasPreset::Studio,
                            CanvasPreset::Circuit, CanvasPreset::Essential}) {
            restored.setPreset(preset);
            QCOMPARE(restored.preset(), preset);
            QVERIFY(!restored.grab().isNull());
            QVERIFY(restored.graph() == saved);
        }
        restored.setMinimapVisible(false);
        QVERIFY(!restored.isMinimapVisible());
    }

    void setGraphKeepsRegisteredPainterButNotAttachedWidget() {
        QString painted;
        QRectF rect;
        bool selected = false;
        Canvas canvas;
        auto graph = portGraph();
        canvas.addNode(graph.nodes.first());
        QVERIFY(canvas.setNodeWidget(u"a"_s, new QLineEdit));
        canvas.setNodePainter(u"custom"_s, [&](QPainter&, const CanvasNodeData& node,
                                                const CanvasNodeLayout& layout, bool active) {
            painted = node.id;
            rect = layout.rect;
            selected = active;
        });
        graph.nodes.first().kind = u"custom"_s;
        QVERIFY(canvas.setGraph(graph));
        QVERIFY(!canvas.nodeWidget(u"a"_s));
        showCanvas(canvas);
        canvas.setSelectedNode(u"a"_s);
        QVERIFY(!canvas.grab().isNull());
        QCOMPARE(painted, u"a"_s);
        QCOMPARE(rect, canvas.nodeLayout(painted).rect);
        QVERIFY(selected);
    }

    void factoryEditorKeepsLiveEditsAndRestoresFromNodeData() {
        Canvas canvas;
        CanvasNodeData node{u"n"_s, u"Prompt"_s, {}, {}, {}, {40, 60}};
        node.kind = u"editor"_s;
        node.data = {{u"text"_s, u"initial"_s}};
        canvas.setNodeWidgetFactory(node.kind, [](const CanvasNodeData& item) {
            return new QLineEdit(item.data.value(u"text"_s).toString());
        });
        QVERIFY(canvas.setGraph({{node}, {}, {}}));
        showCanvas(canvas);
        const auto editor = [&] { return qobject_cast<QLineEdit*>(canvas.nodeWidget(node.id)); };
        QPointer<QLineEdit> live = editor();
        QVERIFY(live && live->isVisible());
        QCOMPARE(live->text(), u"initial"_s);
        live->selectAll();
        QTest::keyClicks(live.data(), "edited");
        QCOMPARE(live->text(), u"edited"_s);
        const QJsonObject data{{u"text"_s, live->text()}};
        QVERIFY(canvas.setNodeData(node.id, data));
        QVERIFY(live && editor() == live.data());
        QCOMPARE(canvas.graph().node(node.id)->data, data);
        QVERIFY(canvas.setNodeCollapsed(node.id, true));
        QVERIFY(!live || !live->isVisible());
        QVERIFY(canvas.setNodeCollapsed(node.id, false));
        QVERIFY(editor() && editor()->isVisible());
        QCOMPARE(editor()->text(), u"edited"_s);
        canvas.removeNode(node.id);
        QVERIFY(!canvas.nodeWidget(node.id));
        canvas.undo();
        QVERIFY(editor() && editor()->isVisible());
        QCOMPARE(editor()->text(), u"edited"_s);
        QCOMPARE(canvas.graph().node(node.id)->data, data);
    }
};

QTEST_MAIN(CanvasTest)
#include "canvas_test.moc"
