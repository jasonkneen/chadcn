// SPDX-License-Identifier: MIT
#include "host.hpp"

#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_icons.hpp>

#include <QFile>
#include <QGridLayout>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QTextBlock>
#include <QTimer>

namespace gallery {
namespace {
using namespace shadcn;

constexpr struct { const char* name; const char* title; } examples[] = {
    {"palette", "Theme colors, drawn as SVG"},
    {"easing", "Easing curves, drawn as SVG"},
    {"transcript", "Chat transcript model"},
    {"cpp23", "Ranges and std::expected"},
    {"terminal", "Sandbox terminal, as an HTML page"},
    {"music", "Music player, as an HTML page"},
};

constexpr char brief[] = R"(You are writing one C++23 program for an editor in a web page. The page compiles it to WebAssembly and runs it in the browser.
Rules:
- Reply with the complete program in a single ```cpp block and at most two sentences after it. Do not use tools and do not write files.
- One file with int main(). It has the standard library, no arguments, no input, no threads, no files and no network, and it must finish within a few seconds.
- It may include <shadcn/core.hpp> (shadcn::Theme::preset(ThemePreset, ColorMode), theme.color(Role) giving an Rgba with doubles r, g, b, a from 0 to 1, theme.radius(), CubicBezier::make(...)).
- To show a picture or an interactive page, print one complete <svg xmlns=...> or <!doctype html> document to standard output and nothing else. Otherwise print plain text.)";

Theme themeFor(const QWidget& widget) {
    const auto* style = qobject_cast<const Style*>(widget.style());
    return style ? style->theme() : Theme::neutral();
}

QColor ink(const Theme& theme, Role role) {
    const auto c = theme.color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}

QLabel* label(QWidget* parent, const QString& title = {}) {
    auto* text = new QLabel(parent);
    text->setTextFormat(Qt::PlainText);
    auto font = text->font();
    font.setPixelSize(13);
    if (!title.isEmpty()) font.setWeight(QFont::DemiBold);
    text->setFont(font);
    text->setText(title);
    text->setMinimumHeight(20);
    if (title.isEmpty()) {
        text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        text->setWordWrap(true);
    }
    return text;
}

void tint(QLabel* label, const QColor& color) {
    auto palette = label->palette();
    palette.setColor(QPalette::WindowText, color);
    label->setPalette(palette);
}

QString plain(QString text) {
    static const QRegularExpression ansi("\x1b\\[[0-9;]*m");
    return text.remove(ansi);
}

// Accept an unfinished first fence while tokens are arriving. Never render the prose.
QString program(QString reply) {
    reply.replace("\r\n", "\n").replace('\r', '\n').replace("\t", "    ");
    static const QRegularExpression open(R"(^( {0,3})(`{3,}|~{3,})[^`\n]*\n)", QRegularExpression::MultilineOption);
    const auto start = open.match(reply);
    if (!start.hasMatch()) return {};
    const auto fence = start.captured(2);
    const QRegularExpression close(QStringLiteral("^ {0,3}%1{%2,}[ \\t]*$").arg(fence.left(1)).arg(fence.size()),
                                   QRegularExpression::MultilineOption);
    const auto end = close.match(reply, start.capturedEnd());
    auto code = reply.sliced(start.capturedEnd());
    if (end.hasMatch()) {
        code.truncate(end.capturedStart() - start.capturedEnd());
        if (code.endsWith('\n')) code.chop(1);
    }
    if (const auto indent = start.capturedLength(1))
        code.remove(QRegularExpression(QStringLiteral("^ {1,%1}").arg(indent), QRegularExpression::MultilineOption));
    return code;
}

class Source final : public CodeEditor {
public:
    using CodeEditor::CodeEditor;

    void markErrors(const QString& messages) {
        static const QRegularExpression error(R"(main\.cpp:(\d+):\d+:\s*(?:fatal )?error\b)");
        lines_.clear();
        auto matches = error.globalMatch(messages);
        while (matches.hasNext()) {
            const int line = matches.next().captured(1).toInt();
            if (line > 0 && line <= blockCount()) lines_.insert(line);
        }
        highlight();
    }

protected:
    void changeEvent(QEvent* event) override {
        CodeEditor::changeEvent(event);
        if (!lines_.isEmpty() && (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange))
            highlight();
    }

private:
    void highlight() {
        auto color = ink(themeFor(*this), Role::Destructive);
        color.setAlphaF(0.17f);
        QList<QTextEdit::ExtraSelection> selections;
        for (int line : lines_) {
            QTextEdit::ExtraSelection selection;
            selection.cursor = QTextCursor(document()->findBlockByNumber(line - 1));
            selection.format.setBackground(color);
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
            selections.append(selection);
        }
        setExtraSelections(selections);
    }
    QSet<int> lines_;
};

// One owner per conversation. Retiring it also disconnects its host event stream.
struct Session final : QObject {
    using QObject::QObject;
    QString agent, id;
};

class Studio final : public QWidget {
public:
    explicit Studio(QWidget* parent) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        // Let the parent shrink the two-column layout through its stacking breakpoint.
        setMinimumWidth(1);
        auto* page = new QVBoxLayout(this);
        page->setContentsMargins(0, 0, 0, 0);
        page->setSpacing(8);
        page->addLayout(askRow_);
        page->addWidget(progress_);
        page->addWidget(panels_);

        askRow_->setSpacing(8);
        askRow_->setColumnStretch(1, 1);
        agents_->setAccessibleName("Agent");
        agents_->setPlaceholderText("Agent");
        agents_->setMinimumWidth(1);
        agents_->setMaximumWidth(190);
        input_->setPlaceholderText("Describe a program, for example: an animated sine wave as an HTML page");
        input_->setAccessibleName("What to write");
        for (QWidget* control : QList<QWidget*>{agents_, input_, write_}) control->setFixedHeight(36);
        progress_->setText("Looking for local agents…");
        connect(write_, &Button::clicked, this, [this] {
            if (writing_) stop();
            else ask(input_->text().trimmed());
        });
        connect(input_, &Input::returnPressed, this, [this] { ask(input_->text().trimmed()); });
        connect(agents_, &Select::currentIndexChanged, this, [this] { controls(); });
        flush_->setSingleShot(true);
        connect(flush_, &QTimer::timeout, this, &Studio::showProgram);

        panes_->setContentsMargins(1, 1, 1, 1);
        panes_->setSpacing(1);
        panes_->addWidget(source_);
        panes_->addWidget(result_);
        makeSource();
        makeResult();
        arrange(1120);
        for (QWidget* control : QList<QWidget*>{agents_, input_, write_, samples_, run_, editor_, fix_,
                                               diagnostics_, output_, errors_})
            control->installEventFilter(this);
        controls();
        load(0);
        request(this, "agents", {}, [this](const QJsonObject& reply) { listAgents(reply); });
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        arrange(event->size().width());
    }

    void changeEvent(QEvent* event) override {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) refreshTheme();
    }

    void paintEvent(QPaintEvent*) override {
        const auto theme = themeFor(*this);
        QPainter p(this);
        p.translate(panels_->pos());
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(ink(theme, Role::Border));
        p.drawRoundedRect(QRectF(panels_->rect()).adjusted(.5, .5, -.5, -.5), theme.radius(), theme.radius());
        p.setRenderHint(QPainter::Antialiasing, false);
        if (stacked_) {
            const int y = source_->geometry().bottom() + 1;
            p.drawLine(1, y, panels_->width() - 2, y);
        } else {
            const int x = qMax(source_->x(), result_->x()) - 1;
            p.drawLine(x, 1, x, panels_->height() - 2);
        }
        const auto r = result_->geometry();
        p.drawLine(r.left(), r.top() + 48, r.right(), r.top() + 48);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == editor_ && event->type() == QEvent::FocusOut) leaving_ = false;
        if (event->type() != QEvent::KeyPress) return false;
        const auto* key = static_cast<QKeyEvent*>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
            (key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
            compile();
            return true;
        }
        if (watched == editor_) {
            if (key->key() == Qt::Key_Tab && !key->modifiers() && !leaving_ && !editor_->isReadOnly()) {
                editor_->insertPlainText("    ");
                return true;
            }
            leaving_ = key->key() == Qt::Key_Escape;
            if (leaving_) return true; // CodeEditor normally moves focus on Tab.
        }
        return false;
    }

private:
    void makeSource() {
        source_->setAccessibleName("Source");
        auto* column = new QVBoxLayout(source_);
        column->setContentsMargins(10, 8, 10, 10);
        column->setSpacing(8);
        column->addLayout(tools_);
        tools_->setSpacing(8);
        tools_->setColumnStretch(1, 1);
        tools_->addWidget(label(source_, "main.cpp"), 0, 0);
        samples_->setAccessibleName("Example program");
        samples_->setPlaceholderText("Examples");
        samples_->setMinimumWidth(1);
        samples_->setFixedHeight(32);
        samples_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        for (const auto& sample : examples) samples_->addItem(sample.title, sample.name);
        connect(samples_, &Select::currentIndexChanged, this, &Studio::load);
        run_->setObjectName("studioRun");
        run_->setIcon(werkIcon("play"));
        run_->setIconSize({14, 14});
        run_->setButtonSize(ButtonSize::Sm);
        run_->setToolTip("Compile and run (Ctrl/⌘ + Enter)");
        tools_->addWidget(run_, 0, 2);
        connect(run_, &Button::clicked, this, &Studio::compile);
        editor_->setFilePath("main.cpp");
        editor_->setLanguage(CodeEditor::Language::Cpp);
        editor_->setLineNumbersVisible(true);
        editor_->setObjectName("studioEditor");
        editor_->setAccessibleName("C++ source");
        editor_->setAccessibleDescription("Ctrl or Command + Enter to compile and run. Escape then Tab to leave the editor.");
        column->addWidget(editor_, 1);
        connect(editor_, &CodeEditor::textChanged, this, [this] {
            samples_->setCurrentIndex(-1);
            editor_->markErrors({});
            problem_.clear();
            fix_->hide();
        });
    }

    Textarea* console(const QString& name, bool problem) {
        auto* text = new Textarea(result_);
        text->setAccessibleName(name);
        text->setReadOnly(true);
        text->setTabChangesFocus(true);
        text->setInvalid(problem);
        text->setFont(editor_->font());
        text->setMinimumSize(1, 44);
        text->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        text->hide();
        return text;
    }

    void makeResult() {
        result_->setAccessibleName("Result");
        auto* column = new QVBoxLayout(result_);
        column->setContentsMargins(14, 8, 14, 14);
        column->setSpacing(0);
        auto* head = new QHBoxLayout;
        auto* title = label(result_, "Result");
        title->setFixedHeight(32);
        head->addWidget(title);
        head->addStretch();
        fix_->setVariant(Variant::Outline);
        fix_->setButtonSize(ButtonSize::Xs);
        fix_->setIcon(werkIcon("wrench"));
        fix_->setIconSize({14, 14});
        connect(fix_, &Button::clicked, this, [this] { ask("It did not work. Fix it.\n\n" + problem_); });
        head->addWidget(fix_);
        column->addLayout(head);
        column->addSpacing(22);
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        icon_->setFixedSize(16, 20);
        row->addWidget(icon_, 0, Qt::AlignTop);
        row->addWidget(status_, 1);
        column->addLayout(row);
        column->addSpacing(10);
        auto* body = new QVBoxLayout;
        body->setSpacing(10);
        diagnostics_ = console("Compiler diagnostics", true);
        output_ = console("Standard output", false);
        errors_ = console("Standard error", true);
        preview_->setAccessibleName("Program output");
        preview_->hide();
        nothing_->setText("The program ran and printed nothing.");
        body->addWidget(diagnostics_, 2);
        body->addWidget(output_, 4);
        body->addWidget(preview_, 6);
        body->addWidget(errors_, 2);
        body->addWidget(nothing_, 0, Qt::AlignTop);
        body->addStretch(0);
        column->addLayout(body, 1);
    }

    void arrange(int width) {
        const bool stacked = width <= 860;
        const bool compact = width < 450;
        if (askRow_->count() && stacked_ == stacked && compact_ == compact) return;
        stacked_ = stacked;
        compact_ = compact;
        panes_->setDirection(stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        panes_->setStretch(0, stacked ? 21 : 23);
        panes_->setStretch(1, stacked ? 19 : 20);
        panels_->setFixedHeight(stacked ? 803 : 540);
        askRow_->removeWidget(agents_);
        askRow_->removeWidget(input_);
        askRow_->removeWidget(write_);
        askRow_->addWidget(input_, 0, stacked ? 0 : 1, 1, stacked ? 3 : 1);
        askRow_->addWidget(agents_, stacked ? 1 : 0, 0, 1, stacked ? 2 : 1);
        askRow_->addWidget(write_, stacked ? 1 : 0, 2);
        tools_->removeWidget(samples_);
        tools_->addWidget(samples_, compact ? 1 : 0, compact ? 0 : 1, 1, compact ? 3 : 1);
        QWidget::setTabOrder({stacked ? static_cast<QWidget*>(input_) : agents_,
                              stacked ? static_cast<QWidget*>(agents_) : input_, write_, samples_, run_,
                              editor_, fix_, diagnostics_, output_, errors_});
    }

    enum class Status { Hint, Busy, Ok, Failed };

    void refreshTheme() {
        const auto theme = themeFor(*this);
        const auto quiet = ink(theme, Role::MutedForeground);
        tint(progress_, quiet);
        tint(nothing_, quiet);
        const auto color = state_ == Status::Hint ? quiet : ink(theme, state_ == Status::Failed ? Role::Destructive : Role::Foreground);
        tint(status_, color);
        icon_->setVisible(state_ != Status::Hint);
        if (state_ != Status::Hint) {
            const auto name = state_ == Status::Busy ? "loader" : state_ == Status::Ok ? "circle-check" : "circle-x";
            icon_->setPixmap(werkIcon(name, color).pixmap(16, 16));
        }
        update();
    }

    void status(Status state, const QString& text) {
        state_ = state;
        status_->setText(text);
        refreshTheme();
    }

    void clearResult() {
        if (!preview_->isHidden()) {
            previewDocument(preview_, {}, "Program output");
            preview_->hide();
        }
        for (auto* text : {diagnostics_, output_, errors_}) {
            text->clear();
            text->hide();
        }
        nothing_->hide();
        editor_->markErrors({});
        problem_.clear();
        fix_->hide();
    }

    void load(int index) {
        if (index < 0) return; // A manual edit clears the selection, not the editor.
        clearResult();
        QFile file(":/programs/" + samples_->itemData(index).toString() + ".cpp");
        const QSignalBlocker block(samples_);
        if (!file.open(QIODevice::ReadOnly)) {
            samples_->setCurrentIndex(-1);
            status(Status::Failed, "The example could not be loaded.");
            return;
        }
        editor_->setPlainText(QString::fromUtf8(file.readAll()));
        samples_->setCurrentIndex(index);
        status(Status::Hint, "Compile and run to see the result.");
    }

    void compile() {
        if (compiling_ || writing_) return;
        compiling_ = true;
        clearResult();
        controls();
        status(Status::Busy, "Starting the compiler");
        const auto source = editor_->toPlainText();
        request(this, "compile", {{"source", source}}, [this, source](const QJsonObject& reply) {
            compiling_ = false;
            if (source == editor_->toPlainText()) showResult(reply);
            else status(Status::Hint, "The source changed. Compile and run again.");
            controls();
        }, [this](const QJsonObject& event) {
            if (!compiling_ || event.value("type") != "stage") return;
            const auto stage = event.value("data").toObject().value("stage");
            if (stage == "loading") status(Status::Busy, "Loading the compiler (one time)");
            if (stage == "compiling") status(Status::Busy, "Compiling C++23");
            if (stage == "running") status(Status::Busy, "Running");
        });
    }

    void showResult(const QJsonObject& reply) {
        const bool ok = reply.value("ok").toBool();
        const auto messages = plain(reply.value("diagnostics").toString());
        const auto out = plain(reply.value("stdout").toString());
        const auto err = plain(reply.value("stderr").toString());
        if (ok) {
            const double ms = reply.value("runMs").toDouble();
            status(Status::Ok, QStringLiteral("Compiled in %1 ms · %2 KB · ran in %3 ms")
                .arg(qRound64(reply.value("compileMs").toDouble()))
                .arg(qMax<qint64>(1, qRound64(reply.value("size").toDouble() / 1024)))
                .arg(ms < 1 ? QStringLiteral("under 1") : QString::number(qRound64(ms))));
        } else {
            auto error = plain(reply.value("error").toString());
            if (error.isEmpty()) error = reply.value("exitCode").isDouble()
                ? QStringLiteral("Exited with code %1").arg(reply.value("exitCode").toInt()) : QStringLiteral("Did not compile");
            status(Status::Failed, error);
            problem_ = messages.isEmpty() ? error : messages;
            if (!err.isEmpty()) problem_ += "\n" + err;
        }
        editor_->markErrors(messages);
        const auto print = [](Textarea* console, const QString& text) {
            if (text.isEmpty()) return;
            console->setPlainText(text);
            console->show();
        };
        print(diagnostics_, messages);
        static const QRegularExpression drawn(R"(^\s*(?:<!doctype\s+html\b|<html\b|<svg\b))", QRegularExpression::CaseInsensitiveOption);
        if (drawn.match(out).hasMatch()) {
            preview_->show();
            previewDocument(preview_, out, "Program output");
        } else print(output_, out);
        print(errors_, err);
        nothing_->setVisible(ok && out.isEmpty() && err.isEmpty());
    }

    void listAgents(const QJsonObject& reply) {
        QStringList problems;
        for (const auto& item : reply.value("agents").toArray()) {
            const auto agent = item.toObject();
            // An agent that bypasses permission requests cannot be used here.
            if (!agent.value("asksFirst").toBool()) continue;
            const auto issue = agent.value("problem").toString();
            const auto id = agent.value("id").toString();
            if (!issue.isEmpty()) problems.append(issue);
            else if (!id.isEmpty()) agents_->addItem(agent.value("name").toString(id), id);
        }
        if (agents_->count()) {
            agents_->setCurrentIndex(0);
            progress_->clear();
        } else if (!problems.isEmpty()) progress_->setText(problems.join(' '));
        else if (reply.contains("error")) progress_->setText("Start tools/acp-bridge/server.mjs to have an agent write the program. The compiler works without it.");
        else progress_->setText("No local agent that asks for tool permissions is available. The compiler works without it.");
        controls();
    }

    void controls() {
        const bool available = agents_->currentIndex() >= 0;
        agents_->setEnabled(available && !writing_);
        input_->setEnabled(available && !writing_);
        write_->setEnabled(writing_ ? !stopping_ : available && !compiling_);
        write_->setText(writing_ ? "Stop" : "Write it");
        write_->setIcon(werkIcon(writing_ ? "square" : "sparkles"));
        write_->setIconSize({16, 16});
        editor_->setReadOnly(writing_ != nullptr);
        samples_->setEnabled(!writing_ && !compiling_);
        run_->setEnabled(!compiling_ && !writing_);
        fix_->setVisible(available && !problem_.isEmpty() && !writing_ && !compiling_);
        if (available) fix_->setText(QStringLiteral("Ask %1 to fix it").arg(agents_->currentText()));
    }

    void ask(const QString& text) {
        const auto key = agents_->currentData().toString();
        if (text.isEmpty() || key.isEmpty() || writing_ || compiling_) return;
        auto* session = sessions_.value(key);
        const bool first = !session;
        if (first) {
            session = new Session(this);
            session->agent = key;
            sessions_.insert(key, session);
        }
        writing_ = session;
        ++turn_;
        stopping_ = false;
        reply_.clear();
        written_.clear();
        controls();
        const auto prompt = (first ? QString::fromUtf8(brief) + "\n\n" : QString{}) + "Request: " + text +
                            "\n\nThe editor currently holds:\n```cpp\n" + editor_->toPlainText() + "\n```";
        if (!first) return sendPrompt(prompt);
        progress_->setText("Starting " + agents_->currentText());
        request(session, "open", {{"agent", key}}, [this, session, prompt](const QJsonObject& reply) {
            if (writing_ != session) return;
            session->id = reply.value("id").toString();
            if (session->id.isEmpty()) return retire(session, reply.value("error").toString("The agent could not start."));
            sendPrompt(prompt);
        }, [this, session](const QJsonObject& event) { receive(session, event); });
    }

    void sendPrompt(const QString& prompt) {
        progress_->setText(agents_->currentText() + " is working");
        request(writing_, "prompt", {{"id", writing_->id}, {"text", prompt}},
                [this, session = writing_, turn = turn_](const QJsonObject& reply) {
            if (turn == turn_ && writing_ == session && reply.contains("error")) retire(session, reply.value("error").toString());
        });
    }

    void stop() {
        if (!writing_ || stopping_) return;
        stopping_ = true;
        flush_->stop();
        if (writing_->id.isEmpty()) return retire(writing_, "Stopped.");
        controls();
        progress_->setText("Stopping…");
        request(writing_, "cancel", {{"id", writing_->id}}, [this, session = writing_, turn = turn_](const QJsonObject& reply) {
            if (turn == turn_ && writing_ == session && reply.contains("error")) retire(session, reply.value("error").toString());
        });
    }

    void receive(Session* session, const QJsonObject& event) {
        if (sessions_.value(session->agent) != session) return;
        const auto type = event.value("type");
        const auto payload = event.value("data").toObject();
        if (type == "permission") {
            // Deny even when this conversation is not the selected one. Null cancels
            // the request if the agent didn't offer a one-time rejection.
            QJsonValue reject(QJsonValue::Null);
            for (const auto& item : payload.value("options").toArray()) {
                const auto option = item.toObject();
                if (option.value("kind") == "reject_once") {
                    reject = option.value("optionId");
                    break;
                }
            }
            request(session, "permission", {{"id", session->id}, {"requestId", payload.value("requestId")}, {"optionId", reject}},
                    [this, session](const QJsonObject& reply) {
                if (reply.contains("error")) retire(session, reply.value("error").toString());
            });
        } else if (type == "closed") {
            retire(session, payload.value("reason").toString("The connection to the agent was lost."));
        } else if (session == writing_ && type == "turn" && payload.value("state") != "started") {
            if (stopping_ || payload.value("stopReason") == "cancelled") finish("Stopped.");
            else if (payload.value("state") == "failed") finish(payload.value("message").toString("The agent failed."));
            else finish({});
        } else if (session == writing_ && !stopping_ && type == "update") {
            const auto update = payload.value("sessionUpdate");
            if (update == "agent_thought_chunk") progress_->setText(agents_->currentText() + " is thinking");
            if (update == "agent_message_chunk") {
                reply_ += payload.value("content").toObject().value("text").toString();
                if (!flush_->isActive()) flush_->start(40);
            }
        }
    }

    void showProgram() {
        const auto code = program(reply_);
        if (code.isEmpty() || code == written_) return;
        if (written_.isEmpty()) {
            clearResult();
            status(Status::Hint, "Waiting for the program…");
        }
        progress_->setText(agents_->currentText() + " is writing");
        written_ = code;
        editor_->setPlainText(code);
        editor_->verticalScrollBar()->setValue(editor_->verticalScrollBar()->maximum());
    }

    void retire(Session* session, const QString& reason) {
        if (sessions_.value(session->agent) != session) return;
        sessions_.remove(session->agent);
        session->deleteLater(); // The host closes the associated session.
        if (writing_ == session) finish(reason.isEmpty() ? QStringLiteral("The agent stopped.") : reason);
    }

    void finish(QString problem) {
        flush_->stop();
        if (problem.isEmpty()) {
            showProgram();
            if (written_.trimmed().isEmpty()) {
                problem = reply_.trimmed();
                if (problem.isEmpty()) problem = agents_->currentText() + " did not return a program.";
            }
        }
        writing_ = nullptr;
        controls();
        if (!problem.isEmpty()) {
            progress_->setText(problem);
            if (!written_.isEmpty()) status(Status::Hint, "Compile and run to see the result.");
            return;
        }
        progress_->setText("Written by " + agents_->currentText() + ".");
        input_->clear();
        compile();
    }

    QGridLayout* askRow_ = new QGridLayout;
    Select* agents_ = new Select(this);
    Input* input_ = new Input(this);
    Button* write_ = new Button("Write it", this);
    QLabel* progress_ = label(this);
    QWidget* panels_ = new QWidget(this);
    QBoxLayout* panes_ = new QBoxLayout(QBoxLayout::LeftToRight, panels_);
    QWidget* source_ = new QWidget(panels_);
    QWidget* result_ = new QWidget(panels_);
    QGridLayout* tools_ = new QGridLayout;
    Select* samples_ = new Select(source_);
    Button* run_ = new Button("Compile and run", source_);
    Source* editor_ = new Source(source_);
    Button* fix_ = new Button({}, result_);
    QLabel* status_ = label(result_);
    QLabel* icon_ = new QLabel(result_);
    QLabel* nothing_ = label(result_);
    QWidget* preview_ = new QWidget(result_);
    Textarea *diagnostics_, *output_, *errors_;
    Status state_ = Status::Hint;
    bool stacked_ = false, compact_ = false, leaving_ = false, compiling_ = false;
    QString problem_;
    QHash<QString, Session*> sessions_;
    Session* writing_ = nullptr;
    quint64 turn_ = 0;
    bool stopping_ = false;
    QString reply_, written_;
    QTimer* flush_ = new QTimer(this);
};
} // namespace

QWidget* studioPage(QWidget* parent) { return new Studio(parent); }
} // namespace gallery
