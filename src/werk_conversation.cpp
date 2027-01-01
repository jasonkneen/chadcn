// SPDX-License-Identifier: MIT
// Design source: n8n Werk desktop renderer, transcript and usage controls.
#include <shadcn/werk_conversation.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/werk_tools.hpp>

#include "accessibility.hpp"
#include "focus_ring.hpp"
#include "kept_colour.hpp"

#include <QAction>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QSet>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace shadcn {
namespace {

QColor colour(const QWidget& widget, Role role) {
    return detail::ringColor(detail::ringTheme(widget), role);
}

void paintCard(QWidget& widget) {
    QPainter painter(&widget);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(colour(widget, Role::Border));
    painter.setBrush(colour(widget, Role::Card));
    const auto radius = detail::ringTheme(widget).radius();
    painter.drawRoundedRect(QRectF(widget.rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
}

QVBoxLayout* column(QWidget* parent, int margin = 0, int spacing = 6) {
    auto* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(spacing);
    return layout;
}

QHBoxLayout* row(QWidget* parent = nullptr) {
    auto* layout = new QHBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    return layout;
}

void type(QWidget* widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget->font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    widget->setFont(font);
}

QLabel* plain(QWidget* parent, const QString& text = {}) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(text);
    return label;
}

QLabel* muted(QWidget* parent, const QString& text = {}) {
    auto* label = plain(parent, text);
    type(label, 12);
    detail::keepColour(*label, *parent, QPalette::WindowText,
                       [](const QWidget& widget) { return colour(widget, Role::MutedForeground); });
    return label;
}

QLabel* heading(QWidget* parent, const QString& text) {
    auto* label = plain(parent, text);
    type(label, 14, QFont::DemiBold);
    label->setWordWrap(false);
    label->setFixedHeight(20);
    return label;
}

Button* action(QWidget* parent, const QString& text, Variant variant = Variant::Ghost,
               const QString& icon = {}) {
    auto* button = new Button(text, parent);
    button->setVariant(variant);
    button->setButtonSize(ButtonSize::Xs);
    if (!icon.isEmpty()) button->setIcon(werkIcon(icon));
    button->setIconSize({14, 14});
    // ButtonSize::Xs scales the base font from 14 to 12 px.
    type(button, 14, QFont::Medium);
    if (!icon.isEmpty()) button->setMinimumWidth(button->sizeHint().width() + 4);
    button->setAccessibleName(text);
    return button;
}

// Keep the Trace controls' animation, focus and hit targets, replacing only their artwork.
class TraceArt final : public QObject {
public:
    TraceArt(TraceIcon& icon, const QString& name, Role role = Role::Foreground)
        : QObject(&icon), art_(werkIcon(name)), role_(role) {
        icon.setFixedSize(14, 14);
        icon.installEventFilter(this);
        timer_.start();
    }
    void setIcon(const QString& name) {
        art_ = werkIcon(name);
        static_cast<TraceIcon*>(parent())->update();
    }
protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() != QEvent::Paint) return false;
        auto* icon = static_cast<TraceIcon*>(object);
        QPainter p(icon);
        p.setPen(colour(*icon, role_));
        p.translate(7, 7);
        const auto* style = Style::resolve(*icon);
        const bool spin = icon->isSpinning() && style && style->motion() == MotionPolicy::Full;
        p.rotate(spin ? (timer_.elapsed() % 1000) * .36 : icon->rotationDegrees());
        art_.paint(&p, {-7, -7, 14, 14});
        return true;
    }
private:
    QIcon art_;
    Role role_;
    QElapsedTimer timer_;
};

class MessageSurface final : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto radius = detail::ringTheme(*this).radius();
        p.setPen(Qt::NoPen);
        p.setBrush(colour(*this, Role::Secondary));
        p.drawRoundedRect(rect(), radius, radius);
        p.drawRoundedRect(QRectF(width() - radius * 2, height() - radius * 2, radius * 2, radius * 2), 3, 3);
    }
};

class MessageText final : public QLabel {
public:
    using QLabel::QLabel;
    QSize sizeHint() const override {
        const int w = fontMetrics().size(0, text()).width();
        return {w, heightForWidth(w)};
    }
    int heightForWidth(int width) const override {
        const int measured = QLabel::heightForWidth(width);
        return std::max(measured, fontMetrics().lineSpacing());
    }
};

// These layouts contain only widget rows and spacers. A rebuild can be triggered by a
// row's own signal, so remove it immediately but defer destruction until after dispatch.
void clearRows(QLayout& layout) {
    while (auto* item = layout.takeAt(0)) {
        if (auto* widget = item->widget()) {
            widget->hide();
            widget->setEnabled(false);
            widget->deleteLater();
        }
        delete item;
    }
}

QString elapsed(const QDateTime& start, const QDateTime& now) {
    if (!start.isValid()) return {};
    const qint64 seconds = std::max<qint64>(0, start.secsTo(now));
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

ActivityGroup::ActivityGroup(QWidget* parent) : TraceCollapsible({}, parent) {
    setAccessibleName(tr("Activity"));
    auto& toggle = trigger();
    toggle.setFixedHeight(24);
    auto* layout = static_cast<QHBoxLayout*>(toggle.layout());
    layout->setDirection(QBoxLayout::RightToLeft);
    layout->setContentsMargins(9, 0, 9, 0);
    layout->setSpacing(6);
    type(&toggle.line().titleLabel(), 13);
    if (auto* arrow = toggle.findChild<TraceIcon*>(QString(), Qt::FindDirectChildrenOnly))
        new TraceArt(*arrow, "chevron-right", Role::MutedForeground);
    content().setContentsMargins(21, 4, 0, 0);
    connect(this, &TraceCollapsible::openChanged, this, &ActivityGroup::updateRows);
    updateSummary();
}

void ActivityGroup::setEntries(QList<Entry> entries) {
    entries_ = std::move(entries);
    updateSummary();
    if (entries_.isEmpty()) setOpen(false);
    updateRows();
}

void ActivityGroup::setTail(const QString& note) {
    tail_ = note;
    updateSummary();
}

int ActivityGroup::failedCount() const {
    return static_cast<int>(std::count_if(entries_.cbegin(), entries_.cend(),
        [](const Entry& entry) { return entry.status == TraceStatus::Error; }));
}

bool ActivityGroup::isRunning() const {
    return std::any_of(entries_.cbegin(), entries_.cend(),
        [](const Entry& entry) { return entry.status == TraceStatus::Running; });
}

void ActivityGroup::updateSummary() {
    QStringList done;
    QStringList live;
    for (const auto& entry : std::as_const(entries_)) {
        auto& parts = entry.status == TraceStatus::Running ? live : done;
        const auto& part = entry.summary.isEmpty() ? entry.title : entry.summary;
        if (!part.isEmpty() && !parts.contains(part)) parts << part;
    }
    const auto separator = QStringLiteral(" · ");
    auto shown = done.mid(0, 3);
    if (done.size() > 3) shown << tr("+%1 more").arg(done.size() - 3);
    if (!live.isEmpty()) shown << live.first();
    if (shown.isEmpty()) shown << tr("Reviewed changes");
    if (!tail_.isEmpty()) shown << tail_;
    setTitle(shown.join(separator));
    const auto failed = failedCount();
    const bool running = isRunning();
    setDescription(!running && failed > 0 ? tr("%1 failed").arg(failed) : QString{});
    setGlyph(running ? TraceGlyph::Circle : TraceGlyph::None);
    setStatus(running ? TraceStatus::Running : failed ? TraceStatus::Error : TraceStatus::Idle);
    setExpandable(!entries_.isEmpty());
    trigger().setAccessibleDescription(description());
    trigger().setToolTip(Qt::convertFromPlainText((done + live).join(separator)));
}

void ActivityGroup::updateRows() {
    if (rows_) {
        content().removeWidget(rows_);
        rows_->hide();
        rows_->setEnabled(false);
        rows_->deleteLater();
        rows_ = nullptr;
    }
    if (!isOpen() || entries_.isEmpty()) return;
    rows_ = new Trace(this);
    rows_->content().setSpacing(0);
    for (const auto& entry : std::as_const(entries_)) {
        auto* line = new TraceLine(entry.title, rows_);
        line->setGlyph(entry.status == TraceStatus::Running ? TraceGlyph::Circle : entry.glyph);
        line->setStatus(entry.status);
        type(&line->titleLabel(), 13);
        if (entry.status == TraceStatus::Idle && (entry.glyph == TraceGlyph::File || entry.glyph == TraceGlyph::GitCommit))
            new TraceArt(line->icon(), entry.glyph == TraceGlyph::File ? "file" : "code", Role::MutedForeground);
        auto& button = rows_->addButton(*line);
        button.layout()->setContentsMargins(9, 0, 9, 0);
        button.setAccessibleDescription(entry.detail);
        connect(&button, &QAbstractButton::clicked, this, [this, id = entry.id] {
            emit entryActivated(id);
        });
        if (!entry.detail.isEmpty()) {
            auto* detail = plain(rows_, entry.detail);
            detail->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            detail->setIndent(24);
            rows_->addWidget(*detail);
        }
    }
    addContentWidget(*rows_);
}

EditableUserMessage::EditableUserMessage(const QString& text, QWidget* parent)
    : QWidget(parent), bubble_(new MessageText(text, this)), edit_(action(this, tr("Edit"), Variant::Ghost, "pencil")),
      form_(new QWidget(this)), editor_(new Textarea(form_)),
      save_(action(form_, tr("Save && rewind"), Variant::Default, "retry")) {
    setAccessibleName(tr("User message"));
    auto* outer = column(this);
    auto* surface = new MessageSurface(this);
    auto* sent = row(surface);
    sent->setContentsMargins(12, 8, 8, 8);
    type(bubble_, 14);
    bubble_->setObjectName("userMessageText");
    bubble_->setTextFormat(Qt::PlainText);
    bubble_->setWordWrap(true);
    bubble_->setMinimumWidth(1);
    edit_->setAccessibleName(tr("Edit message"));
    edit_->setMinimumWidth(59);
    sent->addWidget(bubble_, 1);
    sent->addWidget(edit_);
    outer->addWidget(surface, 0, Qt::AlignTrailing);
    auto* form = column(form_, 11, 8);
    type(editor_, 14);
    editor_->setAccessibleName(tr("Edit message"));
    editor_->setTabChangesFocus(true);
    editor_->setFixedHeight(54);
    editor_->document()->setDocumentMargin(0);
    editor_->installEventFilter(this);
    form->addWidget(editor_);
    auto* buttons = new detail::ToolRow;
    buttons->addWidget(muted(form_, tr("Rewinding removes later turns.")));
    auto* cancelButton = action(form_, tr("Cancel"));
    cancelButton->setToolTip(tr("Cancel (Esc)"));
    save_->setAccessibleName(tr("Save and rewind"));
    save_->setToolTip(tr("Save and rewind (Enter)"));
    buttons->addStretch();
    buttons->addWidget(cancelButton);
    buttons->addWidget(save_);
    form->addLayout(buttons);
    form_->hide();
    outer->addWidget(form_);
    connect(edit_, &Button::clicked, this, &EditableUserMessage::beginEdit);
    connect(cancelButton, &Button::clicked, this, &EditableUserMessage::cancel);
    connect(save_, &Button::clicked, this, &EditableUserMessage::save);
    connect(editor_, &Textarea::textChanged, this, [this] { save_->setEnabled(canSave()); });
}

QString EditableUserMessage::text() const { return bubble_->text(); }

void EditableUserMessage::setText(const QString& text) {
    if (text == this->text()) return;
    bubble_->setText(text);
    cancel();
}

void EditableUserMessage::setEditable(bool editable) {
    editable_ = editable;
    edit_->setVisible(editable && !editing_);
    if (!editable) cancel();
}

bool EditableUserMessage::canSave() const {
    const auto draft = editor_->toPlainText().trimmed();
    return editing_ && isEnabled() && editable_ && !draft.isEmpty() && draft != text();
}

void EditableUserMessage::setEditing(bool editing) {
    if (editing_ == editing) return;
    editing_ = editing;
    composing_ = false;
    editor_->setPlainText(text());
    save_->setEnabled(canSave());
    form_->setVisible(editing);
    bubble_->parentWidget()->setVisible(!editing);
    edit_->setVisible(!editing && editable_);
    if (editing) {
        editor_->setFocus(Qt::OtherFocusReason);
        editor_->moveCursor(QTextCursor::End);
    } else if (editable_ && isEnabled()) {
        edit_->setFocus(Qt::OtherFocusReason);
    }
    emit editingChanged(editing);
}

void EditableUserMessage::beginEdit() {
    if (isEnabled() && editable_) setEditing(true);
}

void EditableUserMessage::cancel() { setEditing(false); }

void EditableUserMessage::save() {
    if (!canSave()) return;
    const auto draft = editor_->toPlainText().trimmed();
    bubble_->setText(draft);
    QPointer<EditableUserMessage> guard(this);
    setEditing(false);
    if (guard) emit rewindRequested(draft);
}

bool EditableUserMessage::eventFilter(QObject* object, QEvent* event) {
    if (object == editor_ && event->type() == QEvent::InputMethod) {
        composing_ = !static_cast<QInputMethodEvent*>(event)->preeditString().isEmpty();
    }
    if (object == editor_ && !composing_ && editing_ &&
        (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool escape = key->key() == Qt::Key_Escape;
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (escape || (enter && !key->modifiers().testFlag(Qt::ShiftModifier) && canSave())) {
            event->accept();
            if (event->type() == QEvent::KeyPress) {
                if (escape) cancel();
                else save();
            }
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}

void EditableUserMessage::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::EnabledChange && !isEnabled()) cancel();
}

ProposalCard::ProposalCard(QWidget* parent)
    : QFrame(parent), title_(heading(this, {})), domain_(action(this, {}, Variant::Secondary)),
      editor_(new Textarea(this)), preview_(plain(this)), note_(new Input(this)),
      approve_(action(this, tr("Accept"), Variant::Default, "check")),
      reject_(action(this, tr("Decline"), Variant::Outline)),
      target_(action(this, tr("Open"))), outcome_(new TraceLine({}, this)) {
    auto* layout = column(this, 11, 8);
    auto* header = new detail::ToolRow;
    header->addWidget(title_);
    header->addSpacing(12); // Flexible spacer with room between title and target before wrapping.
    header->addWidget(domain_);
    layout->addLayout(header);
    type(editor_, 13);
    editor_->document()->setDocumentMargin(0);
    editor_->setAccessibleName(tr("Proposed change"));
    editor_->setTabChangesFocus(true);
    editor_->setMaximumHeight(144);
    preview_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(editor_);
    layout->addWidget(preview_);
    note_->setPlaceholderText(tr("Optional note"));
    note_->setAccessibleName(tr("Decision note"));
    note_->setTextMargins(8, 2, 8, 2);
    note_->setFixedHeight(27);
    type(note_, 12);
    auto* footer = row();
    footer->addWidget(note_, 1);
    footer->addWidget(outcome_, 1);
    footer->addWidget(target_);
    footer->addWidget(reject_);
    footer->addWidget(approve_);
    layout->addLayout(footer);
    connect(editor_, &Textarea::textChanged, this, [this] {
        approve_->setEnabled(!editable_ || !value().trimmed().isEmpty());
    });
    connect(approve_, &Button::clicked, this, &ProposalCard::approve);
    connect(reject_, &Button::clicked, this, &ProposalCard::reject);
    connect(domain_, &Button::clicked, this, [this] { emit targetRequested(id_); });
    connect(target_, &Button::clicked, this, [this] { emit targetRequested(id_); });
    refresh();
}

void ProposalCard::setProposal(const QString& id, const QString& domain, const QString& title,
                               const QString& value, bool editable) {
    id_ = id;
    domain_->setText(domain);
    domain_->setAccessibleName(domain);
    domain_->setIcon(domain.compare("memory", Qt::CaseInsensitive) == 0 ? werkIcon("brain") : QIcon{});
    domain_->setMinimumWidth(domain_->icon().isNull() ? 0 : 82);
    domain_->setVisible(!domain.isEmpty());
    title_->setText(title);
    setAccessibleName(title);
    original_ = value;
    editable_ = editable;
    live_ = true;
    state_ = ConfirmationState::Pending;
    result_ = TraceStatus::Idle;
    summary_.clear();
    editor_->setPlainText(value);
    note_->clear();
    refresh();
}

QString ProposalCard::value() const {
    return editable_ && state_ != ConfirmationState::Denied ? editor_->toPlainText() : original_;
}

void ProposalCard::setState(ConfirmationState state) {
    if (state_ == state) return;
    state_ = state;
    refresh();
}

void ProposalCard::setLive(bool live) {
    live_ = live;
    refresh();
}

void ProposalCard::setResult(TraceStatus status, const QString& summary) {
    result_ = status;
    summary_ = summary;
    refresh();
}

void ProposalCard::refresh() {
    const bool pending = state_ == ConfirmationState::Pending;
    const bool approved = state_ == ConfirmationState::Approved;
    title_->setVisible(pending);
    domain_->setVisible(pending && !domain_->text().isEmpty());
    editor_->setVisible(pending && editable_);
    preview_->setText(value());
    preview_->setVisible((!pending || !editable_) && !preview_->text().isEmpty());
    note_->setVisible(pending);
    approve_->setVisible(pending);
    approve_->setEnabled(!editable_ || !value().trimmed().isEmpty());
    reject_->setVisible(pending);
    target_->setVisible(approved && live_);
    outcome_->setVisible(!pending);
    const auto status = approved ? result_ : TraceStatus::Idle;
    outcome_->setGlyph(!approved ? TraceGlyph::CircleX : status == TraceStatus::Running
        ? TraceGlyph::Circle : status == TraceStatus::Error ? TraceGlyph::Alert : TraceGlyph::Check);
    outcome_->setStatus(status);
    QString outcome = approved ? tr("Approved") : tr("Declined");
    if (approved && !summary_.isEmpty()) outcome = summary_;
    else if (status == TraceStatus::Running) outcome = tr("Applying…");
    else if (status == TraceStatus::Error) outcome = tr("Could not apply change");
    outcome_->setTitle(outcome);
    setAccessibleDescription(pending ? tr("Waiting for approval") : outcome);
}

void ProposalCard::approve() { answer(true); }
void ProposalCard::reject() { answer(false); }

void ProposalCard::answer(bool approved) {
    if (!isEnabled() || state_ != ConfirmationState::Pending ||
        (approved && !approve_->isEnabled())) return;
    setState(approved ? ConfirmationState::Approved : ConfirmationState::Denied);
    emit answered(id_, approved, value(), note_->text().trimmed());
}

PendingCard::PendingCard(QWidget* parent) : QWidget(parent), layout_(column(this)) {
    setAccessibleName(tr("Waiting for a reply"));
}

void PendingCard::reset(const QString& id, Kind kind) {
    clearRows(*layout_);
    form_ = nullptr;
    id_ = id;
    kind_ = kind;
    state_ = ConfirmationState::Pending;
    answers_.clear();
    textAnswers_.clear();
    rules_.clear();
    proposalValue_.clear();
    setAccessibleDescription(tr("Pending"));
}

void PendingCard::setApproval(const QString& id, const QString& title, const QString& preview,
                              const QString& reason, const QStringList& suggestedRules) {
    reset(id, Kind::Approval);
    auto* confirmation = new Confirmation(this);
    confirmation->setTitle(title);
    confirmation->setDescription(reason);
    confirmation->setCommandPreview(preview);
    form_ = confirmation;
    layout_->addWidget(confirmation);
    auto* note = new Input(this);
    note->setPlaceholderText(tr("Note for the agent (optional)"));
    note->setAccessibleName(tr("Note for the agent"));
    layout_->addWidget(note);
    QList<Checkbox*> rules;
    if (!suggestedRules.isEmpty()) {
        auto* choices = new TraceCollapsible(tr("Always allow selected rules on approval"), this);
        choices->setGlyph(TraceGlyph::Shield);
        for (const auto& rule : suggestedRules) {
            auto* check = new Checkbox(rule, choices);
            choices->addContentWidget(*check);
            rules << check;
        }
        layout_->addWidget(choices);
    }
    connect(confirmation, &Confirmation::approved, this, [this, confirmation, note, rules] {
        if (form_ != confirmation || state_ != ConfirmationState::Pending) return;
        for (const auto* rule : rules)
            if (rule->isChecked()) rules_ << rule->text();
        finish(true, note->text().trimmed());
    });
    connect(confirmation, &Confirmation::denied, this, [this, confirmation, note] {
        if (form_ == confirmation) finish(false, note->text().trimmed());
    });
}

ProposalCard& PendingCard::setProposal(const QString& id, const QString& domain, const QString& title,
                                       const QString& value, bool editable) {
    reset(id, Kind::Proposal);
    auto* proposal = new ProposalCard(this);
    proposal->setProposal(id, domain, title, value, editable);
    form_ = proposal;
    layout_->addWidget(proposal);
    connect(proposal, &ProposalCard::answered, this,
            [this, proposal](const QString&, bool approved, const QString& revised, const QString& note) {
        if (form_ != proposal || state_ != ConfirmationState::Pending) return;
        proposalValue_ = revised;
        finish(approved, note);
    });
    return *proposal;
}

Questionnaire& PendingCard::setQuestions(const QString& id) {
    reset(id, Kind::Questions);
    auto* questions = new Questionnaire(this);
    form_ = questions;
    layout_->addWidget(questions);
    auto* custom = new Input(this);
    custom->setPlaceholderText(tr("Type your own answer…"));
    custom->setAccessibleName(tr("Your own answer"));
    layout_->addWidget(custom);
    connect(custom, &Input::textChanged, this, [this, questions](const QString& text) {
        if (form_ != questions || state_ != ConfirmationState::Pending) return;
        const int index = questions->currentQuestion();
        if (index < 0) return;
        if (text.trimmed().isEmpty()) textAnswers_.remove(index);
        else textAnswers_.insert(index, text.trimmed());
    });
    connect(custom, &Input::returnPressed, questions, &Questionnaire::next);
    connect(questions, &Questionnaire::questionChanged, this, [this, questions, custom](int index) {
        if (form_ != questions) return;
        const QSignalBlocker block(custom);
        custom->setText(textAnswers_.value(index));
    });
    connect(questions, &Questionnaire::skipped, this, [this, questions](int index) {
        if (form_ != questions || state_ != ConfirmationState::Pending) return;
        questions->setAnswer(index, {});
        textAnswers_.remove(index);
    });
    connect(questions, &Questionnaire::submitted, this, [this, questions] {
        if (form_ != questions || state_ != ConfirmationState::Pending || !questions->questionCount()) return;
        answers_ = questions->answers();
        QStringList lines;
        for (int i = 0; i < questions->questionCount(); ++i) {
            auto values = answers_.value(i);
            if (textAnswers_.contains(i)) values << textAnswers_.value(i);
            lines << tr("%1. %2").arg(i + 1).arg(values.isEmpty() ? tr("Skipped") : values.join(", "));
        }
        questions->hide();
        layout_->insertWidget(0, plain(this, lines.join('\n')));
        finish(true);
    });
    return *questions;
}

void PendingCard::finish(bool approved, const QString& note) {
    if (state_ != ConfirmationState::Pending) return;
    state_ = approved ? ConfirmationState::Approved : ConfirmationState::Denied;
    for (int i = 1; i < layout_->count(); ++i) layout_->itemAt(i)->widget()->hide();
    setAccessibleDescription(approved ? tr("Answered") : tr("Declined"));
    emit answered(id_, approved, note);
}

JobBar::JobBar(QWidget* parent) : QWidget(parent), layout_(column(this, 0, 2)) {
    setAccessibleName(tr("Running background commands"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    clock_.setInterval(1000);
    connect(&clock_, &QTimer::timeout, this, &JobBar::updateTimes);
}

void JobBar::setJobs(QList<Job> jobs) {
    clearRows(*layout_);
    times_.clear();
    stops_.clear();
    jobs_.clear();
    QSet<QString> seen;
    for (const auto& job : std::as_const(jobs)) {
        if (job.id.isEmpty() || seen.contains(job.id)) continue;
        seen.insert(job.id);
        jobs_ << job;
        auto* host = new QWidget(this);
        auto* layout = new detail::ToolRow(host);
        const auto title = job.description.isEmpty() ? job.command.simplified() : job.description;
        const bool commandLink = job.description.isEmpty() && job.revealable;
        if (commandLink) {
            auto* command = action(host, title, Variant::Ghost, "terminal");
            command->setButtonSize(ButtonSize::Sm);
            auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
            font.setPixelSize(13); // Sm renders this at 12 px.
            font.setWeight(QFont::Medium);
            command->setFont(font);
            command->setMinimumWidth(std::max(144, command->sizeHint().width() + 6));
            connect(command, &Button::clicked, this, [this, id = job.id] { emit showRequested(id); });
            layout->addWidget(command);
        } else {
            auto* line = new TraceLine(title, host);
            line->setStatus(TraceStatus::Running);
            line->setGlyph(TraceGlyph::Circle);
            line->setToolTip(Qt::convertFromPlainText(job.command));
            layout->addWidget(line, 1);
        }
        if (!job.latest.isEmpty()) {
            auto* latest = muted(host, job.latest);
            type(latest, 11);
            latest->setWordWrap(false);
            latest->setToolTip(Qt::convertFromPlainText(job.latest));
            layout->addWidget(latest);
        }
        layout->addStretch();
        if (job.waiting) layout->addWidget(new TraceDescription(tr("Agent is waiting"), host));
        auto* time = new TraceDescription({}, host);
        type(time, 11);
        time->setAccessibleName(tr("Elapsed time"));
        times_ << time;
        time->setVisible(job.startedAt.isValid());
        layout->addWidget(time);
        if (job.revealable && !commandLink) {
            auto* show = action(host, tr("Show"));
            show->setAccessibleName(tr("Show %1 in transcript").arg(title));
            connect(show, &Button::clicked, this, [this, id = job.id] { emit showRequested(id); });
            layout->addWidget(show);
        }
        auto* stop = action(host, job.stopping ? tr("Stopping…") : tr("Stop"), Variant::Outline, "square");
        stop->setEnabled(!job.stopping);
        stop->setAccessibleName(tr("Stop %1").arg(title));
        stops_ << stop;
        connect(stop, &Button::clicked, this, [this, id = job.id] { requestStop(id); });
        layout->addWidget(stop);
        layout_->addWidget(host);
    }
    updateTimes();
}

void JobBar::requestStop(const QString& id) {
    if (!isEnabled()) return;
    for (qsizetype i = 0; i < jobs_.size(); ++i) {
        auto& job = jobs_[i];
        if (job.id != id || job.stopping) continue;
        job.stopping = true;
        stops_[i]->setEnabled(false);
        stops_[i]->setText(tr("Stopping…"));
        emit stopRequested(id);
        return;
    }
}

void JobBar::removeJob(const QString& id) {
    auto remaining = jobs_;
    if (remaining.removeIf([&id](const Job& job) { return job.id == id; })) setJobs(std::move(remaining));
}

void JobBar::updateTimes() {
    const auto now = QDateTime::currentDateTime();
    bool timed = false;
    for (qsizetype i = 0; i < jobs_.size(); ++i) {
        const auto& start = jobs_.at(i).startedAt;
        timed |= start.isValid();
        times_[i]->setText(elapsed(start, now));
    }
    // Only the actual command clock ticks; reduced-motion styles stop the trace animation.
    if (!timed || !isVisible()) clock_.stop();
    else if (!clock_.isActive()) clock_.start();
}

void JobBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateTimes();
}

void JobBar::hideEvent(QHideEvent* event) {
    clock_.stop();
    QWidget::hideEvent(event);
}

MemoryChips::MemoryChips(QWidget* parent)
    : QWidget(parent), chip_(action(this, {})), retry_(action(this, tr("Retry"), Variant::Outline)),
      popup_(new Popover(this)), details_(plain(popup_)) {
    setAccessibleName(tr("Memory updates"));
    auto* layout = row(this);
    chip_->setButtonSize(ButtonSize::Xs);
    chip_->setIcon(werkIcon("brain"));
    retry_->setIcon(werkIcon("retry"));
    retry_->setButtonSize(ButtonSize::Xs);
    layout->addWidget(chip_);
    layout->addWidget(retry_);
    layout->addStretch();
    popup_->setContentWidth(340);
    popup_->setAccessibleName(tr("Memory updates"));
    popup_->content().addWidget(new Label(tr("Memory updates"), popup_));
    popup_->content().addWidget(details_);
    connect(chip_, &Button::clicked, this, [this] { popup_->showFor(*chip_); });
    connect(retry_, &Button::clicked, this, [this] {
        if (!canRetry()) return;
        events_.last().retrying = true;
        refresh();
        emit retryRequested(events_.constLast().id);
    });
    refresh();
}

QString MemoryChips::summary() const { return chip_->text(); }
QString MemoryChips::details() const { return details_->text(); }

void MemoryChips::setEvents(QList<Event> events) {
    events_ = std::move(events);
    refresh();
}

bool MemoryChips::canRetry() const {
    return !events_.isEmpty() && events_.constLast().phase == Phase::Failed &&
           !events_.constLast().retrying;
}

void MemoryChips::setInActivity(bool inActivity) {
    if (inActivity_ == inActivity) return;
    inActivity_ = inActivity;
    refresh();
}

void MemoryChips::refresh() {
    const auto tokens = [](int value) {
        return value < 0 ? QStringLiteral("–") : ContextUsage::formatTokens(value);
    };
    refreshes_ = 0;
    int saves = 0;
    int first = -1;
    int saved = -1;
    QStringList log;
    for (const auto& event : std::as_const(events_)) {
        if (event.phase == Phase::Observed) {
            ++saves;
            if (first < 0) first = event.tokensBefore < 0 ? event.tokensAfter : event.tokensBefore;
            if (event.tokensAfter >= 0) saved = event.tokensAfter;
        } else if (event.phase == Phase::Resumed) {
            ++refreshes_;
            log << tr("%1. %2 · %3 → %4 · summary %5").arg(refreshes_)
                       .arg(event.contextFull ? tr("Context full") : tr("Cache expired"),
                            tokens(event.tokensBefore), tokens(event.tokensAfter), tokens(saved));
        }
    }
    if (refreshes_) log.prepend(tr("Continued from a summary. The full history is kept."));
    if (saves && first >= 0 && saved >= 0)
        log << tr("Summary: %1 → %2 · %3 saves").arg(tokens(first), tokens(saved)).arg(saves);
    const auto* last = events_.isEmpty() ? nullptr : &events_.constLast();
    const bool failed = last && last->phase == Phase::Failed;
    const bool observing = last && last->phase == Phase::Observing;
    QString label;
    if (failed) {
        label = last->retrying ? tr("Retrying memory save…") : tr("Memory save failed");
        log.prepend(last->error.isEmpty() ? tr("Could not save memory.") : last->error);
    } else if (refreshes_) {
        if (inActivity_)
            label = refreshes_ == 1 ? tr("Refreshed context") : tr("Refreshed context %1×").arg(refreshes_);
        else
            label = refreshes_ == 1 ? tr("1 refresh") : tr("%1 refreshes").arg(refreshes_);
        if (observing) label += tr(" · saving…");
    } else if (observing) {
        label = last->contextFull ? tr("Saving memory before continuing…") : tr("Saving memory…");
        log.prepend(last->contextFull ? tr("Waiting for the summary before continuing.")
                                      : tr("Summarising in the background."));
    }
    if (label.isEmpty()) popup_->hide();
    chip_->setVariant(failed ? Variant::Destructive : Variant::Ghost);
    chip_->setText(label);
    chip_->setAccessibleName(label);
    const bool retryOnly = failed && events_.size() == 1 && canRetry();
    chip_->setVisible(!label.isEmpty() && !retryOnly);
    retry_->setVariant(retryOnly ? Variant::Destructive : Variant::Outline);
    retry_->setText(retryOnly ? tr("Retry summary") : tr("Retry"));
    retry_->setAccessibleName(retry_->text());
    retry_->setMinimumWidth(retryOnly ? 119 : 0);
    retry_->setToolTip(failed ? Qt::convertFromPlainText(last->error) : QString{});
    details_->setText(log.join('\n'));
    chip_->setAccessibleDescription(details());
    retry_->setVisible(canRetry());
}

namespace {

class TopicFilter final : public Button {
public:
    explicit TopicFilter(QWidget* parent) : Button(tr("Filter topics"), parent) {
        setVariant(Variant::Outline);
        setIcon(werkIcon("chevron-down"));
        setIconSize({14, 14});
        setTrailingIcon(true);
        type(this, 13);
    }
};

class TopicTick final : public QAbstractButton {
public:
    explicit TopicTick(QWidget* parent) : QAbstractButton(parent) {
        type(this, 11);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setProperty("shadcnRadius", 4.0);
        new detail::FocusRing(*this);
        setCheckable(true);
        detail::setAccess(*this, detail::Access::Current);
    }
    QSize sizeHint() const override { return {137, 32}; }

protected:
    void paintEvent(QPaintEvent*) override {
        const bool stacked = height() > 32;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) painter.setOpacity(.5);
        if (underMouse()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour(*this, Role::Accent));
            painter.drawRoundedRect(rect(), 5, 5);
        }
        auto f = font();
        f.setWeight(isChecked() ? QFont::DemiBold : QFont::Medium);
        painter.setFont(f);
        const auto ink = colour(*this, isChecked() ? Role::Foreground : Role::MutedForeground);
        painter.setPen(ink);
        painter.setBrush(isChecked() ? colour(*this, Role::Primary) : QColor(Qt::transparent));
        painter.drawEllipse(QPointF(stacked ? width() / 2. : 9., stacked ? 8. : 16.), 3.5, 3.5);
        if (stacked) painter.drawText(rect().adjusted(3, 16, -3, -3), Qt::AlignCenter | Qt::TextWordWrap, text());
        else painter.drawText(rect().adjusted(19, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeading,
                              painter.fontMetrics().elidedText(text(), Qt::ElideRight, width() - 23));
    }
    void nextCheckState() override {} // The current turn, not an independent check, owns selection.
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) click();
        else QAbstractButton::keyPressEvent(event);
    }
};

} // namespace

TopicRail::TopicRail(QWidget* parent)
    : QWidget(parent), filter_(new TopicFilter(this)),
      popup_(new Popover(this)), search_(new Command(popup_)) {
    setAccessibleName(tr("Thread topics"));
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    filter_->setAccessibleName(tr("Filter topics"));
    filter_->setToolTip(tr("Filter topics"));
    filter_->hide();
    popup_->setContentWidth(292);
    popup_->content().addWidget(search_);
    search_->search().setPlaceholderText(tr("Jump to topic…"));
    search_->search().setAccessibleName(tr("Filter topics"));
    search_->search().setClearButtonEnabled(true);
    search_->list().setAccessibleName(tr("Thread topics"));
    search_->setEmptyText(tr("No matching topics"));
    connect(filter_, &Button::clicked, this, &TopicRail::openSearch);
    connect(search_, &Command::triggered, this, [this](const QVariant& id) { jumpToTopic(id.toString()); });
}

QSize TopicRail::sizeHint() const { return {144, heightForWidth(144)}; }

int TopicRail::heightForWidth(int width) const {
    const int n = static_cast<int>(ticks_.size());
    if (n < 2) return 0;
    return 32 + (width > 144 ? ((n + 2) / 3) * 54 : n * 32);
}

void TopicRail::arrange() {
    const bool stacked = width() > 144;
    const int inset = stacked ? 0 : 7;
    filter_->setGeometry(inset, 0, width() - inset, 32);
    for (int i = 0; i < ticks_.size(); ++i) {
        const int x = i % 3 * width() / 3;
        if (stacked) ticks_[i]->setGeometry(x, 32 + i / 3 * 54, (i % 3 + 1) * width() / 3 - x, 54);
        else ticks_[i]->setGeometry(inset, 32 + i * 32, width() - inset, 32);
    }
}

void TopicRail::resizeEvent(QResizeEvent*) { arrange(); }

void TopicRail::paintEvent(QPaintEvent*) {
    if (width() <= 144) QPainter(this).fillRect(0, 0, 1, height(), colour(*this, Role::Border));
}

void TopicRail::setTopics(QList<Topic> topics) {
    popup_->hide();
    search_->search().clear();
    search_->clearItems();
    for (auto* tick : std::as_const(ticks_)) {
        tick->hide();
        tick->deleteLater();
    }
    ticks_.clear();
    topics_.clear();
    QSet<QString> ids;
    for (const auto& topic : std::as_const(topics)) {
        if (topic.id.isEmpty() || topic.turnIndex < 0 || ids.contains(topic.id)) continue;
        ids.insert(topic.id);
        topics_ << topic;
    }
    std::stable_sort(topics_.begin(), topics_.end(), [](const Topic& a, const Topic& b) {
        return a.turnIndex < b.turnIndex;
    });
    const bool navigable = topics_.size() > 1;
    filter_->setVisible(navigable);
    for (const auto& topic : std::as_const(topics_)) {
        auto* tick = new TopicTick(this);
        tick->setText(topic.label);
        tick->setVisible(navigable);
        tick->setAccessibleName(topic.label);
        const auto when = locale().toString(topic.createdAt.toLocalTime(), QLocale::ShortFormat);
        tick->setAccessibleDescription(when);
        tick->setToolTip(Qt::convertFromPlainText(topic.label + (when.isEmpty() ? QString{} : " · " + when)));
        connect(tick, &QAbstractButton::clicked, this, [this, id = topic.id] { jumpToTopic(id); });
        ticks_ << tick;
    }
    arrange();
    updateGeometry();
    for (auto it = topics_.crbegin(); it != topics_.crend(); ++it) {
        auto& item = search_->addItem(it->label, it->id);
        item.setToolTip(locale().toString(it->createdAt.toLocalTime(), QLocale::ShortFormat));
    }
    const auto fallback = topics_.isEmpty() ? QString{} : topics_.constLast().id;
    setActive(ids.contains(activeId_) ? activeId_ : fallback);
}

void TopicRail::setActive(const QString& id) {
    const bool changed = activeId_ != id;
    activeId_ = id;
    for (int i = 0; i < ticks_.size(); ++i) {
        auto* tick = ticks_.at(i);
        tick->setChecked(topics_.at(i).id == id);
        auto* item = search_->list().item(static_cast<int>(ticks_.size()) - 1 - i);
        if (item) {
            auto font = item->font();
            font.setBold(tick->isChecked());
            item->setFont(font);
        }
    }
    if (changed) emit activeChanged(activeId_);
}

void TopicRail::setCurrentTurn(int turnIndex) {
    if (topics_.isEmpty()) return;
    auto it = std::upper_bound(topics_.cbegin(), topics_.cend(), turnIndex,
                               [](int turn, const Topic& topic) { return turn < topic.turnIndex; });
    if (it != topics_.cbegin()) --it;
    if (it->id != activeId_) setActive(it->id);
}

void TopicRail::openSearch() {
    if (topics_.size() < 2) return;
    search_->search().clear();
    popup_->showFor(*filter_, Side::Bottom);
    search_->search().setFocus(Qt::PopupFocusReason);
}

void TopicRail::jumpToTopic(const QString& id) {
    const auto it = std::find_if(topics_.cbegin(), topics_.cend(),
                                 [&id](const Topic& topic) { return topic.id == id; });
    if (it == topics_.cend()) return;
    const int turn = it->turnIndex;
    popup_->hide();
    search_->search().clear();
    QPointer<TopicRail> guard(this);
    setActive(id);
    if (guard) emit jumpRequested(turn);
}

ThreadReportCard::ThreadReportCard(QWidget* parent)
    : QFrame(parent), thread_(new TraceLine({}, this)), report_(muted(this)),
      more_(action(this, tr("Open report"), Variant::Outline)) {
    auto* layout = column(this, 11, 8);
    auto* header = row();
    auto* links = new Trace(this);
    open_ = &links->addButton(*thread_);
    open_->layout()->setContentsMargins(0, 0, 0, 0);
    type(&thread_->titleLabel(), 13, QFont::Medium);
    type(report_, 13);
    auto* art = new TraceArt(thread_->icon(), "file");
    connect(this, &ThreadReportCard::expandedChanged, this, [this, art] {
        art->setIcon(failed_ ? "circle-x" : "file");
    });
    header->addWidget(links, 1);
    header->addWidget(more_);
    layout->addLayout(header);
    report_->setAlignment(Qt::AlignTop | Qt::AlignLeading);
    report_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(report_);
    connect(open_, &QAbstractButton::clicked, this, [this] { emit openRequested(id_); });
    connect(more_, &Button::clicked, this, [this] { setExpanded(!expanded_); });
    setReport({}, {}, {});
}

void ThreadReportCard::setReport(const QString& threadId, const QString& title, const QString& text,
                                 bool failed) {
    const bool collapse = expanded_ && threadId != id_;
    id_ = threadId;
    failed_ = failed;
    setAccessibleDescription(failed ? tr("Thread · couldn’t finish") : tr("Thread · reported back"));
    thread_->setTitle(title);
    thread_->setStatus(failed ? TraceStatus::Error : TraceStatus::Idle);
    thread_->setGlyph(failed ? TraceGlyph::CircleX : TraceGlyph::File);
    thread_->titleLabel().setCustomColor(colour(*this, failed ? Role::Destructive : Role::Foreground));
    open_->setAccessibleName(tr("Open thread: %1").arg(title));
    open_->setEnabled(!id_.isEmpty());
    report_->setText(text);
    setAccessibleName(title);
    if (collapse) setExpanded(false);
    else updatePreview();
}

QString ThreadReportCard::text() const { return report_->text(); }

void ThreadReportCard::setPreviewLines(int lines) {
    lines_ = std::clamp(lines, 1, 1000);
    updatePreview();
}

void ThreadReportCard::setExpanded(bool expanded) {
    if (expanded_ == expanded) return;
    expanded_ = expanded;
    updatePreview();
    emit expandedChanged(expanded);
}

void ThreadReportCard::updatePreview() {
    const int height = qRound(17.4 * lines_);
    const int available = std::max(1, contentsRect().width() - layout()->contentsMargins().left()
                                             - layout()->contentsMargins().right());
    const auto bounds = report_->fontMetrics().boundingRect(QRect(0, 0, available, QWIDGETSIZE_MAX),
                                                            Qt::TextWordWrap, text());
    const int lines = std::max(1, qRound(double(bounds.height()) / report_->fontMetrics().lineSpacing()));
    report_->setMinimumHeight(std::min(height, qRound(17.4 * lines)));
    report_->setMaximumHeight(expanded_ ? QWIDGETSIZE_MAX : height);
    more_->setVisible(expanded_ || lines > lines_);
    const auto label = expanded_ ? tr("Collapse") : failed_ ? tr("Show more") : tr("Open report");
    more_->setText(label);
    more_->setAccessibleName(label);
}

void ThreadReportCard::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    updatePreview();
}

void ThreadReportCard::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) updatePreview();
}

void ProposalCard::paintEvent(QPaintEvent*) { paintCard(*this); }
void ThreadReportCard::paintEvent(QPaintEvent*) { paintCard(*this); }

namespace {

// Command still owns search, keyboard navigation, selection and empty state.
class SessionCommand final : public Command {
public:
    using Command::Command;
protected:
    void paintEvent(QPaintEvent*) override {} // The session panel supplies the border.
};

class SessionDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const bool compact = option.widget && option.widget->width() <= 468;
        return {1, compact ? 54 : index.row() + 1 == index.model()->rowCount() ? 34 : 35};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto& host = *option.widget;
        const auto box = option.rect.adjusted(0, 0, 0, -1);
        const bool compact = box.width() <= 468;
        const bool selected = option.state & QStyle::State_Selected;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (selected || option.state & QStyle::State_MouseOver) {
            p->setPen(Qt::NoPen);
            p->setBrush(colour(host, Role::Secondary));
            p->drawRoundedRect(box, 6, 6);
        }
        if (selected) p->fillRect(box.left(), box.top() + 2, 3, box.height() - 4, colour(host, Role::Primary));
        auto font = option.font;
        font.setPixelSize(12);
        p->setFont(font);
        const auto meta = index.data(Qt::AccessibleDescriptionRole).toString();
        const auto area = box.adjusted(11, 8, -9, -8);
        auto title = area;
        title.setHeight(17);
        if (!compact) title.setRight(area.right() - p->fontMetrics().horizontalAdvance(meta) - 12);
        p->setPen(colour(host, Role::Foreground));
        p->drawText(title, Qt::AlignVCenter | Qt::AlignLeading,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, title.width()));
        p->setPen(colour(host, Role::MutedForeground));
        p->drawText(area, int(compact ? Qt::AlignBottom | Qt::AlignLeading : Qt::AlignVCenter | Qt::AlignTrailing), meta);
        p->restore();
    }
};

// Reserve only the visible rows rather than QListWidget's default viewport height.
class SessionRows final : public QWidget {
public:
    explicit SessionRows(Command* command) : QWidget(command), list_(command->list()) {
        list_.setParent(this);
        list_.setMinimumHeight(0);
        list_.setItemDelegate(new SessionDelegate(&list_));
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override {
        int n = 0;
        for (int i = 0; i < list_.count(); ++i) n += !list_.item(i)->isHidden();
        return std::min(n, 6) * (w <= 468 ? 54 : 35) - (w > 468 && n && n == list_.count() ? 1 : 0);
    }
    QSize sizeHint() const override { return {360, heightForWidth(588)}; }
protected:
    void resizeEvent(QResizeEvent*) override {
        list_.setGeometry(rect());
        list_.doItemsLayout();
    }
private:
    QListWidget& list_;
};

} // namespace

void AgentSessionPanel::paintEvent(QPaintEvent*) { paintCard(*this); }

AgentSessionPanel::AgentSessionPanel(QWidget* parent)
    : QWidget(parent), allSessions_(new QAction(tr("All sessions"), this)), agents_(new ToggleGroup(Qt::Horizontal, this)),
      reload_(action(this, tr("Refresh"), Variant::Ghost, "retry")), error_(plain(this)), list_(new SessionCommand(this)),
      open_(action(this, tr("Transcript"), Variant::Outline)), resume_(action(this, tr("Resume"), Variant::Default, "play")),
      import_(action(this, tr("Continue"), Variant::Outline)), reveal_(action(this, tr("Reveal"))),
      copy_(new QAction(tr("Copy session ID"), this)) {
    setAccessibleName(tr("Agent sessions"));
    auto* layout = column(this, 11, 8);
    auto* header = row();
    allSessions_->setCheckable(true);
    reload_->setContextMenuPolicy(Qt::ActionsContextMenu);
    reload_->addAction(allSessions_);
    reload_->setToolTip(tr("Refresh sessions · right-click for session scope"));
    agents_->setAccessibleName(tr("Filter by agent"));
    agents_->setSpacing(0);
    agents_->layout()->setContentsMargins(3, 3, 3, 3);
    agents_->setFixedHeight(32);
    reload_->setAccessibleName(tr("Refresh sessions"));
    header->addWidget(heading(this, tr("Agent sessions")), 1);
    header->addWidget(reload_);
    layout->addLayout(header);
    detail::keepColour(*error_, *this, QPalette::WindowText,
                       [](const QWidget& widget) { return colour(widget, Role::Destructive); });
    error_->hide();
    layout->addWidget(error_);
    list_->search().setAccessibleName(tr("Search sessions"));
    list_->search().setPlaceholderText(tr("Search sessions…"));
    list_->search().setClearButtonEnabled(true);
    list_->list().setAccessibleName(tr("Sessions grouped by time"));
    list_->setEmptyText(tr("No matching sessions. Refresh to clear filters."));
    auto* fields = new detail::ToolRow;
    list_->layout()->removeWidget(&list_->search());
    list_->search().setFixedHeight(32);
    fields->addWidget(&list_->search(), 1);
    fields->addWidget(agents_);
    auto* results = static_cast<QVBoxLayout*>(list_->layout());
    results->setContentsMargins(0, 0, 0, 0);
    results->setSpacing(8);
    results->insertLayout(0, fields);
    results->insertWidget(1, new SessionRows(list_));
    layout->addWidget(list_);
    auto* actions = new detail::ToolRow;
    open_->setAccessibleName(tr("View transcript"));
    resume_->setAccessibleName(tr("Resume in terminal"));
    import_->setAccessibleName(tr("Continue in this workspace"));
    reveal_->setAccessibleName(tr("Reveal file"));
    reveal_->setContextMenuPolicy(Qt::ActionsContextMenu);
    reveal_->addAction(copy_);
    reveal_->setToolTip(tr("Reveal file · right-click to copy session ID"));
    connect(copy_, &QAction::triggered, this, [this] {
        QGuiApplication::clipboard()->setText(currentSession().id);
    });
    actions->addWidget(open_);
    actions->addWidget(resume_);
    actions->addWidget(import_);
    actions->addWidget(reveal_);
    layout->addLayout(actions);
    connect(reload_, &Button::clicked, this, &AgentSessionPanel::refreshRequested);
    connect(allSessions_, &QAction::toggled, this, [this](bool all) {
        setScope(all ? Scope::All : Scope::Checkout);
    });
    connect(agents_, &ToggleGroup::valuesChanged, this, [this](const QStringList& values) {
        if (values.isEmpty()) {
            const QSignalBlocker block(agents_);
            agents_->setCheckedValues({"*"});
        }
        rebuild();
        emit filterChanged();
    });
    connect(&list_->search(), &Input::textChanged, this, [this] {
        updateActions();
        emit filterChanged();
    });
    connect(&list_->list(), &QListWidget::currentItemChanged, this, &AgentSessionPanel::updateActions);
    connect(list_, &Command::triggered, this, [this](const QVariant& value) {
        if (!value.isValid()) return;
        const auto session = sessions_.value(value.toInt());
        if (!session.id.isEmpty()) emit transcriptRequested(session.agent, session.id);
    });
    connect(open_, &Button::clicked, this, [this] {
        const auto session = currentSession();
        if (!session.id.isEmpty()) emit transcriptRequested(session.agent, session.id);
    });
    connect(resume_, &Button::clicked, this, [this] {
        const auto session = currentSession();
        if (!session.id.isEmpty() && session.resumable) emit resumeRequested(session.agent, session.id);
    });
    connect(import_, &Button::clicked, this, [this] {
        const auto session = currentSession();
        if (session.importable) emit importRequested(session.agent, session.id);
    });
    connect(reveal_, &Button::clicked, this, [this] {
        const auto session = currentSession();
        if (!session.id.isEmpty()) emit revealRequested(session.agent, session.id);
    });
    rebuild();
}

void AgentSessionPanel::setSessions(QList<Session> sessions) {
    const auto old = currentSession();
    const auto agent = agentFilter();
    const QSignalBlocker block(agents_);
    for (auto* button : agents_->toggles()) {
        agents_->removeToggle(*button);
        button->deleteLater();
    }
    const auto addAgent = [this](const QString& name, const QString& value) {
        auto* button = new Toggle(name, agents_);
        type(button, 12);
        button->setToggleSize(ToggleSize::Sm);
        button->setFixedSize(button->fontMetrics().horizontalAdvance(name) + 18, 26);
        agents_->addToggle(*button, value);
    };
    addAgent(tr("All"), "*");
    QStringList names;
    sessions_.clear();
    QSet<QPair<QString, QString>> seen;
    for (const auto& session : std::as_const(sessions)) {
        const auto key = qMakePair(session.agent, session.id);
        if (session.agent.isEmpty() || session.id.isEmpty() || seen.contains(key)) continue;
        seen.insert(key);
        sessions_ << session;
        if (!names.contains(session.agent)) {
            names << session.agent;
            addAgent(session.agent, ":" + session.agent);
        }
    }
    agents_->setCheckedValues({names.contains(agent) ? ":" + agent : QString("*")});
    rebuild();
    for (int i = 0; i < list_->list().count(); ++i) {
        auto* item = list_->list().item(i);
        if (item->isHidden() || !item->data(Qt::UserRole).isValid()) continue;
        const auto& session = sessions_.at(item->data(Qt::UserRole).toInt());
        if (session.agent == old.agent && session.id == old.id) {
            list_->list().setCurrentItem(item);
            break;
        }
    }
    if (agent != agentFilter()) emit filterChanged();
}

void AgentSessionPanel::setScope(Scope scope) {
    if (scope_ == scope) return;
    scope_ = scope;
    allSessions_->setChecked(scope == Scope::All);
    rebuild();
    emit filterChanged();
}

void AgentSessionPanel::setAgentFilter(const QString& agent) {
    if (agentFilter() == agent) return;
    if (!agent.isEmpty() && std::none_of(sessions_.cbegin(), sessions_.cend(), [&](const Session& s) {
            return s.agent == agent;
        })) return;
    {
        const QSignalBlocker block(agents_);
        agents_->setCheckedValues({agent.isEmpty() ? QString("*") : ":" + agent});
    }
    rebuild();
    emit filterChanged();
}

QString AgentSessionPanel::agentFilter() const { return agents_->checkedValues().value(0).mid(1); }
void AgentSessionPanel::setQuery(const QString& query) { list_->search().setText(query); }
QString AgentSessionPanel::query() const { return list_->search().text(); }

QList<AgentSessionPanel::Session> AgentSessionPanel::visibleSessions() const {
    QList<Session> visible;
    for (int i = 0; i < list_->list().count(); ++i) {
        const auto* item = list_->list().item(i);
        const auto index = item->data(Qt::UserRole);
        if (!item->isHidden() && index.isValid()) visible << sessions_.at(index.toInt());
    }
    return visible;
}

AgentSessionPanel::Session AgentSessionPanel::currentSession() const {
    const auto* item = list_->list().currentItem();
    if (!item || item->isHidden() || !item->data(Qt::UserRole).isValid()) return {};
    return sessions_.value(item->data(Qt::UserRole).toInt());
}

void AgentSessionPanel::setLoading(bool loading) {
    reload_->setEnabled(!loading);
    reload_->setText(loading ? tr("Loading…") : tr("Refresh"));
    list_->setEmptyText(loading ? tr("Loading sessions…") : tr("No matching sessions"));
}

void AgentSessionPanel::setError(const QString& error) {
    error_->setText(error);
    error_->setVisible(!error.isEmpty());
    setAccessibleDescription(error);
}

void AgentSessionPanel::rebuild() {
    const QSignalBlocker block(&list_->list());
    list_->clearItems();
    const auto today = QDate::currentDate();
    const auto agent = agentFilter();
    const QStringList groups{tr("Today"), tr("Yesterday"), tr("Earlier this week"), tr("Older")};
    for (int group = 0; group < groups.size(); ++group) {
        for (int i = 0; i < sessions_.size(); ++i) {
            const auto& session = sessions_.at(i);
            if ((scope_ == Scope::Checkout && !session.inCheckout) ||
                (!agent.isEmpty() && session.agent != agent)) continue;
            const auto date = session.updatedAt.toLocalTime().date();
            const auto age = date.isValid() ? date.daysTo(today) : 7;
            if (group != (age <= 0 ? 0 : age == 1 ? 1 : age <= 6 ? 2 : 3)) continue;
            const auto when = age > 1 && date.isValid() ? tr("%1 days ago").arg(age) : groups.at(group);
            auto& item = list_->addItem(session.title, i, {session.agent, session.directory, session.transcript});
            item.setData(Qt::AccessibleDescriptionRole, session.agent + " · " + when);
            item.setToolTip(Qt::convertFromPlainText(session.title + "\n" + session.directory));
        }
    }
    updateActions();
}

void AgentSessionPanel::updateActions() {
    const auto session = currentSession();
    const bool hasSession = !session.id.isEmpty();
    auto* rows = list_->list().parentWidget();
    rows->setVisible(hasSession);
    rows->updateGeometry();
    open_->setEnabled(hasSession);
    open_->setVisible(hasSession);
    resume_->setVisible(hasSession);
    resume_->setEnabled(hasSession && session.resumable);
    import_->setVisible(hasSession && session.importable);
    reveal_->setVisible(hasSession);
    copy_->setEnabled(hasSession);
}

namespace {

QString money(double cost) {
    return QStringLiteral("$") + QString::number(cost, 'f', cost > 0 && cost < 0.01 ? 4 : 2);
}

bool validCost(double cost) { return std::isfinite(cost) && cost >= 0; }

const UnitSpend& unitsFor(const SpendBucket& bucket, SpendChart::Metric metric) {
    return metric == SpendChart::Metric::TaskAverage ? bucket.tasks : bucket.bots;
}

QString metricName(SpendChart::Metric metric) {
    switch (metric) {
    case SpendChart::Metric::TaskAverage: return SpendChart::tr("Avg / task");
    case SpendChart::Metric::BotAverage: return SpendChart::tr("Avg / bot");
    case SpendChart::Metric::Spend: return SpendChart::tr("Total spend");
    }
    return {};
}

} // namespace

// Spend uses stacked daily columns. Average metrics retain Chart's axes and reference line.
class SpendChart::Plot final : public Chart {
public:
    explicit Plot(SpendChart* owner) : Chart(owner), owner_(owner) {
        setLegendVisible(false);
        setChartType(ChartType::Bar);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Spend by period"));
        new detail::FocusRing(*this);
    }

    QSize sizeHint() const override { return {460, 146}; }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || !area().contains(event->position()) || !count()) {
            Chart::mousePressEvent(event);
            return;
        }
        press_ = indexAt(event->position().x());
        scrubbed_ = false;
        setFocus(Qt::MouseFocusReason);
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (owner_->metric_ == Metric::Spend && count()) {
            const auto& b = owner_->buckets_.at(indexAt(event->position().x()));
            setToolTip(tr("%1 · %2 · %3 calls").arg(b.label, money(b.cost)).arg(b.calls));
        } else Chart::mouseMoveEvent(event);
        if (press_ < 0 || !count() || !(event->buttons() & Qt::LeftButton)) return;
        const int index = indexAt(event->position().x());
        if (index != press_) scrubbed_ = true;
        if (scrubbed_) owner_->selectIndex(index);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || press_ < 0 || !count()) {
            Chart::mouseReleaseEvent(event);
            return;
        }
        const int index = indexAt(event->position().x());
        const bool clear = !scrubbed_ && press_ == index && owner_->selected_ == index;
        press_ = -1;
        event->accept();
        owner_->selectIndex(clear ? -1 : index);
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (!count()) return Chart::keyPressEvent(event);
        const int current = owner_->selected_;
        int next = current;
        switch (event->key()) {
        case Qt::Key_Left: next = current < 0 ? count() - 1 : std::max(0, current - 1); break;
        case Qt::Key_Right: next = std::min(count() - 1, current + 1); break;
        case Qt::Key_Home: next = 0; break;
        case Qt::Key_End: next = count() - 1; break;
        case Qt::Key_Escape: next = -1; break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space: next = current < 0 ? count() - 1 : -1; break;
        default: return Chart::keyPressEvent(event);
        }
        event->accept();
        owner_->selectIndex(next);
    }

    void paintEvent(QPaintEvent* event) override {
        if (owner_->metric_ == Metric::Spend && count()) return paintSpend();
        Chart::paintEvent(event);
        if (!count()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto plot = area();
        const double step = plot.width() / count();
        double high = 0;
        for (int i = 0; i < count(); ++i) {
            const double value = owner_->value(i);
            high = std::max(high, value);
            const double center = plot.left() + step * (i + .5);
            const bool selected = owner_->selected_ == i;
            if (value == 0) {
                painter.fillRect(QRectF(center - step * .35, plot.bottom() - 2, step * .7, 2),
                                 colour(*this, Role::Border));
            }
            if (owner_->buckets_.at(i).current || selected) {
                painter.setPen(QPen(colour(*this, selected ? Role::Foreground : Role::Chart2), 2));
                painter.drawLine(QPointF(center - step * .36, plot.bottom() + 3),
                                 QPointF(center + step * .36, plot.bottom() + 3));
            }
            if (selected) {
                painter.setPen(QPen(colour(*this, Role::Foreground), 1.5));
                painter.drawRoundedRect(QRectF(center - step * .46, plot.top(), step * .92, plot.height()), 3, 3);
            }
        }
        if (high > 0 && owner_->metric_ != Metric::Spend) {
            const double y = plot.bottom() - plot.height() * (owner_->rangeValue() / high);
            painter.setPen(QPen(colour(*this, Role::Foreground), 1, Qt::DashLine));
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
    }

private:
    int count() const { return static_cast<int>(owner_->buckets_.size()); }
    void paintSpend() {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int baseline = height() - 25;
        const int bars = baseline - 25;
        for (int y = baseline - 1; y >= 25; y -= 32) p.fillRect(0, y, width(), 1, colour(*this, Role::Border));
        double peak = .01;
        for (const auto& b : owner_->buckets_) peak = std::max(peak, b.cost);
        const auto step = (width() + 3.) / count();
        const auto column = std::max(1., step - 3);
        const auto bar = std::min(32., std::max(1., .6 * (column - 2)));
        for (int i = 0; i < count(); ++i) {
            const auto& b = owner_->buckets_.at(i);
            const auto x = i * step;
            const auto center = x + column / 2;
            if (i == owner_->selected_) {
                p.setBrush(colour(*this, Role::Secondary));
                p.setPen(colour(*this, Role::Ring));
                p.drawRoundedRect(QRectF(x + .5, .5, column - 1, height() - 1), 6, 6);
            }
            auto font = this->font();
            font.setPixelSize(11);
            font.setWeight(b.current ? QFont::Bold : QFont::Medium);
            p.setFont(font);
            p.setPen(colour(*this, b.current ? Role::Foreground : Role::MutedForeground));
            if (width() > 300) p.drawText(QRectF(x, 4, column, 16), Qt::AlignCenter, money(b.cost));
            p.drawText(QRectF(x, height() - 20, column, 16), Qt::AlignCenter,
                       b.axisLabel.isEmpty() ? b.label : b.axisLabel);
            const auto segment = [&](double top, double bottom, Role role) {
                if (bottom <= top) return;
                const auto radius = std::min(3., (bottom - top) / 2);
                const QRectF box(center - bar / 2, top, bar, bottom - top);
                p.setPen(Qt::NoPen);
                p.setBrush(colour(*this, role));
                p.drawRoundedRect(box, radius, radius);
                p.fillRect(box.adjusted(0, radius, 0, 0), p.brush());
            };
            const double top = baseline - bars * (b.cost / peak);
            const double split = top + bars * (std::min(b.bots.totalCost, b.cost) / peak);
            segment(top, split, Role::Chart1);
            segment(split, baseline, Role::Chart4);
        }
    }
    QRectF area() const {
        if (owner_->metric_ == Metric::Spend) return QRectF(rect()).adjusted(0, 0, 3, 0);
        return QRectF(rect()).adjusted(44, 12, -12, -30);
    }
    int indexAt(double x) const {
        const auto plot = area();
        const auto ratio = std::clamp((x - plot.left()) / plot.width(), 0.0, 1.0);
        return std::min(count() - 1, static_cast<int>(ratio * count()));
    }
    SpendChart* owner_;
    int press_ = -1;
    bool scrubbed_ = false;
};

namespace {
class SwatchLabel final : public QLabel {
public:
    SwatchLabel(QWidget* parent, Role role, int gap) : QLabel(parent), role_(role) {
        setTextFormat(Qt::PlainText);
        setContentsMargins(9 + gap, 0, 0, 0);
        setFixedHeight(17);
        type(this, 12);
    }
protected:
    void paintEvent(QPaintEvent* event) override {
        QLabel::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(colour(*this, role_));
        p.drawRoundedRect(QRect(0, 4, 9, 9), 3, 3);
    }
private:
    Role role_;
};

QString number(qint64 value) { return QLocale(QLocale::English, QLocale::UnitedStates).toString(value); }
} // namespace

SpendChart::SpendChart(QWidget* parent)
    : QWidget(parent), metrics_(new ToggleGroup(Qt::Horizontal, this)), plot_(new Plot(this)),
      period_(heading(this, {})), tasks_(new SwatchLabel(this, Role::Chart4, 8)),
      bots_(new SwatchLabel(this, Role::Chart1, 8)), inspection_(muted(this)),
      clear_(action(this, tr("All days"), Variant::Outline)) {
    setAccessibleName(tr("Spend"));
    auto* layout = column(this, 0, 12);
    metrics_->setAccessibleName(tr("Chart metric"));
    for (auto metric : {Metric::Spend, Metric::TaskAverage, Metric::BotAverage}) {
        auto* toggle = new Toggle(metricName(metric), metrics_);
        toggle->setToggleSize(ToggleSize::Sm);
        metrics_->addToggle(*toggle, QString::number(static_cast<int>(metric)));
    }
    metrics_->setCheckedValues({QStringLiteral("0")});
    auto* showMetrics = new QAction(tr("Show chart metrics"), plot_);
    showMetrics->setCheckable(true);
    plot_->setContextMenuPolicy(Qt::ActionsContextMenu);
    plot_->addAction(showMetrics);
    connect(showMetrics, &QAction::toggled, metrics_, &QWidget::setVisible);
    metrics_->hide();
    layout->addWidget(metrics_, 0, Qt::AlignLeading);
    plot_->setFixedHeight(146);
    layout->addWidget(plot_);
    auto* breakdown = new QVBoxLayout;
    breakdown->setSpacing(4);
    auto* summary = new detail::ToolRow;
    summary->addWidget(period_);
    summary->addStretch();
    summary->addWidget(tasks_);
    summary->addWidget(bots_);
    breakdown->addLayout(summary);
    auto* footer = row();
    inspection_->setMinimumHeight(17);
    footer->addWidget(inspection_, 1);
    footer->addWidget(clear_);
    breakdown->addLayout(footer);
    layout->addLayout(breakdown);
    connect(metrics_, &ToggleGroup::valuesChanged, this, [this](const QStringList& values) {
        if (values.isEmpty()) {
            const QSignalBlocker block(metrics_);
            metrics_->setCheckedValues({QString::number(static_cast<int>(metric_))});
        } else {
            setMetric(static_cast<Metric>(values.first().toInt()));
        }
    });
    connect(clear_, &Button::clicked, this, &SpendChart::clearSelection);
    updatePlot();
}

bool SpendChart::setBuckets(QList<SpendBucket> buckets) {
    if (buckets.size() > std::numeric_limits<int>::max()) return false;
    QSet<QString> keys;
    double spend = 0;
    double tasks = 0;
    double bots = 0;
    for (const auto& bucket : std::as_const(buckets)) {
        const auto validUnits = [](const UnitSpend& stat) {
            return validCost(stat.totalCost) && stat.count >= 0 && stat.calls >= 0;
        };
        if (bucket.key.isEmpty() || keys.contains(bucket.key) || !validCost(bucket.cost) ||
            !validCost(bucket.planCost) || !validUnits(bucket.tasks) || !validUnits(bucket.bots) ||
            bucket.calls < 0 || bucket.tokens < 0 || bucket.cachedTokens < 0) return false;
        keys.insert(bucket.key);
        spend += bucket.cost;
        tasks += bucket.tasks.totalCost;
        bots += bucket.bots.totalCost;
    }
    if (!std::isfinite(spend) || !std::isfinite(tasks) || !std::isfinite(bots)) return false;
    const auto key = selection();
    buckets_ = std::move(buckets);
    selected_ = -1;
    for (int i = 0; i < buckets_.size(); ++i)
        if (buckets_.at(i).key == key) selected_ = i;
    updatePlot();
    if (selection() != key) emit selectionChanged(selection());
    return true;
}

void SpendChart::setMetric(Metric metric) {
    if (metric == metric_ || metricName(metric).isEmpty()) return;
    metric_ = metric;
    {
        const QSignalBlocker block(metrics_);
        metrics_->setCheckedValues({QString::number(static_cast<int>(metric))});
    }
    updatePlot();
    emit metricChanged(metric);
}

void SpendChart::setGranularity(Granularity granularity) {
    if (granularity_ == granularity) return;
    granularity_ = granularity;
    updateInspection();
}

QString SpendChart::selection() const {
    return selected_ < 0 ? QString{} : buckets_.at(selected_).key;
}

void SpendChart::setSelection(const QString& key) {
    if (key.isEmpty()) return clearSelection();
    for (int i = 0; i < buckets_.size(); ++i)
        if (buckets_.at(i).key == key) return selectIndex(i);
}

void SpendChart::clearSelection() { selectIndex(-1); }

void SpendChart::selectIndex(int index) {
    if (index == selected_ || index < -1 || index >= buckets_.size()) return;
    selected_ = index;
    updateInspection();
    plot_->update();
    emit selectionChanged(selection());
}

double SpendChart::value(int index) const {
    if (index < 0 || index >= buckets_.size()) return 0;
    const auto& bucket = buckets_.at(index);
    if (metric_ == Metric::Spend) return bucket.cost;
    const auto& stat = unitsFor(bucket, metric_);
    return stat.count > 0 ? stat.totalCost / stat.count : 0;
}

double SpendChart::rangeValue() const {
    double cost = 0;
    qint64 count = 0;
    for (const auto& bucket : buckets_) {
        if (metric_ == Metric::Spend) cost += bucket.cost;
        else if (const auto& stat = unitsFor(bucket, metric_); stat.count > 0) {
            cost += stat.totalCost;
            count += stat.count;
        }
    }
    return count > 0 ? cost / static_cast<double>(count) : cost;
}

QString SpendChart::inspection() const { return inspection_->text(); }

void SpendChart::updatePlot() {
    QStringList labels;
    ChartSeries series{metricName(metric_) + tr(" (USD)"), {}, Role::Chart1};
    for (int i = 0; i < buckets_.size(); ++i) {
        const auto& bucket = buckets_.at(i);
        labels << (bucket.axisLabel.isEmpty() ? bucket.label : bucket.axisLabel);
        series.values << value(i);
    }
    plot_->setLabels(labels);
    plot_->setSeries({series});
    updateInspection();
}

void SpendChart::updateInspection() {
    const bool hourly = granularity_ == Granularity::Hour;
    const auto unit = metric_ == Metric::TaskAverage ? tr("task") : tr("bot");
    const auto clearLabel = hourly ? tr("All hours") : tr("All days");
    clear_->setText(clearLabel);
    clear_->setAccessibleName(clearLabel);
    clear_->setVisible(selected_ >= 0 && metric_ != Metric::Spend);
    const bool showSpend = metric_ == Metric::Spend && !buckets_.isEmpty();
    for (auto* label : {period_, tasks_, bots_}) label->setVisible(showSpend);
    QStringList fields;
    if (buckets_.isEmpty()) fields << tr("No usage in range");
    else if (showSpend) {
        auto period = (hourly ? tr("Last %1 hours") : tr("Last %1 days")).arg(buckets_.size());
        double total = 0, tasks = 0, bots = 0;
        qint64 calls = 0, tokens = 0, cached = 0;
        for (int i = 0; i < buckets_.size(); ++i) {
            if (selected_ >= 0 && selected_ != i) continue;
            const auto& bucket = buckets_.at(i);
            if (selected_ >= 0) period = bucket.label.isEmpty() ? bucket.key : bucket.label;
            total += bucket.cost;
            tasks += bucket.tasks.totalCost;
            bots += bucket.bots.totalCost;
            calls += bucket.calls;
            tokens += std::min(bucket.tokens, std::numeric_limits<qint64>::max() - tokens);
            cached += std::min(bucket.cachedTokens, std::numeric_limits<qint64>::max() - cached);
        }
        period_->setText(period + " · " + money(total));
        tasks_->setText(tr("Tasks %1").arg(money(tasks)));
        bots_->setText(tr("Bots %1").arg(money(bots)));
        if (calls || total != 0.0 || tokens || cached)
            fields << tr("%1 calls").arg(number(calls)) << tr("%1 tokens").arg(number(tokens))
                   << tr("%1 cached").arg(number(cached));
        else fields << tr("No usage matches these filters.");
    } else if (selected_ < 0) {
        fields << tr("%1 avg %2 / %3").arg(hourly ? tr("Hourly") : tr("Daily"), money(rangeValue()), unit);
    } else {
        const auto& bucket = buckets_.at(selected_);
        fields << (bucket.label.isEmpty() ? bucket.key : bucket.label);
        const auto& stat = unitsFor(bucket, metric_);
        if (stat.count == 0) fields << tr("No active %1s").arg(unit);
        else {
            fields << tr("%1 / %2").arg(money(value(selected_)), unit)
                   << tr("%1 across %2").arg(money(stat.totalCost)).arg(stat.count)
                   << tr("%1 calls").arg(stat.calls);
        }
    }
    inspection_->setText(fields.join(" · "));
    plot_->setAccessibleDescription(inspection() + tr(". Use arrows to inspect, Escape to clear."));
}

UsageCard::UsageCard(QWidget* parent) : QAbstractButton(parent) {
    setAccessibleName(tr("Usage"));
    type(this, 13, QFont::Medium);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);
    new detail::FocusRing(*this);
    connect(this, &QAbstractButton::clicked, this, &UsageCard::openRequested);
    setDays({});
}

void UsageCard::setDays(const QList<SpendBucket>& days) {
    double plan = 0;
    double total = 0;
    for (const auto& day : days) {
        if (!validCost(day.cost) || !validCost(day.planCost)) return;
        plan += day.planCost;
        total += day.cost;
    }
    if (!validCost(total) || !validCost(plan)) return;
    days_ = days;
    total_ = total;
    auto hint = days_.isEmpty() ? tr("View usage by day")
        : tr("Usage: %1 today, %2 in %3 days").arg(money(todayCost()), money(total_)).arg(days_.size());
    if (plan > 0) hint += tr(" · %1 included in subscription").arg(money(plan));
    setToolTip(hint);
    setAccessibleDescription(hint);
    updateGeometry();
    update();
}

void UsageCard::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    setAccessibleName(active ? tr("Usage, current page") : tr("Usage"));
    update();
}

double UsageCard::todayCost() const { return days_.isEmpty() ? 0 : days_.constLast().cost; }

double UsageCard::recentCost() const {
    double cost = 0;
    for (qsizetype i = std::max<qsizetype>(0, days_.size() - 5); i < days_.size(); ++i) cost += days_[i].cost;
    return cost;
}

QSize UsageCard::sizeHint() const {
    return {360, 48};
}

QSize UsageCard::minimumSizeHint() const { return {140, sizeHint().height()}; }

void UsageCard::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) click();
    else QAbstractButton::keyPressEvent(event);
}

void UsageCard::paintEvent(QPaintEvent*) {
    paintCard(*this);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) painter.setOpacity(.5);
    if (isDown() || underMouse() || active_) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour(*this, active_ ? Role::Secondary : Role::Muted));
        painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 6, 6);
    }
    const auto visual = [this](const QRect& r) { return QStyle::visualRect(layoutDirection(), rect(), r); };
    painter.setPen(colour(*this, Role::Foreground));
    const bool compact = width() <= 300;
    const int center = compact ? 23 : height() / 2;
    auto f = font();
    f.setWeight(QFont::Bold);
    f.setPixelSize(20);
    f.setLetterSpacing(QFont::AbsoluteSpacing, -.6);
    painter.setFont(f);
    const auto total = money(total_);
    const int amount = painter.fontMetrics().horizontalAdvance(total) + 2;
    painter.drawText(visual({11, center - 15, amount, 30}), Qt::AlignVCenter | Qt::AlignLeading, total);
    f = font();
    f.setPixelSize(12);
    f.setWeight(QFont::Normal);
    painter.setFont(f);
    painter.drawText(visual({11, center - 10, width() - 42, 20}), Qt::AlignVCenter | Qt::AlignTrailing,
                     tr("Today %1").arg(money(todayCost())));
    werkIcon(isRightToLeft() ? "chevron-left" : "chevron-right").paint(&painter, visual({width() - 25, center - 7, 14, 14}));
    painter.setPen(colour(*this, Role::MutedForeground));
    const int x = compact ? 11 : 17 + amount;
    painter.drawText(visual({x, compact ? 44 : center - 9, width() - x - 11, 18}), Qt::AlignVCenter | Qt::AlignLeading,
                     tr("Last %1 days").arg(days_.size()));
}

namespace {
class FacetSelect final : public Select {
public:
    using Select::Select;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(.5);
        p.setPen(colour(*this, hasFocus() && !detail::quietFocus() ? Role::Ring : Role::Input));
        p.setBrush(colour(*this, underMouse() ? Role::Accent : Role::Background));
        const auto radius = detail::ringTheme(*this).radius() * .8;
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
        p.setPen(colour(*this, Role::Foreground));
        const auto text = QStyle::visualRect(layoutDirection(), rect(), rect().adjusted(8, 0, -30, 0));
        p.drawText(text, Qt::AlignLeading | Qt::AlignVCenter,
                   fontMetrics().elidedText(currentText(), Qt::ElideRight, text.width()));
        p.setPen(colour(*this, Role::MutedForeground));
        werkIcon("chevron-down").paint(&p, QStyle::visualRect(layoutDirection(), rect(), {width() - 22, 9, 14, 14}));
    }
};

class FacetGrid final : public QHBoxLayout {
public:
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return w <= 490 ? 70 : 32; }
    QSize minimumSize() const override { return {0, 32}; }
    QSize maximumSize() const override { return {QWIDGETSIZE_MAX, 70}; }
    QSize sizeHint() const override { return {610, 32}; }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        const int columns = rect.width() <= 490 ? 2 : 4;
        for (int i = 0; i < count(); ++i) {
            const int x = (rect.width() + 6) * (i % columns) / columns;
            const int right = (rect.width() + 6) * (i % columns + 1) / columns;
            itemAt(i)->setGeometry({rect.x() + x, rect.y() + 38 * (i / columns), right - x - 6, 32});
        }
    }
};
} // namespace

UsageFilters::UsageFilters(QWidget* parent) : QWidget(parent), reset_(action(this, tr("Clear filters"))) {
    setAccessibleName(tr("Usage filters"));
    auto* layout = column(this);
    auto* grid = new FacetGrid;
    layout->addLayout(grid);
    const QStringList prompts{tr("All workspaces"), tr("All bots"), tr("All models"), tr("All kinds")};
    const QStringList labels{tr("Filter by workspace"), tr("Filter by bot"),
                             tr("Filter by model"), tr("Filter by call kind")};
    for (int i = 0; i < prompts.size(); ++i) {
        auto* field = new FacetSelect(this);
        field->setAccessibleName(labels.at(i));
        field->addItem(prompts.at(i), QString{});
        field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        field->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        field->setMinimumContentsLength(1);
        type(field, 12, QFont::Medium);
        fields_ << field;
        grid->addWidget(field);
        connect(field, &Select::currentIndexChanged, this, [this] {
            reset_->setEnabled(hasFilters());
            emit filtersChanged();
        });
    }
    reset_->setEnabled(false);
    reset_->setAccessibleName(tr("Reset usage filters"));
    layout->addWidget(reset_, 0, Qt::AlignLeading);
    connect(reset_, &Button::clicked, this, &UsageFilters::reset);
}

void UsageFilters::setOptions(Facet facet, const QList<Option>& options) {
    auto* field = fields_.value(static_cast<int>(facet));
    if (!field) return;
    const auto selected = filter(facet);
    const QSignalBlocker block(field);
    const auto prompt = field->itemText(0);
    field->clear();
    field->addItem(prompt, QString{});
    QSet<QString> seen;
    for (const auto& option : options) {
        if (option.id.isEmpty() || seen.contains(option.id)) continue;
        seen.insert(option.id);
        auto label = option.label.isEmpty() ? option.id : option.label;
        if (validCost(option.cost)) label += " · " + money(option.cost);
        field->addItem(label, option.id);
    }
    // Keep a selected value even if a narrower range has no usage for it.
    if (!selected.isEmpty() && !seen.contains(selected)) field->addItem(selected, selected);
    field->setCurrentIndex(field->findData(selected));
}

void UsageFilters::setFilter(Facet facet, const QString& id) {
    auto* field = fields_.value(static_cast<int>(facet));
    if (!field || filter(facet) == id) return;
    if (field->findData(id) < 0) field->addItem(id, id);
    field->setCurrentIndex(field->findData(id));
}

QString UsageFilters::filter(Facet facet) const {
    auto* field = fields_.value(static_cast<int>(facet));
    return field ? field->currentData().toString() : QString{};
}

bool UsageFilters::hasFilters() const {
    return std::any_of(fields_.cbegin(), fields_.cend(), [](const Select* field) {
        return !field->currentData().toString().isEmpty();
    });
}

bool UsageFilters::matches(const QString& workspace, const QString& bot,
                           const QString& model, const QString& kind) const {
    const auto match = [this](Facet facet, const QString& id) {
        const auto selected = filter(facet);
        return selected.isEmpty() || selected == id;
    };
    return match(Facet::Workspace, workspace) && match(Facet::Bot, bot) &&
           match(Facet::Model, model) && match(Facet::Kind, kind);
}

void UsageFilters::reset() {
    if (!hasFilters()) return;
    for (auto* field : std::as_const(fields_)) {
        const QSignalBlocker block(field);
        field->setCurrentIndex(0);
    }
    reset_->setEnabled(false);
    emit filtersChanged();
}

namespace {
class ContextTrack final : public Progress {
public:
    explicit ContextTrack(ContextBreakdown* owner) : Progress(owner), owner_(owner) {
        setAccessibleName(tr("Context tokens"));
        setFixedHeight(10);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath mask;
        mask.addRoundedRect(QRectF(rect()), 5, 5);
        p.setClipPath(mask);
        p.fillRect(rect(), colour(*this, Role::Muted));
        double x = 0;
        for (const auto& slice : owner_->slices()) {
            const double w = width() * (double(slice.tokens) / std::max(maximum(), 1));
            p.fillRect(QRectF(x, 0, w, height()), colour(*this, slice.colour));
            x += w;
            p.fillRect(QRectF(x - 1, 0, 1, height()), colour(*this, Role::Card));
        }
    }
private:
    ContextBreakdown* owner_;
};

class ContextKey final : public Button {
public:
    ContextKey(const ContextBreakdown::Slice& slice, QWidget* parent) : Button({}, parent) {
        setButtonSize(ButtonSize::Xs);
        setVariant(Variant::Ghost);
        setCheckable(true);
        setAutoExclusive(true);
        auto* layout = row(this);
        layout->setContentsMargins(9, 0, 9, 0);
        layout->setSpacing(6);
        auto* label = new SwatchLabel(this, slice.colour, 6);
        label->setText(slice.label);
        auto* count = muted(this, number(slice.tokens));
        count->setWordWrap(false);
        for (auto* child : {static_cast<QLabel*>(label), count}) {
            child->setAttribute(Qt::WA_TransparentForMouseEvents);
            layout->addWidget(child);
        }
        setAccessibleName(slice.label);
        connect(this, &Button::toggled, this, [this](bool checked) {
            setVariant(checked ? Variant::Secondary : Variant::Ghost);
        });
    }
    QSize sizeHint() const override { return {std::max(150, layout()->sizeHint().width()), 24}; }
};
} // namespace

ContextBreakdown::ContextBreakdown(QWidget* parent)
    : QFrame(parent), usage_(new ContextUsage(this)), track_(new ContextTrack(this)), free_(muted(this)),
      rows_(new detail::ToolRow), newChat_(action(this, tr("New chat"), Variant::Outline)) {
    setAccessibleName(tr("Context usage"));
    usage_->hide();
    auto* layout = column(this, 0, 8);
    layout->setContentsMargins(0, 13, 0, 0);
    auto* header = new detail::ToolRow;
    auto* details = action(this, tr("Details"));
    details->setAccessibleName(tr("Context details"));
    free_->setWordWrap(false);
    auto* title = heading(this, tr("Context"));
    type(title, 12, QFont::Medium);
    header->addWidget(title);
    header->addWidget(free_);
    header->addStretch();
    header->addWidget(details);
    header->addWidget(newChat_);
    layout->addLayout(header);
    layout->addWidget(track_);
    layout->addLayout(rows_);
    connect(details, &Button::clicked, this, &ContextBreakdown::detailsRequested);
    connect(newChat_, &Button::clicked, this, &ContextBreakdown::newChatRequested);
    setUsage(0, 0, 0, 0);
}

void ContextBreakdown::setUsage(int input, int output, int reasoning, int limit, QList<Slice> slices) {
    // ContextUsage adds three ints. Saturate the sum rather than overflowing on bad input.
    input = std::max(0, input);
    output = std::clamp(output, 0, std::numeric_limits<int>::max() - input);
    reasoning = std::clamp(reasoning, 0, std::numeric_limits<int>::max() - input - output);
    limit_ = std::max(0, limit);
    usage_->setUsage(input, output, reasoning, std::max(1, limit_));
    track_->setVisible(limit_ > 0);
    track_->setRange(0, std::max(1, limit_));
    track_->setValue(std::min(usedTokens(), limit_));
    track_->update();
    const auto free = limit_ ? tr("%1 free").arg(ContextUsage::formatTokens(freeTokens()))
                             : tr("Context limit unknown");
    free_->setText(limit_ ? tr("%1% used").arg(percent()) : free);
    setAccessibleDescription(tr("%1 tokens used · %2").arg(usedTokens()).arg(free));
    track_->setAccessibleDescription(accessibleDescription());
    clearRows(*rows_);
    slices_.clear();
    if (usedTokens()) {
        for (const auto& slice : std::as_const(slices))
            if (slice.tokens > 0) slices_ << slice;
        if (slices_.isEmpty())
            slices_ << Slice{tr("Conversation"), usedTokens(), tr("Messages, tool calls and results"), Role::Chart1};
    }
    for (int i = 0; i < slices_.size(); ++i) {
        const auto& slice = slices_.at(i);
        const double share = 100.0 * slice.tokens / usedTokens();
        const auto percentText = share < 1 ? tr("<1%") : QString::number(std::round(share), 'f', 0) + '%';
        const auto size = ContextUsage::formatTokens(slice.tokens) + " · " + percentText;
        auto* link = new ContextKey(slice, this);
        rows_->addWidget(link);
        link->setToolTip(Qt::convertFromPlainText(slice.hint));
        link->setAccessibleDescription(size + " · " + slice.hint);
        connect(link, &Button::clicked, this, [this, i] { emit sliceActivated(i); });
    }
    const auto severity = level();
    free_->setToolTip(severity == Level::Critical
        ? tr("Context nearly full. Start a new chat to keep earlier details from being lost.")
        : severity == Level::Warning ? tr("The agent may lose track of earlier details as the context fills up.") : free);
    newChat_->setVisible(newChatEnabled_ && severity != Level::Normal);
}

int ContextBreakdown::usedTokens() const { return usage_->usedTokens(); }
int ContextBreakdown::freeTokens() const { return std::max(0, limit_ - usedTokens()); }
int ContextBreakdown::percent() const {
    if (limit_ <= 0) return 0;
    return usedTokens() >= limit_ ? 100 : usage_->percent();
}

ContextBreakdown::Level ContextBreakdown::level() const {
    if (!limit_) return Level::Normal;
    const double ratio = static_cast<double>(usedTokens()) / limit_;
    return ratio >= .9 ? Level::Critical : ratio >= .7 ? Level::Warning : Level::Normal;
}

void ContextBreakdown::setNewChatEnabled(bool enabled) {
    newChatEnabled_ = enabled;
    newChat_->setVisible(enabled && level() != Level::Normal);
}

void ContextBreakdown::paintEvent(QPaintEvent*) {
    QPainter(this).fillRect(0, 0, width(), 1, colour(*this, Role::Border));
}

ActivityLine::ActivityLine(QWidget* parent)
    : QWidget(parent), line_(new TraceLine({}, this)), tooltip_(new Tooltip({}, this)) {
    auto* trace = new Trace(this);
    action_ = &trace->addButton(*line_);
    row(this)->addWidget(trace);
    trace->content().setAlignment(action_, Qt::Alignment{});
    action_->layout()->setContentsMargins(9, 0, 9, 0);
    action_->setFixedHeight(29);
    line_->setSpread(true);
    line_->layout()->setSpacing(6);
    type(&line_->titleLabel(), 12);
    auto* art = new TraceArt(line_->icon(), "loader");
    connect(this, &ActivityLine::waitingChanged, this, [art](bool waiting) {
        art->setIcon(waiting ? "play" : "loader");
    });
    tooltip_->attach(*action_, Side::Right);
    connect(action_, &QAbstractButton::clicked, this, &ActivityLine::activated);
    line_->setGlyph(TraceGlyph::Circle);
    line_->setStatus(TraceStatus::Running);
}

void ActivityLine::setActivity(const QString& text, const QString& title, const QStringList& lines,
                               const QString& note) {
    line_->setTitle(text);
    line_->titleLabel().setCustomColor(colour(*this, Role::Foreground));
    setAccessibleName(text);
    QStringList description{title};
    description += lines;
    if (!note.isEmpty()) description << note;
    details_ = description.join('\n');
    tooltip_->setText(details_);
    setAccessibleDescription(details_);
    action_->setAccessibleName((waiting_ ? tr("Waiting: ") : tr("Running: ")) + text);
}

QString ActivityLine::text() const { return line_->title(); }

void ActivityLine::setWaiting(bool waiting) {
    if (waiting_ == waiting) return;
    waiting_ = waiting;
    line_->setGlyph(waiting ? TraceGlyph::Clock : TraceGlyph::Circle);
    line_->setStatus(waiting ? TraceStatus::Pending : TraceStatus::Running);
    line_->titleLabel().setCustomColor(colour(*this, Role::Foreground));
    action_->setAccessibleName((waiting ? tr("Waiting: ") : tr("Running: ")) + text());
    emit waitingChanged(waiting);
}

namespace {

QString bytesText(qint64 bytes) {
    if (bytes < 1024) return QString::number(bytes) + " B";
    const auto kb = static_cast<double>(bytes) / 1024;
    if (kb < 1024) return QString::number(kb, 'f', 0) + " KB";
    if (kb < 1024 * 1024) return QString::number(kb / 1024, 'f', 1) + " MB";
    return QString::number(kb / (1024 * 1024), 'f', 2) + " GB";
}

class SyncTrack final : public Progress {
public:
    using Progress::Progress;

protected:
    void paintEvent(QPaintEvent* event) override {
        Progress::paintEvent(event);
        if (maximum() != minimum()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(detail::ringAlpha(colour(*this, Role::Foreground), .45));
        const auto track = QStyle::visualRect(layoutDirection(), rect(), QRect(0, 0, width() / 3, height()));
        painter.drawRoundedRect(track, 2, 2);
    }
};

} // namespace

SyncProgressBar::SyncProgressBar(QWidget* parent)
    : QWidget(parent), label_(plain(this)), metric_(muted(this)),
      bar_(new SyncTrack(this)), footnote_(plain(this)) {
    setAccessibleName(tr("Account sync"));
    auto* layout = column(this, 0, 12);
    type(label_, 13, QFont::Bold);
    label_->setMinimumHeight(19);
    metric_->setWordWrap(false);
    bar_->setFixedHeight(8);
    auto* header = row();
    header->addWidget(label_, 1);
    header->addWidget(metric_);
    layout->addLayout(header);
    layout->addWidget(bar_);
    detail::keepColour(*footnote_, *this, QPalette::WindowText,
                       [](const QWidget& widget) { return colour(widget, Role::MutedForeground); });
    layout->addWidget(footnote_);
    setProgress({});
}

int SyncProgressBar::percent() const {
    if (progress_.total <= 0) return progress_.metadata ? 95 : -1;
    if (progress_.done >= progress_.total) return 100;
    return qRound(100.0 * static_cast<double>(progress_.done) / static_cast<double>(progress_.total));
}

QString SyncProgressBar::metricText() const { return metric_->text(); }

void SyncProgressBar::setProgress(Snapshot progress) {
    const auto old = percent();
    progress.done = std::max<qint64>(0, progress.done);
    progress.bytesDone = std::max<qint64>(0, progress.bytesDone);
    progress_ = std::move(progress);
    const auto pct = percent();
    label_->setText(progress_.label);
    auto metric = progress_.bytesTotal > 0
        ? bytesText(progress_.bytesDone) + " / " + bytesText(progress_.bytesTotal)
        : pct < 0 ? QString{} : QString::number(pct) + '%';
    if (compact_ && progress_.total > 0 && progress_.bytesTotal > 0)
        metric = tr("%1 / %2 · %3 / %4 KiB").arg(progress_.done).arg(progress_.total)
                     .arg(progress_.bytesDone / 1024).arg(progress_.bytesTotal / 1024);
    metric_->setText(metric);
    metric_->setVisible(!metric.isEmpty());
    bar_->setAccessibleName(progress_.label.isEmpty() ? tr("Sync progress") : progress_.label);
    bar_->setAccessibleDescription(pct < 0 ? tr("In progress") : metric);
    bar_->setRange(0, pct < 0 ? 0 : 100);
    bar_->setValue(std::max(0, pct));
    const auto skipped = progress_.alreadySynced;
    footnote_->setText(skipped == 1 ? tr("Skipped 1 already-synced thread.")
                                   : tr("Skipped %1 already-synced threads.").arg(locale().toString(skipped)));
    footnote_->setVisible(!compact_ && skipped > 0);
    setAccessibleDescription(progress_.label + " " + metric);
    if (old != pct) emit percentChanged(pct);
}

void SyncProgressBar::setCompact(bool compact) {
    compact_ = compact;
    setProgress(progress_);
}

} // namespace shadcn
