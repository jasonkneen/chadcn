// SPDX-License-Identifier: MIT
#include "demos.hpp"

#include <shadcn/canvas.hpp>
#include <shadcn/overlays.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>

#include <QFontDatabase>
#include <QIntValidator>
#include <QPainter>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QTimer>

namespace gallery {
namespace {
using namespace shadcn;

CanvasNodeData makeNode(const QString& kind, const QString& id, QPointF position) {
    using enum CanvasPortDirection;
    const QColor violet("#9264ef"), gold("#e89637"), jade("#14b89a");
    const auto socket = [](const QString& key, CanvasPortDirection direction, const QString& label,
                           const QString& type, QColor color) {
        CanvasPort port{key, direction, label, type};
        port.color = color;
        port.maxConnections = direction == Input ? 1 : 4;
        return port;
    };
    CanvasNodeData node;
    node.kind = kind;
    node.id = id;
    node.position = position;
    node.status = CanvasNodeStatus::Succeeded;
    if (kind == "prompt") {
        node.title = "Art direction";
        node.icon = "pencil";
        node.badge = "Text";
        node.accent = violet;
        node.size = {230, 258};
        node.ports = {socket("prompt", Output, "Prompt", "text", violet),
                      socket("seed", Output, "Seed", "integer", gold)};
        node.data = {{"prompt", "An alpine lake at dusk"}, {"seed", 7342}};
    } else if (kind == "generate") {
        node.title = "Generate";
        node.icon = "sparkles";
        node.badge = "FX";
        node.accent = gold;
        node.status = CanvasNodeStatus::Running;
        node.size = {232, 252};
        node.ports = {socket("prompt", Input, "Prompt", "text", violet),
                      socket("seed", Input, "Seed", "integer", gold),
                      socket("image", Output, "Image", "image", jade)};
        node.data = {{"glow", 68}, {"moonlight", false}};
    } else {
        node.title = "Preview";
        node.icon = "eye";
        node.badge = "Local";
        node.accent = jade;
        node.size = {238, 248};
        node.ports = {socket("image", Input, "Image", "image", jade)};
    }
    return node;
}

CanvasGraph landscape() {
    CanvasGraph graph;
    graph.nodes = {makeNode("prompt", "art", {0, 66}), makeNode("generate", "fx", {290, 0}),
                   makeNode("preview", "view", {582, 76})};
    graph.edges = {{"text", "art", "fx", {}, CanvasEdgeStyle::Animated, "prompt", "prompt"},
                   {"noise", "art", "fx", {}, CanvasEdgeStyle::Animated, "seed", "seed"},
                   {"render", "fx", "view", {}, CanvasEdgeStyle::Animated, "image", "image"}};
    return graph;
}

// Resolve the actual wiring, including forks and edits made in the JSON editor.
const CanvasNodeData* upstream(const CanvasGraph& graph, const QString& target, const QString& socket) {
    for (const auto& edge : graph.edges)
        if (edge.targetId == target && edge.targetPort == socket) return graph.node(edge.sourceId);
    return nullptr;
}

class LandscapePreview final : public QWidget {
public:
    LandscapePreview(Canvas* canvas, const QString& id) : canvas_(canvas), id_(id) {
        setAccessibleName(tr("Procedural mountain lake preview"));
        connect(canvas, &Canvas::graphChanged, this, [this] { update(); });
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& graph = canvas_->graph();
        const auto* fx = upstream(graph, id_, "image");
        const auto* art = fx ? upstream(graph, fx->id, "prompt") : nullptr;
        const auto* noise = fx ? upstream(graph, fx->id, "seed") : nullptr;
        if (!fx || !art || !noise) {
            p.setPen(canvas_->appearance().muted);
            p.drawText(rect(), Qt::AlignCenter, !fx ? tr("Connect an image") :
                       !art ? tr("Connect a prompt") : tr("Connect a seed"));
            return;
        }
        // This is a deterministic local illustration, not a call to a model.
        auto seed = static_cast<quint32>(noise->data.value("seed").toInt());
        for (const auto c : art->data.value("prompt").toString()) seed = seed * 31u + c.unicode();
        QRandomGenerator rng(seed);
        const bool night = fx->data.value("moonlight").toBool();
        const double glow = qBound(0, fx->data.value("glow").toInt(68), 100) / 100.;
        const QColor zenith(night ? "#0d143d" : "#513697"), haze(night ? "#5759ca" : "#e17ec4");
        const QColor horizon(night ? "#68eced" : "#ffbb75"), light(night ? "#d4ffff" : "#fff6cd");
        const double x = 86 + rng.bounded(86), y = 54 + rng.bounded(12);
        QPainterPath frame;
        frame.addRoundedRect(rect(), 8, 8);
        p.setClipPath(frame);
        p.scale(width() / 240., height() / 160.);
        p.setPen(Qt::NoPen);
        QLinearGradient sky(0, 0, 0, 160);
        sky.setColorAt(0, zenith);
        sky.setColorAt(.34, haze);
        sky.setColorAt(.60, horizon);
        sky.setColorAt(.68, haze);
        sky.setColorAt(1, QColor("#252161"));
        p.fillRect(QRectF(0, 0, 240, 160), sky);
        QRadialGradient bloom(x, y, 29 + glow * 75);
        bloom.setColorAt(0, light);
        bloom.setColorAt(.45, QColor(light.red(), light.green(), light.blue(), 75));
        bloom.setColorAt(1, Qt::transparent);
        p.fillRect(QRectF(0, 0, 240, 160), bloom);
        p.setBrush(light);
        for (int i = 0; i < 55; ++i) {
            const double r = rng.bounded(8) == 0 ? .85 : .38;
            p.drawEllipse(QPointF(rng.bounded(240), rng.bounded(48)), r, r);
        }
        QPainterPath sun;
        const double radius = 11 + 13 * glow;
        sun.addEllipse(QPointF(x, y), radius, radius);
        if (night) {
            QPainterPath shadow;
            shadow.addEllipse(QPointF(x + radius * .45, y - radius * .35), radius * .89, radius * .89);
            sun = sun.subtracted(shadow);
        }
        p.drawPath(sun);

        // Successively darker ridges, then a broken column of reflected light.
        const auto ridge = [&](int base, int depth, QColor ink) {
            QPainterPath path;
            path.moveTo(0, 160);
            for (int i = 0; i <= 240; i += 8) {
                const double slope = qAbs(i - x) / 140.;
                path.lineTo(i, base - slope * depth - rng.bounded(10));
            }
            path.lineTo(240, 160);
            p.fillPath(path, ink);
        };
        p.save();
        p.setClipRect(QRectF(0, 0, 240, 99), Qt::IntersectClip);
        ridge(91, 55, QColor(108, 71, 161, 135));
        ridge(101, 43, QColor(75, 57, 141, 198));
        ridge(108, 38, QColor("#312864"));
        p.restore();
        p.setBrush(light);
        for (int i = 0; i < 78; ++i) {
            const double distance = rng.generateDouble();
            p.setOpacity((1 - distance) * (.25 + glow * .7));
            p.drawRoundedRect(QRectF(x + (rng.generateDouble() - .5) * (18 + distance * 65) - 6,
                                     99 + distance * 61, 2 + rng.bounded(18), .9), .45, .45);
        }
        p.setOpacity(1);
        ridge(184, 82, QColor("#17183f"));
    }

private:
    Canvas* canvas_;
    QString id_;
};

QLabel* caption(QWidget* parent, const QString& text) {
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    auto font = label->font();
    font.setPixelSize(12);
    font.setWeight(QFont::Medium);
    label->setFont(font);
    return label;
}

Button* button(QWidget* parent, const QString& icon, const QString& name, const QString& text = {}) {
    auto* action = new Button(text, parent);
    action->setButtonSize(text.isEmpty() ? ButtonSize::IconSm : ButtonSize::Sm);
    action->setVariant(Variant::Ghost);
    action->setIcon(werkIcon(icon));
    action->setIconSize({16, 16});
    action->setAccessibleName(name);
    action->setToolTip(name);
    return action;
}

// Keep no graph pointers in signal handlers. Other controls, undo or an import
// may have changed the node since this particular editor was constructed.
void commit(Canvas* canvas, const QString& id, const QString& key, const QJsonValue& value) {
    const auto* node = canvas->graph().node(id);
    if (!node || node->data.value(key) == value) return;
    auto fields = node->data;
    fields.insert(key, value);
    canvas->setNodeData(id, fields);
}

QWidget* parameters(Canvas* canvas, const CanvasNodeData& node) {
    auto* body = new QWidget;
    auto* stack = new QVBoxLayout(body);
    stack->setSizeConstraint(QLayout::SetNoConstraint);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(5);
    const auto id = node.id;
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    if (node.kind == "prompt") {
        auto* prompt = new Input(body);
        prompt->setText(node.data.value("prompt").toString());
        prompt->setPlaceholderText(QObject::tr("Describe a landscape"));
        prompt->setAccessibleName(QObject::tr("Landscape prompt"));
        auto* scene = caption(body, QObject::tr("Scene"));
        scene->setBuddy(prompt);
        stack->addWidget(scene);
        stack->addWidget(prompt);
        auto* seed = new Input(body);
        seed->setAccessibleName(QObject::tr("Landscape seed"));
        seed->setValidator(new QIntValidator(0, 999999, seed));
        seed->setText(QString::number(node.data.value("seed").toInt()));
        auto* label = caption(body, QObject::tr("Seed"));
        label->setBuddy(seed);
        row->addWidget(label);
        row->addWidget(seed, 1);
        auto* next = button(body, "retry", QObject::tr("Next seed"));
        next->setVariant(Variant::Outline);
        row->addWidget(next);
        QObject::connect(next, &Button::clicked, seed, [seed] {
            seed->setText(QString::number((seed->text().toInt() + 1) % 1000000));
        });
        QObject::connect(prompt, &Input::textEdited, canvas, [canvas, id](const QString& text) {
            commit(canvas, id, "prompt", text);
        });
        QObject::connect(seed, &Input::textChanged, canvas, [canvas, id](const QString& text) {
            commit(canvas, id, "seed", text.toInt());
        });
    } else {
        auto* glow = new Slider(0, 100, body);
        glow->setAccessibleName(QObject::tr("Sky glow"));
        glow->setSingleStep(1);
        glow->setValues({double(node.data.value("glow").toInt(68))});
        auto* level = caption(body, QString::number(glow->values().first()) + "%");
        auto* head = new QHBoxLayout;
        auto* label = caption(body, QObject::tr("Glow"));
        label->setBuddy(glow);
        head->addWidget(label);
        head->addStretch();
        head->addWidget(level);
        stack->addLayout(head);
        stack->addWidget(glow);
        auto* night = new Switch(body);
        night->setAccessibleName(QObject::tr("Moonlight"));
        night->setChecked(node.data.value("moonlight").toBool());
        auto* moon = caption(body, QObject::tr("Moonlight"));
        moon->setBuddy(night);
        row->addWidget(moon);
        row->addStretch();
        row->addWidget(night);
        QObject::connect(glow, &Slider::valuesChanged, body, [canvas, id, level](const QVector<double>& values) {
            const int value = qRound(values.first());
            level->setText(QString::number(value) + "%");
            commit(canvas, id, "glow", value);
        });
        QObject::connect(night, &Switch::toggled, canvas, [canvas, id](bool checked) {
            commit(canvas, id, "moonlight", checked);
        });
    }
    stack->addSpacing(3);
    stack->addLayout(row);
    return body;
}

void editJson(Canvas* canvas) {
    auto* dialog = new Dialog(canvas);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setContentWidth(530);
    dialog->setTitle(QObject::tr("Workflow JSON"));
    dialog->setDescription(QObject::tr("Copy the graph or paste a replacement to import."));
    auto* text = new Textarea(&dialog->panel());
    text->setAccessibleName(QObject::tr("Graph JSON"));
    auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(12);
    text->setFont(font);
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setPlainText(QString::fromUtf8(canvas->exportJson()));
    dialog->content().addWidget(text, 1);
    auto* error = caption(&dialog->panel(), {});
    error->setWordWrap(true);
    error->hide();
    dialog->content().addWidget(error);
    auto* copy = button(&dialog->panel(), "copy", QObject::tr("Copy JSON"), QObject::tr("Copy"));
    copy->setVariant(Variant::Outline);
    auto* apply = button(&dialog->panel(), "arrow-down", QObject::tr("Import JSON"), QObject::tr("Import"));
    apply->setVariant(Variant::Default);
    dialog->footer().addWidget(copy);
    dialog->footer().addWidget(apply);
    QObject::connect(copy, &Button::clicked, text, [text] {
        text->selectAll();
        text->copy();
        text->setFocus();
    });
    QObject::connect(apply, &Button::clicked, dialog, [=] {
        QString reason;
        if (!canvas->importJson(text->toPlainText().toUtf8(), &reason)) {
            if (reason.isEmpty()) reason = QObject::tr("Invalid graph JSON.");
            text->setError(reason);
            error->setText(reason);
            error->show();
            text->setFocus();
            return;
        }
        canvas->fitView();
        dialog->accept();
    });
    dialog->open();
    text->setFocus();
}

SettingsSelect* picker(QWidget* parent, const QString& name, const QList<SettingsSelect::Option>& items) {
    auto* select = new SettingsSelect(parent);
    select->setAccessibleName(name);
    select->setHeading(name);
    select->setVariant(Variant::Outline);
    select->setButtonSize(ButtonSize::Sm);
    select->setIconSize({14, 14});
    select->setPopupAlign(PopupAlign::Start);
    select->setOptions(items);
    select->setValue(items.first().value);
    return select;
}

SettingsSelect::Option option(auto value, const QString& label, const QIcon& icon = {}) {
    return {QString::number(static_cast<int>(value)), label, icon};
}

class Workflow final : public QWidget {
public:
    explicit Workflow(QWidget* parent) : QWidget(parent), canvas_(new Canvas(this)) {
        setFixedHeight(600);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        canvas_->setMinimumWidth(0); // The standalone canvas normally reserves 320 px.
        canvas_->setAccessibleName(tr("Landscape workflow"));
        canvas_->setMinimapVisible(false);
        canvas_->setSnapToGrid(true);
        auto* layout = new QVBoxLayout(this);
        layout->setSizeConstraint(QLayout::SetNoConstraint);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);
        layout->addLayout(toolbar());
        layout->addWidget(canvas_, 1);
        layout->addLayout(hints());
        selectionTools();

        const auto editor = [this](const CanvasNodeData& node) { return parameters(canvas_, node); };
        canvas_->setNodeWidgetFactory("prompt", editor);
        canvas_->setNodeWidgetFactory("generate", editor);
        canvas_->setNodeWidgetFactory("preview", [this](const CanvasNodeData& node) {
            return new LandscapePreview(canvas_, node.id);
        });
        connect(canvas_, &Canvas::connectionRejected, this, &Workflow::notify);
        connect(canvas_, &Canvas::contextMenuRequested, this, [this](QMenu* menu, QPointF point) {
            menu->addSeparator();
            for (const auto& item : add_->options()) {
                const auto kind = item.value;
                auto* action = menu->addAction(werkIcon(makeNode(kind, {}, {}).icon), tr("Add %1").arg(item.label));
                connect(action, &QAction::triggered, this, [this, kind, point] { insertNode(kind, point); });
            }
        });
        QString reason;
        if (!canvas_->setGraph(landscape(), &reason)) notify(reason);
        canvas_->clearHistory();
        syncEdges();
        connect(canvas_, &Canvas::graphChanged, this, &Workflow::syncEdges);
        connect(canvas_, &Canvas::presetChanged, this, &Workflow::syncEdges);
    }

    QSize sizeHint() const override { return {940, 600}; }
    QSize minimumSizeHint() const override { return {0, 600}; }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        const bool stacked = width() < 770;
        const bool compact = width() < 410;
        tools_->setDirection(stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        styleLabel_->setVisible(!compact);
        routeLabel_->setVisible(!compact);
        add_->setIconOnly(compact);
        add_->setFixedWidth(compact ? 56 : 118);
        json_->setButtonSize(compact ? ButtonSize::IconSm : ButtonSize::Sm);
        const bool labels = width() >= (stacked ? 600 : 960);
        for (auto* toggle : toggles_) toggle->setButtonSize(labels ? ButtonSize::Sm : ButtonSize::IconSm);
        const bool mobile = width() < 650;
        browse_->setVisible(mobile);
        if (!notice_->isActive()) showHint();
        // Let the layout settle before centering a single card on phones. A
        // desktop resize otherwise follows Canvas's own fit/manual-zoom mode.
        if (mobile || event->oldSize().width() < 650) {
            QTimer::singleShot(0, this, [this] {
                if (width() < 650) focusNode(current_);
                else canvas_->fitView();
            });
        }
    }

private:
    QBoxLayout* toolbar() {
        tools_ = new QHBoxLayout;
        tools_->setSpacing(8);
        auto* choices = new QHBoxLayout;
        choices->setSpacing(8);
        styleLabel_ = caption(this, tr("Style"));
        choices->addWidget(styleLabel_);
        auto* style = picker(this, tr("Canvas style"), {
            option(CanvasPreset::Essential, "Essential", werkIcon("square")),
            option(CanvasPreset::Iris, "Iris", werkIcon("brain", QColor("#9872ed"))),
            option(CanvasPreset::Blueprint, "Blueprint", werkIcon("split-horizontal", QColor("#3292db"))),
            option(CanvasPreset::Studio, "Studio", werkIcon("sparkles", QColor("#e98b43"))),
            option(CanvasPreset::Circuit, "Circuit", werkIcon("panel-top", QColor("#16ab89")))});
        style->setMaximumWidth(180);
        styleLabel_->setBuddy(style);
        choices->addWidget(style, 1);
        connect(style, &SettingsSelect::valueChanged, canvas_, [this](const QString& value) {
            canvas_->setPreset(static_cast<CanvasPreset>(value.toInt()));
        });
        routeLabel_ = caption(this, tr("Route"));
        choices->addWidget(routeLabel_);
        route_ = picker(this, tr("Edge route"), {
            option(CanvasEdgeRoute::Auto, tr("Auto")), option(CanvasEdgeRoute::Bezier, tr("Bézier")),
            option(CanvasEdgeRoute::Straight, tr("Straight")), option(CanvasEdgeRoute::Orthogonal, tr("Orthogonal")),
            option(CanvasEdgeRoute::SmoothStep, tr("Smooth step"))});
        route_->setMaximumWidth(160);
        routeLabel_->setBuddy(route_);
        choices->addWidget(route_, 1);
        tools_->addLayout(choices, 1);
        auto* actions = new QHBoxLayout;
        actions->setSpacing(3);
        const auto toggle = [this, actions](const QString& icon, const QString& name, const QString& label, bool checked) {
            auto* control = button(this, icon, name, label);
            toggles_.append(control);
            control->setCheckable(true);
            connect(control, &Button::toggled, control, [control](bool on) {
                control->setVariant(on ? Variant::Secondary : Variant::Ghost);
            });
            control->setChecked(checked);
            actions->addWidget(control);
            return control;
        };
        motion_ = toggle("play", tr("Animate connections"), tr("Motion"), true);
        arrows_ = toggle("transfer", tr("Show arrowheads"), tr("Arrows"), false);
        auto* snap = toggle("pin", tr("Snap to grid"), tr("Snap"), canvas_->snapToGrid());
        auto* map = toggle("globe", tr("Show minimap"), tr("Map"), canvas_->isMinimapVisible());
        connect(snap, &Button::toggled, canvas_, &Canvas::setSnapToGrid);
        connect(map, &Button::toggled, canvas_, &Canvas::setMinimapVisible);
        connect(route_, &SettingsSelect::valueChanged, this, [this](const QString& value) {
            changeEdges(&CanvasEdgeData::route, static_cast<CanvasEdgeRoute>(value.toInt()));
        });
        connect(motion_, &Button::clicked, this, [this](bool on) {
            changeEdges(&CanvasEdgeData::style, on ? CanvasEdgeStyle::Animated : CanvasEdgeStyle::Solid);
        });
        connect(arrows_, &Button::clicked, this, [this](bool on) {
            changeEdges(&CanvasEdgeData::arrows, on ? CanvasArrow::End : CanvasArrow::None);
        });
        actions->addStretch();
        auto* rule = new Separator(Qt::Vertical, this);
        rule->setFixedHeight(18);
        actions->addWidget(rule);
        auto* undo = button(this, "chevron-left", tr("Undo"));
        auto* redo = button(this, "chevron-right", tr("Redo"));
        actions->addWidget(undo);
        actions->addWidget(redo);
        connect(undo, &Button::clicked, canvas_, &Canvas::undo);
        connect(redo, &Button::clicked, canvas_, &Canvas::redo);
        const auto history = [this, undo, redo] {
            undo->setEnabled(canvas_->canUndo());
            redo->setEnabled(canvas_->canRedo());
        };
        connect(canvas_, &Canvas::historyChanged, this, history);
        history();
        json_ = button(this, "code", tr("Import or export JSON"), "JSON");
        connect(json_, &Button::clicked, this, [this] { editJson(canvas_); });
        actions->addWidget(json_);
        add_ = picker(this, tr("Add node"), {{"prompt", tr("Art direction")},
                      {"generate", tr("Generator")}, {"preview", tr("Preview")}});
        add_->setPopupAlign(PopupAlign::End);
        add_->setTriggerIcon(werkIcon("plus"));
        add_->setTriggerLabel(tr("Add node"));
        add_->setVariant(Variant::Secondary);
        connect(add_, &SettingsSelect::activated, this, [this](const QString& kind) { insertNode(kind); });
        actions->addWidget(add_);
        tools_->addLayout(actions);
        return tools_;
    }

    // Use one atomic history entry for the whole change. Keep all other edge
    // properties, including custom waypoints and imported colors, intact.
    template<class T> void changeEdges(T CanvasEdgeData::* field, T value) {
        defaults_.*field = value;
        canvas_->setDefaultEdge(defaults_);
        auto graph = canvas_->graph();
        if (graph.edges.isEmpty()) return;
        for (auto& edge : graph.edges) edge.*field = value;
        const auto nodes = canvas_->selectedNodes();
        const auto selectedEdge = canvas_->selectedEdge();
        QString reason;
        if (!canvas_->setGraph(graph, &reason)) {
            syncEdges();
            return notify(reason);
        }
        if (!selectedEdge.isEmpty()) canvas_->setSelectedEdge(selectedEdge);
        else if (!nodes.isEmpty()) canvas_->setSelectedNodes(nodes);
    }

    void syncEdges() {
        const auto& edges = canvas_->graph().edges;
        if (!edges.isEmpty()) {
            defaults_.style = edges.first().style;
            defaults_.arrows = edges.first().arrows;
            defaults_.route = edges.first().route;
            canvas_->setDefaultEdge(defaults_);
        }
        const QSignalBlocker guard(route_);
        route_->setValue(QString::number(static_cast<int>(defaults_.route)));
        motion_->setChecked(defaults_.style == CanvasEdgeStyle::Animated);
        const auto arrows = defaults_.arrows == CanvasArrow::Auto ? canvas_->appearance().arrows : defaults_.arrows;
        arrows_->setChecked(arrows != CanvasArrow::None);
    }

    void selectionTools() {
        auto* bar = new QWidget(canvas_);
        auto* row = new QHBoxLayout(bar);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        auto* group = button(bar, "split-horizontal", tr("Group selection"), tr("Group"));
        auto* remove = button(bar, "trash", tr("Delete selection"));
        group->setFixedWidth(108);
        for (auto* item : {group, remove}) {
            item->setVariant(Variant::Outline);
            row->addWidget(item);
        }
        const auto refresh = [this, group] {
            const bool grouped = !selectedGroups().isEmpty();
            group->setText(grouped ? tr("Ungroup") : tr("Group"));
            group->setAccessibleName(group->text());
            group->setToolTip(grouped ? tr("Ungroup selection") : tr("Group selected nodes"));
            group->setEnabled(grouped || canvas_->selectedNodes().size() > 1);
        };
        connect(canvas_, &Canvas::selectionChanged, bar, refresh);
        connect(canvas_, &Canvas::graphChanged, bar, refresh);
        connect(group, &Button::clicked, this, [this] {
            const auto groups = selectedGroups();
            if (groups.isEmpty()) {
                if (!canvas_->groupSelection(tr("Composition"))) notify(tr("Select two ungrouped nodes."));
            } else {
                for (const auto& id : groups) canvas_->ungroup(id);
            }
        });
        connect(remove, &Button::clicked, canvas_, &Canvas::deleteSelection);
        refresh();
        canvas_->setToolbarWidget(*bar);
    }

    QStringList selectedGroups() const {
        QStringList result;
        const auto selection = canvas_->selectedNodes();
        for (const auto& group : canvas_->graph().groups) {
            for (const auto& id : group.nodeIds) {
                if (!selection.contains(id)) continue;
                result.append(group.id);
                break;
            }
        }
        return result;
    }

    void insertNode(const QString& kind, std::optional<QPointF> point = {}) {
        const auto& graph = canvas_->graph();
        QString id;
        int index = 1;
        do { id = kind + "-" + QString::number(index++); }
        while (graph.node(id) || graph.edge(id) || graph.group(id));
        auto node = makeNode(kind, id, point.value_or(QPointF{}));
        if (!point) {
            // Fill the first free slot below the pipeline instead of extending
            // the canvas to the right on every addition.
            for (int slot = 0;; ++slot) {
                node.position = {290. * (slot % 3), 380. + 300. * (slot / 3)};
                bool occupied = false;
                for (const auto& other : graph.nodes) {
                    if (QRectF(other.position, other.size).intersects(QRectF(node.position, node.size))) {
                        occupied = true;
                        break;
                    }
                }
                if (!occupied) break;
            }
        }
        canvas_->addNode(node);
        if (!canvas_->graph().node(id)) return notify(tr("Could not add a node."));
        canvas_->setSelectedNode(id);
        if (width() < 650) focusNode(canvas_->nodeCount() - 1);
        else canvas_->fitView();
        notify(tr("Node added. Drag matching ports to connect."));
    }

    QHBoxLayout* hints() {
        auto* line = new QHBoxLayout;
        line->setSpacing(6);
        auto* help = new InfoHint(tr("Drag matching ports to connect. Shift-click or Shift-drag to select. "
                                    "Ctrl+G groups nodes; Delete removes the selection. Double-click a wire to bend it. "
                                    "Right-click for actions. Drag a corner to resize."), this);
        help->setLabel(tr("Canvas shortcuts"));
        line->addWidget(help);
        hint_ = caption(this, {});
        hint_->setForegroundRole(QPalette::PlaceholderText);
        hint_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        line->addWidget(hint_, 1);
        notice_ = new QTimer(this);
        notice_->setSingleShot(true);
        connect(notice_, &QTimer::timeout, this, &Workflow::showHint);
        browse_ = new QWidget(this);
        auto* browse = new QHBoxLayout(browse_);
        browse->setContentsMargins(0, 0, 0, 0);
        browse->setSpacing(2);
        for (const int step : {-1, 1}) {
            auto* nav = button(browse_, step < 0 ? "chevron-left" : "chevron-right",
                               step < 0 ? tr("Previous node") : tr("Next node"));
            nav->setVariant(Variant::Outline);
            connect(nav, &Button::clicked, this, [this, step] { focusNode(current_ + step); });
            browse->addWidget(nav);
        }
        line->addWidget(browse_);
        return line;
    }

    void focusNode(int index) {
        const int count = canvas_->nodeCount();
        if (!count) return;
        current_ = (index % count + count) % count;
        const auto center = canvas_->nodeLayout(canvas_->graph().nodes.at(current_).id).rect.center();
        canvas_->setZoom(1.);
        canvas_->setPan(QPointF(canvas_->rect().center()) - center * canvas_->zoom());
        if (!notice_->isActive()) showHint();
    }

    void showHint() {
        hint_->setToolTip({});
        hint_->setText(width() < 650 ? tr("Browse nodes · Fit for all") :
            tr("Drag ports to connect  ·  Shift-click to select  ·  Double-click a wire to bend"));
    }

    void notify(const QString& message) {
        hint_->setText(message);
        hint_->setToolTip(message);
        notice_->start(4000);
    }

    Canvas* canvas_;
    CanvasEdgeData defaults_;
    QBoxLayout* tools_;
    QLabel *styleLabel_, *routeLabel_, *hint_;
    SettingsSelect *route_, *add_;
    Button *motion_, *arrows_, *json_;
    QList<Button*> toggles_;
    QWidget* browse_;
    QTimer* notice_;
    int current_ = 0;
};

} // namespace

QWidget* workflow(QWidget* parent) {
    return new Workflow(parent);
}
} // namespace gallery
