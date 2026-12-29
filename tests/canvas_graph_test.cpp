// SPDX-License-Identifier: MIT
#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>
#include <shadcn/canvas.hpp>

#include <limits>

using namespace shadcn;
using namespace Qt::StringLiterals;

namespace {

using Direction = CanvasPortDirection;

CanvasGraph pairGraph() {
    CanvasGraph graph;
    graph.nodes = {{u"a"_s, u"Source"_s}, {u"b"_s, u"Target"_s}};
    return graph;
}

CanvasGraph typedGraph() {
    auto graph = pairGraph();
    graph.nodes[0].ports = {{u"send"_s, Direction::Output, u"Result"_s, u"image"_s}};
    graph.nodes[1].ports = {{u"receive"_s, Direction::Input, u"Image"_s, u"image"_s}};
    return graph;
}

} // namespace

class CanvasGraphTest final : public QObject {
    Q_OBJECT
private slots:
    void legacyPortsAndLookup() {
        auto graph = pairGraph();
        graph.edges = {{u"e"_s, u"a"_s, u"b"_s}};
        graph.groups = {{u"g"_s, u"Group"_s, {u"a"_s}}};
        QVERIFY(graph.isValid());
        QVERIFY(graph.node(u"a"_s) == &graph.nodes.constFirst());
        QVERIFY(graph.edge(u"e"_s) == &graph.edges.constFirst());
        QVERIFY(graph.group(u"g"_s) == &graph.groups.constFirst());
        QVERIFY(!graph.node(u"absent"_s));
        QVERIFY(!graph.edge(u"absent"_s));
        QVERIFY(!graph.group(u"absent"_s));
        const auto ports = graph.nodes[0].effectivePorts();
        QCOMPARE(ports.size(), 2);
        QCOMPARE(ports[0].id, u"in"_s);
        QCOMPARE(ports[1].id, u"out"_s);
        QCOMPARE(ports[0].side, CanvasPortSide::Left);
        QCOMPARE(ports[1].side, CanvasPortSide::Right);
        for (const auto& p : ports) {
            QCOMPARE(p.offset, 0.5);
            QVERIFY(p.label.isEmpty());
            QVERIFY(graph.port(u"a"_s, {}, p.direction) == p);
        }
        graph.nodes[0].hasInput = false;
        QVERIFY(!graph.port(u"a"_s, {}, Direction::Input));
        QVERIFY(graph.isValid());
        graph.nodes[0].hasOutput = false;
        QVERIFY(graph.nodes[0].effectivePorts().isEmpty());
        QVERIFY(!graph.isValid());
    }

    void explicitPortsAndCompatibility() {
        auto graph = typedGraph();
        CanvasEdgeData edge{{}, u"a"_s, u"b"_s};
        graph.nodes[0].hasOutput = false;
        QVERIFY(!graph.port(u"a"_s, u"out"_s, Direction::Output));
        QVERIFY(!graph.port(u"a"_s, u"send"_s, Direction::Input));
        QVERIFY(graph.port(u"a"_s, {}, Direction::Output) == graph.nodes[0].ports[0]);
        QString error = u"stale"_s;
        QVERIFY2(graph.canConnect(edge, &error), qPrintable(error));
        QVERIFY(error.isEmpty());
        graph.nodes[1].ports[0].type = u"Image"_s;
        QVERIFY(!graph.canConnect(edge, &error));
        QVERIFY(error.contains(u"type"_s));
        graph.nodes[1].ports[0].type.clear();
        QVERIFY(graph.canConnect(edge));
        graph.nodes[1].ports[0].enabled = false;
        QVERIFY(!graph.canConnect(edge));
        graph.nodes[1].ports[0].enabled = true;
        graph.nodes[0].ports.append({u"other"_s, Direction::Output});
        QVERIFY(!graph.port(u"a"_s, {}, Direction::Output));
        QVERIFY(!graph.canConnect(edge, &error));
        QVERIFY(error.contains(u"Ambiguous"_s));
        graph.nodes[0].ports[1].enabled = false;
        QVERIFY(!graph.canConnect(edge)); // disabled ports still make an empty endpoint ambiguous
        edge.sourcePort = u"other"_s;
        QVERIFY(!graph.canConnect(edge));
        edge.sourcePort = u"send"_s;
        QVERIFY(graph.canConnect(edge));
        edge.targetPort = u"missing"_s;
        QVERIFY(!graph.canConnect(edge));
        edge.targetPort.clear();
        edge.targetId = u"missing"_s;
        QVERIFY(!graph.canConnect(edge));
        graph = pairGraph();
        edge = {{}, u"a"_s, u"a"_s};
        QVERIFY(!graph.canConnect(edge));
        edge.targetId = u"b"_s;
        edge.sourcePort = u"in"_s;
        QVERIFY(!graph.canConnect(edge));
        edge.sourcePort.clear();
        edge.targetPort = u"out"_s;
        QVERIFY(!graph.canConnect(edge));
    }

    void effectiveDuplicatesCapacityAndReplacement() {
        auto graph = typedGraph();
        graph.nodes.append({u"c"_s, u"Third"_s});
        graph.edges = {{u"e"_s, u"a"_s, u"b"_s}};
        CanvasEdgeData candidate{u"new"_s, u"a"_s, u"b"_s};
        candidate.sourcePort = u"send"_s;
        candidate.targetPort = u"receive"_s;
        QVERIFY(!graph.canConnect(candidate));
        graph.edges.append(candidate);
        QVERIFY(!graph.isValid());
        graph.edges.removeLast();
        candidate.id = u"e"_s;
        QVERIFY(graph.canConnect(candidate, nullptr, u"e"_s));
        candidate.targetId = u"c"_s;
        candidate.targetPort.clear();
        QVERIFY(!graph.canConnect(candidate)); // ID already used
        candidate.id.clear();
        QVERIFY(graph.canConnect(candidate));
        graph.nodes[0].ports[0].maxConnections = 1;
        QVERIFY(!graph.canConnect(candidate));
        QVERIFY(graph.canConnect(candidate, nullptr, u"e"_s));
        graph.nodes[1].ports[0].maxConnections = 1;
        candidate = {{}, u"c"_s, u"b"_s};
        candidate.targetPort = u"receive"_s;
        QVERIFY(!graph.canConnect(candidate));
        QVERIFY(!graph.canConnect(candidate, nullptr, u"another"_s));
        QVERIFY(graph.canConnect(candidate, nullptr, u"e"_s));
        candidate.id = u"other"_s;
        graph.edges.append(candidate);
        QVERIFY(!graph.isValid());
    }

    void distinctPortPairsAndCycles() {
        auto graph = pairGraph();
        graph.nodes[0].ports = {{u"x"_s, Direction::Output}, {u"y"_s, Direction::Output}, {u"z"_s, Direction::Input}};
        graph.nodes[1].ports = {{u"x"_s, Direction::Input}, {u"y"_s, Direction::Input}, {u"z"_s, Direction::Output}};
        graph.edges = {{u"1"_s, u"a"_s, u"b"_s}, {u"2"_s, u"a"_s, u"b"_s},
                       {u"3"_s, u"a"_s, u"b"_s}, {u"4"_s, u"b"_s, u"a"_s}};
        graph.edges[0].sourcePort = graph.edges[1].sourcePort = u"x"_s;
        graph.edges[0].targetPort = graph.edges[2].targetPort = u"x"_s;
        graph.edges[1].targetPort = graph.edges[2].sourcePort = u"y"_s;
        QVERIFY(graph.isValid());
        graph.edges[3].id = u"2"_s;
        QVERIFY(!graph.isValid());
        graph.edges[3].id.clear();
        QVERIFY(!graph.isValid());
    }

    void idsAndGroupOwnership() {
        auto graph = pairGraph();
        graph.edges = {{u"a"_s, u"a"_s, u"b"_s}};
        graph.groups = {{u"a"_s, {}, {u"a"_s}}, {u"group"_s, {}, {u"b"_s}}};
        QVERIFY(graph.isValid()); // independent namespaces, singletons allowed
        graph.groups[1].id = u"a"_s;
        QVERIFY(!graph.isValid());
        graph.groups[1].id = u"group"_s;
        graph.groups[0].nodeIds = {u"group"_s};
        QVERIFY(!graph.isValid());
        graph.groups[0].nodeIds = {u"b"_s};
        QVERIFY(!graph.isValid());
        graph.groups[0].nodeIds = {u"a"_s, u"a"_s};
        QVERIFY(!graph.isValid());
        graph.groups[0].nodeIds.clear();
        QVERIFY(!graph.isValid());
        graph = typedGraph();
        graph.nodes[1].ports.append({u"receive"_s, Direction::Output});
        QVERIFY(!graph.isValid());
        graph.nodes[1].ports[1].id.clear();
        QVERIFY(!graph.isValid());
        graph = pairGraph();
        graph.nodes[1].id = u"a"_s;
        QVERIFY(!graph.isValid());
        graph.nodes[1].id = u"  "_s;
        QVERIFY(!graph.isValid());
    }

    void rejectInvalidValues() {
        auto graph = typedGraph();
        graph.edges = {{u"e"_s, u"a"_s, u"b"_s}};
        const auto rejects = [&graph](auto change) {
            auto invalid = graph;
            change(invalid);
            QString error;
            return !invalid.isValid(&error) && !error.isEmpty() && !CanvasGraph::fromJson(invalid.toJson());
        };
        constexpr double inf = std::numeric_limits<double>::infinity();
        constexpr double nan = std::numeric_limits<double>::quiet_NaN();
        QVERIFY(rejects([](auto& g) { g.nodes[0].position.setX(nan); }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].size.setHeight(0); }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].size.setWidth(inf); }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].status = static_cast<CanvasNodeStatus>(99); }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].offset = -0.5; }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].offset = nan; }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].offset = 1.1; }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].radius = -1; }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].maxConnections = -1; }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].direction = static_cast<Direction>(-1); }));
        QVERIFY(rejects([](auto& g) { g.nodes[0].ports[0].shape = static_cast<CanvasPortShape>(4); }));
        QVERIFY(rejects([](auto& g) { g.edges[0].route = static_cast<CanvasEdgeRoute>(5); }));
        QVERIFY(rejects([](auto& g) { g.edges[0].width = -1; }));
        QVERIFY(rejects([](auto& g) { g.edges[0].animationSpeed = inf; }));
        QVERIFY(rejects([](auto& g) { g.edges[0].waypoints = {{0, nan}}; }));
    }

    void jsonRoundTrip() {
        auto graph = typedGraph();
        auto& node = graph.nodes[0];
        node.description = u"First\nline"_s;
        node.content = u"🌿"_s;
        node.footer = u"Footer"_s;
        node.position = {-17.5, 3.125};
        node.size = {201.25, 95};
        node.hasInput = node.hasOutput = false;
        node.kind = u"host.custom"_s;
        node.icon = u"box"_s;
        node.badge = u"B"_s;
        node.accent = QColor::fromRgbF(0.25f, 0.6f, 0.1f, 0.5f);
        node.status = CanvasNodeStatus::Running;
        node.collapsed = true;
        node.resizable = false;
        node.data = {{u"widget"_s, u"inert"_s}, {u"nested"_s, QJsonArray{1, false, QJsonValue::Null,
                     QJsonObject{{u"kind"_s, u"arbitrary"_s}}}}};
        node.ports[0].side = CanvasPortSide::Bottom;
        node.ports[0].offset = 1;
        node.ports[0].color = QColor(10, 20, 30, 40);
        node.ports[0].shape = CanvasPortShape::Diamond;
        node.ports[0].radius = 6.5;
        node.ports[0].maxConnections = 3;
        node.ports.append({.id = u"off"_s, .offset = 0, .enabled = false});
        graph.nodes.append({u"c"_s, u"Legacy"_s});
        graph.edges = {{u"e"_s, u"a"_s, u"b"_s, u"Label"_s, CanvasEdgeStyle::Animated,
                        u"send"_s, u"receive"_s, CanvasEdgeRoute::SmoothStep, QColor(Qt::red),
                        QColor(Qt::transparent), 2.5, CanvasArrow::Both, {{1, 2}, {-4, 5.5}}, 1.75}};
        graph.groups = {{u"g"_s, u"Related"_s, {u"b"_s, u"a"_s}, QColor::fromHsv(100, 130, 160)}};
        const auto json = graph.toJson();
        QCOMPARE(json.value(u"version"_s).toInt(), 1);
        QCOMPARE(json.value(u"nodes"_s).toArray().first().toObject().value(u"status"_s).toString(), u"running"_s);
        QCOMPARE(json.value(u"edges"_s).toArray().first().toObject().value(u"route"_s).toString(), u"smoothStep"_s);
        const auto bytes = QJsonDocument(json).toJson(QJsonDocument::Compact);
        QString error = u"stale"_s;
        const auto parsed = CanvasGraph::fromJson(QJsonDocument::fromJson(bytes).object(), &error);
        QVERIFY2(parsed.has_value(), qPrintable(error));
        QVERIFY(error.isEmpty());
        QVERIFY(*parsed == graph);
        QCOMPARE(parsed->toJson(), json);
    }

    void jsonRejectsMalformedAndInvalidGraphs() {
        auto graph = typedGraph();
        graph.edges = {{u"e"_s, u"a"_s, u"b"_s}};
        const auto json = graph.toJson();
        const auto rejects = [](const QJsonObject& object) {
            QString error;
            return !CanvasGraph::fromJson(object, &error) && !error.isEmpty();
        };
        auto invalid = json;
        invalid[u"version"_s] = 2;
        QVERIFY(rejects(invalid));
        invalid[u"version"_s] = u"1"_s;
        QVERIFY(rejects(invalid));
        invalid = json;
        invalid.remove(u"groups"_s);
        QVERIFY(rejects(invalid));
        invalid = json;
        invalid[u"edges"_s] = QJsonArray{false};
        QVERIFY(rejects(invalid));
        invalid = json;
        const auto nodes = json.value(u"nodes"_s).toArray();
        auto a = nodes.at(0).toObject();
        const auto badNode = [&](const QString& key, const QJsonValue& value) {
            auto changed = a;
            changed.insert(key, value);
            invalid[u"nodes"_s] = QJsonArray{changed, nodes.at(1)};
            return rejects(invalid);
        };
        QVERIFY(badNode(u"status"_s, 0));
        QVERIFY(badNode(u"status"_s, u"other"_s));
        QVERIFY(badNode(u"hasInput"_s, 1));
        QVERIFY(badNode(u"accent"_s, u"not a color"_s));
        QVERIFY(badNode(u"data"_s, QJsonArray{}));
        QVERIFY(badNode(u"position"_s, QJsonObject{{u"x"_s, 0}}));
        QVERIFY(badNode(u"id"_s, u"b"_s));
        QVERIFY(badNode(u"id"_s, u"c"_s)); // edge would dangle
        QVERIFY(badNode(u"extra"_s, true));
        auto port = a.value(u"ports"_s).toArray().first().toObject();
        port[u"maxConnections"_s] = 1.5;
        QVERIFY(badNode(u"ports"_s, QJsonArray{port}));
        QVERIFY(CanvasGraph::fromJson(json) == graph);
    }
};

QTEST_MAIN(CanvasGraphTest)
#include "canvas_graph_test.moc"
