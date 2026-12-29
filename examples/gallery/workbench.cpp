// SPDX-License-Identifier: MIT
#include <shadcn/workbench.hpp>

#include <shadcn/ai.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_icons.hpp>

#include <QResizeEvent>
#include <QTextCursor>

namespace gallery {
namespace {
using namespace shadcn;

CanvasGraph researchGraph() {
    CanvasNodeData lead{"plan", "Planner"};
    lead.kind = "agent";
    lead.icon = "brain";
    lead.hasInput = false;
    lead.position = {0, 76};
    lead.accent = QColor("#8974de");
    lead.data = {{"Enabled", true}, {"Model", "Atlas"}, {"Steps", 6}};
    CanvasNodeData index{"docs", "Library"};
    index.kind = "tool";
    index.icon = "search";
    index.position = {260, 0};
    index.hasOutput = false;
    index.accent = QColor("#16a085");
    index.data = {{"Enabled", true}, {"Collection", "Manuals"}, {"Matches", 8}};
    CanvasNodeData judge{"check", "Reviewer"};
    judge.kind = "agent";
    judge.icon = "shield";
    judge.position = {260, 152};
    judge.hasOutput = false;
    judge.accent = QColor("#4689df");
    judge.data = {{"Enabled", true}, {"Policy", "Citations"}, {"Threshold", 0.8}};
    CanvasGraph graph;
    graph.nodes = {lead, index, judge};
    graph.edges = {{"lookup", "plan", "docs", {}, CanvasEdgeStyle::Animated},
                   {"verify", "plan", "check", {}, CanvasEdgeStyle::Animated}};
    return graph;
}

class AgentInspector final : public QWidget {
public:
    explicit AgentInspector(QWidget* parent)
        : QWidget(parent), canvas_(new Canvas(this)), panels_(new QHBoxLayout) {
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(10);
        auto* tools = new QHBoxLayout;
        auto* count = new Badge({}, this);
        count->setVariant(Variant::Secondary);
        tools->addWidget(count);
        tools->addStretch();
        const auto history = [this, tools](const QString& name, const QString& icon, auto callback) {
            auto* button = new Button(name, this);
            button->setVariant(Variant::Outline);
            button->setButtonSize(ButtonSize::Sm);
            button->setIcon(werkIcon(icon));
            button->setIconSize({14, 14});
            tools->addWidget(button);
            connect(button, &Button::clicked, canvas_, callback);
            return button;
        };
        auto* undo = history(tr("Undo"), "chevron-left", &Canvas::undo);
        auto* redo = history(tr("Redo"), "chevron-right", &Canvas::redo);
        column->addLayout(tools);
        column->addLayout(panels_, 1);
        canvas_->setAccessibleName(tr("Research agents"));
        canvas_->setMinimumWidth(0);
        canvas_->setMinimapVisible(false);
        canvas_->setPreset(CanvasPreset::Langflow);
        canvas_->setGraph(researchGraph());
        canvas_->setSelectedNode("plan");
        panels_->addWidget(canvas_, 5);
        panels_->addWidget(new PropertyInspector(*canvas_, this), 3);
        panels_->setSpacing(14);

        // These are readouts, not another copy of the graph's editable fields.
        const auto body = [](const CanvasNodeData&) {
            auto* label = new QLabel;
            label->setTextFormat(Qt::PlainText);
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            return label;
        };
        canvas_->setNodeWidgetFactory("agent", body);
        canvas_->setNodeWidgetFactory("tool", body);
        connect(canvas_, &Canvas::historyChanged, this, [this, count, undo, redo] {
            undo->setEnabled(canvas_->canUndo());
            redo->setEnabled(canvas_->canRedo());
            int enabled = 0;
            for (const auto& node : canvas_->graph().nodes) {
                const bool on = node.data.value("Enabled").toBool();
                if (on) ++enabled;
                auto* label = qobject_cast<QLabel*>(canvas_->nodeWidget(node.id));
                if (!label) continue;
                QStringList lines{on ? tr("Enabled") : tr("Paused")};
                for (auto it = node.data.begin(); it != node.data.end(); ++it)
                    if (it.key() != "Enabled") lines << it.key() + ": " + it.value().toVariant().toString();
                label->setText(lines.join('\n'));
                label->setEnabled(on);
            }
            count->setText(tr("%1 of %2 active").arg(enabled).arg(canvas_->nodeCount()));
        });
        canvas_->clearHistory();
        canvas_->fitView();
        arrange();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        arrange();
    }

private:
    void arrange() {
        const bool stack = width() < 690;
        panels_->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        panels_->setStretch(0, stack ? 2 : 5);
        setMinimumHeight(stack ? 724 : 502);
    }
    Canvas* canvas_;
    QBoxLayout* panels_;
};

QWidget* sourceDemo(QWidget* parent) {
    auto* workspace = new CodeWorkspace(parent);
    workspace->setMinimumHeight(568);
    workspace->setFiles({
        {"src/timer.hpp", "#pragma once\n\nint secondsLeft(int elapsed);\n"},
        {"src/timer.cpp", "#include \"timer.hpp\"\n\nint secondsLeft(int elapsed) {\n    return 60 - elapsed;\n}\n"},
        {"tests/expiry.cpp", "#include \"timer.hpp\"\n#include <cassert>\n\nint main() {\n    assert(secondsLeft(75) == 0);\n}\n"}
    }, "src/timer.hpp");
    workspace->openFile("src/timer.cpp");
    workspace->editor()->setPlainText("#include \"timer.hpp\"\n#include <algorithm>\n\n"
                                      "int secondsLeft(int elapsed) {\n    return std::max(0, 60 - elapsed);\n}\n");
    workspace->setReviewVisible(true);
    auto& prompt = workspace->prompt();
    prompt.setPlaceholder(QObject::tr("Draft a TODO for the current file…"));
    auto* local = new Badge(QObject::tr("Local · TODO"), &prompt);
    local->setVariant(Variant::Secondary);
    prompt.addToolbarWidget(*local);
    QObject::connect(workspace, &CodeWorkspace::promptSubmitted, workspace, [workspace](const QString&, const QString& text) {
        auto* file = workspace->editor();
        auto cursor = file->textCursor();
        cursor.movePosition(QTextCursor::Start);
        cursor.insertText("// TODO: " + text.simplified() + '\n');
        file->setTextCursor(cursor);
        workspace->setReviewVisible(true);
    });
    return workspace;
}

} // namespace

QWidget* workbench(const QString& slug, QWidget* parent) {
    if (slug == "agent-inspector") return new AgentInspector(parent);
    if (slug == "code-workspace") return sourceDemo(parent);
    return nullptr;
}

} // namespace gallery
