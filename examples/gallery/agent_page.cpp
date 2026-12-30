// SPDX-License-Identifier: MIT
// The host owns the transport. Each open chat owns its widgets and its event subscription.
#include "host.hpp"

#include <QBoxLayout>
#include <QDir>
#include <QElapsedTimer>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTextDocument>
#include <QTextEdit>
#include <QTimer>
#include <algorithm>
#include <utility>
#include <functional>
#include <shadcn/shadcn.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>

namespace gallery {
namespace {
using namespace shadcn;

QColor colour(const QWidget& widget, Role role) {
    const auto* style = qobject_cast<const Style*>(widget.style());
    const auto c = (style ? style->theme() : Theme::neutral()).color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}

QVBoxLayout* column(QWidget* parent, int inset = 0, int gap = 8) {
    auto* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(gap);
    return layout;
}

QHBoxLayout* row(QWidget* parent, int gap = 6) {
    auto* layout = new QHBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(gap);
    return layout;
}

class Text final : public QLabel {
public:
    Text(QWidget* parent, const QString& text, Role role = Role::MutedForeground, int pixels = 13,
         QFont::Weight weight = QFont::Normal) : QLabel(parent), role_(role) {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setWordWrap(true);
        setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont f = font();
        f.setPixelSize(pixels);
        f.setWeight(weight);
        setFont(f);
        setText(text);
        refresh();
    }

protected:
    void changeEvent(QEvent* event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) refresh();
    }

private:
    void refresh() {
        auto p = palette();
        p.setColor(QPalette::WindowText, colour(*this, role_));
        if (p != palette()) setPalette(p);
    }
    Role role_;
};

Button* action(QWidget* parent, const QString& text, const QString& icon = {}, Variant variant = Variant::Outline) {
    auto* button = new Button(text, parent);
    button->setButtonSize(ButtonSize::Sm);
    button->setVariant(variant);
    if (!icon.isEmpty()) {
        button->setIcon(werkIcon(icon));
        button->setIconSize({14, 14});
    }
    return button;
}

Button* iconAction(QWidget* parent, const QString& label, const QString& icon) {
    auto* button = action(parent, {}, icon, Variant::Ghost);
    button->setButtonSize(ButtonSize::IconSm);
    button->setIconSize({16, 16});
    button->setAccessibleName(label);
    button->setToolTip(label);
    return button;
}

// These buttons need to wrap, and arbitrary filenames and option names must not become mnemonics.
class Choice final : public Button {
public:
    explicit Choice(QWidget* parent) : Button({}, parent) { setVariant(Variant::Outline); }
    QSize sizeHint() const override { return layout() ? layout()->sizeHint().expandedTo(Button::sizeHint()) : Button::sizeHint(); }
    QSize minimumSizeHint() const override { return layout() ? QSize(0, layout()->minimumSize().height()) : Button::sizeHint(); }
};

Button* choice(QWidget* parent, const QString& title, const QString& description = {}, const QString& icon = {}) {
    auto* button = new Choice(parent);
    button->setAccessibleName(title);
    button->setAccessibleDescription(description);
    auto* layout = column(button, description.isEmpty() ? 9 : 14, 4);
    if (!icon.isEmpty()) {
        // Paint the vector at the current device scale and in the live palette.
        class Glyph final : public QWidget {
        public:
            Glyph(QWidget* owner, QIcon image) : QWidget(owner), image_(std::move(image)) {
                setFixedSize(20, 20);
                setAttribute(Qt::WA_TransparentForMouseEvents);
            }
            void paintEvent(QPaintEvent*) override {
                QPainter painter(this);
                painter.setPen(palette().windowText().color());
                image_.paint(&painter, rect());
            }
        private:
            QIcon image_;
        };
        layout->addWidget(new Glyph(button, werkIcon(icon)));
    }
    layout->addWidget(new Text(button, title, Role::Foreground, 14, description.isEmpty() ? QFont::Normal : QFont::DemiBold));
    if (!description.isEmpty()) layout->addWidget(new Text(button, description));
    for (auto* label : button->findChildren<QLabel*>()) label->setAttribute(Qt::WA_TransparentForMouseEvents);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return button;
}

QString plain(QString text) {
    static const QRegularExpression ansi(R"(\x1b\[[\d;?]*[A-Za-z])");
    return text.remove(ansi);
}

// Read-only markdown, never a browser. Do not follow links or load local or remote resources.
class Markdown final : public QTextEdit {
public:
    explicit Markdown(QWidget* parent) : QTextEdit(parent) {
        setFrameStyle(QFrame::NoFrame);
        setReadOnly(true);
        setAcceptDrops(false);
        setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        setTabChangesFocus(true);
    }
    void display(const QString& source) {
        document()->setMarkdown(source, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);
    }
protected:
    QVariant loadResource(int, const QUrl&) override { return {}; }
};

QString kindOf(const QString& name) {
    const QString ext = name.section('.', -1).toLower();
    if (ext == "html" || ext == "htm") return "html";
    if (ext == "svg") return ext;
    if (ext == "md" || ext == "markdown") return "markdown";
    if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c++") return "cpp";
    return {};
}

class Artifacts final : public QWidget {
public:
    explicit Artifacts(QWidget* parent) : QWidget(parent) {
        setAccessibleName("Artifacts");
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        auto* layout = column(this, 10);
        auto* header = row(nullptr, 4);
        picker_ = new SettingsSelect(this);
        picker_->setAccessibleName("Artifact");
        picker_->setButtonSize(ButtonSize::Sm);
        picker_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        header->addWidget(picker_, 1);
        toggle_ = action(this, "Code");
        header->addWidget(toggle_);
        copy_ = new CodeBlockCopyButton({}, this);
        copy_->setButtonSize(ButtonSize::IconSm);
        copy_->setAccessibleName("Copy artifact");
        header->addWidget(copy_);
        auto* dismiss = iconAction(this, "Close artifacts", "x");
        header->addWidget(dismiss);
        layout->addLayout(header);

        code_ = new CodeEditor(this);
        code_->setAccessibleName("Source");
        code_->setReadOnly(true);
        code_->setAcceptDrops(false);
        layout->addWidget(code_, 1);
        markdown_ = new Markdown(this);
        layout->addWidget(markdown_, 1);
        run_ = action(this, "Compile and run", "play", Variant::Default);
        layout->addWidget(run_, 0, Qt::AlignLeft);
        status_ = new Text(this, {});
        layout->addWidget(status_);
        output_ = new CodeEditor(this);
        output_->setAccessibleName("Program output and diagnostics");
        output_->setReadOnly(true);
        output_->setLineNumbersVisible(false);
        output_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        layout->addWidget(output_, 1);
        surface_ = new QWidget(this);  // Reserved for the isolated host preview, including graphical stdout.
        layout->addWidget(surface_, 2);
        layout->addStretch(0);
        hide();

        connect(picker_, &SettingsSelect::activated, this, [this](const QString& name) { open(name); });
        connect(toggle_, &Button::clicked, this, [this] { preview_ = !preview_; draw(); });
        connect(dismiss, &Button::clicked, this, [this] { dismissPanel(); });
        connect(run_, &Button::clicked, this, [this] { compile(); });
    }

    std::function<void()> visibilityChanged;

    void dismissPanel() {
        if (isHidden()) return;
        ++revision_;
        previewDocument(surface_, {}, {});
        hide();
        visibilityChanged();
    }

    void put(const QString& name, const QString& source) {
        if (!items_.contains(name)) {
            choices_.append({name, name.section('/', -1), {}, name.contains('/') ? name : QString()});
            picker_->setOptions(choices_);
        } else if (items_.value(name) == source) return;
        items_.insert(name, source);
        if (current_ == name && !isHidden()) draw();
    }

    void open(const QString& name) {
        if (!items_.contains(name)) return;
        current_ = name;
        picker_->setValue(name);
        preview_ = !kindOf(name).isEmpty();
        show();
        visibilityChanged();
        draw();
    }

    void openSnippet(const QString& language, const QString& source) {
        QString name;
        do {
            name = QString("reply-%1.%2").arg(++snippet_).arg(language == "c++" ? "cpp" : language);
        } while (items_.contains(name));
        put(name, source);
        open(name);
    }

private:
    void draw() {
        ++revision_;
        const QString kind = kindOf(current_);
        const QString source = items_.value(current_);
        const bool document = preview_ && (kind == "html" || kind == "svg");
        const bool cpp = preview_ && kind == "cpp";
        toggle_->setVisible(!kind.isEmpty());
        toggle_->setText(preview_ ? "Code" : "Preview");
        copy_->setValue(source);
        code_->setVisible(!preview_);
        markdown_->setVisible(preview_ && kind == "markdown");
        run_->setVisible(cpp);
        run_->setEnabled(true);
        status_->setVisible(cpp);
        status_->setText("Compile and run C++23 in this tab with ftlc.");
        output_->hide();
        surface_->setVisible(document);
        previewDocument(surface_, document ? source : QString(), current_);
        if (!preview_) {
            code_->setFilePath(current_);
            code_->setPlainText(source);
        } else if (kind == "markdown") markdown_->display(source);
    }

    void compile() {
        run_->setEnabled(false);
        status_->setText("Compiling C++23…");
        output_->hide();
        surface_->hide();
        previewDocument(surface_, {}, {});
        request(this, "compile", {{"source", items_.value(current_)}}, [this, revision = ++revision_](const QJsonObject& result) {
            if (revision != revision_) return;  // Switched file, closed the panel or received a newer version.
            run_->setEnabled(true);
            const auto out = plain(result["stdout"].toString());
            const auto error = result["error"].toString();
            const bool ok = result["ok"].toBool();
            QString status = error;
            if (status.isEmpty()) {
                if (ok) status = QString("Compiled in %1 ms · ran in %2 ms").arg(qRound(result["compileMs"].toDouble())).arg(qRound(result["runMs"].toDouble()));
                else status = result.contains("exitCode") ? QString("Exited with code %1").arg(result["exitCode"].toInt()) : "Did not compile";
            }
            static const QRegularExpression drawing(R"(^\s*(<!doctype html|<html|<svg))", QRegularExpression::CaseInsensitiveOption);
            const bool graphical = drawing.match(out).hasMatch();
            QStringList lines{plain(result["diagnostics"].toString()), graphical ? QString() : out, plain(result["stderr"].toString())};
            lines.removeAll(QString());
            if (ok && lines.isEmpty() && !graphical) status += " · No output";
            status_->setText(status);
            output_->setVisible(!lines.isEmpty());
            output_->setPlainText(lines.join('\n'));
            surface_->setVisible(graphical);
            if (graphical) previewDocument(surface_, out, "Program output");
        });
    }

    QHash<QString, QString> items_;
    QList<SettingsSelect::Option> choices_;
    QString current_;
    int revision_ = 0, snippet_ = 0;
    bool preview_ = false;
    SettingsSelect* picker_;
    Button *toggle_, *run_;
    CodeBlockCopyButton* copy_;
    CodeEditor *code_, *output_;
    Markdown* markdown_;
    Text* status_;
    QWidget* surface_;
};

QString jsonText(const QJsonValue& v) {
    if (v.isArray()) return QString::fromUtf8(QJsonDocument(v.toArray()).toJson()).trimmed();
    if (v.isObject()) return QString::fromUtf8(QJsonDocument(v.toObject()).toJson()).trimmed();
    return v.toVariant().toString();
}

// ACP updates are patches. Keep the accumulated state even while the disclosure is closed,
// but defer constructing large terminal and diff views until someone inspects them.
class LiveTool final : public ToolCall {
public:
    explicit LiveTool(QWidget* parent) : ToolCall("Tool", parent) {
        connect(this, &ToolCall::openChanged, this, [this](bool open) { if (open) render(); });
    }

    void apply(const QJsonObject& patch) {
        for (auto it = patch.begin(); it != patch.end(); ++it)
            if (!it.value().isNull()) call_.insert(it.key(), it.value());
        const auto meta = patch["_meta"].toObject();
        terminal_ += meta[meta["terminal_output"].isObject() ? "terminal_output" : "terminal_output_delta"]["data"].toString();
        if (meta["terminal_exit"].isObject()) exit_ = meta["terminal_exit"]["exit_code"].toInt();
        auto name = call_["title"].toString().section('\n', 0, 0);
        if (name.isEmpty()) name = call_["name"].toString("Tool");
        setToolName(name);
        const auto status = call_["status"].toString();
        if (denied_) setPartState(ai::ToolUIPartState::OutputDenied);
        else if (status == "completed") setPartState(ai::ToolUIPartState::OutputAvailable);
        else if (status == "failed") setPartState(ai::ToolUIPartState::OutputError);
        else if (status == "in_progress") setPartState(ai::ToolUIPartState::InputAvailable);
        else setPartState(ai::ToolUIPartState::InputStreaming);
        if (isOpen()) render();
    }

    void answered(bool allowed) {
        denied_ = !allowed;
        setOpen(false);
        setPartState(allowed ? ai::ToolUIPartState::ApprovalResponded : ai::ToolUIPartState::OutputDenied);
    }

    void finish() {
        if (state() == ToolCallState::Pending || state() == ToolCallState::Running || state() == ToolCallState::ApprovalRequired) {
            setSummary("Stopped");
            setState(ToolCallState::Error);
        }
    }

private:
    void render() {
        const auto raw = call_["rawInput"].toObject();
        const auto command = raw["command"];
        QStringList texts;
        QJsonArray diffs;
        for (const QJsonValue& entry : call_["content"].toArray()) {
            if (entry["type"] == "diff") diffs.append(entry);
            else if (entry["type"] == "content" && entry["content"]["type"] == "text")
                texts.append(entry["content"]["text"].toString());
        }
        if (command.isArray()) setInput(command.toVariant().toStringList().join(' '), "sh");
        else if (command.isString()) setInput(command.toString(), "sh");
        else setInput(diffs.isEmpty() && !raw.isEmpty() ? jsonText(raw) : QString());

        if (diffs != shown_) {
            delete changes_;
            changes_ = new QWidget(this);
            auto* layout = column(changes_);
            for (const QJsonValue& diff : diffs) {
                auto* view = new DiffViewer(changes_);
                view->setDiff(diff["oldText"].toString(), diff["newText"].toString());
                view->setContextLines(3);
                view->setFixedHeight(std::clamp(int(view->lines().size()) * 24 + 12, 76, 240));
                auto* caption = new Text(changes_, diff["path"].toString() + QString("  +%1  −%2").arg(view->additions()).arg(view->deletions()));
                layout->addWidget(caption);
                layout->addWidget(view);
            }
            addContentWidget(*changes_);
            shown_ = diffs;
        }
        auto output = terminal_.isEmpty() ? texts.join("\n\n") : terminal_;
        if (output.isEmpty() && diffs.isEmpty()) output = jsonText(call_["rawOutput"]);
        if (exit_) output += QString("\nExit code %1").arg(exit_);
        if (output.isEmpty() && diffs.isEmpty() && raw.isEmpty()) output = state() == ToolCallState::Completed ? "No output." : "Waiting for output.";
        setOutput(plain(output));
    }

    QJsonObject call_;
    QString terminal_;
    int exit_ = 0;
    bool denied_ = false;
    QJsonArray shown_;
    QWidget* changes_ = nullptr;
};

// AssistantMessage and Reasoning sanitize markdown internally. This embedded app also
// disables the library's normal link activation, including on newly streamed paragraphs.
void disableLinks(QWidget* owner) {
    for (auto* label : owner->findChildren<QLabel*>()) {
        if (label->textFormat() != Qt::RichText) continue;
        label->setOpenExternalLinks(false);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QObject::disconnect(label, &QLabel::linkActivated, owner, nullptr);
    }
}

class Turn final : public QWidget {
public:
    Turn(QWidget* parent, const QString& id, const QString& agent, const QString& workspace, Artifacts* artifacts)
        : QWidget(parent), id_(id), agent_(agent), workspace_(workspace), artifacts_(artifacts) {
        clock_.start();
        auto* layout = column(this, 0, 10);
        body_ = new QVBoxLayout;
        body_->setSpacing(10);
        layout->addLayout(body_);
        waiting_ = new ShimmerLabel("Working", this);
        layout->addWidget(waiting_, 0, Qt::AlignLeft);
        setAccessibleName(agent + " reply");
        flush_.setSingleShot(true);
        flush_.setInterval(32);
        connect(&flush_, &QTimer::timeout, this, [this] { flush(); });
    }

    void updatePart(const QJsonObject& part) {
        const auto type = part["sessionUpdate"].toString();
        if (type == "tool_call" || type == "tool_call_update") tool(part);
        else if (type == "plan") plan(part["entries"].toArray());
        else if ((type == "agent_message_chunk" || type == "agent_thought_chunk") && part["content"]["type"] == "text") {
            const auto text = part["content"]["text"].toString();
            const bool thinking = type == "agent_thought_chunk";
            const auto messageId = part["messageId"].toString();
            if (thinking != bool(thought_) || (!thinking && !messageId.isEmpty() && !messageId_.isEmpty() && messageId != messageId_)) endPart();
            if (!thought_ && !reply_) {
                if (text.trimmed().isEmpty()) return;
                if (thinking) {
                    thought_ = new Reasoning(this);
                    thought_->setStreaming(true);
                    body_->addWidget(thought_);
                } else {
                    reply_ = new AssistantMessage(this);
                    reply_->setActionsVisible(false);
                    body_->addWidget(reply_);
                    lastReply_ = reply_;
                    messageId_ = messageId;
                }
            }
            buffer_ += text;
            if (!flush_.isActive()) flush_.start();
        }
    }

    void steered(const QString& text) {
        endPart();
        auto* bubble = new Bubble(text, this);
        bubble->setAlign(BubbleAlign::End);
        bubble->setVariant(BubbleVariant::Muted);
        body_->addWidget(bubble);
    }

    void permission(const QJsonObject& data) {
        const auto requestId = data["requestId"];
        const auto key = requestId.toVariant().toString();
        if (pending_.contains(key)) return;
        endPart();
        const auto call = data["toolCall"].toObject();
        const auto review = call["rawInput"]["plan"].toString();
        auto* step = review.isEmpty() ? tool(call) : nullptr;
        if (step) {
            step->setPartState(ai::ToolUIPartState::ApprovalRequested);
            step->setOpen(true);
        }
        auto* card = new Card(this);
        card->setAccessibleName("Approval needed");
        auto& content = card->content();
        const auto title = review.isEmpty() ? QString("Allow %1 to do this?").arg(agent_) : QString("Review this plan");
        content.addWidget(new Text(card, title, Role::Foreground, 14, QFont::DemiBold));
        if (review.isEmpty()) {
            content.addWidget(new Text(card, call["title"].toString(call["name"].toString("Tool")), Role::Foreground));
        } else {
            auto* planText = new Markdown(card);
            planText->display(review);
            planText->setFixedHeight(200);
            content.addWidget(planText);
        }
        auto* actions = new QWidget(card);
        auto* options = column(actions, 0, 6);
        auto* outcome = new Text(card, {});
        outcome->hide();
        const auto entries = data["options"].toArray();
        pending_.insert(key, {actions, outcome, entries, step});
        for (const QJsonValue& entry : entries) {
            const auto optionId = entry["optionId"];
            auto* select = choice(actions, entry["name"].toString());
            if (entry["kind"] == "allow_once") select->setVariant(Variant::Secondary);
            options->addWidget(select);
            // Only the actual button press sends an answer. In particular, no defaults,
            // fallbacks or locally invented choices for an unrecognised adapter.
            connect(select, &Button::clicked, this, [this, actions, key, requestId, optionId] {
                if (!pending_.contains(key) || !actions->isEnabled()) return;
                actions->setEnabled(false);
                request(this, "permission", {{"id", id_}, {"requestId", requestId}, {"optionId", optionId}},
                    [this, key](const QJsonObject& result) {
                        const auto error = result["error"].toString();
                        if (error.isEmpty() || !pending_.contains(key)) return;
                        pending_[key].actions->setEnabled(true);
                        body_->addWidget(new Text(this, error, Role::Destructive));
                    });
            });
        }
        content.addWidget(actions);
        content.addWidget(outcome);
        body_->addWidget(card);
        waiting_->hide();
    }

    void answered(const QJsonObject& data) {
        const auto key = data["requestId"].toVariant().toString();
        if (!pending_.contains(key)) return;
        const auto item = pending_.take(key);
        QString label = "Cancelled";
        bool allowed = false;
        for (const QJsonValue& option : item.options) {
            if (option["optionId"] != data["optionId"]) continue;
            label = option["name"].toString();
            allowed = option["kind"].toString().startsWith("allow");
            break;
        }
        item.actions->hide();
        item.outcome->setText(label);
        item.outcome->show();
        if (item.tool) item.tool->answered(allowed);
        waiting_->setVisible(pending_.isEmpty());
    }

    bool needsPermission() const { return !pending_.isEmpty(); }

    void finish(const QJsonObject& data, std::function<void()> retry) {
        endPart();
        for (const auto& item : std::as_const(pending_)) {
            item.actions->hide();
            item.outcome->setText("Cancelled");
            item.outcome->show();
        }
        pending_.clear();
        for (auto* step : std::as_const(tools_)) step->finish();
        waiting_->hide();
        if (data["state"] == "failed") body_->addWidget(new Text(this, data["message"].toString(), Role::Destructive));
        auto* footer = new QWidget(this);
        auto* layout = row(footer);
        auto* again = iconAction(footer, "Retry", "retry");
        connect(again, &Button::clicked, this, std::move(retry));
        layout->addWidget(again);
        if (lastReply_) layout->addWidget(new CodeBlockCopyButton(lastReply_->text(), footer));
        static const QHash<QString, QString> reasons{{"cancelled", "Stopped"}, {"max_tokens", "Stopped at the length limit"},
            {"max_turn_requests", "Stopped at the step limit"}, {"refusal", "The agent declined to continue"}};
        QStringList details{reasons.value(data["stopReason"].toString())};
        details.removeAll(QString());
        const int seconds = std::max(1, int((clock_.elapsed() + 500) / 1000));
        details << (seconds < 60 ? QString("Worked for %1s").arg(seconds) : QString("Worked for %1m %2s").arg(seconds / 60).arg(seconds % 60));
        if (const int tokens = data["usage"]["outputTokens"].toInt(); tokens > 0)
            details << ContextUsage::formatTokens(tokens) + " tokens written";
        layout->addWidget(new Text(footer, details.join(" · "), Role::MutedForeground, 12), 1);
        this->layout()->addWidget(footer);
        for (const auto& name : data["files"].toArray()) record(name.toString());
    }

    void readFiles() {
        // An edit diff can be only a fragment. Fetch the whole file, including files
        // created through the shell and reported only by the final turn event.
        outstanding_ = paths_.size();
        for (const auto& path : std::as_const(paths_)) {
            request(this, "file", {{"id", id_}, {"path", path}}, [this, path](const QJsonObject& result) {
                if (result["text"].isString()) files_.insert(path, result["text"].toString());
                if (--outstanding_ != 0 || files_.isEmpty()) return;
                body_->addWidget(new Text(this, "Changed in the folder"));
                QString best;
                for (const auto& name : std::as_const(paths_)) {
                    if (!files_.contains(name)) continue;  // Removed or too large to show.
                    artifacts_->put(name, files_.value(name));
                    if (best.isEmpty() || (kindOf(best).isEmpty() && !kindOf(name).isEmpty())) best = name;
                    auto* file = choice(this, name);
                    connect(file, &Button::clicked, this, [this, name] { artifacts_->open(name); });
                    body_->addWidget(file);
                }
                files_.clear();
                artifacts_->open(best);
            });
        }
    }

private:
    void flush() {
        flush_.stop();
        if (buffer_.isEmpty()) return;
        if (thought_) {
            thought_->appendReasoningText(buffer_);
            disableLinks(thought_);
        } else if (reply_) {
            reply_->appendText(buffer_);
            disableLinks(reply_);
        }
        buffer_.clear();
    }

    void endPart() {
        flush();
        if (thought_) thought_->setStreaming(false);
        thought_ = nullptr;
        if (!reply_) return;
        for (auto* block : reply_->findChildren<CodeBlock*>()) {
            const auto language = block->language().toLower();
            const auto kind = kindOf(language);
            if (language.contains('.') || kind.isEmpty() || kind == "markdown") continue;
            const bool cpp = kind == "cpp";
            auto* preview = action(block, cpp ? "Run" : "Preview", cpp ? "play" : "eye", Variant::Ghost);
            preview->setButtonSize(ButtonSize::Xs);
            block->setTitle(language);
            block->actions().addWidget(*preview);
            connect(preview, &Button::clicked, this, [this, block, language] { artifacts_->openSnippet(language, block->code()); });
        }
        reply_ = nullptr;
        messageId_.clear();
    }

    void record(QString path) {
        path = QDir::cleanPath(path);
        const QString root = workspace_ + '/';
        if (path.startsWith(root)) path.remove(0, root.size());
        if (path.isEmpty() || path == "." || path == ".." || path.startsWith("../") || QDir::isAbsolutePath(path)) return;
        if (!paths_.contains(path)) paths_.append(path);
    }

    LiveTool* tool(const QJsonObject& patch) {
        endPart();
        const auto id = patch["toolCallId"].toString();
        auto* step = tools_.value(id);
        if (!step) {
            if (patch["sessionUpdate"] == "tool_call_update" && patch["title"].toString().isEmpty()) return nullptr;
            step = new LiveTool(this);
            tools_.insert(id, step);
            body_->addWidget(step);
        }
        step->apply(patch);
        for (const QJsonValue& entry : patch["content"].toArray()) {
            if (entry["type"] == "diff" && entry["path"].toString().startsWith(workspace_ + '/')) record(entry["path"].toString());
        }
        return step;
    }

    void plan(const QJsonArray& entries) {
        QStringList steps;
        for (const QJsonValue& entry : entries) steps.append(entry["content"].toString());
        if (!plan_ || steps != steps_) {
            auto* next = new AgentPlan("Plan", this);
            for (const auto& step : steps) next->addStep(step);
            next->setOpen(!plan_ || plan_->isOpen());
            if (plan_) {
                delete body_->replaceWidget(plan_, next);
                delete plan_;
            } else {
                endPart();
                body_->addWidget(next);
            }
            plan_ = next;
            steps_ = steps;
        }
        for (int i = 0; i < entries.size(); ++i) {
            const auto state = entries[i]["status"].toString();
            plan_->setStepStatus(i, state == "completed" ? TraceStatus::Idle : state == "in_progress" ? TraceStatus::Running :
                state == "failed" ? TraceStatus::Error : TraceStatus::Pending);
        }
    }

    struct Pending {
        QWidget* actions;
        Text* outcome;
        QJsonArray options;
        LiveTool* tool;
    };
    QString id_, agent_, workspace_;
    Artifacts* artifacts_;
    QElapsedTimer clock_;
    QVBoxLayout* body_;
    ShimmerLabel* waiting_;
    QTimer flush_;
    QString buffer_, messageId_;
    AssistantMessage *reply_ = nullptr, *lastReply_ = nullptr;
    Reasoning* thought_ = nullptr;
    AgentPlan* plan_ = nullptr;
    QStringList steps_, paths_;
    QHash<QString, LiveTool*> tools_;
    QHash<QString, Pending> pending_;
    QHash<QString, QString> files_;
    qsizetype outstanding_ = 0;
};

// A session, its event subscription, and its entire transcript share one lifetime.
class Conversation final : public QWidget {
public:
    Conversation(QWidget* parent, const QJsonObject& agent) : QWidget(parent), agent_(agent["name"].toString()) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        layout_ = row(this, 0);
        opening_ = new QWidget(this);
        auto* progress = column(opening_, 20);
        progress->addStretch();
        progress->addWidget(new ShimmerLabel("Starting " + agent_, opening_), 0, Qt::AlignCenter);
        progress->addStretch();
        layout_->addWidget(opening_);
    }

    std::function<void()> changed;
    std::function<void()> back;
    QString title = "New chat";
    QString detail() const {
        if (closed_) return agent_ + " · Closed";
        if (turn_ && turn_->needsPermission()) return "Approval needed";
        return agent_;
    }

    void open(const QJsonObject& agent) {
        request(this, "open", {{"agent", agent["id"]}}, [this, agent](const QJsonObject& result) {
            opening_->hide();
            opening_->deleteLater();
            if (result.contains("error")) {
                closed_ = true;
                auto* panel = new QWidget(this);
                auto* failure = column(panel, 24);
                failure->addStretch();
                failure->addWidget(new Text(panel, result["error"].toString(), Role::Destructive));
                auto* goBack = action(panel, "Back", "chevron-left");
                connect(goBack, &Button::clicked, this, back);
                failure->addWidget(goBack, 0, Qt::AlignCenter);
                failure->addStretch();
                layout_->addWidget(panel);
                changed();
                return;
            }
            id_ = result["id"].toString();
            workspace_ = result["workspace"].toString();
            steers_ = result["steers"].toBool();
            buildChat();
            configure(result["configOptions"].toArray());
            intro(result["asksFirst"].toBool(agent["asksFirst"].toBool()));
            if (isVisible()) prompt_->editor().setFocus();
        }, [this](const QJsonObject& event) { receive(event); });
    }

    void shutdown() {
        if (artifacts_) artifacts_->dismissPanel();
        if (!closed_ && !id_.isEmpty()) {
            closed_ = true;
            request(this, "close", {{"id", id_}}, [](const QJsonObject&) {});
        }
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        arrange();
    }

private:
    void buildChat() {
        chat_ = new Chat(this);
        chat_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        chat_->setQueueing(true);
        chat_->modelSelector().hide();
        chat_->suggestions().hide();
        chat_->contextUsage().hide();
        chat_->scroller().setAccessibleName("Conversation");
        chat_->scroller().content().setSpacing(16);
        layout_->addWidget(chat_, 1);
        artifacts_ = new Artifacts(this);
        layout_->addWidget(artifacts_, 1);
        artifacts_->visibilityChanged = [this] { arrange(); };

        prompt_ = &chat_->promptInput();
        prompt_->setPlaceholder("Ask for a change, a file or an explanation");
        prompt_->editor().setAccessibleName("Message");
        prompt_->editor().setTabChangesFocus(true);
        prompt_->setFocusProxy(&prompt_->editor());
        prompt_->attachButton().hide();
        prompt_->sendButton().setIcon(werkIcon("arrow-up"));
        prompt_->sendButton().setIconSize({16, 16});
        MessageQueue& queue = chat_->queue();
        if (steers_) queue.setSendAction("Steer", "Add this to what the agent is doing now");
        else queue.setSendAction("Send now", "Stop the agent and send this");
        connect(chat_, &Chat::messageSubmitted, this, [this](const QString& text) { send(text); });
        connect(chat_, &Chat::steerRequested, this, [this](const QString& text) { steer(text); });
        connect(prompt_, &PromptInput::stopRequested, this, [this] { cancel(); });

        settings_ = new QWidget(prompt_);
        auto* selectors = row(settings_, 2);
        for (const auto& category : {QString("mode"), QString("model"), QString("thought_level")}) {
            SettingsSelect* select;
            if (category == "model") {
                auto* search = new SearchSelect(settings_);
                search->setSearchPlaceholder("Search models");
                select = search;
            } else select = new SettingsSelect(settings_);
            select->setVariant(Variant::Ghost);
            select->setButtonSize(ButtonSize::Sm);
            select->setMaximumWidth(category == "model" ? 178 : 146);
            select->setPopupAlign(PopupAlign::Start);
            selectors->addWidget(select);
            selects_.insert(category, select);
            connect(select, &SettingsSelect::activated, this, [this, category](const QString& value) { setOption(category, value); });
        }
        prompt_->toolbar().insertWidget(0, settings_);
        arrange();
    }

    void arrange() {
        if (!artifacts_) return;
        const bool split = !artifacts_->isHidden() && width() >= 710;
        chat_->setVisible(split || artifacts_->isHidden());
        const int available = split ? width() / 2 : width();
        const int inset = available < 500 ? 10 : 18;
        chat_->layout()->setContentsMargins(inset, 12, inset, 12);
        // Keep the queue/stop controls reachable with three settings and a context readout.
        const bool compact = available < 660;
        if (compact == compact_) return;
        compact_ = compact;
        auto* composer = qobject_cast<QBoxLayout*>(prompt_->layout());
        if (compact) {
            prompt_->toolbar().removeWidget(settings_);
            composer->insertWidget(composer->count() - 1, settings_);
        } else {
            composer->removeWidget(settings_);
            prompt_->toolbar().insertWidget(0, settings_);
        }
    }

    void intro(bool asksFirst) {
        intro_ = new QWidget(chat_);
        auto* layout = column(intro_, 0, 10);
        layout->addSpacing(16);
        layout->addWidget(new Text(intro_, agent_ + " is ready", Role::Foreground, 18, QFont::DemiBold));
        layout->addWidget(new Text(intro_, id_.startsWith("demo-") ? QString("Simulated replies stay in this browser. No files or commands are accessed.") : "It works in " + workspace_ + (asksFirst
            ? " and asks before it changes files or runs commands." : ". It changes files and runs commands without asking.")));
        layout->addSpacing(4);
        const QStringList ideas{
            "Plan it as steps first, then write hello.cpp that prints a multiplication table, and run it.",
            "Make a single-file HTML page called clock.html with an animated analogue clock.",
            "What is in this folder? Answer with a table."};
        for (const auto& text : ideas) {
            auto* suggestion = choice(intro_, text);
            layout->addWidget(suggestion);
            connect(suggestion, &Button::clicked, this, [this, text] {
                prompt_->setText(text);
                prompt_->editor().moveCursor(QTextCursor::End);
                prompt_->editor().setFocus();
            });
        }
        chat_->scroller().content().insertWidget(0, intro_);
    }

    void configure(const QJsonArray& options) {
        config_ = options;
        for (auto* select : std::as_const(selects_)) select->hide();
        bool any = false;
        for (const QJsonValue& option : options) {
            auto* select = selects_.value(option["category"].toString());
            if (!select) continue;
            const auto label = option["name"].toString();
            select->setAccessibleName(label);
            select->setHeading(label);
            select->setPlaceholderText(label);
            QList<SettingsSelect::Option> choices;
            QList<SettingsSelect::Group> groups;
            const auto toOption = [](const QJsonValue& value) -> SettingsSelect::Option {
                return {value["value"].toString(), value["name"].toString(), {}, value["description"].toString()};
            };
            for (const QJsonValue& entry : option["options"].toArray()) {
                if (!entry["options"].isArray()) choices.append(toOption(entry));
                else {
                    SettingsSelect::Group group{entry["name"].toString(), {}};
                    for (const auto& child : entry["options"].toArray()) group.options.append(toOption(child));
                    groups.append(group);
                }
            }
            select->setOptions(choices);
            select->setGroups(groups);
            select->setValue(option["currentValue"].toString());
            select->show();
            any = true;
        }
        settings_->setVisible(any);
    }

    void setOption(const QString& category, const QString& value) {
        if (closed_) return;
        for (const QJsonValue& option : std::as_const(config_)) {
            if (option["category"] != category || option["currentValue"] == value) continue;
            settings_->setEnabled(false);
            request(this, "option", {{"id", id_}, {"optionId", option["id"]}, {"value", value}}, [this](const QJsonObject& result) {
                if (closed_) return;
                settings_->setEnabled(true);
                if (result.contains("error")) {
                    configure(config_);
                    notice(result["error"].toString());
                } else configure(result["configOptions"].toArray());
            });
            break;
        }
    }

    void notice(const QString& text) {
        chat_->scroller().addWidget(*new Text(chat_, text, Role::Destructive));
    }

    void send(const QString& text) {
        if (turn_ || closed_) return;
        if (intro_) {
            intro_->hide();
            intro_->deleteLater();
            intro_ = nullptr;
        }
        title = text.simplified();
        promptText_ = text;
        turn_ = new Turn(chat_, id_, agent_, workspace_, artifacts_);
        chat_->scroller().addWidget(*turn_);
        prompt_->sendButton().setIcon(werkIcon("square"));
        chat_->setStatus(ai::ChatStatus::Streaming);
        changed();
        request(this, "prompt", {{"id", id_}, {"text", text}}, [this, turn = turn_](const QJsonObject& result) {
            // Successful submission is not the end of a turn. The event stream owns that transition.
            if (turn == turn_ && result.contains("error")) finish({{"state", "failed"}, {"message", result["error"]}});
        });
    }

    void steer(const QString& text) {
        if (closed_) return;
        if (!turn_) return chat_->submitNext({text, {}});
        if (!steers_) {
            chat_->queue().setPaused(false);
            chat_->submitNext({text, {}});
            cancel();
            return;
        }
        ++steering_;
        request(this, "steer", {{"id", id_}, {"text", text}}, [this, turn = turn_, text](const QJsonObject& result) {
            --steering_;
            if (closed_) return;
            if (result["taken"].toBool()) turn->steered(text);
            else {
                if (result.contains("error")) notice(result["error"].toString());
                chat_->queue().prepend({text, {}});
            }
            if (!turn_ && steering_ == 0) ready();
        });
    }

    void cancel() {
        // Stop pauses MessageQueue in Chat. Send now on a non-steering agent does not.
        if (!turn_ || closed_) return;
        request(this, "cancel", {{"id", id_}}, [this](const QJsonObject& result) {
            if (result.contains("error")) notice(result["error"].toString());
        });
    }

    void finish(const QJsonObject& result) {
        if (!turn_) return;
        auto* done = std::exchange(turn_, nullptr);
        done->finish(result, [this, text = promptText_] {
            if (!turn_ && !closed_ && !steering_) chat_->submitNext({text, {}});
        });
        failed_ = result["state"] == "failed" || closed_;
        if (failed_) chat_->queue().setPaused(true);
        changed();
        // Wait for any outstanding steering acknowledgements before dequeuing. Otherwise
        // a rejected steer can be overtaken by the next prompt, or sent twice.
        if (!steering_ || closed_) ready();
        if (!closed_) done->readFiles();
    }

    void ready() {
        prompt_->sendButton().setIcon(werkIcon("arrow-up"));
        // Ready may synchronously deliver the next queued message.
        chat_->setStatus(failed_ ? ai::ChatStatus::Error : ai::ChatStatus::Ready);
    }

    void receive(const QJsonObject& event) {
        if (!chat_ || closed_) return;
        const auto type = event["type"].toString();
        const auto data = event["data"].toObject();
        if (type == "update") {
            const auto kind = data["sessionUpdate"].toString();
            if (kind == "usage_update" && data["size"].toInt() > 0) {
                chat_->contextUsage().setUsage(data["used"].toInt(), 0, 0, data["size"].toInt());
                chat_->contextUsage().show();
            } else if (kind == "config_option_update") configure(data["configOptions"].toArray());
            else if (kind == "current_mode_update") {
                for (int i = 0; i < config_.size(); ++i) {
                    auto option = config_[i].toObject();
                    if (option["category"] != "mode") continue;
                    option.insert("currentValue", data["currentModeId"]);
                    config_.replace(i, option);
                    selects_["mode"]->setValue(data["currentModeId"].toString());
                }
            } else if (kind == "session_info_update" && !data["title"].toString().isEmpty()) {
                title = data["title"].toString().simplified();
                changed();
            } else if (turn_) turn_->updatePart(data);
        } else if (type == "permission" && turn_) {
            artifacts_->dismissPanel();
            turn_->permission(data);
            changed();
        } else if (type == "permission-answered" && turn_) {
            turn_->answered(data);
            changed();
        } else if (type == "turn" && data["state"] != "started") finish(data);
        else if (type == "closed") {
            closed_ = true;
            const auto reason = data["reason"].toString("The agent stopped.");
            if (turn_) finish({{"state", "failed"}, {"message", reason}});
            else notice(reason);
            notice("Start a new chat to continue.");
            prompt_->setEnabled(false);
            chat_->queue().setEnabled(false);
            if (intro_) intro_->setEnabled(false);
            changed();
        }
    }

    QString agent_, id_, workspace_, promptText_;
    bool steers_ = false, closed_ = false, failed_ = false, compact_ = false;
    int steering_ = 0;
    QHBoxLayout* layout_;
    QWidget *opening_, *intro_ = nullptr, *settings_ = nullptr;
    Chat* chat_ = nullptr;
    PromptInput* prompt_ = nullptr;
    Artifacts* artifacts_ = nullptr;
    Turn* turn_ = nullptr;
    QJsonArray config_;
    QHash<QString, SettingsSelect*> selects_;
};

// Reflow the same agent buttons (including disabled agents and their reasons) in a
// scrollable stage rather than letting long workspace paths widen the whole gallery.
class Picker final : public ScrollArea {
public:
    explicit Picker(QWidget* parent) : ScrollArea(parent) {
        setFrameShape(QFrame::NoFrame);
        setWidgetResizable(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* body = new QWidget(this);
        setWidget(body);
        auto* layout = column(body, 20, 16);
        layout->addStretch();
        auto* heading = new Text(body, "Choose an agent", Role::Foreground, 18, QFont::DemiBold);
        heading->setAlignment(Qt::AlignCenter);
        layout->addWidget(heading);
        grid_ = new QGridLayout;
        grid_->setSpacing(12);
        layout->addLayout(grid_);
        note_ = new Text(body, {});
        note_->setAlignment(Qt::AlignCenter);
        layout->addWidget(note_);
        instructions_ = new CodeBlock(body);
        instructions_->setBlockSize(CodeBlockSize::Sm);
        instructions_->setTitle("Terminal");
        instructions_->setCode("npm install --prefix tools/acp-bridge --omit=optional\nnode tools/acp-bridge/server.mjs", "sh");
        instructions_->setMaximumWidth(560);
        layout->addWidget(instructions_, 0, Qt::AlignHCenter);
        retry_ = action(body, "Retry", "retry");
        layout->addWidget(retry_, 0, Qt::AlignHCenter);
        connect(retry_, &Button::clicked, this, [this] { load(); });
        layout->addStretch();
    }

    std::function<void(const QJsonObject&)> start;

    void load() {
        for (auto* button : std::as_const(agents_)) {
            grid_->removeWidget(button);
            button->hide();
            button->deleteLater();
        }
        agents_.clear();
        note_->setText("Checking available agents…");
        retry_->hide();
        instructions_->hide();
        request(this, "agents", {}, [this, generation = ++generation_](const QJsonObject& result) {
            if (generation_ != generation) return;
            if (result.contains("error") || result["agents"].toArray().isEmpty()) {
                note_->setText(result["error"].toString("No agents available.") + "\nStart the local agent bridge with:");
                instructions_->show();
                retry_->show();
                return;
            }
            for (const auto& value : result["agents"].toArray()) {
                const auto agent = value.toObject();
                const auto problem = agent["problem"].toString();
                const auto description = agent["simulated"].toBool() ? QString("Local simulation · No account needed") : !problem.isEmpty() ? problem : agent["asksFirst"].toBool()
                    ? QString("Uses the login and plan you already have") : QString("Runs tools without asking first");
                auto* button = choice(widget(), agent["name"].toString(), description, agent["id"] == "claude" ? "sparkles" : "terminal");
                button->setEnabled(problem.isEmpty());
                connect(button, &Button::clicked, this, [this, agent] { start(agent); });
                agents_.append(button);
            }
            note_->setText("Working folder: " + result["workspace"].toString());
            columns_ = 0;
            reflow();
        });
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        ScrollArea::resizeEvent(event);
        reflow();
    }

private:
    void reflow() {
        if (agents_.isEmpty()) return;
        const int columns = std::clamp((viewport()->width() - 28) / 210, 1, int(agents_.size()));
        if (columns == columns_) return;
        columns_ = columns;
        for (int i = 0; i < agents_.size(); ++i) {
            auto* button = agents_.at(i);
            grid_->removeWidget(button);
            button->setMinimumHeight(columns > 1 ? 134 : 106);
            button->setMaximumWidth(columns > 1 ? 246 : 360);
            grid_->addWidget(button, i / columns, i % columns);
        }
    }
    Text* note_;
    CodeBlock* instructions_;
    Button* retry_;
    QGridLayout* grid_;
    QList<Button*> agents_;
    int columns_ = 0, generation_ = 0;
};

class AgentPage final : public QWidget {
public:
    explicit AgentPage(QWidget* parent) : QWidget(parent) {
        setFixedHeight(608);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName("Agent chat");
        layout_ = new QBoxLayout(QBoxLayout::LeftToRight, this);
        layout_->setContentsMargins(1, 1, 1, 1);
        layout_->setSpacing(1);
        nav_ = new QWidget(this);
        nav_->setAccessibleName("Chats");
        bar_ = new QBoxLayout(QBoxLayout::TopToBottom, nav_);
        bar_->setSpacing(8);
        bar_->setContentsMargins(10, 10, 10, 10);
        auto* create = action(nav_, "New chat", "plus");
        create->setButtonSize(ButtonSize::Default);
        bar_->addWidget(create);
        connect(create, &Button::clicked, this, [this] { pick(); });
        list_ = new ScrollArea(nav_);
        list_->setFrameShape(QFrame::NoFrame);
        list_->setWidgetResizable(true);
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* entries = new QWidget(list_);
        list_->setWidget(entries);
        entries->setAutoFillBackground(false);
        list_->viewport()->setAutoFillBackground(false);
        chats_ = column(entries, 0, 2);
        chats_->addStretch();
        bar_->addWidget(list_, 1);
        switcher_ = new SettingsSelect(nav_);
        switcher_->setAccessibleName("Switch chat");
        switcher_->setPlaceholderText("Chats");
        switcher_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        bar_->addWidget(switcher_, 1);
        connect(switcher_, &SettingsSelect::activated, this, [this](const QString& key) {
            for (const auto& entry : std::as_const(sessions_)) if (entry.key == key) select(entry.view);
        });
        close_ = iconAction(nav_, "Close chat", "x");
        bar_->addWidget(close_);
        connect(close_, &Button::clicked, this, [this] { if (active_) remove(active_); });
        layout_->addWidget(nav_);
        stage_ = new QStackedWidget(this);
        stage_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        layout_->addWidget(stage_, 1);
        picker_ = new Picker(stage_);
        picker_->start = [this](const QJsonObject& agent) { start(agent); };
        stage_->addWidget(picker_);
        adapt();
        pick();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        adapt();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto* style = qobject_cast<const Style*>(this->style());
        const double radius = style ? style->theme().radius() : 8;
        painter.setPen(colour(*this, Role::Border));
        painter.setBrush(colour(*this, Role::Background));
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
        const auto bar = nav_->geometry();
        painter.fillRect(bar.adjusted(2, 2, -2, -2), colour(*this, Role::Sidebar));
        if (compact_) painter.drawLine(bar.bottomLeft(), bar.bottomRight());
        else painter.drawLine(bar.topRight(), bar.bottomRight());
    }

private:
    struct Entry {
        QString key;
        Conversation* view;
        QWidget* item;
        Button* select;
        ShimmerLabel *title, *detail;
    };

    void adapt() {
        compact_ = width() < 842;
        layout_->setDirection(compact_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        bar_->setDirection(compact_ ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
        nav_->setMinimumSize(compact_ ? QSize(0, 52) : QSize(188, 0));
        nav_->setMaximumSize(compact_ ? QSize(QWIDGETSIZE_MAX, 52) : QSize(188, QWIDGETSIZE_MAX));
        list_->setVisible(!compact_);
        switcher_->setVisible(compact_ && !sessions_.isEmpty());
        close_->setVisible(compact_ && active_);
    }

    void pick() {
        select(nullptr);
        picker_->load();
    }

    void select(Conversation* view) {
        active_ = view;
        stage_->setCurrentWidget(view ? static_cast<QWidget*>(view) : picker_);
        refresh();
    }

    void refresh() {
        QList<SettingsSelect::Option> choices;
        QString selected;
        for (const auto& entry : std::as_const(sessions_)) {
            const bool current = entry.view == active_;
            if (current) selected = entry.key;
            const QString title = entry.view->title;
            const QString detail = entry.view->detail();
            choices.append({entry.key, title, {}, detail});
            entry.select->setVariant(current ? Variant::Secondary : Variant::Ghost);
            entry.select->setAccessibleName(title + ", " + detail);
            entry.title->setText(title);
            entry.detail->setText(detail);
        }
        switcher_->setOptions(choices);
        switcher_->setValue(selected);
        switcher_->setVisible(compact_ && !sessions_.isEmpty());
        close_->setVisible(compact_ && active_);
    }

    void start(const QJsonObject& agent) {
        auto* view = new Conversation(stage_, agent);
        stage_->addWidget(view);
        auto* item = new QWidget(list_->widget());
        auto* line = row(item, 0);
        auto* button = action(item, {}, {}, Variant::Ghost);
        button->setFixedHeight(50);
        button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* labels = column(button, 6, 1);
        auto* title = new ShimmerLabel({}, button);
        title->setTextRole(Role::Foreground);
        auto* detail = new ShimmerLabel({}, button);
        auto font = detail->font();
        font.setPixelSize(12);
        detail->setFont(font);
        for (auto* label : {title, detail}) {
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            label->setShimmering(false);
            labels->addWidget(label);
        }
        line->addWidget(button, 1);
        auto* close = iconAction(item, "Close chat", "x");
        line->addWidget(close);
        chats_->insertWidget(0, item);
        sessions_.prepend({QString::number(++next_), view, item, button, title, detail});
        connect(button, &Button::clicked, this, [this, view] { select(view); });
        connect(close, &Button::clicked, this, [this, view] { remove(view); });
        view->changed = [this] { refresh(); };
        view->back = [this, view] { remove(view, true); };
        select(view);
        view->open(agent);
    }

    void remove(Conversation* view, bool back = false) {
        for (int i = 0; i < sessions_.size(); ++i) {
            if (sessions_.at(i).view != view) continue;
            auto entry = sessions_.takeAt(i);
            entry.item->hide();
            entry.item->deleteLater();
            view->shutdown();
            stage_->removeWidget(view);
            view->deleteLater();
            if (active_ != view) refresh();
            else if (sessions_.isEmpty() || back) pick();
            else select(sessions_.first().view);
            return;
        }
    }

    QBoxLayout *layout_, *bar_;
    QWidget* nav_;
    ScrollArea* list_;
    QVBoxLayout* chats_;
    SettingsSelect* switcher_;
    Button* close_;
    QStackedWidget* stage_;
    Picker* picker_;
    QList<Entry> sessions_;
    Conversation* active_ = nullptr;
    bool compact_ = false;
    int next_ = 0;
};

} // namespace

QWidget* agentPage(QWidget* parent) { return new AgentPage(parent); }

} // namespace gallery
