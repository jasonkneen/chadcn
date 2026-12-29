// SPDX-License-Identifier: MIT
#include <shadcn/werk_composer.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/werk_search.hpp>

#include <QFormLayout>
#include <QListWidget>
#include <QPainter>
#include <QTextDocument>

namespace gallery {
using namespace shadcn;
namespace {
void fontSize(QWidget& widget, int size, QFont::Weight weight = QFont::Normal) {
    auto font = widget.font();
    font.setPixelSize(size);
    font.setWeight(weight);
    widget.setFont(font);
}

QLabel* muted(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setForegroundRole(QPalette::PlaceholderText);
    fontSize(*label, 12);
    return label;
}

void icon(Button& button, const QString& name) {
    button.setIcon(werkIcon(name));
    button.setIconSize({14, 14});
}

// A single native button keeps both the filename and its trailing hint/action clickable.
class FileButton final : public Button {
public:
    FileButton(const QString& name, bool removable, QWidget* parent)
        : Button({}, parent), name_(name), hint_(removable ? QString{} : tr("Open text preview")) {
        setAccessibleName(removable ? tr("Remove %1").arg(name) : name);
        setAccessibleDescription(hint_);
        setVariant(removable ? Variant::Secondary : Variant::Outline);
        setButtonSize(removable ? ButtonSize::Xs : ButtonSize::Default);
        fontSize(*this, removable ? 11 : 13, QFont::Medium);
    }
    QSize sizeHint() const override {
        return {fontMetrics().horizontalAdvance(name_) + 40 + tailWidth() + (hint_.isEmpty() ? 6 : 14),
                hint_.isEmpty() ? 24 : 32};
    }
    void paintEvent(QPaintEvent* event) override {
        Button::paintEvent(event);
        QPainter painter(this);
        painter.setPen(palette().windowText().color());
        const int labelWidth = fontMetrics().horizontalAdvance(name_);
        const int x = (width() - labelWidth - 26 - tailWidth()) / 2;
        const int y = (height() - 14) / 2;
        werkIcon("file").paint(&painter, QRect(x, y, 14, 14));
        painter.drawText(QRect(x + 20, 0, labelWidth, height()), Qt::AlignCenter, name_);
        const int tail = x + labelWidth + 26;
        if (hint_.isEmpty()) werkIcon("x").paint(&painter, QRect(tail, y, 14, 14));
        else {
            painter.setPen(palette().color(QPalette::PlaceholderText));
            painter.setFont(hintFont());
            painter.drawText(QRect(tail, 0, tailWidth(), height()), Qt::AlignCenter, hint_);
        }
    }
private:
    QFont hintFont() const { auto f = font(); f.setPixelSize(12); return f; }
    int tailWidth() const { return hint_.isEmpty() ? 14 : QFontMetrics(hintFont()).horizontalAdvance(hint_); }
    QString name_, hint_;
};

ComposerControls* controls(QWidget* host, bool details) {
    auto* tools = new ComposerControls(host);
    tools->modelSelector().setModels({
        {"writer", "Writer", "Local", {"Low", "Medium", "High"}, "Medium", "Local", {true, true, true, true}},
        {"fast", "Swift", "Local", {"Low"}, "Low", "Local", {false, true}},
        {"review", "Reviewer", "Team", {"Low", "High"}, "High", "Plan", {true, false, true}}});
    tools->setDetailsVisible(details);
    if (details) {
        tools->approvals().setInheritedPolicy("ask", "App");
        tools->approvals().setValue({});
        tools->network().setInheritedAccess("off", "App");
        tools->network().setValue({});
    }
    return tools;
}

QWidget* modelDemo(QWidget* parent) {
    auto* host = new Card(parent);
    fontSize(*host, 13);
    host->layout()->setContentsMargins(15, 15, 15, 15);
    auto& layout = host->content();
    layout.setContentsMargins(0, 0, 0, 0);
    auto* heading = new Label("Choose a model and pin it with the star.", host);
    fontSize(*heading, 14, QFont::DemiBold);
    heading->setWordWrap(true);
    heading->setMinimumHeight(20);
    layout.addWidget(heading);
    layout.addWidget(controls(host, true));
    auto* context = new ContextUsage(host);
    context->setUsage(12000, 3600, 400, 64000);
    layout.addWidget(context, 0, Qt::AlignLeading);
    auto* file = new FileButton("notes.md", false, host);
    layout.addWidget(file);
    QObject::connect(file, &Button::clicked, host, [host] {
        auto* notes = new Dialog(host);
        notes->setAttribute(Qt::WA_DeleteOnClose);
        notes->setContentWidth(580);
        notes->setAccessibleName("notes.md");
        notes->setCloseButtonVisible(false);
        auto* header = new QHBoxLayout;
        auto* title = new Label("notes.md", notes);
        fontSize(*title, 13, QFont::Bold);
        header->addWidget(title);
        header->addStretch();
        auto* close = new Button("Close", notes);
        close->setVariant(Variant::Ghost);
        close->setButtonSize(ButtonSize::Sm);
        close->setFixedHeight(24);
        fontSize(*close, 12);
        icon(*close, "x");
        header->addWidget(close);
        QObject::connect(close, &Button::clicked, notes, &Dialog::accept);
        notes->content().addLayout(header);
        auto* preview = new QLabel("# Review notes\n\nCheck the keyboard navigation in the model picker.", notes);
        preview->setTextFormat(Qt::PlainText);
        preview->setWordWrap(true);
        preview->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        preview->setContentsMargins(12, 12, 12, 12);
        preview->setBackgroundRole(QPalette::AlternateBase);
        preview->setAutoFillBackground(true);
        fontSize(*preview, 12);
        notes->content().addWidget(preview);
        notes->open();
    });
    return host;
}

void voiceDemo(QWidget* host, QVBoxLayout* layout) {
    auto* hud = new VoiceHUD(host);
    layout->addWidget(hud);
    auto* fields = new QFormLayout;
    fields->setRowWrapPolicy(QFormLayout::WrapLongRows);
    fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    fields->setSpacing(8);
    layout->addLayout(fields);
    auto* stateField = new QWidget(host);
    auto* stateRow = new QHBoxLayout(stateField);
    stateRow->setContentsMargins(0, 0, 0, 0);
    stateRow->setSpacing(6);
    auto* states = new SettingsSelect(stateField);
    states->setVariant(Variant::Outline);
    states->setButtonSize(ButtonSize::Sm);
    states->setFixedHeight(29);
    states->setPopupAlign(PopupAlign::Start);
    states->setAccessibleName("Session state");
    states->setOptions({{"0", "Ready"}, {"1", "Listening"}, {"2", "Working"},
                        {"3", "Speaking"}, {"4", "Connection lost"}});
    icon(*states, "chevron-down");
    QObject::connect(states, &SettingsSelect::openChanged, states, [states](bool open) {
        if (!open) icon(*states, "chevron-down");
    });
    stateRow->addWidget(muted("Session state", stateField));
    stateRow->addWidget(states);
    auto* levelField = new QWidget(host);
    levelField->setMinimumWidth(180);
    levelField->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* row = new QHBoxLayout(levelField);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    fields->addRow(stateField, levelField);
    auto* level = new Slider(0, 100, levelField);
    level->setAccessibleName("Voice level");
    level->setMinimumWidth(60);
    auto* percent = muted({}, levelField);
    percent->setMinimumWidth(percent->fontMetrics().horizontalAdvance("0000"));
    percent->setAlignment(Qt::AlignVCenter | Qt::AlignTrailing);
    row->addWidget(muted("Level", levelField));
    row->addSpacing(4);
    row->addWidget(level, 1);
    row->addSpacing(4);
    row->addWidget(percent);
    const auto syncLevel = [level, hud] {
        level->setEnabled(!hud->isMuted() && (hud->state() == VoiceHUD::State::Listening ||
                                              hud->state() == VoiceHUD::State::Speaking));
    };
    QObject::connect(states, &SettingsSelect::valueChanged, hud, [hud, syncLevel](const QString& value) {
        hud->setState(static_cast<VoiceHUD::State>(value.toInt()), value == "4" ? "Reconnect to resume the session." : "");
        syncLevel();
    });
    QObject::connect(hud, &VoiceHUD::mutedChanged, level, syncLevel);
    QObject::connect(hud, &VoiceHUD::startRequested, states, [states] { states->setValue("1"); });
    QObject::connect(hud, &VoiceHUD::stopRequested, states, [states] { states->setValue("0"); });
    QObject::connect(hud, &VoiceHUD::retryRequested, states, [states] { states->setValue("1"); });
    QObject::connect(level, &Slider::valuesChanged, hud, [hud, percent](const QVector<double>& values) {
        hud->setLevel(values.first() / 100.);
        percent->setText(QString::number(qRound(values.first())) + "%");
    });
    states->setValue("1");
    level->setValues({56});
}

void promptDemo(QWidget* host, QVBoxLayout* layout) {
    auto* stack = new QVBoxLayout;
    stack->setSpacing(0);
    layout->addLayout(stack);
    auto* strip = new QHBoxLayout;
    strip->setContentsMargins(8, 0, 8, 0);
    stack->addLayout(strip);
    auto* tab = new ComposerTab(host);
    tab->setTitle("Review notes");
    tab->setCount(2);
    strip->addWidget(tab);
    auto* context = &tab->addAction("Add context", Variant::Outline);
    auto* dismiss = &tab->addAction("Dismiss");
    dismiss->setAccessibleName("Dismiss");
    dismiss->setToolTip("Dismiss");
    dismiss->setText({});
    dismiss->setButtonSize(ButtonSize::Sm);
    dismiss->setFixedSize(32, 24);
    icon(*dismiss, "x");

    auto* prompt = new PromptInput(host);
    stack->addWidget(prompt);
    auto& editor = prompt->editor();
    editor.setAccessibleName("Message");
    editor.document()->setDocumentMargin(0);
    fontSize(editor, 14);
    prompt->setPlaceholder("Type @ for files or / for skills…");
    prompt->setHistory({"Summarize the open changes"});
    // The embedded Textarea already provides 10px horizontal and 8px vertical insets.
    prompt->layout()->setContentsMargins(6, 8, 6, 10);
    prompt->toolbar().setContentsMargins(4, 13, 4, 0);
    prompt->toolbar().setSpacing(3);
    auto* attach = &prompt->attachButton();
    attach->setText("Attach");
    attach->setVariant(Variant::Ghost);
    attach->setButtonSize(ButtonSize::Sm);
    attach->setFixedHeight(24);
    fontSize(*attach, 12);
    icon(*attach, "plus");
    icon(prompt->sendButton(), "arrow-up");
    auto* mentions = new MentionPicker(prompt);
    mentions->setEntries({{"plan.md", "plan.md", "Files", "Roadmap for this release"},
                          {"review.md", "review.md", "Files", "Current notes"}});
    auto* skills = new SkillPicker(prompt);
    skills->setEntries({{"review", "review", "Skills", "Review changes in a file"},
                        {"summarize", "summarize", "Skills", "Write a short summary"}});
    const auto complete = [&editor](CompletionPicker* picker, const QString& name) {
        auto* list = &picker->findChild<Command*>()->list();
        list->setIconSize({14, 14});
        picker->content().setSpacing(9);
        QObject::connect(picker, &CompletionPicker::queryChanged, list, [list, glyph = werkIcon(name)] {
            for (int i = 0; i < list->count(); ++i) {
                auto* item = list->item(i);
                if (item->flags().testFlag(Qt::ItemIsEnabled)) item->setIcon(glyph);
            }
        });
        picker->attach(editor);
    };
    complete(mentions, "file");
    complete(skills, "sparkles");
    const auto trigger = [prompt, &editor](const QString& label, QChar token, int index) {
        auto* button = new Button(label, prompt);
        button->setButtonSize(ButtonSize::Xs);
        button->setVariant(Variant::Ghost);
        prompt->toolbar().insertWidget(index, button);
        QObject::connect(button, &Button::clicked, &editor, [&editor, token] {
            editor.setFocus();
            const int start = editor.textCursor().selectionStart();
            const bool space = start > 0 && !editor.document()->characterAt(start - 1).isSpace();
            editor.insertPlainText(space ? QStringLiteral(" ") + token : QString(token));
        });
        return button;
    };
    auto* files = trigger("@ Files", '@', 1);
    auto* commands = trigger("/ Skills", '/', 2);
    QWidget::setTabOrder(attach, files);
    QWidget::setTabOrder(files, commands);
    QWidget::setTabOrder(commands, &prompt->sendButton());
    const auto bindFile = [prompt](Button* source, const QString& name) {
        QObject::connect(source, &Button::clicked, prompt, [prompt, source, name] {
            auto* chip = new FileButton(name, true, prompt);
            prompt->addAttachmentWidget(name, *chip);
            source->setEnabled(false);
            QObject::connect(chip, &Button::clicked, prompt, [prompt, source, name] {
                prompt->removeAttachment(name);
                source->setEnabled(true);
                prompt->editor().setFocus();
            });
            prompt->editor().setFocus();
        });
        QObject::connect(prompt, &PromptInput::submitted, source, [source] { source->setEnabled(true); });
    };
    bindFile(attach, "plan.md");
    bindFile(context, "review.md");
    layout->addWidget(controls(host, false));
    auto* workspace = new WorkspaceLine(host);
    workspace->setWorkspace("Studio", "main");
    workspace->setChangeCount(2);
    layout->addWidget(workspace);
    auto* status = muted("Send a message, then press ↑ to recall it. Shift+Enter adds a line.", host);
    status->setWordWrap(true);
    status->setMinimumHeight(17);
    layout->addWidget(status);
    QObject::connect(dismiss, &Button::clicked, tab, [tab, workspace] {
        tab->hide();
        workspace->changesButton().setFocus();
    });
    QObject::connect(workspace, &WorkspaceLine::changesRequested, tab, [tab] { tab->setVisible(tab->isHidden()); });
    QObject::connect(workspace, &WorkspaceLine::branchRequested, status, [status] { status->setText("Branch selector requested"); });
    QObject::connect(workspace, &WorkspaceLine::terminalRequested, status, [status] { status->setText("Terminal requested"); });
    QObject::connect(workspace, &WorkspaceLine::workspaceRequested, status, [status] { status->setText("Workspace selector requested"); });
    QObject::connect(prompt, &PromptInput::submitted, status, [prompt, status](const QString& text, QStringList attachments) {
        if (!text.isEmpty()) attachments.prepend(text);
        status->setText("Sent: " + attachments.join(" · "));
        prompt->editor().setFocus();
    });
}
} // namespace

QWidget* werkComposer(const QString& name, QWidget* parent) {
    if (name == "werk-models") return modelDemo(parent);
    auto* host = new QWidget(parent);
    fontSize(*host, 13);
    auto* layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    if (name == "werk-voice") voiceDemo(host, layout);
    else promptDemo(host, layout);
    return host;
}
} // namespace gallery
