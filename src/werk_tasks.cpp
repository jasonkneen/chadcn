// SPDX-License-Identifier: MIT
// Adapted from Werk's desktop renderer: board, todos, thread schedules,
// workspace-groups/task-drawer, onboarding and components/unsaved-changes.
#include <shadcn/werk_icons.hpp>
#include <shadcn/werk_tasks.hpp>

#include "accessibility.hpp"
#include "focus_ring.hpp"
#include "kept_colour.hpp"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTextDocument>
#include <QUuid>
#include <algorithm>
#include <initializer_list>
#include <utility>

namespace shadcn {
namespace {
void type(QWidget* widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget->font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    widget->setFont(font);
}

template<class Label = QLabel>
Label* label(QWidget* parent, const QString& text = {}, Role role = Role::MutedForeground) {
    auto* result = new Label(parent);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setText(text);
    type(result, 12);
    detail::keepColour(*result, *parent, QPalette::WindowText, [role](const QWidget& owner) {
        return detail::ringColor(detail::ringTheme(owner), role);
    });
    return result;
}

Button* button(QWidget* parent, const QString& text, Variant variant = Variant::Default) {
    auto* result = new Button(text, parent);
    result->setVariant(variant);
    result->setButtonSize(ButtonSize::Sm);
    result->setAutoDefault(false);
    return result;
}

Button* closeButton(QWidget* parent, const QString& name) {
    auto* result = button(parent, {}, Variant::Ghost);
    result->setButtonSize(ButtonSize::IconXs);
    result->setIcon(werkIcon("x"));
    result->setAccessibleName(name);
    result->setToolTip(name);
    return result;
}

class TaskIcon final : public QWidget {
  public:
    TaskIcon(QIcon icon, QWidget* parent, Role role = Role::Foreground)
        : QWidget(parent), icon_(std::move(icon)), role_(role) {
        setFixedSize(14, 14);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(detail::ringColor(detail::ringTheme(*this), role_));
        icon_.paint(&painter, rect());
    }
  private:
    QIcon icon_;
    Role role_;
};

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QString statusName(WerkTask::Status status) {
    using enum WerkTask::Status;
    switch (status) {
    case InStage: return TaskCard::tr("In stage");
    case Working: return TaskCard::tr("Working");
    case Waiting: return TaskCard::tr("Waiting for you");
    case SentBack: return TaskCard::tr("Sent back");
    case Done: return TaskCard::tr("Done");
    }
    return {};
}

// Qt's stylesheet draws dashed sides and solid corner arcs separately. Stroke
// one inset path so the dashes follow the curve without overlapping its ends.
class DropHint final : public QLabel {
  public:
    using QLabel::QLabel;
    void paintEvent(QPaintEvent* event) override {
        QLabel::paintEvent(event);
        const auto& theme = detail::ringTheme(*this);
        const auto radius = theme.radius();
        auto stroke = detail::ringColor(theme, Role::Foreground);
        stroke.setAlphaF(theme.mode() == ColorMode::Dark ? .16f : .10f);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(stroke, 1, Qt::DashLine, Qt::FlatCap, Qt::RoundJoin));
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    }
};

class Lane final : public QWidget {
  public:
    using QWidget::QWidget;
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        auto fill = detail::ringColor(theme, Role::Muted);
        fill.setAlphaF(.7f);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(detail::ringColor(theme, Role::Border));
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), theme.radius(), theme.radius());
    }
};

// A scroll area ordinarily caches the initial (often empty) board size. Report
// the actual height of the lanes after wrapping or adding/removing cards.
class StageArea final : public ScrollArea {
  public:
    using ScrollArea::ScrollArea;
    QSize sizeHint() const override {
        if (!widget()) return ScrollArea::sizeHint();
        auto size = widget()->sizeHint();
        if (widget()->hasHeightForWidth())
            size.setHeight(std::max(size.height(), widget()->heightForWidth(viewport()->width())));
        return size;
    }
};

constexpr auto taskFormat = "application/x-shadcn-werk-task";

// A drag is a move within one board, never an import of arbitrary text. Keep
// the origin as well as the id in case a snapshot changes during QDrag::exec.
class TaskMimeData final : public QMimeData {
  public:
    explicit TaskMimeData(const TaskCard& card) : origin(&card) {
        setData(taskFormat, card.task().id.toUtf8());
    }
    QPointer<const TaskCard> origin;
};
} // namespace

TaskCard::TaskCard(QWidget* parent) : TaskCard(WerkTask{}, parent) {}

TaskCard::TaskCard(const WerkTask& task, QWidget* parent)
    : Card(parent), title_(label(this, {}, Role::CardForeground)), key_(label(this)), status_(label(this)),
      details_(label(this)), checks_(label(this)), checklist_(new QWidget(this)),
      remove_(closeButton(this, tr("Remove from board"))), back_(button(this, tr("Back"), Variant::Ghost)),
      next_(button(this, {}, Variant::Outline)) {
    setFocusPolicy(Qt::StrongFocus);
    detail::setAccess(*this, detail::Access::Group);
    setCursor(Qt::OpenHandCursor);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    new detail::FocusRing(*this);
    layout()->setContentsMargins(0, 11, 0, 11);
    content().setContentsMargins(11, 0, 11, 0);
    content().setSpacing(7);
    setProperty("inspectPart", "card");
    title_->setProperty("inspectPart", "title");
    key_->setProperty("inspectPart", "key");
    status_->setProperty("inspectPart", "status");
    checklist_->setProperty("inspectPart", "checklist");
    checks_->setProperty("inspectPart", "count");
    type(title_, 13, QFont::Medium);
    title_->setMinimumHeight(18);
    auto wrap = title_->sizePolicy();
    wrap.setHorizontalPolicy(QSizePolicy::Ignored);
    wrap.setHeightForWidth(true);
    title_->setSizePolicy(wrap);
    for (auto* meta : {key_, status_, details_, checks_}) {
        type(meta, 11);
        meta->setMinimumHeight(15);
    }
    key_->setWordWrap(false);
    key_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    status_->setWordWrap(false);
    status_->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
    auto* header = new QHBoxLayout;
    header->setSpacing(4);
    header->addWidget(key_, 1);
    header->addWidget(status_);
    header->addWidget(remove_);
    content().addLayout(header);
    content().addWidget(title_);
    auto* count = new QHBoxLayout(checklist_);
    count->setContentsMargins(0, 0, 0, 0);
    count->setSpacing(3);
    auto* icon = new TaskIcon(werkIcon("list-todo"), checklist_, Role::MutedForeground);
    icon->setProperty("inspectPart", "icon");
    count->addWidget(icon);
    count->addWidget(checks_);
    auto* meta = new QHBoxLayout;
    meta->setSpacing(4);
    meta->addWidget(details_, 1);
    meta->addWidget(checklist_, 0, Qt::AlignTrailing);
    content().addLayout(meta);
    auto* actions = new QHBoxLayout;
    back_->setButtonSize(ButtonSize::Xs);
    next_->setButtonSize(ButtonSize::Xs);
    next_->setObjectName(QStringLiteral("werkTaskAdvance"));
    actions->addWidget(back_);
    actions->addWidget(next_, 0, Qt::AlignTrailing);
    content().addLayout(actions);
    for (auto* text : {title_, key_, status_, details_}) text->setAttribute(Qt::WA_TransparentForMouseEvents);
    checklist_->setAttribute(Qt::WA_TransparentForMouseEvents);
    connect(remove_, &Button::clicked, this, [this] { emit removeRequested(task_.id); });
    connect(back_, &Button::clicked, this, [this] { emit moveRequested(task_.id, -1, 0); });
    connect(next_, &Button::clicked, this, [this] {
        const bool done = task_.status == WerkTask::Status::Done;
        if (hasNext_ && !done) {
            emit moveRequested(task_.id, 1, 0);
        } else {
            if (!board_) {
                task_.status = done ? WerkTask::Status::InStage : WerkTask::Status::Done;
                present(task_, false, false);
            }
            emit completionRequested(task_.id, !done);
        }
    });
    setTask(task);
}

void TaskCard::setTask(const WerkTask& task) {
    if (!board_) present(task, false, false);
    else if (task.id == task_.id) board_->updateTask(task);
}

void TaskCard::present(const WerkTask& task, bool previous, bool next) {
    task_ = task;
    hasNext_ = next;
    title_->setText(task.title);
    setAccessibleName(task.title);
    using enum WerkTask::Status;
    const auto fields = board_ ? board_->cardFields() : KanbanBoard::CardFields{};
    content().setSpacing(fields.cardGap);
    key_->setVisible(fields.key);
    status_->setVisible(fields.status);
    key_->setText(task.key.isEmpty() ? task.id : task.key);
    status_->setText(task.status == InStage ? tr("Open") : task.status == Waiting ? tr("Waiting") : statusName(task.status));
    auto font = title_->font();
    if (title_->property("cardTitleSize").toInt() != fields.titleSize) {
        title_->setProperty("cardTitleSize", fields.titleSize);
        font.setPixelSize(fields.titleSize);
    }
    font.setStrikeOut(task.status == Done);
    title_->setFont(font);
    detail::keepColour(*title_, *this, QPalette::WindowText, [done = task.status == Done](const QWidget& owner) {
        return detail::ringColor(detail::ringTheme(owner), done ? Role::MutedForeground : Role::CardForeground);
    });
    QStringList parts;
    // Preserve the single wrapping label and its separators. Offsets are
    // UTF-16 positions in the rendered text, never task identifiers.
    QVariantList ranges;
    qsizetype offset = 0;
    auto append = [&](QString part, const QString& value) {
        if (value.isEmpty()) return;
        if (!parts.isEmpty()) offset += 3;
        ranges << QVariantMap{{"part", part}, {"start", offset}, {"end", offset + value.size()}};
        offset += value.size();
        parts << value;
    };
    if (fields.source && task.source != QStringLiteral("Local")) append("source", task.source);
    if (fields.assignee) append("assignee", task.assignee);
    if (fields.date && task.plannedFor.isValid()) append("date", locale().toString(task.plannedFor, QStringLiteral("MMM d")));
    details_->setProperty("inspectRanges", ranges);
    const auto count = std::ranges::count(task.checklist, true, &WerkTask::Step::done);
    checks_->setText(tr("%1/%2").arg(count).arg(task.checklist.size()));
    checklist_->setVisible(fields.checklist && !task.checklist.isEmpty());
    details_->setText(parts.join(QStringLiteral(" · ")));
    details_->setVisible(!parts.isEmpty());
    remove_->setVisible(!board_);
    back_->setVisible(!board_ && previous);
    back_->setEnabled(previous);
    next_->setVisible(!board_);
    next_->setText(task.status == Done ? tr("Reopen") : !next ? tr("Complete")
                   : task.status == Waiting ? tr("Approve") : tr("Next"));
    next_->setVariant(task.status == Waiting ? Variant::Default : Variant::Outline);
    if (!task.checklist.isEmpty()) parts << tr("%1 steps").arg(checks_->text());
    setAccessibleDescription(tr("%1. %2. %3. Enter to open. Arrow keys to browse. Ctrl+arrows to move.")
                                 .arg(key_->text(), status_->text(), parts.join(QStringLiteral(" · "))));
}

void TaskCard::paintEvent(QPaintEvent*) {
    const auto& theme = detail::ringTheme(*this);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(detail::ringColor(theme, underMouse() ? Role::Ring : Role::Border));
    painter.setBrush(detail::ringColor(theme, Role::Card));
    const auto radius = std::max(0., double(theme.radius()) - 2.);
    painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
}

void TaskCard::contextMenuEvent(QContextMenuEvent* event) {
    if (!board_) return Card::contextMenuEvent(event);
    auto* menu = new QMenu(this);
    if (back_->isEnabled()) menu->addAction(back_->text(), back_, &Button::click);
    menu->addAction(next_->text(), next_, &Button::click);
    menu->addSeparator();
    menu->addAction(werkIcon("x"), remove_->accessibleName(), remove_, &Button::click);
    connect(menu, &QMenu::aboutToHide, menu, &QMenu::deleteLater);
    menu->popup(event->globalPos());
}

void TaskCard::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    const bool move = event->modifiers() == Qt::ControlModifier;
    if (event->modifiers() == Qt::NoModifier || move) {
        int dx = int(key == Qt::Key_Right) - int(key == Qt::Key_Left);
        if (isRightToLeft()) dx = -dx;
        const int dy = int(key == Qt::Key_Down) - int(key == Qt::Key_Up);
        if (dx || dy) {
            if (move) emit moveRequested(task_.id, dx, dy);
            else if (board_) board_->navigate(this, dx, dy, false);
            event->accept();
            return;
        }
        if (!move && (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space)) {
            event->accept();
            if (!event->isAutoRepeat()) emit activated(task_.id);
            return;
        }
    }
    Card::keyPressEvent(event);
}

QMimeData* TaskCard::createDragData() const { return new TaskMimeData(*this); }

void TaskCard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return Card::mousePressEvent(event);
    pressed_ = true;
    pressPosition_ = event->position().toPoint();
    setFocus(Qt::MouseFocusReason);
    event->accept();
}

void TaskCard::mouseMoveEvent(QMouseEvent* event) {
    if (!board_ || !pressed_ || !(event->buttons() & Qt::LeftButton)
        || (event->position().toPoint() - pressPosition_).manhattanLength() < QApplication::startDragDistance())
        return Card::mouseMoveEvent(event);
    pressed_ = false;
    auto* drag = new QDrag(this);
    drag->setMimeData(createDragData());
    drag->setPixmap(grab());
    drag->setHotSpot(pressPosition_);
    drag->exec(Qt::MoveAction);
}

void TaskCard::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !std::exchange(pressed_, false))
        return Card::mouseReleaseEvent(event);
    event->accept();
    if (rect().contains(event->position().toPoint())) emit activated(task_.id);
}

KanbanBoard::KanbanBoard(QWidget* parent)
    : QWidget(parent), scroll_(new StageArea(this)), entry_(new QWidget(this)),
      newTask_(new Input(entry_)), marker_(new QWidget(scroll_->viewport())) {
    setAccessibleName(tr("Task board"));
    setAcceptDrops(true);
    scroll_->setAccessibleName(tr("Stages"));
    scroll_->viewport()->setAutoFillBackground(false);
    scroll_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    marker_->setAttribute(Qt::WA_TransparentForMouseEvents);
    marker_->setAutoFillBackground(true);
    detail::keepColour(*marker_, *this, QPalette::Window, [](const QWidget& owner) {
        return detail::ringColor(detail::ringTheme(owner), Role::Primary);
    });
    marker_->hide();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    auto* header = new QHBoxLayout(entry_);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    newTask_->setAccessibleName(tr("New task title"));
    newTask_->setPlaceholderText(tr("What needs doing?"));
    auto* add = button(entry_, tr("New task"));
    auto* cancel = closeButton(entry_, tr("Cancel"));
    add->setEnabled(false);
    header->addWidget(newTask_, 1);
    header->addWidget(add);
    header->addWidget(cancel);
    root->addWidget(entry_);
    entry_->hide();
    connect(cancel, &Button::clicked, entry_, &QWidget::hide);
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), entry_);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, entry_, &QWidget::hide);
    root->addWidget(scroll_, 1);
    root->addWidget(label(this, tr("Open a card to edit. Drag or use Ctrl+← → to move between stages and Ctrl+↑ ↓ to reorder.")));
    connect(newTask_, &Input::textChanged, this, [add](const QString& text) {
        add->setEnabled(!text.trimmed().isEmpty());
    });
    connect(newTask_, &Input::returnPressed, add, &Button::click);
    connect(add, &Button::clicked, this, [this] {
        const QString text = newTask_->text().trimmed();
        const auto& stage = columns_.at(entryColumn_).stage;
        WerkTask task{newId(), text.section('\n', 0, 0).simplified(), stage.id};
        task.status = stage.completes ? WerkTask::Status::Done : stage.gate ? WerkTask::Status::Waiting : WerkTask::Status::InStage;
        task.key = tr("TASK-%1").arg(task.id.left(4).toUpper());
        if (task.title.size() > 100) task.title = task.title.left(99).trimmed() + QStringLiteral("…");
        if (task.title != text) task.notes = text;
        if (addTask(task)) {
            newTask_->clear();
            entry_->hide();
            entryColumn_ = 0;
        }
    });
    setStages({{"prepare", tr("Prepare")}, {"build", tr("Build")},
               {"proof", tr("Proof"), true}, {"prepare-pr", tr("Prepare PR")}});
}

QList<WerkStage> KanbanBoard::stages() const {
    QList<WerkStage> result;
    for (const auto& column : columns_) result << column.stage;
    return result;
}

QList<WerkTask> KanbanBoard::tasks() const {
    QList<WerkTask> result;
    for (const auto& column : columns_)
        for (const auto* item : column.cards) result << item->task_;
    return result;
}

int KanbanBoard::stageIndex(const QString& id) const {
    for (int i = 0; i < columns_.size(); ++i)
        if (columns_[i].stage.id == id) return i;
    return -1;
}

TaskCard* KanbanBoard::card(const QString& id) const {
    for (const auto& column : columns_)
        for (auto* item : column.cards)
            if (item->task_.id == id) return item;
    return nullptr;
}

bool KanbanBoard::setStages(const QList<WerkStage>& stages) {
    if (stages.isEmpty()) return false;
    QSet<QString> ids;
    for (const auto& stage : stages) {
        if (stage.id.trimmed().isEmpty() || ids.contains(stage.id) || stage.name.trimmed().isEmpty()
            || (stage.gate && stage.completes)) return false;
        ids.insert(stage.id);
    }
    if (stages == this->stages()) return true;
    const auto previous = tasks();
    if (auto* old = scroll_->takeWidget()) {
        old->hide();
        old->deleteLater();
    }
    columns_.clear();
    entryColumn_ = 0;
    auto* board = new QWidget;
    auto* row = new QBoxLayout(QBoxLayout::LeftToRight, board);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    for (const auto& stage : stages) {
        auto* panel = new Lane(board);
        panel->setAccessibleName(stage.name);
        panel->setProperty("inspectPart", "lane:" + stage.id);
        panel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto* lane = new QVBoxLayout(panel);
        lane->setContentsMargins(9, 9, 9, 9);
        lane->setSpacing(8);
        auto* header = new QHBoxLayout;
        header->setSpacing(5);
        const auto icon = stage.completes ? werkIcon("circle-check") : stage.gate ? werkIcon("circle-dot") : werkIcon("circle");
        auto* marker = new TaskIcon(icon, panel);
        marker->setProperty("inspectPart", "icon");
        header->addWidget(marker);
        auto* name = label(panel, stage.name, Role::Foreground);
        name->setProperty("inspectPart", "label");
        name->setWordWrap(false);
        type(name, 12, QFont::Medium);
        header->addWidget(name);
        auto* count = new Badge({}, panel);
        count->setProperty("inspectPart", "count");
        count->setVariant(Variant::Secondary);
        header->addWidget(count);
        header->addStretch();
        auto* add = button(panel, {}, Variant::Ghost);
        add->setProperty("inspectPart", "add");
        add->setButtonSize(ButtonSize::IconXs);
        add->setIcon(werkIcon("plus"));
        add->setAccessibleName(tr("Add task in %1").arg(stage.name));
        add->setToolTip(add->accessibleName());
        connect(add, &Button::clicked, this, [this, stage] {
            entryColumn_ = stageIndex(stage.id);
            newTask_->setPlaceholderText(tr("New task in %1").arg(stage.name));
            entry_->show();
            newTask_->setFocus();
        });
        header->addWidget(add);
        lane->addLayout(header);
        auto* stack = new QVBoxLayout;
        stack->setSpacing(8);
        lane->addLayout(stack);
        auto* empty = label<DropHint>(panel, tr("Drop a task here"));
        empty->setProperty("inspectPart", "empty");
        empty->setAlignment(Qt::AlignCenter);
        // QLabel includes its own margin in the wrapped text size hint. Frame
        // contents margins can be reset when Qt polishes the lane's widgets.
        empty->setMargin(14);
        empty->setMinimumHeight(44);
        lane->addWidget(empty);
        lane->addStretch();
        row->addWidget(panel, 1);
        columns_.append({stage, panel, count, empty, stack, {}});
    }
    scroll_->setWidget(board);
    board->setAutoFillBackground(false);
    load(previous);
    emit stagesChanged();
    if (previous != tasks()) emit tasksChanged();
    return true;
}

bool KanbanBoard::setTasks(const QList<WerkTask>& tasks) {
    QSet<QString> ids;
    for (const auto& task : tasks) {
        if (task.id.trimmed().isEmpty() || ids.contains(task.id) || task.title.trimmed().isEmpty()) return false;
        ids.insert(task.id);
    }
    if (tasks == this->tasks()) return true;
    load(tasks);
    emit tasksChanged();
    return true;
}

void KanbanBoard::load(const QList<WerkTask>& tasks) {
    marker_->hide();
    for (auto& column : columns_) {
        for (auto* item : std::as_const(column.cards)) {
            column.stack->removeWidget(item);
            item->hide();
            item->deleteLater();
        }
        column.cards.clear();
    }
    for (const auto& task : tasks) insert(task, std::max(0, stageIndex(task.stageId)));
    refresh();
}

void KanbanBoard::insert(const WerkTask& task, int column) {
    auto& dest = columns_[column];
    auto* item = new TaskCard(dest.panel);
    item->board_ = this;
    detail::setAccess(*item, detail::Access::Button); // the board hides the buttons inside it
    WerkTask normalized = task;
    normalized.stageId = dest.stage.id;
    item->present(normalized, column > 0, column + 1 < columns_.size());
    dest.cards.append(item);
    dest.stack->addWidget(item);
    connect(item, &TaskCard::activated, this, &KanbanBoard::taskActivated);
    connect(item, &TaskCard::removeRequested, this, &KanbanBoard::removeTask);
    connect(item, &TaskCard::moveRequested, this, [this, item](const QString&, int dx, int dy) {
        navigate(item, dx, dy, true);
    });
    connect(item, &TaskCard::completionRequested, this, [this, item](const QString&, bool done) {
        auto edited = item->task();
        edited.status = done ? WerkTask::Status::Done : WerkTask::Status::InStage;
        updateTask(edited);
    });
    item->show();
}

void KanbanBoard::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    arrangeColumns();
}

void KanbanBoard::arrangeColumns() {
    const bool stacked = width() <= 485 || width() < columns_.size() * 152;
    auto* row = static_cast<QBoxLayout*>(scroll_->widget()->layout());
    row->setDirection(stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    for (int i = 0; i < columns_.size(); ++i) {
        row->setStretch(i, stacked ? 0 : 1);
        columns_.at(i).panel->setMinimumHeight(stacked ? 0 : 194);
    }
    scroll_->updateGeometry();
}

void KanbanBoard::setCardFields(CardFields fields) {
    fields.titleSize = std::clamp(fields.titleSize, 8, 40);
    fields.cardGap = std::clamp(fields.cardGap, 0, 64);
    if (fields_ == fields) return;
    fields_ = fields;
    for (int i = 0; i < columns_.size(); ++i)
        for (auto* item : columns_.at(i).cards)
            item->present(item->task_, i > 0, i + 1 < columns_.size());
}

void KanbanBoard::refresh() {
    int total = 0, attention = 0;
    for (const auto& column : std::as_const(columns_)) {
        column.count->setText(QString::number(column.cards.size()));
        column.empty->setVisible(column.cards.isEmpty());
        for (const auto* item : column.cards) {
            ++total;
            if (item->task_.status == WerkTask::Status::Waiting || item->task_.status == WerkTask::Status::SentBack)
                ++attention;
        }
    }
    setAccessibleDescription(tr("%1 tasks").arg(total) + (attention ? tr(" · %1 need you").arg(attention) : QString{}));
    arrangeColumns();
    detail::tabInLayoutOrder(*scroll_->widget());
}

bool KanbanBoard::addTask(const WerkTask& task) {
    if (task.id.trimmed().isEmpty() || task.title.trimmed().isEmpty() || card(task.id)) return false;
    insert(task, std::max(0, stageIndex(task.stageId)));
    const auto added = card(task.id)->task();
    refresh();
    emit taskAdded(added);
    emit tasksChanged();
    return true;
}

bool KanbanBoard::removeTask(const QString& id) {
    auto* item = card(id);
    if (!item) return false;
    auto& column = columns_[stageIndex(item->task_.stageId)];
    column.cards.removeOne(item);
    column.stack->removeWidget(item);
    item->hide();
    item->deleteLater();
    refresh();
    emit taskRemoved(id);
    emit tasksChanged();
    return true;
}

bool KanbanBoard::updateTask(const WerkTask& task) {
    auto* item = card(task.id);
    const int column = stageIndex(task.stageId);
    if (!item || column < 0 || task.title.trimmed().isEmpty()) return false;
    const int row = static_cast<int>(columns_[column].cards.indexOf(item));
    return replace(item, task, column, row);
}

bool KanbanBoard::moveTask(const QString& id, const QString& stageId, int row) {
    auto* item = card(id);
    const int dest = stageIndex(stageId);
    if (!item || dest < 0) return false;
    auto task = item->task();
    const int from = stageIndex(task.stageId);
    if (dest != from) {
        const auto& stage = columns_[dest].stage;
        task.stageId = stage.id;
        using enum WerkTask::Status;
        task.status = stage.completes ? Done : dest < from ? SentBack : stage.gate ? Waiting : InStage;
    }
    return replace(item, task, dest, row);
}

bool KanbanBoard::replace(TaskCard* item, WerkTask task, int column, int row) {
    const QString previous = item->task_.stageId;
    const int from = stageIndex(previous);
    auto& source = columns_[from];
    auto& dest = columns_[column];
    const int last = static_cast<int>(dest.cards.size()) - int(from == column);
    if (row == -1) row = last;
    if (row < 0 || row > last) return false;
    const bool moved = from != column || source.cards.indexOf(item) != row;
    if (!moved && item->task_ == task) return true;
    const bool focused = item->hasFocus() || item->isAncestorOf(QApplication::focusWidget());
    if (moved) {
        source.stack->removeWidget(item);
        source.cards.removeOne(item);
        dest.cards.insert(row, item);
        dest.stack->insertWidget(row, item);
        item->show();
    }
    item->present(task, column > 0, column + 1 < columns_.size());
    refresh();
    if (moved) {
        scroll_->widget()->layout()->activate();
        dest.panel->layout()->activate();
        if (focused) item->setFocus(Qt::OtherFocusReason);
        scroll_->ensureWidgetVisible(item);
        emit taskMoved(task.id, previous, task.stageId, row);
    }
    emit tasksChanged();
    return true;
}

void KanbanBoard::navigate(TaskCard* item, int stageDelta, int rowDelta, bool move) {
    const int from = stageIndex(item->task_.stageId);
    const int dest = from + stageDelta;
    if (from < 0 || dest < 0 || dest >= columns_.size()) return;
    const int row = static_cast<int>(columns_[from].cards.indexOf(item)) + rowDelta;
    const auto& target = columns_[dest];
    if (row < 0 || (!stageDelta && row >= target.cards.size())) return;
    if (move) {
        moveTask(item->task_.id, target.stage.id, stageDelta ? -1 : row);
    } else if (!target.cards.isEmpty()) {
        auto* sibling = target.cards.at(std::min(row, static_cast<int>(target.cards.size()) - 1));
        sibling->setFocus(Qt::TabFocusReason);
        scroll_->ensureWidgetVisible(sibling);
    }
}

TaskCard* KanbanBoard::dragSource(const QDropEvent* event) const {
    if (!(event->possibleActions() & Qt::MoveAction) || !event->mimeData()->hasFormat(taskFormat)) return nullptr;
    const auto* origin = qobject_cast<TaskCard*>(event->source());
    if (const auto* local = dynamic_cast<const TaskMimeData*>(event->mimeData())) origin = local->origin.data();
    if (!origin || !origin->isEnabled()) return nullptr;
    auto* item = card(QString::fromUtf8(event->mimeData()->data(taskFormat)));
    return item == origin ? item : nullptr;
}

void KanbanBoard::dragEnterEvent(QDragEnterEvent* event) {
    if (!dragSource(event)) return event->ignore();
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

bool KanbanBoard::dropPosition(const QDropEvent* event, int& column, int& row) {
    marker_->hide();
    auto* origin = dragSource(event);
    auto* viewport = scroll_->viewport();
    const auto pos = viewport->mapFrom(this, event->position().toPoint());
    if (!origin || !viewport->rect().contains(pos)) return false;
    for (int i = 0; i < columns_.size(); ++i) {
        const auto& dest = columns_.at(i);
        const auto p = dest.panel->mapFrom(viewport, pos);
        if (!dest.panel->rect().contains(p)) continue;
        column = i;
        row = 0;
        int top = dest.count->geometry().bottom() + 5;
        for (auto* item : dest.cards) {
            if (item == origin) continue; // row is after removal, even for same-column reordering
            if (p.y() < item->geometry().center().y()) {
                top = item->y() - 5;
                break;
            }
            ++row;
            top = item->geometry().bottom() + 3;
        }
        marker_->move(dest.panel->mapTo(viewport, QPoint(10, top)));
        marker_->resize(dest.panel->width() - 20, 2);
        marker_->raise();
        marker_->show();
        return true;
    }
    return false;
}

void KanbanBoard::dragMoveEvent(QDragMoveEvent* event) {
    const auto* viewport = scroll_->viewport();
    const auto pos = viewport->mapFrom(this, event->position().toPoint());
    auto pan = [](QScrollBar* bar, int position, int extent, int direction) {
        const int delta = position < 20 ? -1 : position >= extent - 20 ? 1 : 0;
        bar->setValue(bar->value() + delta * direction * bar->singleStep());
    };
    if (viewport->rect().contains(pos)) {
        pan(scroll_->horizontalScrollBar(), pos.x(), viewport->width(), isRightToLeft() ? -1 : 1);
        pan(scroll_->verticalScrollBar(), pos.y(), viewport->height(), 1);
    }
    int column, row;
    if (!dropPosition(event, column, row)) return event->ignore();
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

void KanbanBoard::dragLeaveEvent(QDragLeaveEvent* event) {
    marker_->hide();
    event->accept();
}

void KanbanBoard::dropEvent(QDropEvent* event) {
    int column, row;
    if (!dropPosition(event, column, row)) return event->ignore();
    marker_->hide();
    auto* item = dragSource(event);
    if (!moveTask(item->task_.id, columns_[column].stage.id, row)) return event->ignore();
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

UnsavedChangesDialog::UnsavedChangesDialog(QWidget* parent)
    : Dialog(parent), error_(label(panel_, {}, Role::Destructive)),
      cancel_(button(panel_, tr("Cancel"), Variant::Ghost)),
      discard_(button(panel_, tr("Discard changes"), Variant::Outline)),
      save_(button(panel_, tr("Save changes"))) {
    setContentWidth(448);
    setTitle(tr("Save changes before leaving?"));
    setDescription(tr("If you leave without saving, you’ll lose your changes."));
    setCloseButtonVisible(false);
    error_->hide();
    content().addWidget(error_);
    footer().addWidget(cancel_);
    footer().addWidget(discard_);
    footer().addWidget(save_);
    connect(save_, &Button::clicked, this, &UnsavedChangesDialog::save);
    connect(discard_, &Button::clicked, this, &UnsavedChangesDialog::discard);
    connect(cancel_, &Button::clicked, this, &Dialog::reject);
    connect(this, &QDialog::finished, this, [this](int result) {
        closing_ = false;
        if (result == Accepted) emit saved();
        else if (result == Discarded) emit discarded();
        else emit cancelled();
    });
}

void UnsavedChangesDialog::open() {
    closing_ = false;
    Dialog::open();
}

void UnsavedChangesDialog::showEvent(QShowEvent* event) {
    closing_ = false;
    setPending(pending_);
    Dialog::showEvent(event);
    cancel_->setFocus(Qt::PopupFocusReason);
}

void UnsavedChangesDialog::setPending(bool pending, const QString& error) {
    pending_ = pending;
    save_->setEnabled(!pending);
    discard_->setEnabled(!pending);
    cancel_->setEnabled(!pending);
    save_->setText(pending ? tr("Saving…") : tr("Save changes"));
    error_->setText(error);
    error_->setVisible(!error.isEmpty());
    save_->setAccessibleDescription(error);
    arrangePanel();
}

void UnsavedChangesDialog::save() {
    if (pending_ || closing_) return;
    setPending(true);
    emit saveRequested();
}

void UnsavedChangesDialog::finishSave(const QString& error) {
    if (!pending_) return;
    setPending(false, error);
    if (error.isEmpty()) accept();
    else save_->setFocus(Qt::OtherFocusReason);
}

void UnsavedChangesDialog::discard() { done(Discarded); }

void UnsavedChangesDialog::done(int result) {
    if (pending_ || closing_) return;
    closing_ = true;
    Dialog::done(result);
}

namespace {
// Keep the native item delegate (including its check state for accessibility),
// but also toggle on a click anywhere in a link/app row and on Enter.
class CheckList final : public QListWidget {
  public:
    CheckList(QWidget* parent, const QString& name) : QListWidget(parent) {
        setAccessibleName(name);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setWordWrap(true);
        setSpacing(3);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setStyleSheet(QStringLiteral(
            "QListWidget { background:transparent; }"
            "QListWidget::item { padding:9px 10px; border:1px solid palette(mid); border-radius:6px; }"
            "QListWidget::item:hover { background:palette(alternate-base); }"
            "QListWidget::item:checked { background:palette(alternate-base); border-color:palette(placeholder-text); }"
            "QListWidget::item:selected { color:palette(text); background:palette(alternate-base); }"));
        new detail::FocusRing(*this);
    }
  protected:
    void mousePressEvent(QMouseEvent* event) override {
        pressed_ = indexAt(event->position().toPoint());
        checked_ = pressed_.data(Qt::CheckStateRole).toInt() == Qt::Checked;
        QListWidget::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        QListWidget::mouseReleaseEvent(event);
        if (event->button() == Qt::LeftButton && pressed_.isValid() && pressed_ == indexAt(event->position().toPoint())) {
            auto* row = item(pressed_.row());
            // The delegate already toggled the row if the checkbox itself was hit.
            if (row && (row->checkState() == Qt::Checked) == checked_) toggle(row);
        }
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
            event->accept();
            if (!event->isAutoRepeat()) toggle(currentItem());
        } else QListWidget::keyPressEvent(event);
    }
  private:
    static void toggle(QListWidgetItem* row) {
        if (row && (row->flags() & Qt::ItemIsEnabled) && (row->flags() & Qt::ItemIsUserCheckable))
            row->setCheckState(row->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    }
    QPersistentModelIndex pressed_;
    bool checked_ = false;
};

void checkRow(QListWidget& list, const QString& id, const QString& text, bool checked, bool enabled = true) {
    auto* row = new QListWidgetItem(text);
    row->setData(Qt::UserRole, id);
    row->setFlags(enabled ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
                          : Qt::ItemFlags(Qt::ItemIsUserCheckable));
    row->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    list.addItem(row);
}

void addField(QGridLayout* grid, int row, const QString& name, QWidget* control) {
    auto* caption = new Label(name, grid->parentWidget());
    caption->setBuddy(control);
    control->setAccessibleName(name);
    grid->addWidget(caption, row, 0, Qt::AlignLeading | Qt::AlignVCenter);
    grid->addWidget(control, row, 1);
}

bool localTask(const WerkTask& task) {
    return task.source.isEmpty() || task.source.compare(QStringLiteral("Local"), Qt::CaseInsensitive) == 0;
}
} // namespace

TaskDetailPanel::TaskDetailPanel(QWidget* parent)
    : QWidget(parent), source_(label(this)), body_(new ScrollArea(this)), title_(new Input(this)),
      notes_(new Textarea(this)), status_(new Select(this)), assignee_(new Input(this)),
      workspace_(new Select(this)), planned_(new DatePicker(this)), steps_(new CheckList(this, tr("Checklist"))),
      newStep_(new Input(this)), thread_(button(this, {}, Variant::Outline)),
      remove_(button(this, {}, Variant::Ghost)), discard_(button(this, tr("Discard"), Variant::Outline)),
      save_(button(this, tr("Save changes"))), error_(label(this, {}, Role::Destructive)),
      confirm_(new UnsavedChangesDialog(this)) {
    setAccessibleName(tr("Task details"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* header = new QHBoxLayout;
    auto* close = closeButton(this, tr("Close task"));
    header->addWidget(source_, 1);
    header->addWidget(close);
    layout->addLayout(header);
    layout->addWidget(body_, 1);
    body_->setAccessibleName(tr("Edit task"));
    auto* fields = new QWidget;
    auto* form = new QGridLayout(fields);
    form->setContentsMargins(3, 3, 8, 3);
    form->setSpacing(8);
    form->setColumnStretch(1, 1);
    addField(form, 0, tr("Title"), title_);
    addField(form, 1, tr("Notes"), notes_);
    notes_->setMaximumHeight(104);
    using enum WerkTask::Status;
    for (auto status : {InStage, Working, Waiting, SentBack, Done})
        status_->addItem(statusName(status), static_cast<int>(status));
    addField(form, 2, tr("Status"), status_);
    addField(form, 3, tr("Assignee"), assignee_);
    addField(form, 4, tr("Workspace"), workspace_);
    workspace_->addItem(tr("No workspace"), QString{});
    addField(form, 5, tr("Plan for"), planned_);
    auto* dates = new QHBoxLayout;
    auto* today = button(fields, tr("Today"), Variant::Secondary);
    auto* tomorrow = button(fields, tr("Tomorrow"), Variant::Secondary);
    auto* none = button(fields, tr("None"), Variant::Ghost);
    dates->addStretch();
    for (auto* quick : {today, tomorrow, none}) {
        quick->setButtonSize(ButtonSize::Xs);
        dates->addWidget(quick);
    }
    form->addLayout(dates, 6, 0, 1, 2);
    form->addWidget(new Separator(Qt::Horizontal, fields), 7, 0, 1, 2);
    auto* checklistHeader = new QHBoxLayout;
    auto* removeStepButton = button(fields, tr("Remove step"), Variant::Ghost);
    removeStepButton->setButtonSize(ButtonSize::Xs);
    removeStepButton->setEnabled(false);
    checklistHeader->addWidget(new Label(tr("Checklist"), fields));
    checklistHeader->addStretch();
    checklistHeader->addWidget(removeStepButton);
    form->addLayout(checklistHeader, 8, 0, 1, 2);
    steps_->setMaximumHeight(124);
    form->addWidget(steps_, 9, 0, 1, 2);
    auto* entry = new QHBoxLayout;
    auto* add = button(fields, tr("Add item"), Variant::Outline);
    add->setIcon(werkIcon("plus"));
    add->setButtonSize(ButtonSize::Xs);
    add->setEnabled(false);
    newStep_->setAccessibleName(tr("New checklist step"));
    newStep_->setPlaceholderText(tr("Add a step…"));
    entry->addWidget(newStep_, 1);
    entry->addWidget(add);
    form->addLayout(entry, 10, 0, 1, 2);
    auto* actions = new QHBoxLayout;
    actions->addWidget(remove_);
    actions->addStretch();
    actions->addWidget(thread_);
    form->addLayout(actions, 11, 0, 1, 2);
    form->setRowStretch(12, 1);
    body_->setWidget(fields);
    fields->setAutoFillBackground(false);
    layout->addWidget(error_);
    auto* footer = new QHBoxLayout;
    footer->addStretch();
    footer->addWidget(discard_);
    footer->addWidget(save_);
    layout->addLayout(footer);
    connect(title_, &Input::textChanged, this, &TaskDetailPanel::edited);
    connect(notes_, &Textarea::textChanged, this, &TaskDetailPanel::edited);
    connect(status_, &Select::currentIndexChanged, this, &TaskDetailPanel::edited);
    connect(workspace_, &Select::currentIndexChanged, this, &TaskDetailPanel::edited);
    connect(assignee_, &Input::textChanged, this, &TaskDetailPanel::edited);
    connect(planned_, &DatePicker::dateChanged, this, &TaskDetailPanel::edited);
    connect(today, &Button::clicked, this, [this] { planned_->setDate(QDate::currentDate()); });
    connect(tomorrow, &Button::clicked, this, [this] { planned_->setDate(QDate::currentDate().addDays(1)); });
    connect(none, &Button::clicked, this, [this] { planned_->setDate({}); });
    connect(steps_, &QListWidget::itemChanged, this, &TaskDetailPanel::edited);
    connect(steps_, &QListWidget::currentRowChanged, this, [removeStepButton](int row) {
        removeStepButton->setEnabled(row >= 0);
    });
    connect(removeStepButton, &Button::clicked, this, [this] {
        if (auto* step = steps_->currentItem()) removeStep(step->data(Qt::UserRole).toString());
    });
    connect(newStep_, &Input::textChanged, this, [this, add](const QString& text) {
        add->setEnabled(!text.trimmed().isEmpty());
        edited();
    });
    connect(newStep_, &Input::returnPressed, add, &Button::click);
    connect(add, &Button::clicked, this, [this] {
        if (addStep(newStep_->text())) newStep_->clear();
        newStep_->setFocus();
    });
    connect(thread_, &Button::clicked, this, [this] {
        if (task_.threadId.isEmpty()) emit startThreadRequested(task_.id);
        else emit openThreadRequested(task_.threadId);
    });
    connect(remove_, &Button::clicked, this, [this] {
        if (localTask(task_)) emit deleteRequested(task_.id);
        else {
            dismissed_ = !dismissed_;
            edited();
        }
    });
    connect(save_, &Button::clicked, this, &TaskDetailPanel::save);
    connect(discard_, &Button::clicked, this, &TaskDetailPanel::discard);
    connect(close, &Button::clicked, this, &TaskDetailPanel::requestClose);
    auto* shortcut = new QShortcut(QKeySequence::Save, this);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut, &QShortcut::activated, this, &TaskDetailPanel::save);
    connect(confirm_, &UnsavedChangesDialog::saveRequested, this, &TaskDetailPanel::save);
    connect(confirm_, &UnsavedChangesDialog::saved, this, &TaskDetailPanel::closeRequested);
    connect(confirm_, &UnsavedChangesDialog::discarded, this, [this] {
        discard();
        emit closeRequested();
    });
    setTask({});
    detail::tabInLayoutOrder(*this);
}

void TaskDetailPanel::setWorkspaces(const QStringList& names) {
    const auto selected = workspace_->currentData().toString();
    QSignalBlocker block(workspace_);
    workspace_->clear();
    workspace_->addItem(tr("No workspace"), QString{});
    for (const auto& name : names)
        if (!name.trimmed().isEmpty() && workspace_->findData(name) < 0) workspace_->addItem(name, name);
    selectWorkspace(selected);
}

void TaskDetailPanel::selectWorkspace(const QString& name) {
    if (workspace_->findData(name) < 0) workspace_->addItem(name, name);
    workspace_->setCurrentIndex(workspace_->findData(name));
}

void TaskDetailPanel::setTask(const WerkTask& task) {
    if (pending_) return;
    loading_ = true;
    task_ = task;
    dismissed_ = task.dismissed;
    source_->setText(task.key.isEmpty() ? task.source : task.source + QStringLiteral(" · ") + task.key);
    title_->setError({});
    title_->setText(task.title);
    notes_->setPlainText(task.notes);
    status_->setCurrentIndex(status_->findData(static_cast<int>(task.status)));
    assignee_->setText(task.assignee);
    selectWorkspace(task.workspace);
    planned_->setDate(task.plannedFor);
    steps_->clear();
    for (const auto& step : task.checklist) checkRow(*steps_, step.id, step.text, step.done);
    newStep_->clear();
    body_->verticalScrollBar()->setValue(0);
    loading_ = false;
    const bool changed = std::exchange(dirty_, false);
    refresh();
    if (changed) emit dirtyChanged(false);
}

WerkTask TaskDetailPanel::draft() const {
    WerkTask result = task_;
    result.title = title_->text();
    result.notes = notes_->toPlainText();
    result.status = static_cast<WerkTask::Status>(status_->currentData().toInt());
    result.assignee = assignee_->text();
    result.workspace = workspace_->currentData().toString();
    result.plannedFor = planned_->date();
    result.dismissed = dismissed_;
    result.checklist.clear();
    for (int i = 0; i < steps_->count(); ++i) {
        const auto* row = steps_->item(i);
        result.checklist.append({row->data(Qt::UserRole).toString(), row->text(), row->checkState() == Qt::Checked});
    }
    return result;
}

bool TaskDetailPanel::addStep(const QString& text) {
    if (pending_ || text.trimmed().isEmpty()) return false;
    checkRow(*steps_, newId(), text.trimmed(), false);
    steps_->setCurrentRow(steps_->count() - 1);
    edited();
    return true;
}

bool TaskDetailPanel::removeStep(const QString& stepId) {
    if (pending_) return false;
    for (int i = 0; i < steps_->count(); ++i) {
        if (steps_->item(i)->data(Qt::UserRole).toString() == stepId) {
            delete steps_->takeItem(i);
            edited();
            return true;
        }
    }
    return false;
}

void TaskDetailPanel::edited() {
    if (loading_ || pending_) return;
    const bool changed = !newStep_->text().trimmed().isEmpty() || draft() != task_;
    const bool previous = std::exchange(dirty_, changed);
    title_->setError({});
    refresh();
    if (previous != dirty_) emit dirtyChanged(dirty_);
}

void TaskDetailPanel::refresh(const QString& error) {
    body_->setEnabled(!pending_);
    discard_->setEnabled(!pending_ && dirty_);
    save_->setEnabled(!pending_ && dirty_);
    save_->setText(pending_ ? tr("Saving…") : tr("Save changes"));
    remove_->setText(localTask(task_) ? tr("Delete") : dismissed_ ? tr("Restore") : tr("Dismiss"));
    remove_->setIcon(localTask(task_) ? werkIcon("trash") : QIcon{});
    remove_->setVariant(localTask(task_) ? Variant::Destructive : Variant::Ghost);
    remove_->setButtonSize(ButtonSize::Xs);
    remove_->setEnabled(!task_.id.isEmpty() && (!localTask(task_) || !dirty_));
    thread_->setText(task_.threadId.isEmpty() ? tr("Start thread") : tr("Open thread"));
    thread_->setButtonSize(ButtonSize::Xs);
    thread_->setEnabled(!task_.id.isEmpty() && !dirty_);
    error_->setText(error);
    error_->setVisible(!error.isEmpty());
    save_->setAccessibleDescription(error);
}

void TaskDetailPanel::save() {
    if (pending_ || !dirty_) return;
    if (title_->text().trimmed().isEmpty()) {
        const QString error = tr("Enter a task title.");
        title_->setError(error);
        refresh(error);
        confirm_->finishSave(error);
        if (!confirm_->isVisible()) title_->setFocus();
        return;
    }
    if (addStep(newStep_->text())) newStep_->clear();
    submitted_ = draft();
    submitted_.title = submitted_.title.trimmed();
    submitted_.assignee = submitted_.assignee.trimmed();
    pending_ = true;
    refresh();
    emit saveRequested(submitted_);
}

void TaskDetailPanel::finishSave(const QString& error) {
    if (!pending_) return;
    pending_ = false;
    if (error.isEmpty()) {
        setTask(submitted_);
        emit saved(task_);
    } else refresh(error);
    confirm_->finishSave(error);
}

void TaskDetailPanel::discard() {
    if (pending_ || !dirty_) return;
    setTask(task_);
    emit discarded();
}

void TaskDetailPanel::requestClose() {
    if (pending_) return;
    if (!dirty_) emit closeRequested();
    else confirm_->open();
}

TaskDrawer::TaskDrawer(QWidget* parent)
    : Sheet(Side::Right, parent), search_(new Input(panel_)), source_(new Select(panel_)),
      list_(new CheckList(panel_, tr("Tasks to link"))), empty_(label(panel_, tr("No matching tasks."))),
      count_(label(panel_)), error_(label(panel_, {}, Role::Destructive)),
      cancel_(button(panel_, tr("Cancel"), Variant::Ghost)), link_(button(panel_, tr("Link tasks"))) {
    setTitle(tr("Link tasks"));
    setContentWidth(420);
    search_->setAccessibleName(tr("Search by title or ID"));
    search_->setPlaceholderText(search_->accessibleName());
    search_->setClearButtonEnabled(true);
    source_->setAccessibleName(tr("Source"));
    content().addWidget(search_);
    content().addWidget(source_);
    content().addWidget(list_, 1);
    content().addWidget(empty_, 1, Qt::AlignCenter);
    content().addWidget(error_);
    footer().insertWidget(0, count_);
    footer().addWidget(cancel_);
    footer().addWidget(link_);
    connect(search_, &Input::textChanged, this, &TaskDrawer::filter);
    connect(source_, &Select::currentIndexChanged, this, &TaskDrawer::filter);
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        const auto id = item->data(Qt::UserRole).toString();
        if (pending_ || linked_.contains(id)) return;
        if (item->checkState() == Qt::Checked) picked_.insert(id);
        else picked_.remove(id);
        refresh();
        emit selectionChanged(selectedTaskIds());
    });
    connect(link_, &Button::clicked, this, &TaskDrawer::link);
    connect(cancel_, &Button::clicked, this, &Dialog::reject);
    connect(this, &QDialog::finished, this, [this] {
        search_->clear();
        source_->setCurrentIndex(0);
        picked_.clear();
        rebuild();
    });
    rebuild();
}

void TaskDrawer::setWorkspaceName(const QString& name) {
    setDescription(tr("Choose tasks to add to %1.").arg(name));
}

void TaskDrawer::setTasks(const QList<WerkTask>& tasks) {
    if (pending_) return;
    tasks_.clear();
    QSet<QString> ids;
    for (const auto& task : tasks) {
        if (task.dismissed || task.id.trimmed().isEmpty() || ids.contains(task.id)) continue;
        ids.insert(task.id);
        tasks_.append(task);
    }
    const auto before = picked_;
    picked_.intersect(ids);
    rebuild();
    if (before != picked_) emit selectionChanged(selectedTaskIds());
}

void TaskDrawer::setLinkedTaskIds(const QSet<QString>& ids) {
    if (pending_ || linked_ == ids) return;
    linked_ = ids;
    const auto before = picked_;
    picked_.subtract(ids);
    rebuild();
    if (before != picked_) emit selectionChanged(selectedTaskIds());
}

QStringList TaskDrawer::selectedTaskIds() const {
    QStringList result;
    for (const auto& task : tasks_)
        if (picked_.contains(task.id)) result << task.id;
    return result;
}

void TaskDrawer::rebuild() {
    const auto previous = source_->currentData().toString();
    QSignalBlocker blockSource(source_);
    QSignalBlocker blockList(list_);
    source_->clear();
    source_->addItem(tr("All sources"), QString{});
    list_->clear();
    QList<WerkTask> ordered = tasks_;
    std::stable_sort(ordered.begin(), ordered.end(), [this](const WerkTask& a, const WerkTask& b) {
        if (a.source != b.source) return a.source < b.source;
        return linked_.contains(a.id) < linked_.contains(b.id);
    });
    for (const auto& task : std::as_const(ordered)) {
        if (source_->findData(task.source) < 0) source_->addItem(task.source, task.source);
        const bool linked = linked_.contains(task.id);
        const auto key = task.key.isEmpty() ? task.id : task.key;
        const QString text = tr("%1\n%2 · %3").arg(task.title, task.source, linked ? tr("Linked") : key);
        checkRow(*list_, task.id, text, linked || picked_.contains(task.id), !linked);
        auto* item = list_->item(list_->count() - 1);
        item->setData(Qt::UserRole + 1, task.source);
        item->setData(Qt::UserRole + 2, QStringList{task.title, task.key, task.id, task.source}.join(' '));
    }
    source_->setCurrentIndex(std::max(0, source_->findData(previous)));
    source_->setVisible(source_->count() > 2);
    filter();
    refresh();
}

void TaskDrawer::filter() {
    const auto query = search_->text().trimmed();
    const auto source = source_->currentData().toString();
    int matches = 0;
    int first = -1;
    for (int i = 0; i < list_->count(); ++i) {
        auto* row = list_->item(i);
        const bool match = (source.isEmpty() || row->data(Qt::UserRole + 1).toString() == source)
                           && row->data(Qt::UserRole + 2).toString().contains(query, Qt::CaseInsensitive);
        row->setHidden(!match);
        if (match) {
            ++matches;
            if (first < 0 && (row->flags() & Qt::ItemIsEnabled)) first = i;
        }
    }
    list_->setCurrentRow(first);
    list_->setVisible(matches != 0);
    empty_->setVisible(matches == 0);
}

void TaskDrawer::refresh(const QString& error) {
    search_->setEnabled(!pending_);
    source_->setEnabled(!pending_);
    list_->setEnabled(!pending_);
    cancel_->setEnabled(!pending_);
    setCloseButtonVisible(!pending_);
    link_->setEnabled(!pending_ && !picked_.isEmpty());
    link_->setText(pending_ ? tr("Linking…") : picked_.size() == 1 ? tr("Link task") : tr("Link tasks"));
    count_->setText(tr("%1 selected").arg(picked_.size()));
    error_->setText(error);
    error_->setVisible(!error.isEmpty());
    link_->setAccessibleDescription(error);
    arrangePanel();
}

void TaskDrawer::showEvent(QShowEvent* event) {
    Sheet::showEvent(event);
    search_->setFocus(Qt::PopupFocusReason);
}

void TaskDrawer::link() {
    if (pending_ || picked_.isEmpty()) return;
    pending_ = true;
    refresh();
    emit linkRequested(selectedTaskIds());
}

void TaskDrawer::finishLink(const QString& error) {
    if (!pending_) return;
    pending_ = false;
    if (!error.isEmpty()) {
        refresh(error);
        link_->setFocus();
        return;
    }
    linked_.unite(picked_);
    picked_.clear();
    rebuild();
    emit selectionChanged({});
    accept();
}

void TaskDrawer::done(int result) {
    if (!pending_) Sheet::done(result);
}

QDateTime WerkSchedule::nextRun(QDateTime after) const {
    if (!after.isValid()) return {};
    after = after.toLocalTime();
    // Do not silently shift a one-off into a different wall time in a DST gap.
    auto candidate = [&after](QDate d, QTime t) {
        if (!d.isValid() || !t.isValid()) return QDateTime{};
        const QDateTime local(d, t);
        return local.date() == d && local.time() == t && local > after ? local : QDateTime{};
    };
    using enum Kind;
    if (kind == Once) return candidate(date, time);
    if (kind == Hourly) {
        if (minute < 0 || minute > 59) return {};
        // Walk real hours across a clock change, not just the wall hour number.
        const auto at = after.time();
        auto run = after.addMSecs(QTime(at.hour(), minute).msecsSinceStartOfDay() - at.msecsSinceStartOfDay());
        if (run <= after) run = run.addSecs(3600);
        return run;
    }
    if (!time.isValid()) return {};
    // Up to two weeks: a weekly occurrence may itself be in a clock gap.
    for (int n = 0; n <= 14; ++n) {
        const auto d = after.date().addDays(n);
        if (kind != Daily && !(kind == Weekdays && d.dayOfWeek() <= Qt::Friday)
            && !(kind == Weekly && d.dayOfWeek() == day)) continue;
        const auto run = candidate(d, time);
        if (run.isValid()) return run;
    }
    return {};
}

namespace {
// Use the shared tab list for keyboard navigation and theme changes, while
// retaining Select as the source of truth for setters and currentIndexChanged.
class TaskSwitch final : public QWidget {
  public:
    TaskSwitch(QWidget* parent, Select* select, const QStringList& names)
        : QWidget(parent), tabs_(new Tabs(Qt::Horizontal, this)) {
        setFixedHeight(34);
        tabs_->setAccessibleName(select->accessibleName());
        tabs_->layout()->setSpacing(0);
        select->hide();
        int widest = 0;
        for (int i = 0; i < names.size(); ++i) {
            if (names.at(i).isEmpty()) continue;
            auto& tab = tabs_->addTab(QString::number(i), names.at(i));
            type(&tab, 12, QFont::Medium);
            tab.setFixedHeight(28);
            tab.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            tabs_->list().setStretch(tabs_->list().count() - 1, 1);
            widest = std::max(widest, tab.fontMetrics().horizontalAdvance(tab.text()));
            buttons_ << &tab;
        }
        preferred_ = 6 + (widest + 22) * static_cast<int>(buttons_.size());
        auto updateSelection = [this](int index) {
            const auto value = QString::number(index);
            const QSignalBlocker block(tabs_);
            tabs_->setCurrentValue(value);
            for (auto* tab : std::as_const(buttons_)) {
                const bool selected = tab->property("shadcnTabValue").toString() == value;
                tab->setChecked(selected);
                tab->setFocusPolicy(selected ? Qt::StrongFocus : Qt::ClickFocus);
                if (selected) setFocusProxy(tab);
            }
        };
        connect(tabs_, &Tabs::currentChanged, select, [select](const QString& value) { select->setCurrentIndex(value.toInt()); });
        connect(select, &Select::currentIndexChanged, this, updateSelection);
        updateSelection(select->currentIndex());
    }
    QSize sizeHint() const override { return {preferred_, 34}; }
    QSize minimumSizeHint() const override { return {0, 34}; }
    void resizeEvent(QResizeEvent*) override {
        const bool narrow = width() <= 330;
        for (int i = 0; i < buttons_.size(); ++i) {
            auto* tab = buttons_.at(i);
            type(tab, narrow ? 11 : 12, QFont::Medium);
            tabs_->list().setStretch(i, narrow ? tab->fontMetrics().horizontalAdvance(tab->text()) + 12 : 1);
        }
        const int extent = narrow ? width() : std::min(width(), preferred_);
        tabs_->setGeometry(isRightToLeft() ? width() - extent : 0, 0, extent, 34);
    }
  private:
    Tabs* tabs_;
    QList<QPushButton*> buttons_;
    int preferred_ = 0;
};

QWidget* taskField(QWidget* parent, const QString& name, QWidget* control) {
    auto* field = new QWidget(parent);
    auto* layout = new QVBoxLayout(field);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    auto* caption = new Label(name, field);
    type(caption, 12, QFont::Medium);
    caption->setMinimumHeight(17);
    caption->setBuddy(control);
    control->setAccessibleName(name);
    control->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    type(control, 13);
    layout->addWidget(caption);
    layout->addWidget(control);
    return field;
}

class TaskFields final : public QWidget {
  public:
    explicit TaskFields(QWidget* parent) : QWidget(parent), row_(new QBoxLayout(QBoxLayout::LeftToRight, this)) {
        row_->setContentsMargins(0, 0, 0, 0);
        row_->setSpacing(10);
    }
    void add(const QString& name, QWidget* control) { row_->addWidget(taskField(this, name, control), 1); }
    void resizeEvent(QResizeEvent*) override {
        row_->setDirection(width() < 320 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    }
  private:
    QBoxLayout* row_;
};
} // namespace

SchedulePicker::SchedulePicker(QWidget* parent) : SchedulePicker(WerkTaskLayout::Standalone, parent) {}

SchedulePicker::SchedulePicker(WerkTaskLayout mode, QWidget* parent)
    : QWidget(parent), inline_(mode == WerkTaskLayout::Inline), message_(new Textarea(this)),
      repeat_(new Select(this)), preset_(new Select(this)),
      date_(new DatePicker(this)), time_(new QTimeEdit(this)), day_(new Select(this)), minute_(new Select(this)),
      preview_(label(this)), error_(label(this, {}, Role::Destructive)),
      cancel_(button(this, tr("Cancel"), Variant::Ghost)), submit_(button(this, tr("Schedule"))) {
    setAccessibleName(tr("Schedule a message"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    message_->setPlaceholderText(tr("What to post here, e.g. check if the deploy finished"));
    message_->setFixedHeight(54);
    message_->document()->setDocumentMargin(0);
    layout->addWidget(taskField(this, tr("Message"), message_));
    repeat_->setAccessibleName(tr("Frequency"));
    repeat_->addItems({tr("Once"), tr("Every hour"), tr("Every day"), tr("Every weekday"), tr("Every week")});
    preset_->setAccessibleName(tr("Quick pick"));
    preset_->addItems({tr("Quick pick…"), tr("In 30 minutes"), tr("In 1 hour"), tr("In 3 hours"),
                       tr("Tomorrow, 9 AM"), tr("Next Monday, 9 AM")});
    day_->setAccessibleName(tr("Day of week"));
    for (int d = Qt::Monday; d <= Qt::Sunday; ++d) day_->addItem(locale().dayName(d, QLocale::LongFormat), d);
    minute_->setAccessibleName(tr("Minute past the hour"));
    for (int m = 0; m < 60; m += 5) minute_->addItem(tr("At :%1").arg(m, 2, 10, QChar('0')), m);
    date_->setAccessibleName(tr("Date"));
    time_->setAccessibleName(tr("Local time"));
    time_->setDisplayFormat(QStringLiteral("HH:mm"));
    time_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    time_->setStyleSheet(QStringLiteral("QTimeEdit { background:palette(base); border:1px solid palette(mid); "
                                       "border-radius:6px; padding:0 10px; }"));
    time_->setFixedHeight(33);
    date_->setFixedHeight(33);
    date_->setIcon(werkIcon("chevron-down"));
    new detail::FocusRing(*time_, true);
    frequency_ = new TaskSwitch(this, repeat_, {tr("Once"), inline_ ? QString{} : tr("Hourly"), tr("Daily"),
                                                tr("Weekdays"), tr("Weekly")});
    layout->addWidget(frequency_);
    auto* fields = new TaskFields(this);
    fields->add(tr("Date"), date_);
    fields->add(tr("Day of week"), day_);
    fields->add(tr("Local time"), time_);
    fields->add(tr("Minute past the hour"), minute_);
    fields->add(tr("Quick pick"), preset_);
    layout->addWidget(fields);
    auto* footer = new QHBoxLayout;
    footer->setSpacing(8);
    footer->addWidget(preview_, 1);
    footer->addWidget(error_, 1);
    cancel_->setVisible(!inline_);
    footer->addWidget(cancel_);
    submit_->setIcon(werkIcon("plus"));
    footer->addWidget(submit_);
    layout->addLayout(footer);
    connect(repeat_, &Select::currentIndexChanged, this, &SchedulePicker::edited);
    connect(message_, &Textarea::textChanged, this, &SchedulePicker::edited);
    connect(preset_, &Select::activated, this, [this](int index) {
        if (index > 0) pick(static_cast<Preset>(index - 1));
        preset_->setCurrentIndex(0);
    });
    connect(minute_, &Select::currentIndexChanged, this, &SchedulePicker::edited);
    connect(day_, &Select::currentIndexChanged, this, &SchedulePicker::edited);
    connect(date_, &DatePicker::dateChanged, this, &SchedulePicker::edited);
    connect(time_, &QTimeEdit::timeChanged, this, &SchedulePicker::edited);
    connect(submit_, &Button::clicked, this, &SchedulePicker::submit);
    connect(cancel_, &Button::clicked, this, &SchedulePicker::cancel);
    for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* submit = new QShortcut(QKeySequence(Qt::ControlModifier | key), this);
        submit->setContext(Qt::WidgetWithChildrenShortcut);
        connect(submit, &QShortcut::activated, this, &SchedulePicker::submit);
    }
    auto* cancel = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    cancel->setContext(Qt::WidgetWithChildrenShortcut);
    connect(cancel, &QShortcut::activated, this, &SchedulePicker::cancel);
    day_->setCurrentIndex(QDate::currentDate().dayOfWeek() - 1);
    pick(Preset::In30Minutes);
}

WerkSchedule SchedulePicker::schedule() const {
    return {message_->toPlainText(), static_cast<WerkSchedule::Kind>(repeat_->currentIndex()),
            date_->date(), time_->time(), minute_->currentData().toInt(),
            static_cast<Qt::DayOfWeek>(day_->currentData().toInt())};
}

bool SchedulePicker::setSchedule(const WerkSchedule& value) {
    if (pending_ || value.kind < WerkSchedule::Kind::Once || value.kind > WerkSchedule::Kind::Weekly
        || !value.time.isValid() || value.day < Qt::Monday || value.day > Qt::Sunday
        || minute_->findData(value.minute) == -1) return false;
    if (value.date.isValid() && (value.date < date_->calendar().minimumDate()
                                 || value.date > date_->calendar().maximumDate())) return false;
    const auto before = schedule();
    loading_ = true;
    if (before.message != value.message) message_->setPlainText(value.message);
    repeat_->setCurrentIndex(static_cast<int>(value.kind));
    date_->setDate(value.date);
    time_->setTime(QTime(value.time.hour(), value.time.minute()));
    day_->setCurrentIndex(static_cast<int>(value.day) - 1);
    minute_->setCurrentIndex(minute_->findData(value.minute));
    loading_ = false;
    refresh();
    if (before != schedule()) emit scheduleChanged(schedule());
    return true;
}

void SchedulePicker::pick(Preset preset, QDateTime now) {
    if (pending_ || !now.isValid()) return;
    now = now.toLocalTime();
    auto draft = schedule();
    draft.kind = WerkSchedule::Kind::Once;
    if (preset == Preset::TomorrowNine || preset == Preset::NextMondayNine) {
        const int weekday = now.date().dayOfWeek();
        draft.date = now.date().addDays(preset == Preset::TomorrowNine ? 1 : 8 - weekday);
        draft.time = QTime(9, 0);
    } else {
        const int minutes = preset == Preset::In30Minutes ? 30 : preset == Preset::In1Hour ? 60 : 180;
        auto target = now.addSecs(minutes * 60);
        constexpr int fiveMinutes = 300000;
        const int remainder = target.time().msecsSinceStartOfDay() % fiveMinutes;
        if (remainder) target = target.addMSecs(fiveMinutes - remainder);
        draft.date = target.date();
        draft.time = target.time();
    }
    setSchedule(draft);
}

void SchedulePicker::edited() {
    if (loading_ || pending_) return;
    refresh();
    emit scheduleChanged(schedule());
}

void SchedulePicker::refresh(const QString& error) {
    using enum WerkSchedule::Kind;
    const auto value = schedule();
    const auto showField = [](QWidget* control, bool visible) {
        control->parentWidget()->setVisible(visible);
        control->setVisible(visible);
    };
    showField(preset_, !inline_ && value.kind == Once);
    showField(date_, value.kind == Once);
    showField(minute_, value.kind == Hourly);
    showField(time_, value.kind != Hourly);
    showField(day_, value.kind == Weekly);
    if (value.date.isValid()) date_->setText(locale().toString(value.date, QLocale::ShortFormat));
    frequency_->setEnabled(!pending_);
    for (auto* field : std::initializer_list<QWidget*>{message_, repeat_, preset_, date_, time_, day_, minute_, cancel_})
        field->setEnabled(!pending_);
    const auto run = value.nextRun();
    preview_->setVisible(error.isEmpty());
    preview_->setText(run.isValid() ? tr("Next: %1").arg(locale().toString(run, QLocale::ShortFormat))
                                    : tr("Choose a future local date and time."));
    message_->setError(value.message.trimmed().isEmpty() ? error : QString{});
    error_->setText(error);
    error_->setVisible(!error.isEmpty());
    submit_->setAccessibleDescription(error);
    submit_->setEnabled(!pending_ && !value.message.trimmed().isEmpty() && run.isValid());
    submit_->setText(pending_ ? tr("Saving…") : tr("Schedule"));
}

void SchedulePicker::submit() {
    if (pending_) return;
    auto value = schedule();
    value.message = value.message.trimmed();
    if (value.message.isEmpty()) {
        refresh(tr("Enter a message to schedule."));
        message_->setFocus();
        return;
    }
    if (!value.nextRun().isValid()) {
        refresh(tr("That time has passed or does not exist. Pick a later local time."));
        date_->setFocus();
        return;
    }
    pending_ = true;
    refresh();
    emit scheduleRequested(value);
}

void SchedulePicker::finishSave(const QString& error) {
    if (!pending_) return;
    pending_ = false;
    if (error.isEmpty()) message_->clear();
    refresh(error);
}

void SchedulePicker::cancel() {
    if (pending_) return;
    message_->clear();
    pick(Preset::In30Minutes);
    emit cancelled();
}

namespace {
QString stepName(OnboardingStepper::Step step) {
    using enum OnboardingStepper::Step;
    switch (step) {
    case Welcome: return OnboardingStepper::tr("Welcome");
    case Appearance: return OnboardingStepper::tr("Appearance");
    case Provider: return OnboardingStepper::tr("Provider");
    case Model: return OnboardingStepper::tr("Model");
    case Apps: return OnboardingStepper::tr("Apps");
    case Import: return OnboardingStepper::tr("Import");
    }
    return {};
}

class StepMarker final : public Button {
  public:
    explicit StepMarker(const QString& name, QWidget* parent) : Button({}, parent) {
        setToolTip(name);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(55);
    }
    void setPosition(int position, int current, int total) {
        position_ = position;
        current_ = current;
        total_ = total;
        setText(QString::number(position + 1));
        update();
    }
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        const auto color = [&theme](Role role) { return detail::ringColor(theme, role); };
        const bool active = position_ == current_;
        const bool complete = position_ < current_;
        QPainter painter(this);
        const int center = width() / 2;
        const auto line = [&](bool before, bool filled) {
            painter.setPen(color(filled ? Role::Primary : Role::Border));
            const bool left = before != isRightToLeft();
            if (center >= 17) painter.drawLine(left ? 0 : width(), 16, center + (left ? -17 : 17), 16);
        };
        if (position_ > 0) line(true, position_ <= current_);
        if (position_ + 1 < total_) line(false, complete);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(color(active ? Role::Primary : Role::Muted));
        painter.setPen(color(active || complete ? Role::Primary : Role::Border));
        painter.drawEllipse(QRectF(center - 12, 4.5, 24, 24));
        auto f = font();
        f.setPixelSize(12);
        f.setWeight(active ? QFont::DemiBold : QFont::Normal);
        painter.setFont(f);
        if (complete) {
            painter.setPen(color(Role::Foreground));
            werkIcon("check").paint(&painter, QRect(center - 7, 9, 14, 14));
        } else {
            painter.setPen(color(active ? Role::PrimaryForeground : Role::MutedForeground));
            painter.drawText(QRect(0, 4, width(), 25), Qt::AlignCenter, text());
        }
        if (parentWidget()->width() <= 330) f.setPixelSize(10);
        painter.setFont(f);
        painter.setPen(color(active ? Role::Foreground : Role::MutedForeground));
        painter.drawText(QRect(0, 34, width(), 17), Qt::AlignCenter,
                         painter.fontMetrics().elidedText(toolTip(), Qt::ElideRight, width()));
    }
  private:
    int position_ = 0;
    int current_ = 0;
    int total_ = 0;
};

// Only the displayed step contributes to the preview's preferred height.
class SetupPages final : public QStackedWidget {
  public:
    using QStackedWidget::QStackedWidget;
    QSize sizeHint() const override { return currentWidget() ? currentWidget()->sizeHint() : QSize{}; }
    QSize minimumSizeHint() const override { return {0, 0}; }
};

QStringList checkedNames(const QListWidget& list) {
    QStringList result;
    for (int i = 0; i < list.count(); ++i)
        if (list.item(i)->checkState() == Qt::Checked) result << list.item(i)->text();
    return result;
}

void setChoices(QListWidget& list, const QStringList& choices) {
    const auto previous = checkedNames(list);
    QSignalBlocker block(list);
    list.clear();
    QSet<QString> seen;
    for (const auto& choice : choices) {
        if (choice.trimmed().isEmpty() || seen.contains(choice)) continue;
        seen.insert(choice);
        checkRow(list, choice, choice, previous.contains(choice));
    }
    if (list.count()) list.setCurrentRow(0);
    list.setFixedHeight(std::min(180, 45 * list.count()));
}

void clearChoices(QListWidget& list) {
    QSignalBlocker block(list);
    for (int i = 0; i < list.count(); ++i) list.item(i)->setCheckState(Qt::Unchecked);
}
} // namespace

OnboardingStepper::OnboardingStepper(QWidget* parent) : OnboardingStepper(WerkTaskLayout::Standalone, parent) {}

OnboardingStepper::OnboardingStepper(WerkTaskLayout mode, QWidget* parent)
    : QWidget(parent), inline_(mode == WerkTaskLayout::Inline), heading_(label(this)),
      description_(label(this, {}, Role::Foreground)), error_(label(this, {}, Role::Destructive)),
      pages_(new SetupPages(this)),
      appearance_(new Select(pages_)), provider_(new Select(pages_)), model_(new Select(pages_)),
      apps_(new CheckList(pages_, tr("Apps to connect"))), imports_(new CheckList(pages_, tr("Sources to import"))),
      back_(button(this, tr("Back"), Variant::Outline)), skip_(button(this, tr("Skip"), Variant::Ghost)),
      next_(button(this, tr("Next"))) {
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Welcome and setup"));
    setFocusPolicy(Qt::StrongFocus);
    new detail::FocusRing(*this);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    auto* title = label(this, tr("Workspace setup"), Role::CardForeground);
    type(title, 14, QFont::DemiBold);
    title->setMinimumHeight(20);
    header->addWidget(title, 1);
    heading_->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
    header->addWidget(heading_);
    layout->addLayout(header);
    auto* progress = new QHBoxLayout;
    progress->setSpacing(0);
    for (int i = 0; i <= int(Step::Import); ++i) {
        const auto step = static_cast<Step>(i);
        auto* stop = new StepMarker(stepName(step), this);
        connect(stop, &Button::clicked, this, [this, step] { goBackTo(step); });
        progress->addWidget(stop, 1);
        stops_.append(stop);
    }
    layout->addLayout(progress);
    type(description_, 14, QFont::DemiBold);
    description_->setMinimumHeight(20);
    layout->addWidget(description_);
    auto* welcome = new Card(pages_);
    welcome->setTitle(tr("Plan, build and review"));
    welcome->setDescription(tr("Organize tasks on the board, open a thread to work on a task, and schedule a reminder to follow up."));
    pages_->addWidget(welcome);
    appearance_->setAccessibleName(tr("Appearance"));
    appearance_->addItem(tr("System"), QStringLiteral("system"));
    appearance_->addItem(tr("Light"), QStringLiteral("light"));
    appearance_->addItem(tr("Dark"), QStringLiteral("dark"));
    appearanceTabs_ = new TaskSwitch(pages_, appearance_, {tr("System"), tr("Light"), tr("Dark")});
    pages_->addWidget(appearanceTabs_);
    auto* providers = new TaskFields(pages_);
    providers->add(tr("Provider"), provider_);
    pages_->addWidget(providers);
    if (inline_) {
        providers->add(tr("Model"), model_);
        pages_->addWidget(new QWidget(pages_)); // Preserve the Step enum's page indexes.
    } else {
        pages_->addWidget(taskField(pages_, tr("Model"), model_));
    }
    pages_->addWidget(apps_);
    pages_->addWidget(imports_);
    pages_->setMaximumHeight(180);
    layout->addWidget(pages_);
    layout->addWidget(error_);
    auto* footer = new QHBoxLayout;
    footer->setSpacing(8);
    footer->addWidget(back_);
    footer->addStretch();
    footer->addWidget(skip_);
    footer->addWidget(next_);
    layout->addLayout(footer);
    connect(back_, &Button::clicked, this, &OnboardingStepper::back);
    connect(next_, &Button::clicked, this, &OnboardingStepper::next);
    connect(skip_, &Button::clicked, this, &OnboardingStepper::skip);
    connect(provider_, &Select::currentIndexChanged, this, [this] {
        QSignalBlocker block(model_);
        model_->clear();
        model_->addItem(tr("Choose a model…"));
        const auto choices = provider_->currentData().toStringList();
        for (const auto& choice : choices)
            if (!choice.trimmed().isEmpty() && model_->findText(choice) == -1) model_->addItem(choice);
        if (inline_) {
            model_->parentWidget()->setVisible(model_->count() > 1);
            if (model_->count() > 1) model_->setCurrentIndex(static_cast<int>(model_->count() / 2));
        }
        if (current_ == Step::Model && model_->count() < 2) showStep(Step::Provider);
        else refresh();
    });
    connect(appearance_, &Select::currentIndexChanged, this, [this] { refresh(); });
    connect(model_, &Select::currentIndexChanged, this, [this] { refresh(); });
    connect(apps_, &QListWidget::itemChanged, this, [this] { refresh(); });
    connect(imports_, &QListWidget::itemChanged, this, [this] { refresh(); });
    setProviders({});
    showStep(inline_ ? Step::Appearance : Step::Welcome);
    detail::tabInLayoutOrder(*this);
}

void OnboardingStepper::setProviders(const QList<Provider>& providers) {
    const auto previous = provider();
    const auto previousModel = model();
    {
        QSignalBlocker block(provider_);
        provider_->clear();
        provider_->addItem(tr("Choose a provider…"));
        for (const auto& entry : providers) {
            if (!entry.name.trimmed().isEmpty() && provider_->findText(entry.name) == -1)
                provider_->addItem(entry.name, entry.models);
        }
        provider_->setCurrentIndex(-1);
    }
    const int first = inline_ && provider_->count() > 1 ? 1 : 0;
    provider_->setCurrentIndex(std::max(first, provider_->findText(previous)));
    const int modelIndex = model_->findText(previousModel);
    if (modelIndex > 0 || !inline_) model_->setCurrentIndex(std::max(0, modelIndex));
    if (!previous.isEmpty() && provider().isEmpty() && current_ > Step::Provider) showStep(Step::Provider);
}

void OnboardingStepper::setApps(const QStringList& apps) {
    setChoices(*apps_, apps);
    if (current_ == Step::Apps && !apps_->count()) showStep(!inline_ && model_->count() > 1 ? Step::Model : Step::Provider);
    else refresh();
}

void OnboardingStepper::setImportSources(const QStringList& sources) {
    setChoices(*imports_, sources);
    if (current_ == Step::Import && !imports_->count()) showStep(steps().last());
    else refresh();
}

void OnboardingStepper::setValidator(std::function<QString(Step)> validator) {
    validator_ = std::move(validator);
}

QList<OnboardingStepper::Step> OnboardingStepper::steps() const {
    QList<Step> result{Step::Appearance, Step::Provider};
    if (!inline_) result.prepend(Step::Welcome);
    if (!inline_ && model_->count() > 1) result << Step::Model;
    if (apps_->count()) result << Step::Apps;
    if (imports_->count()) result << Step::Import;
    return result;
}

QString OnboardingStepper::appearance() const { return appearance_->currentData().toString(); }
QString OnboardingStepper::provider() const { return provider_->currentIndex() > 0 ? provider_->currentText() : QString{}; }
QString OnboardingStepper::model() const { return model_->currentIndex() > 0 ? model_->currentText() : QString{}; }
QStringList OnboardingStepper::selectedApps() const { return checkedNames(*apps_); }
QStringList OnboardingStepper::selectedImports() const { return checkedNames(*imports_); }

void OnboardingStepper::setBusy(bool busy) {
    if (busy_ == busy) return;
    busy_ = busy;
    refresh(error());
}

void OnboardingStepper::refresh(const QString& error) {
    const auto path = steps();
    const auto index = path.indexOf(current_);
    const bool active = !busy_ && !complete_;
    pages_->setEnabled(active);
    back_->setEnabled(active && index > 0);
    skip_->setVisible((!inline_ && current_ == Step::Provider) || current_ == Step::Apps || current_ == Step::Import);
    skip_->setEnabled(active);
    next_->setText(complete_ ? tr("Finished") : busy_ ? tr("Working…")
                    : index + 1 == path.size() ? tr("Finish") : tr("Next"));
    next_->setEnabled(active);
    heading_->setText(tr("Step %1 of %2").arg(index + 1).arg(path.size()));
    for (int i = 0; i < stops_.size(); ++i) {
        const auto step = static_cast<Step>(i);
        const auto position = path.indexOf(step);
        auto* stop = stops_.at(i);
        stop->setVisible(position >= 0);
        static_cast<StepMarker*>(stop)->setPosition(static_cast<int>(position), static_cast<int>(index), static_cast<int>(path.size()));
        stop->setEnabled(active && position >= 0 && position < index);
        stop->setAccessibleName(step == current_ ? tr("Current: %1").arg(stepName(step))
                                : position < index ? tr("Go back to %1").arg(stepName(step)) : stepName(step));
    }
    error_->setText(error);
    error_->setVisible(!error.isEmpty());
    next_->setAccessibleDescription(error);
    provider_->setInvalid(current_ == Step::Provider && !error.isEmpty());
    model_->setInvalid(current_ == Step::Model && !error.isEmpty());
}

void OnboardingStepper::showStep(Step step) {
    const bool changed = current_ != step;
    current_ = step;
    pages_->setCurrentIndex(static_cast<int>(step));
    pages_->updateGeometry();
    QWidget* focus = next_;
    switch (step) {
    case Step::Welcome:
        description_->setText(tr("Set up your workspace. You can change these choices later."));
        break;
    case Step::Appearance:
        description_->setText(tr("Choose your workspace appearance"));
        focus = appearanceTabs_;
        break;
    case Step::Provider:
        description_->setText(inline_ ? tr("Choose a model provider") : tr("Choose a provider, or skip to connect later."));
        focus = provider_;
        break;
    case Step::Model:
        description_->setText(tr("Pick the default model for %1.").arg(provider()));
        focus = model_;
        break;
    case Step::Apps:
        description_->setText(tr("Which apps would you like to add?"));
        focus = apps_;
        break;
    case Step::Import:
        description_->setText(tr("What would you like to import?"));
        focus = imports_;
        break;
    }
    refresh();
    if (isVisible()) focus->setFocus(Qt::TabFocusReason);
    if (changed) emit currentStepChanged(current_);
}

bool OnboardingStepper::next() { return advance(false); }
bool OnboardingStepper::skip() { return advance(true); }

bool OnboardingStepper::advance(bool skipStep) {
    if (busy_ || complete_) return false;
    if (skipStep) {
        switch (current_) {
        case Step::Provider: provider_->setCurrentIndex(0); break;
        case Step::Apps: clearChoices(*apps_); break;
        case Step::Import: clearChoices(*imports_); break;
        default: return false;
        }
    } else {
        QString problem;
        if (current_ == Step::Provider && provider().isEmpty()) problem = tr("Select a provider or skip this step.");
        else if ((current_ == Step::Model || (inline_ && current_ == Step::Provider && model_->count() > 1))
                 && model().isEmpty()) problem = tr("Choose a default model.");
        else if (!inline_ && current_ == Step::Apps && selectedApps().isEmpty()) problem = tr("Select an app or skip this step.");
        else if (!inline_ && current_ == Step::Import && selectedImports().isEmpty()) problem = tr("Select a source or skip this step.");
        else if (validator_) problem = validator_(current_);
        if (!problem.isEmpty()) {
            refresh(problem);
            return false;
        }
    }
    const auto path = steps();
    const auto index = path.indexOf(current_);
    const Step previous = current_;
    if (index + 1 == path.size()) {
        complete_ = true;
        refresh();
        emit stepCompleted(previous, skipStep);
        emit completed();
    } else {
        showStep(path.at(index + 1));
        emit stepCompleted(previous, skipStep);
    }
    return true;
}

bool OnboardingStepper::back() {
    const auto path = steps();
    const auto index = path.indexOf(current_);
    return index > 0 && goBackTo(path.at(index - 1));
}

bool OnboardingStepper::goBackTo(Step step) {
    if (busy_ || complete_ || step >= current_ || !steps().contains(step)) return false;
    showStep(step);
    return true;
}

void OnboardingStepper::restart() {
    if (busy_) return;
    complete_ = false;
    appearance_->setCurrentIndex(0);
    provider_->setCurrentIndex(inline_ && provider_->count() > 1 ? 1 : 0);
    clearChoices(*apps_);
    clearChoices(*imports_);
    showStep(inline_ ? Step::Appearance : Step::Welcome);
}

void OnboardingStepper::keyPressEvent(QKeyEvent* event) {
    if (event->modifiers() == Qt::NoModifier) {
        if (event->key() == Qt::Key_Escape && current_ != Step::Welcome) {
            event->accept();
            if (!event->isAutoRepeat()) back();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            event->accept();
            if (!event->isAutoRepeat()) next();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

} // namespace shadcn
