// SPDX-License-Identifier: MIT
#include <shadcn/canvas.hpp>

#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <array>
#include <cmath>
#include <type_traits>
#include <utility>

namespace shadcn {
using namespace Qt::StringLiterals;

QList<CanvasPort> CanvasNodeData::effectivePorts() const {
    if (!ports.isEmpty()) return ports;
    QList<CanvasPort> result;
    if (hasInput)
        result.append({.id = u"in"_s, .direction = CanvasPortDirection::Input,
                       .side = CanvasPortSide::Left, .offset = 0.5});
    if (hasOutput)
        result.append({.id = u"out"_s, .direction = CanvasPortDirection::Output,
                       .side = CanvasPortSide::Right, .offset = 0.5});
    return result;
}

namespace {

template<class T>
const T* findById(const QList<T>& items, const QString& id) {
    for (const auto& item : items)
        if (item.id == id) return &item;
    return nullptr;
}

// The same tables define both the wire names and the valid enum ranges.
constexpr auto names(CanvasNodeStatus) { return std::array{"idle"_L1, "queued"_L1, "running"_L1, "succeeded"_L1, "failed"_L1}; }
constexpr auto names(CanvasPortDirection) { return std::array{"input"_L1, "output"_L1}; }
constexpr auto names(CanvasPortSide) { return std::array{"auto"_L1, "left"_L1, "right"_L1, "top"_L1, "bottom"_L1}; }
constexpr auto names(CanvasPortShape) { return std::array{"auto"_L1, "circle"_L1, "square"_L1, "diamond"_L1}; }
constexpr auto names(CanvasEdgeStyle) { return std::array{"solid"_L1, "animated"_L1, "temporary"_L1}; }
constexpr auto names(CanvasEdgeRoute) { return std::array{"auto"_L1, "bezier"_L1, "straight"_L1, "orthogonal"_L1, "smoothStep"_L1}; }
constexpr auto names(CanvasArrow) { return std::array{"auto"_L1, "none"_L1, "start"_L1, "end"_L1, "both"_L1}; }

template<class E>
QLatin1StringView enumName(E value) {
    constexpr auto table = names(E{});
    const auto index = static_cast<std::size_t>(value);
    return index < table.size() ? table[index] : QLatin1StringView{};
}

bool fail(QString* error, const QString& message) {
    if (error) *error = message;
    return false;
}

bool validId(const QString& id) {
    return !id.isEmpty() && QStringView(id).trimmed() == id && !id.contains(QChar::Null);
}

bool finitePoint(const QPointF& point) {
    return std::isfinite(point.x()) && std::isfinite(point.y());
}

bool finiteColor(const QColor& color) {
    return color.spec() != QColor::ExtendedRgb ||
           (std::isfinite(color.redF()) && std::isfinite(color.greenF()) && std::isfinite(color.blueF()));
}

// QJsonDocument would silently change non-finite numbers to null on export.
bool finiteData(const QJsonValue& value) {
    if (value.isDouble()) return std::isfinite(value.toDouble());
    if (value.isArray()) {
        for (const auto& child : value.toArray())
            if (!finiteData(child)) return false;
    } else if (value.isObject()) {
        const auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it)
            if (!finiteData(it.value())) return false;
    }
    return true;
}

// Index once per validation. A port number identifies both its node and its port,
// so a legacy empty endpoint and its explicit spelling share a count and a key.
struct NodePorts {
    static constexpr qsizetype missing = -1, ambiguous = -2;
    QHash<QString, qsizetype> named;
    qsizetype input = missing, output = missing;
};

struct IndexedPort {
    CanvasPort port;
    qsizetype connections = 0;
};

class GraphCheck {
public:
    explicit GraphCheck(QString* error) : error_(error) {}

    bool addNode(const CanvasNodeData& node) {
        if (!validId(node.id)) return fail(error_, u"Invalid or empty node ID '%1'"_s.arg(node.id));
        if (nodes_.contains(node.id)) return fail(error_, u"Duplicate node ID '%1'"_s.arg(node.id));
        if (!finitePoint(node.position)) return fail(error_, u"Node '%1': non-finite position"_s.arg(node.id));
        if (!std::isfinite(node.size.width()) || !std::isfinite(node.size.height()) ||
            node.size.width() <= 0 || node.size.height() <= 0)
            return fail(error_, u"Node '%1': size must be finite and positive"_s.arg(node.id));
        if (enumName(node.status).isEmpty()) return fail(error_, u"Node '%1': invalid status"_s.arg(node.id));
        if (!finiteColor(node.accent) || !finiteData(node.data))
            return fail(error_, u"Node '%1': non-finite accent or data"_s.arg(node.id));

        auto& index = nodes_[node.id];
        const auto effective = node.effectivePorts();
        for (const auto& port : effective) {
            if (!validId(port.id) || index.named.contains(port.id))
                return fail(error_, u"Node '%1': invalid or duplicate port ID '%2'"_s.arg(node.id, port.id));
            if (enumName(port.direction).isEmpty() || enumName(port.side).isEmpty() || enumName(port.shape).isEmpty())
                return fail(error_, u"Node '%1', port '%2': invalid direction, side or shape"_s.arg(node.id, port.id));
            if (port.offset != -1 && !(port.offset >= 0 && port.offset <= 1))
                return fail(error_, u"Node '%1', port '%2': offset must be -1 or in [0,1]"_s.arg(node.id, port.id));
            if (!std::isfinite(port.radius) || port.radius < 0 || !finiteColor(port.color))
                return fail(error_, u"Node '%1', port '%2': invalid radius or color"_s.arg(node.id, port.id));
            if (port.maxConnections < 0)
                return fail(error_, u"Node '%1', port '%2': negative maxConnections"_s.arg(node.id, port.id));
            auto& sole = port.direction == CanvasPortDirection::Input ? index.input : index.output;
            sole = sole == NodePorts::missing ? ports_.size() : NodePorts::ambiguous;
            index.named.insert(port.id, ports_.size());
            ports_.append({port});
        }
        return true;
    }

    bool addEdge(const CanvasEdgeData& edge, bool candidate = false) {
        if (!candidate || !edge.id.isEmpty()) {
            if (!validId(edge.id)) return fail(error_, u"Invalid or empty edge ID '%1'"_s.arg(edge.id));
            if (edgeIds_.contains(edge.id)) return fail(error_, u"Duplicate edge ID '%1'"_s.arg(edge.id));
            edgeIds_.insert(edge.id);
        }
        if (edge.sourceId == edge.targetId)
            return fail(error_, u"Cannot connect node '%1' to itself"_s.arg(edge.sourceId));
        if (enumName(edge.style).isEmpty() || enumName(edge.route).isEmpty() || enumName(edge.arrows).isEmpty())
            return fail(error_, u"Edge '%1': invalid style, route or arrows"_s.arg(edge.id));
        if (!std::isfinite(edge.width) || edge.width < 0 || !std::isfinite(edge.animationSpeed) ||
            edge.animationSpeed <= 0 || !finiteColor(edge.color) || !finiteColor(edge.endColor))
            return fail(error_, u"Edge '%1': invalid width, animationSpeed or color"_s.arg(edge.id));
        for (const auto& point : edge.waypoints)
            if (!finitePoint(point)) return fail(error_, u"Edge '%1': non-finite waypoint"_s.arg(edge.id));

        const auto source = resolve(edge.sourceId, edge.sourcePort, CanvasPortDirection::Output);
        if (source < 0) return false;
        const auto target = resolve(edge.targetId, edge.targetPort, CanvasPortDirection::Input);
        if (target < 0) return false;
        auto& out = ports_[source];
        auto& in = ports_[target];
        if (!out.port.type.isEmpty() && !in.port.type.isEmpty() && out.port.type != in.port.type)
            return fail(error_, u"Incompatible port types '%1' and '%2'"_s.arg(out.port.type, in.port.type));
        const std::pair endpoints{source, target};
        if (links_.contains(endpoints))
            return fail(error_, u"Duplicate connection %1:%2 to %3:%4"_s.arg(edge.sourceId, out.port.id, edge.targetId, in.port.id));
        if (out.port.maxConnections && out.connections >= out.port.maxConnections)
            return fail(error_, u"Output '%1:%2' has reached maxConnections"_s.arg(edge.sourceId, out.port.id));
        if (in.port.maxConnections && in.connections >= in.port.maxConnections)
            return fail(error_, u"Input '%1:%2' has reached maxConnections"_s.arg(edge.targetId, in.port.id));
        links_.insert(endpoints);
        ++out.connections;
        ++in.connections;
        return true;
    }

    bool checkGroups(const QList<CanvasGroupData>& groups) const {
        QSet<QString> ids, members;
        for (const auto& group : groups) {
            if (!validId(group.id) || ids.contains(group.id))
                return fail(error_, u"Invalid or duplicate group ID '%1'"_s.arg(group.id));
            if (group.nodeIds.isEmpty()) return fail(error_, u"Group '%1' has no nodes"_s.arg(group.id));
            if (!finiteColor(group.color)) return fail(error_, u"Group '%1': non-finite color"_s.arg(group.id));
            ids.insert(group.id);
            for (const auto& id : group.nodeIds) {
                if (!nodes_.contains(id)) return fail(error_, u"Group '%1': unknown node '%2'"_s.arg(group.id, id));
                if (members.contains(id)) return fail(error_, u"Node '%1' is grouped more than once"_s.arg(id));
                members.insert(id);
            }
        }
        return true;
    }

private:
    qsizetype resolve(const QString& nodeId, const QString& portId, CanvasPortDirection direction) const {
        const auto node = nodes_.constFind(nodeId);
        if (node == nodes_.cend()) {
            fail(error_, u"Unknown node '%1'"_s.arg(nodeId));
            return -1;
        }
        const auto sole = direction == CanvasPortDirection::Input ? node->input : node->output;
        const auto index = portId.isEmpty() ? sole : node->named.value(portId, NodePorts::missing);
        if (index == NodePorts::ambiguous)
            fail(error_, u"Ambiguous %1 on node '%2'; specify a port"_s.arg(enumName(direction), nodeId));
        else if (index < 0 || ports_.at(index).port.direction != direction)
            fail(error_, u"Node '%1' has no %2 port '%3'"_s.arg(nodeId, enumName(direction), portId));
        else if (!ports_.at(index).port.enabled)
            fail(error_, u"Port '%1:%2' is disabled"_s.arg(nodeId, ports_.at(index).port.id));
        else
            return index;
        return -1;
    }

    QString* error_;
    QHash<QString, NodePorts> nodes_;
    QList<IndexedPort> ports_;
    QSet<QString> edgeIds_;
    QSet<std::pair<qsizetype, qsizetype>> links_;
};

bool checkGraph(const CanvasGraph& graph, QString* error, const CanvasEdgeData* candidate = nullptr,
                const QString& replacingEdge = {}) {
    if (error) error->clear();
    GraphCheck check(error);
    for (const auto& node : graph.nodes)
        if (!check.addNode(node)) return false;
    for (const auto& edge : graph.edges) {
        if (!replacingEdge.isEmpty() && edge.id == replacingEdge) continue;
        if (!check.addEdge(edge)) return false;
    }
    return candidate ? check.addEdge(*candidate, true) : check.checkGroups(graph.groups);
}

// Version 1 uses null for an unset color and #AARRGGBB for ordinary RGB.
// Retain the original channels when 8-bit RGB would change a QColor.
QJsonValue colorJson(const QColor& color) {
    if (!color.isValid()) return QJsonValue::Null;
    if (color.spec() == QColor::Rgb && QColor::fromRgba(color.rgba()) == color)
        return color.name(QColor::HexArgb);
    if (color.spec() == QColor::Hsv)
        return QJsonArray{u"hsv"_s, color.hsvHueF(), color.hsvSaturationF(), color.valueF(), color.alphaF()};
    if (color.spec() == QColor::Hsl)
        return QJsonArray{u"hsl"_s, color.hslHueF(), color.hslSaturationF(), color.lightnessF(), color.alphaF()};
    if (color.spec() == QColor::Cmyk)
        return QJsonArray{u"cmyk"_s, color.cyanF(), color.magentaF(), color.yellowF(), color.blackF(), color.alphaF()};
    return QJsonArray{color.spec() == QColor::ExtendedRgb ? u"extendedRgb"_s : u"rgb"_s,
                      color.redF(), color.greenF(), color.blueF(), color.alphaF()};
}

bool readColor(const QJsonValue& json, QColor& color) {
    if (json.isNull()) {
        // A braced assignment can select QColor::operator=(Qt::GlobalColor).
        color = QColor();
        return true;
    }
    if (json.isString()) {
        const auto text = json.toString();
        if (text.size() != 9 || !text.startsWith(u'#')) return false;
        color = QColor::fromString(text);
        return color.isValid();
    }
    const auto values = json.toArray();
    if (values.size() != 5 && values.size() != 6) return false;
    const auto space = values.at(0).toString();
    if ((space == "cmyk"_L1) != (values.size() == 6)) return false;
    float c[5]{};
    for (qsizetype i = 1; i < values.size(); ++i) {
        const auto channel = values.at(i);
        const double v = channel.toDouble();
        if (!channel.isDouble() || !std::isfinite(v)) return false;
        if (space == "extendedRgb"_L1 && i <= 3) {
            if (std::abs(v) > 65504) return false; // finite half-precision range
        } else if (i == 1 && (space == "hsl"_L1 || space == "hsv"_L1) && v == -1) {
            // Undefined hue for achromatic colors.
        } else if (v < 0 || v > 1) return false;
        c[i - 1] = static_cast<float>(v);
    }
    if (space == "rgb"_L1) color = QColor::fromRgbF(c[0], c[1], c[2], c[3]);
    else if (space == "extendedRgb"_L1) color = QColor::fromRgbF(c[0], c[1], c[2], c[3]).toExtendedRgb();
    else if (space == "hsv"_L1) color = QColor::fromHsvF(c[0], c[1], c[2], c[3]);
    else if (space == "hsl"_L1) color = QColor::fromHslF(c[0], c[1], c[2], c[3]);
    else if (space == "cmyk"_L1) color = QColor::fromCmykF(c[0], c[1], c[2], c[3], c[4]);
    else return false;
    return color.isValid();
}

// One field list for reading and writing. Only node.data is an open-ended object.
template<class T>
void fields(T& v, auto field) {
    using Value = std::remove_const_t<T>;
    if constexpr (std::is_same_v<Value, CanvasGraph>) {
        field(u"nodes"_s, v.nodes);
        field(u"edges"_s, v.edges);
        field(u"groups"_s, v.groups);
    } else if constexpr (std::is_same_v<Value, CanvasNodeData>) {
        field(u"id"_s, v.id);
        field(u"title"_s, v.title);
        field(u"description"_s, v.description);
        field(u"content"_s, v.content);
        field(u"footer"_s, v.footer);
        field(u"position"_s, v.position);
        field(u"size"_s, v.size);
        field(u"hasInput"_s, v.hasInput);
        field(u"hasOutput"_s, v.hasOutput);
        field(u"ports"_s, v.ports);
        field(u"kind"_s, v.kind);
        field(u"icon"_s, v.icon);
        field(u"badge"_s, v.badge);
        field(u"accent"_s, v.accent);
        field(u"status"_s, v.status);
        field(u"collapsed"_s, v.collapsed);
        field(u"resizable"_s, v.resizable);
        field(u"data"_s, v.data);
    } else if constexpr (std::is_same_v<Value, CanvasPort>) {
        field(u"id"_s, v.id);
        field(u"direction"_s, v.direction);
        field(u"label"_s, v.label);
        field(u"type"_s, v.type);
        field(u"side"_s, v.side);
        field(u"offset"_s, v.offset);
        field(u"color"_s, v.color);
        field(u"shape"_s, v.shape);
        field(u"radius"_s, v.radius);
        field(u"maxConnections"_s, v.maxConnections);
        field(u"enabled"_s, v.enabled);
    } else if constexpr (std::is_same_v<Value, CanvasEdgeData>) {
        field(u"id"_s, v.id);
        field(u"sourceId"_s, v.sourceId);
        field(u"targetId"_s, v.targetId);
        field(u"label"_s, v.label);
        field(u"style"_s, v.style);
        field(u"sourcePort"_s, v.sourcePort);
        field(u"targetPort"_s, v.targetPort);
        field(u"route"_s, v.route);
        field(u"color"_s, v.color);
        field(u"endColor"_s, v.endColor);
        field(u"width"_s, v.width);
        field(u"arrows"_s, v.arrows);
        field(u"waypoints"_s, v.waypoints);
        field(u"animationSpeed"_s, v.animationSpeed);
    } else if constexpr (std::is_same_v<Value, CanvasGroupData>) {
        field(u"id"_s, v.id);
        field(u"title"_s, v.title);
        field(u"nodeIds"_s, v.nodeIds);
        field(u"color"_s, v.color);
    } else if constexpr (std::is_same_v<Value, QPointF>) {
        auto x = v.x(), y = v.y();
        field(u"x"_s, x);
        field(u"y"_s, y);
        if constexpr (!std::is_const_v<T>) v = {x, y};
    } else if constexpr (std::is_same_v<Value, QSizeF>) {
        auto width = v.width(), height = v.height();
        field(u"width"_s, width);
        field(u"height"_s, height);
        if constexpr (!std::is_const_v<T>) v = {width, height};
    }
}

template<class T>
concept JsonList = std::is_same_v<T, QList<typename T::value_type>>;

template<class T>
QJsonValue encode(const T& value) {
    if constexpr (std::is_enum_v<T>) {
        return enumName(value).toString();
    } else if constexpr (std::is_same_v<T, QColor>) {
        return colorJson(value);
    } else if constexpr (JsonList<T>) {
        QJsonArray array;
        for (const auto& item : value) array.append(encode(item));
        return array;
    } else if constexpr (std::is_convertible_v<T, QJsonValue>) {
        return value;
    } else {
        QJsonObject object;
        fields(value, [&](const QString& key, const auto& item) { object.insert(key, encode(item)); });
        return object;
    }
}

template<class T>
bool decode(const QJsonValue& json, T& value, QString& error) {
    if (json.isUndefined()) return fail(&error, u"missing field"_s);
    if constexpr (std::is_enum_v<T>) {
        constexpr auto table = names(T{});
        const auto text = json.toString();
        for (std::size_t i = 0; i < table.size(); ++i) {
            if (text == table[i]) {
                value = static_cast<T>(i);
                return true;
            }
        }
        return fail(&error, u"unknown enum name '%1'"_s.arg(text));
    } else if constexpr (std::is_same_v<T, QColor>) {
        return readColor(json, value) || fail(&error, u"invalid color"_s);
    } else if constexpr (std::is_same_v<T, QString>) {
        if (!json.isString()) return fail(&error, u"expected string"_s);
        value = json.toString();
    } else if constexpr (std::is_same_v<T, bool>) {
        if (!json.isBool()) return fail(&error, u"expected boolean"_s);
        value = json.toBool();
    } else if constexpr (std::is_same_v<T, int>) {
        if (!json.isDouble() || json.toDouble() != json.toInt()) return fail(&error, u"expected integer"_s);
        value = json.toInt();
    } else if constexpr (std::is_same_v<T, double>) {
        if (!json.isDouble() || !std::isfinite(json.toDouble())) return fail(&error, u"expected finite number"_s);
        value = json.toDouble();
    } else if constexpr (std::is_same_v<T, QJsonObject>) {
        if (!json.isObject()) return fail(&error, u"expected object"_s);
        value = json.toObject();
    } else if constexpr (JsonList<T>) {
        if (!json.isArray()) return fail(&error, u"expected array"_s);
        const auto array = json.toArray();
        value.reserve(array.size());
        for (const auto& element : array) {
            typename T::value_type item{};
            if (!decode(element, item, error)) {
                error.prepend(u"[%1]: "_s.arg(value.size()));
                return false;
            }
            value.append(std::move(item));
        }
    } else {
        if (!json.isObject()) return fail(&error, u"expected object"_s);
        const auto object = json.toObject();
        qsizetype count = 0;
        fields(value, [&](const QString& key, auto& item) {
            if (!error.isEmpty()) return;
            ++count;
            if (!decode(object.value(key), item, error)) error.prepend(key + u": "_s);
        });
        if (!error.isEmpty()) return false;
        if (count != object.size()) return fail(&error, u"unexpected field"_s);
    }
    return true;
}

} // namespace

const CanvasNodeData* CanvasGraph::node(const QString& id) const { return findById(nodes, id); }
const CanvasEdgeData* CanvasGraph::edge(const QString& id) const { return findById(edges, id); }
const CanvasGroupData* CanvasGraph::group(const QString& id) const { return findById(groups, id); }

std::optional<CanvasPort> CanvasGraph::port(const QString& nodeId, const QString& id, CanvasPortDirection direction) const {
    const auto* owner = node(nodeId);
    if (!owner || enumName(direction).isEmpty()) return std::nullopt;
    const auto effective = owner->effectivePorts();
    const CanvasPort* match = nullptr;
    for (const auto& p : effective) {
        if (p.direction != direction || (!id.isEmpty() && id != p.id)) continue;
        if (match) return std::nullopt;
        match = &p;
    }
    if (!match) return std::nullopt;
    return *match;
}

bool CanvasGraph::canConnect(const CanvasEdgeData& candidate, QString* error, const QString& replacingEdge) const {
    return checkGraph(*this, error, &candidate, replacingEdge);
}

bool CanvasGraph::isValid(QString* error) const {
    return checkGraph(*this, error);
}

QJsonObject CanvasGraph::toJson() const {
    auto json = encode(*this).toObject();
    json.insert(u"version"_s, 1);
    return json;
}

std::optional<CanvasGraph> CanvasGraph::fromJson(const QJsonObject& json, QString* error) {
    auto object = json;
    if (object.take(u"version"_s).toInt(-1) != 1) {
        fail(error, u"Missing or unsupported canvas graph version (expected 1)"_s);
        return std::nullopt;
    }
    CanvasGraph graph;
    QString reason;
    if (!decode(object, graph, reason) || !graph.isValid(&reason)) {
        fail(error, reason);
        return std::nullopt;
    }
    if (error) error->clear();
    return graph;
}

} // namespace shadcn
