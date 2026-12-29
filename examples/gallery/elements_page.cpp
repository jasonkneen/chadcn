// SPDX-License-Identifier: MIT
#include "host.hpp"
#include "demos.hpp"

#include <shadcn/ai.hpp>
#include <shadcn/ai_elements_ext.hpp>

#include <QButtonGroup>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>

namespace gallery {
namespace {
using namespace shadcn;

// [demo:elements-persona] Persona
class PersonaStates final : public QWidget {
public:
    explicit PersonaStates(Persona* orb, QWidget* parent) : QWidget(parent) {
        auto* group = new QButtonGroup(this);
        const auto add = [this, group, orb](const QString& text, PersonaState state) {
            auto* button = new Button(text, this);
            button->setButtonSize(ButtonSize::Xs);
            button->setVariant(Variant::Outline);
            button->setCheckable(true);
            group->addButton(button);
            buttons_.append(button);
            connect(button, &Button::toggled, orb, [button, orb, state](bool checked) {
                button->setVariant(checked ? Variant::Default : Variant::Outline);
                if (checked) {
                    orb->setState(state);
                    orb->setAccessibleName(QStringLiteral("Voice orb, ") + button->text().toLower());
                }
            });
            button->setChecked(state == PersonaState::Idle);
        };
        add(QStringLiteral("Idle"), PersonaState::Idle);
        add(QStringLiteral("Listening"), PersonaState::Listening);
        add(QStringLiteral("Thinking"), PersonaState::Thinking);
        add(QStringLiteral("Speaking"), PersonaState::Speaking);
        add(QStringLiteral("Asleep"), PersonaState::Asleep);
    }

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(width, false); }
    QSize sizeHint() const override { return {360, heightForWidth(360)}; }

protected:
    void resizeEvent(QResizeEvent* event) override {
        setFixedHeight(arrange(event->size().width(), true));
    }

private:
    int arrange(int width, bool place) const {
        constexpr int gap = 8;
        int y = 0;
        for (qsizetype first = 0; first < buttons_.size();) {
            qsizetype last = first;
            int used = 0;
            while (last < buttons_.size()) {
                const int next = used + (last == first ? 0 : gap) + buttons_[last]->sizeHint().width();
                if (last != first && next > width) break;
                used = next;
                ++last;
            }
            int x = (width - used) / 2;
            const int height = buttons_[first]->sizeHint().height();
            for (; first < last; ++first) {
                const int w = buttons_[first]->sizeHint().width();
                if (place) buttons_[first]->setGeometry(x, y, w, height);
                x += w + gap;
            }
            y += height + gap;
        }
        return y - gap;
    }
    QList<Button*> buttons_;
};

QWidget* personaDemo(QWidget* parent) {
    auto* card = new Card(parent);
    auto* orb = new Persona(card);
    orb->setFixedSize(176, 176);
    card->content().addWidget(orb, 0, Qt::AlignHCenter);
    card->content().addWidget(new PersonaStates(orb, card));
    return card;
}
// [/demo:elements-persona]

// [demo:elements-trace] Reasoning, tools and plan
QWidget* traceDemo(QWidget* parent) {
    auto* card = new Card(parent);
    card->content().setSpacing(18);
    auto* trace = new Trace(card);
    trace->content().setSpacing(10);
    auto* thought = new Reasoning(trace);
    thought->setDurationSeconds(1);
    thought->setReasoningText(QStringLiteral("The build fails in one file, so I will read it before changing anything."));
    thought->setOpen(true);
    QTimer::singleShot(1000, thought, [thought] { thought->setOpen(false); });
    trace->addWidget(*thought);

    auto* read = new ToolCall(QStringLiteral("Read src/core.cpp"), trace);
    read->setState(ToolCallState::Completed);
    read->setGlyph(TraceGlyph::File);
    read->setSpread(true);
    read->setOutput(QStringLiteral("124  return radius_;"));
    trace->addWidget(*read);

    const auto command = QStringLiteral("cmake --build build");
    auto* build = new ToolCall(command, trace);
    build->setState(ToolCallState::Running);
    build->setTitle(command);
    build->setDescription(QStringLiteral("Running"));
    build->setGlyph(TraceGlyph::Terminal);
    build->setSpread(true);
    build->setInput(command, QStringLiteral("sh"));
    trace->addWidget(*build);
    card->content().addWidget(trace);

    auto* panel = new Card(card);
    panel->layout()->setContentsMargins(0, 10, 0, 12);
    panel->content().setContentsMargins(14, 0, 14, 0);
    auto* plan = new AgentPlan(QStringLiteral("Plan"), panel);
    plan->addStep(QStringLiteral("Find the failing file"), TraceStatus::Idle);
    plan->addStep(QStringLiteral("Build again"), TraceStatus::Running);
    plan->addStep(QStringLiteral("Run the tests"), TraceStatus::Pending);
    plan->setGlyph(TraceGlyph::ListTodo);
    plan->setOpen(true);
    panel->content().addWidget(plan);
    card->content().addWidget(panel);
    return card;
}
// [/demo:elements-trace]

// [demo:elements-code-block] Code block
class CodePair final : public QWidget {
public:
    explicit CodePair(QWidget* parent) : QWidget(parent), row_(new QBoxLayout(QBoxLayout::LeftToRight, this)) {
        row_->setContentsMargins(0, 0, 0, 0);
        row_->setSpacing(14);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        const auto before = QStringLiteral("    ThemePreset::Neutral, ColorMode::Light);");
        const auto after = QStringLiteral("    ThemePreset::Violet, ColorMode::Dark);");
        auto* source = new CodeBlock(this);
        source->setTitle(QStringLiteral("main.cpp"));
        source->setLineNumbersVisible(true);
        source->setCode(QStringLiteral("auto theme = shadcn::Theme::preset(\n%1\nshadcn::install(app, theme);").arg(after),
                        QStringLiteral("cpp"));
        row_->addWidget(source, 1, Qt::AlignTop);

        auto* diff = new CodeBlock(this);
        diff->setTitle(QStringLiteral("main.cpp   +1  -1"));
        diff->setLineNumbersVisible(false);
        diff->setLines({{before, CodeBlockLineVariant::Removed}, {after, CodeBlockLineVariant::Added}},
                       QStringLiteral("cpp"));
        diff->copyButton().setValue(after + QLatin1Char('\n'));
        row_->addWidget(diff, 1, Qt::AlignTop);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        row_->setDirection(event->size().width() <= 860 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    }

private:
    QBoxLayout* row_;
};
// [/demo:elements-code-block]
} // namespace

QWidget* elementsPage(QWidget* parent) {
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(40);
    layout->setAlignment(Qt::AlignTop);
    layout->addWidget(section(page, QStringLiteral("Persona"),
        QStringLiteral("A voice orb that follows the state of a conversation."),
        personaDemo(page), QStringLiteral("elements-persona")));
    layout->addWidget(section(page, QStringLiteral("Canvas"),
        QStringLiteral("Drag between compatible ports to connect nodes. Scroll to pan, Ctrl/Cmd-scroll or pinch to zoom."),
        workflow(page), QStringLiteral("workflow")));
    layout->addWidget(section(page, QStringLiteral("Reasoning, tools and plan"),
        QStringLiteral("The parts an agent's reply is built from."),
        traceDemo(page), QStringLiteral("elements-trace")));
    layout->addWidget(section(page, QStringLiteral("Code block"),
        QStringLiteral("Highlighted source and a change to a file."),
        new CodePair(page), QStringLiteral("elements-code-block")));
    return page;
}
} // namespace gallery
