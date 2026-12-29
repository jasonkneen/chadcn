// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include <shadcn/controls.hpp>
#include <shadcn/overlays.hpp>
#include <QRegularExpression>
#include <QTextCursor>
#include <QTextEdit>
#include <QFileDialog>
#include <QFontDatabase>
#include <QPainter>
#include <QTimer>

namespace werkapp {
namespace {
// Paint the preview as part of the dialog rather than marking its rectangle
// opaque via autoFillBackground. During a panel fade Qt can otherwise exclude
// this child from the backing-store repaint, exposing the window behind it.
class ThemePreview final : public QFrame {
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        auto base = palette().color(QPalette::Window);
        base.setAlpha(255);
        painter.fillRect(rect(), base);
    }
};

// Extra selections paint the actual colour behind each literal without
// adding characters to the draft, clipboard, AI prompt or undo stack.
void previewColors(Textarea& editor, const QString& code, bool dark) {
    QList<QTextEdit::ExtraSelection> selections;
    const auto colors = UserThemes::colorPreviews(code, dark);
    selections.reserve(colors.size());
    const auto base = ink(Role::Background);
    for (const auto& preview : colors) {
        QTextEdit::ExtraSelection s;
        s.cursor = QTextCursor(editor.document());
        s.cursor.setPosition(preview.start);
        s.cursor.setPosition(preview.start + preview.length, QTextCursor::KeepAnchor);
        const auto c = preview.color;
        const auto alpha = c.alphaF();
        const auto mix = [alpha](int a, int b) { return qRound(a * alpha + b * (1 - alpha)); };
        const QColor fill(mix(c.red(), base.red()), mix(c.green(), base.green()), mix(c.blue(), base.blue()));
        s.format.setBackground(fill);
        s.format.setForeground(qGray(fill.rgb()) >= 130 ? Qt::black : Qt::white);
        selections.append(s);
    }
    editor.setExtraSelections(selections);
}

// A one-shot CSS edit, not a conversation: no transcript, MCP servers or
// automatic approvals. Only Save in the parent dialog writes the theme.
class ThemeRequest final : public QObject {
public:
    ThemeRequest(Shell& app, Dialog& form, Textarea& css)
        : QObject(&form), app_(app), css_(css) {
        auto* group = new InputGroup;
        input_ = new Input(group);
        input_->setObjectName("themePrompt");
        input_->setAccessibleName("Request a theme change");
        input_->setPlaceholderText("Ask AI, e.g. make the accent warmer…");
        input_->setMaxLength(4000);
        group->addInput(*input_);
        send_ = &group->addButton("Ask AI", InputGroupButtonSize::Sm);
        send_->setObjectName("requestThemeChange");
        send_->setAutoDefault(false);
        form.content().addWidget(group);
        status_ = text({}, 12, true, QFont::Normal, true);
        status_->setObjectName("themeRequestStatus");
        form.content().addWidget(status_);
        connect(input_, &Input::textChanged, this, [this] { refresh(); });
        connect(&app.models, &ModelStore::changed, this, [this] { refresh(); });
        connect(input_, &Input::returnPressed, this, [this] { if (!session_) request(); });
        connect(send_, &Button::clicked, this, [this] {
            if (session_) stop("Cancelled. Your draft was not changed.");
            else request();
        });
        connect(&form, &QDialog::finished, this, [this] { stop({}); });
        refresh();
    }
private:
    void refresh() {
        if (session_) return;
        const auto model = app_.models.taskModel("themeModelId");
        send_->setText("Ask AI");
        input_->setReadOnly(false);
        send_->setEnabled(!model.id.isEmpty() && !input_->text().trimmed().isEmpty());
        status_->setText(model.id.isEmpty() ? QString("Connect a model in Settings → Models to request changes.")
            : QString("Sends your request and this CSS to %1.").arg(model.name));
    }
    void stop(const QString& reason) {
        if (!session_) return;
        auto* pending = session_;
        session_ = nullptr;
        pending->disconnect(this);
        pending->cancel();
        pending->deleteLater();
        refresh();
        status_->setText(reason);
    }
    void request() {
        const auto model = app_.models.taskModel("themeModelId");
        const auto change = input_->text().trimmed();
        if (model.id.isEmpty() || change.isEmpty() || session_) return;
        const auto profile = app_.agents.profile(model.connection);
        if (profile.id.isEmpty() || !profile.problem.isEmpty()) {
            status_->setText("The theme model is unavailable. Check Settings → Models.");
            return;
        }
        original_ = css_.toPlainText();
        reply_.clear();
        input_->setReadOnly(true);
        send_->setText("Stop");
        status_->setText("Requesting changes from " + model.name + "…");
        session_ = new AgentSession(this, false);
        connect(session_, &AgentSession::update, this, [this](const QJsonObject& update) {
            if (update["sessionUpdate"] != "agent_message_chunk") return;
            const auto part = update["content"].toObject();
            if (part["type"] != "text") return;
            reply_ += part["text"].toString();
            if (reply_.size() > 256 * 1024 + 128) stop("The response was too large. Your draft was not changed.");
        });
        connect(session_, &AgentSession::permission, this, [this] {
            stop("Theme edits cannot approve tool requests. Your draft was not changed.");
        });
        connect(session_, &AgentSession::finished, this, [this](const QString& error) {
            session_->deleteLater();
            session_ = nullptr;
            refresh();
            if (!error.isEmpty()) return status_->setText(error);
            if (css_.toPlainText() != original_)
                return status_->setText("The draft changed during the request. Try again with the current CSS.");
            auto code = reply_.trimmed();
            static const QRegularExpression fence(R"(^```(?:css)?\s*\n([\s\S]+?)\n```$)", QRegularExpression::CaseInsensitiveOption);
            const auto match = fence.match(code);
            if (match.hasMatch()) code = match.captured(1).trimmed();
            if (!code.endsWith('}') || code.count('{') != code.count('}') || code.contains("```") ||
                !UserThemes::validate(code).isEmpty())
                return status_->setText("The model returned invalid theme CSS. Your draft was not changed.");
            auto cursor = css_.textCursor();
            cursor.select(QTextCursor::Document);
            cursor.insertText(code + '\n');
            cursor.movePosition(QTextCursor::Start);
            css_.setTextCursor(cursor);
            input_->clear();
            status_->setText("Draft updated. Review the preview, undo in the CSS editor, or save.");
        });
        session_->send(model, QStringLiteral(
            "Werk theme edit\nReturn only the full updated theme.css, no explanation or Markdown. "
            "Do not use tools or access files. Preserve unrelated variables, comments and mode selectors. "
            "Use :root or :root[data-color-mode='light'] and :root[data-color-mode='dark']. "
            "Use hex or rgb colours for --color-canvas, --color-floor, --color-surface, --color-surface-card, "
            "--color-surface-soft, --color-surface-strong, --color-floor-hover, --color-selected, --color-on-selected, "
            "--color-ink, --color-body, --color-muted, --color-primary, --color-on-primary, --color-danger, "
            "--color-hairline, --color-input-border and --color-focus-ring. "
            "Use px for --radius, --radius-sm, --radius-lg (0–64), --border-width (0–8), "
            "--border-width-thick (0–12), --divider-width (0–6, 0 hides rules). "
            "For hard shadows define --color-shadow and --shadow-hard, --shadow-hard-xs, --shadow-hard-sm, "
            "--shadow-hard-lg, --shadow-hard-xl, --shadow-hard-pressed (e.g. 3px 3px 0 var(--color-shadow) or none), "
            "--shadow-hard-inset (inset 2px 2px 0 #222), --shadow-hard-focus (0 0 0 2px var(--color-focus-ring), "
            "3px 3px 0 var(--color-shadow)). Use nonnegative offsets up to 24px and no blur. "
            "Do not invent CSS variables, element rules or unsupported effects.\n"
            "Request: ") + change + "\nCurrent theme.css:\n" + original_, profile.mode);
    }
    Shell& app_;
    Textarea& css_;
    Input* input_;
    Button* send_;
    QLabel* status_;
    AgentSession* session_ = nullptr;
    QString original_, reply_;
};
} // namespace

void editTheme(Shell& app, bool create) {
    const auto current = app.appearance();
    const bool editing = !create && app.userThemes.find(current.theme);
    const auto source = UserThemes::templateFor(current);
    auto* form = dialog(&app, editing ? "Edit theme" : "Create theme",
        editing ? "Edit theme.css. Saving applies the changes across Werk."
                : "Start with a copy of the current theme. The original stays unchanged.", 610);
    form->setObjectName("themeEditor");
    form->setDismissOnOutsideClick(false);
    auto* name = new Input;
    name->setObjectName("themeName");
    name->setAccessibleName("Theme name");
    name->setPlaceholderText("Theme name, e.g. Deep sea");
    name->setMaxLength(96);
    if (editing) {
        name->setText(UserThemes::displayName(current.theme));
        name->setReadOnly(true);
    }
    form->content().addWidget(name);

    auto* preview = new ThemePreview;
    preview->setObjectName("themePreview");
    auto* sample = row(preview, 8, 10);
    auto* previewField = new Input(preview);
    previewField->setAccessibleName("Theme preview");
    previewField->setPlaceholderText("Preview");
    previewField->setReadOnly(true);
    previewField->setFocusPolicy(Qt::NoFocus);
    sample->addWidget(previewField, 1);
    auto* accent = button("Accent", {}, Variant::Default);
    accent->setAccessibleName("Preview accent and pressed state");
    sample->addWidget(accent);
    form->content().addWidget(preview);
    auto* css = new Textarea;
    css->setObjectName("themeCss");
    css->setAccessibleName("Theme CSS");
    css->setProperty("werkCodeFont", true);
    css->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    css->setTabChangesFocus(true);
    css->setMinimumHeight(110);
    css->setMaximumHeight(320);
    css->setPlainText(source);
    new ThemeRequest(app, *form, *css);
    auto* editor = new QWidget;
    auto* body = column(editor, 6);
    auto* files = new QHBoxLayout;
    files->setSpacing(6);
    auto* cssLabel = new Label("CSS");
    cssLabel->setBuddy(css);
    files->addWidget(cssLabel);
    files->addStretch();
    body->addLayout(files);
    body->addWidget(css, 1);
    form->content().addWidget(editor, 1);
    auto* message = text({}, 12, true, QFont::Normal, true);
    message->setObjectName("themeEditorMessage");
    form->content().addWidget(message);
    auto* save = button(editing ? "Save changes" : "Create theme", {}, Variant::Default);
    save->setObjectName("saveTheme");
    const auto refresh = [=] {
        const auto code = css->toPlainText();
        previewColors(*css, code, current.dark());
        const auto error = UserThemes::validate(code);
        save->setEnabled(error.isEmpty() && !name->text().trimmed().isEmpty());
        const auto warning = error.isEmpty() ? UserThemes::unsupported(code) : error;
        message->setText(warning.isEmpty() ? "Use :root for both modes, or color-scheme: dark or light to fix one mode." : warning);
        if (error.isEmpty()) {
            const Appearance draft{"preview", current.mode, code, UserThemes::scheme(code)};
            install(*preview, themeFor(draft), MotionPolicy::Reduced, 0);
        }
    };
    auto* timer = new QTimer(form);
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, form, refresh);
    QObject::connect(css, &QPlainTextEdit::textChanged, form, [timer] { timer->start(100); });
    QObject::connect(name, &Input::textChanged, form, refresh);
    QObject::connect(save, &Button::clicked, form, [=, &app] {
        timer->stop();
        const auto id = editing ? current.theme : name->text().trimmed();
        const auto error = app.userThemes.save(id, css->toPlainText(), editing ? &source : nullptr);
        if (!error.isEmpty()) {
            message->setText(error);
            return;
        }
        app.setTheme(id);
        form->accept();
    });
    auto* import = button("Import…", [=] {
        QFileDialog::getOpenFileContent("Werk theme (*.css)",
            [owner = QPointer(form), name, css, message, editing](const QString& filename, const QByteArray& bytes) {
                if (!owner || filename.isEmpty()) return;
                if (bytes.size() > 256 * 1024) { message->setText("Theme files must be 256 KB or smaller."); return; }
                if (!editing && name->text().isEmpty()) name->setText(QFileInfo(filename).completeBaseName());
                css->setPlainText(QString::fromUtf8(bytes));
            });
    }, Variant::Ghost);
    files->addWidget(import);
    files->addWidget(button("Export…", [css] {
        QFileDialog::saveFileContent(css->toPlainText().toUtf8(), "theme.css");
    }, Variant::Ghost));
    form->footer().addWidget(button("Cancel", [form] { form->reject(); }, Variant::Ghost));
    form->footer().addWidget(save);
    refresh();
    form->open();
    if (editing) css->setFocus(); else name->setFocus();
}
} // namespace werkapp
