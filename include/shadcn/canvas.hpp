// SPDX-License-Identifier: MIT
#pragma once

#include <QByteArray>
#include <QColor>
#include <QFrame>
#include <QJsonObject>
#include <QList>
#include <QMenu>
#include <QPainterPath>
#include <QPointF>
#include <QSizeF>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

namespace shadcn {

// A preset changes presentation, never graph identities, data or connections.
enum class CanvasPreset {
    Essential, Iris, Blueprint, Studio, Circuit,
    // Source compatibility for existing clients. Keep the original numeric IDs.
    Shadcn = Essential, Langflow = Iris, Flowise = Blueprint, Krea = Studio, ComfyUI = Circuit
};
enum class CanvasGrid { None, Dots, Lines };
enum class CanvasNodeStatus { Idle, Queued, Running, Succeeded, Failed };
enum class CanvasPortDirection { Input, Output };
enum class CanvasPortSide { Auto, Left, Right, Top, Bottom };
enum class CanvasPortShape { Auto, Circle, Square, Diamond };

struct CanvasPort {
    QString id;
    CanvasPortDirection direction = CanvasPortDirection::Input;
    QString label = {};
    QString type = {};                  // Empty accepts any type. Other types match exactly.
    CanvasPortSide side = CanvasPortSide::Auto;
    double offset = -1;                 // Fraction along the side [0,1]; -1 distributes automatically.
    QColor color = {};
    CanvasPortShape shape = CanvasPortShape::Auto;
    double radius = 0;                  // Zero uses the preset's radius.
    int maxConnections = 0;             // Zero means unlimited.
    bool enabled = true;
    bool operator==(const CanvasPort&) const = default;
};

struct CanvasNodeData {
    // The original aggregate prefix is source compatible with the AI Elements canvas.
    QString id;
    QString title;
    QString description = {};
    QString content = {};
    QString footer = {};
    QPointF position = {};
    QSizeF size{200.0, 124.0};
    bool hasInput = true;
    bool hasOutput = true;
    // Explicit ports replace both legacy booleans. IDs are unique within the node.
    QList<CanvasPort> ports = {};
    QString kind = {};                  // Host-supplied painter or widget factory key.
    QString icon = {};                  // Name from werkIcon().
    QString badge = {};
    QColor accent = {};
    CanvasNodeStatus status = CanvasNodeStatus::Idle;
    bool collapsed = false;
    bool resizable = true;
    QJsonObject data = {};              // Host-defined field values, media IDs, etc.
    [[nodiscard]] QList<CanvasPort> effectivePorts() const;
    bool operator==(const CanvasNodeData&) const = default;
};

/// Animated runs a dot along the route. Temporary draws a dashed line.
/// Graph respects serialized styles. Active follows queued or running endpoints.
enum class CanvasEdgeAnimation { Graph, Never, Active, Always };

enum class CanvasWheelAction { Scroll, Pan, Zoom, None };
struct CanvasWheelPolicy {
    CanvasWheelAction overflow = CanvasWheelAction::Scroll;
    CanvasWheelAction background = CanvasWheelAction::Pan;
    CanvasWheelAction modified = CanvasWheelAction::Zoom;
    bool chain = false; // Route outward scroll at a text boundary to the background.
};
enum class CanvasEdgeStyle { Solid, Animated, Temporary };
enum class CanvasEdgeRoute { Auto, Bezier, Straight, Orthogonal, SmoothStep };
enum class CanvasArrow { Auto, None, Start, End, Both };

struct CanvasEdgeData {
    QString id;
    QString sourceId;
    QString targetId;
    QString label = {};
    CanvasEdgeStyle style = CanvasEdgeStyle::Solid;
    QString sourcePort = {};            // Empty selects the sole output (legacy edges).
    QString targetPort = {};            // Empty selects the sole input.
    CanvasEdgeRoute route = CanvasEdgeRoute::Auto;
    QColor color = {};                  // Invalid follows the preset/port.
    QColor endColor = {};               // Valid enables a gradient.
    double width = 0;                   // Zero uses the preset stroke.
    CanvasArrow arrows = CanvasArrow::Auto;
    QList<QPointF> waypoints = {};      // Ordered, editable world-space routing anchors.
    double animationSpeed = 1;          // Multiplier of the default two-second trip.
    bool operator==(const CanvasEdgeData&) const = default;
};

struct CanvasGroupData {
    QString id;
    QString title;
    QStringList nodeIds;
    QColor color = {};
    bool operator==(const CanvasGroupData&) const = default;
};

/// Serializable graph data. No QObject pointers or executable callbacks enter JSON.
struct CanvasGraph {
    QList<CanvasNodeData> nodes;
    QList<CanvasEdgeData> edges;
    QList<CanvasGroupData> groups;
    [[nodiscard]] const CanvasNodeData* node(const QString& id) const;
    [[nodiscard]] const CanvasEdgeData* edge(const QString& id) const;
    [[nodiscard]] const CanvasGroupData* group(const QString& id) const;
    /// Resolve a port by ID/direction or, for an empty ID, the sole port of that direction.
    [[nodiscard]] std::optional<CanvasPort> port(const QString& nodeId, const QString& id,
                                                 CanvasPortDirection direction) const;
    [[nodiscard]] bool canConnect(const CanvasEdgeData& candidate, QString* error = nullptr,
                                  const QString& replacingEdge = {}) const;
    [[nodiscard]] bool isValid(QString* error = nullptr) const;
    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static std::optional<CanvasGraph> fromJson(const QJsonObject& json, QString* error = nullptr);
    bool operator==(const CanvasGraph&) const = default;
};

/// Editable preset defaults. Colors are resolved against the installed theme.
struct CanvasAppearance {
    CanvasPreset preset = CanvasPreset::Essential;
    QColor background, gridColor, card, header, border, foreground, muted, selection, edge;
    double cornerRadius = 8;
    double headerHeight = 36;
    double rowHeight = 22;
    double padding = 12;
    double portRadius = 4.5;
    double edgeWidth = 1.25;
    double gridSize = 20;
    int titlePixels = 13;
    int bodyPixels = 12;
    CanvasGrid grid = CanvasGrid::Dots;
    CanvasPortShape portShape = CanvasPortShape::Circle;
    CanvasEdgeRoute route = CanvasEdgeRoute::Bezier;
    CanvasArrow arrows = CanvasArrow::None;
    [[nodiscard]] static CanvasAppearance forPreset(CanvasPreset preset, const QWidget& owner);
};

/// Geometry supplied to custom renderers, in world coordinates. Port order follows effectivePorts().
struct CanvasPortLayout {
    CanvasPort port;
    QPointF center;
    QRectF label;
};
struct CanvasNodeLayout {
    QRectF rect, header, body, footer, collapse, resize;
    QList<CanvasPortLayout> ports;
};

class Canvas : public QFrame {
    Q_OBJECT
public:
    explicit Canvas(QWidget* parent = nullptr);
    ~Canvas() override;

    [[nodiscard]] const CanvasGraph& graph() const;
    /// Replace the whole graph atomically, preserving registered renderers, not attached widgets.
    bool setGraph(const CanvasGraph& graph, QString* error = nullptr);
    [[nodiscard]] QByteArray exportJson() const;
    bool importJson(const QByteArray& json, QString* error = nullptr);
    void addNode(const CanvasNodeData& node);
    bool updateNode(const CanvasNodeData& node);
    void removeNode(const QString& id);
    void clearNodes();
    [[nodiscard]] int nodeCount() const noexcept;
    bool setNodePosition(const QString& id, const QPointF& position);
    bool setNodeSize(const QString& id, const QSizeF& size);
    bool setNodeCollapsed(const QString& id, bool collapsed);
    /// For live controls: commit serializable values without replacing the active editor.
    bool setNodeData(const QString& id, const QJsonObject& data);
    void addEdge(const CanvasEdgeData& edge);
    bool updateEdge(const CanvasEdgeData& edge);
    void removeEdge(const QString& id);
    void clearEdges();
    [[nodiscard]] int edgeCount() const noexcept;
    using ConnectionValidator = std::function<bool(const CanvasEdgeData&)>;
    void setConnectionValidator(ConnectionValidator validator);
    [[nodiscard]] bool canConnect(const CanvasEdgeData& edge, QString* error = nullptr) const;
    bool connectPorts(const QString& source, const QString& output, const QString& target, const QString& input);
    /// Input routing and per-node reading positions are view state, independent of graph history.
    void setWheelPolicy(CanvasWheelPolicy policy);
    [[nodiscard]] CanvasWheelPolicy wheelPolicy() const;
    [[nodiscard]] double nodeScrollOffset(const QString& id) const;
    [[nodiscard]] double nodeScrollMaximum(const QString& id) const;
    void setEdgeAnimation(CanvasEdgeAnimation mode);
    [[nodiscard]] CanvasEdgeAnimation edgeAnimation() const;
    [[nodiscard]] bool edgeAnimated(const QString& id) const;
    /// Update live output without changing selection, viewport or undo history.
    bool setNodeOutput(const QString& id, const QString& content, const QString& footer, CanvasNodeStatus status);
    void setDefaultEdge(const CanvasEdgeData& defaults);
    bool addGroup(const CanvasGroupData& group);
    bool groupSelection(const QString& title = {});
    void ungroup(const QString& id);
    [[nodiscard]] QRectF groupRect(const QString& id) const;

    void setSelectedNode(const QString& id);
    [[nodiscard]] QString selectedNode() const;
    void setSelectedNodes(const QStringList& ids);
    [[nodiscard]] QStringList selectedNodes() const;
    void setSelectedEdge(const QString& id);
    [[nodiscard]] QString selectedEdge() const;
    void deleteSelection();
    void selectAll();
    void setSnapToGrid(bool enabled);
    [[nodiscard]] bool snapToGrid() const;
    void setGridSize(double size);
    [[nodiscard]] double gridSize() const;
    void setMinimapVisible(bool visible);
    [[nodiscard]] bool isMinimapVisible() const;
    void setPreset(CanvasPreset preset);
    [[nodiscard]] CanvasPreset preset() const;
    void setAppearance(const CanvasAppearance& style);
    [[nodiscard]] const CanvasAppearance& appearance() const;

    using NodePainter = std::function<void(QPainter&, const CanvasNodeData&, const CanvasNodeLayout&, bool selected)>;
    using WidgetFactory = std::function<QWidget*(const CanvasNodeData&)>;
    /// Register a world-space card painter or a factory for native body controls by node kind.
    void setNodePainter(const QString& kind, NodePainter paint);
    void setNodeWidgetFactory(const QString& kind, WidgetFactory create);
    /// Takes ownership of an unparented widget. Use factories to reconstruct bodies on import.
    bool setNodeWidget(const QString& id, QWidget* widget);
    [[nodiscard]] QWidget* nodeWidget(const QString& id) const;
    [[nodiscard]] CanvasNodeLayout nodeLayout(const QString& id) const;
    [[nodiscard]] QPainterPath edgePath(const QString& id) const;
    [[nodiscard]] QPointF worldToScreen(const QPointF& p) const;
    [[nodiscard]] QPointF screenToWorld(const QPointF& p) const;
    void setZoom(double zoom);
    [[nodiscard]] double zoom() const noexcept;
    void setPan(const QPointF& pan);
    [[nodiscard]] QPointF pan() const;
    void fitView();
    void setPanelWidget(QWidget& widget);
    void setToolbarWidget(QWidget& widget);
    bool canUndo() const;
    bool canRedo() const;
    void clearHistory();
public slots:
    void undo();
    void redo();
signals:
    void nodeSelected(const QString& id);
    void selectionChanged();
    void nodeMoved(const QString& id, const QPointF& position);
    void nodeResized(const QString& id, const QSizeF& size);
    void nodeRemoved(const QString& id);
    void nodesConnected(const QString& sourceId, const QString& targetId);
    void portsConnected(const QString& sourceId, const QString& sourcePort, const QString& targetId, const QString& targetPort);
    void connectionRejected(const QString& reason);
    void edgeRemoved(const QString& id);
    void graphChanged();
    void historyChanged();
    void presetChanged(shadcn::CanvasPreset preset);
    void zoomChanged(double zoom);
    /// Append host actions to the supplied menu; the position is in world coordinates.
    void contextMenuRequested(QMenu* menu, const QPointF& position);
protected:
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent*) override;
private:
    void paintContent(QPainter& painter, bool gpu);
    struct State;
    std::unique_ptr<State> d;
};

} // namespace shadcn
