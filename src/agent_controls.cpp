// SPDX-License-Identifier: MIT
#include <shadcn/agent_controls.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/werk_icons.hpp>

#include "focus_ring.hpp"
#include "kept_colour.hpp"

#include <QButtonGroup>
#include <QDateTime>
#include <QMouseEvent>
#include <QPainterPath>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <algorithm>

namespace shadcn {
namespace {
using detail::ringAlpha;
using detail::ringColor;
using detail::ringTheme;

QLabel* line(QWidget* parent, const QString& text = {}, bool strong = false) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(true);
    auto policy = label->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Ignored);
    label->setSizePolicy(policy);
    auto font = label->font();
    font.setPixelSize(strong ? 14 : 12);
    if (strong) font.setWeight(QFont::DemiBold);
    label->setFont(font);
    if (!strong) detail::keepColour(*label, *parent, QPalette::WindowText, [](const QWidget& w) {
        return ringColor(ringTheme(w), Role::MutedForeground);
    });
    return label;
}

Button* button(QWidget* parent, const QString& label, const QString& icon, Variant variant, bool iconOnly = false) {
    auto* b = new Button(iconOnly ? QString{} : QString(label).replace('&', "&&"), parent);
    b->setAccessibleName(label);
    b->setVariant(variant);
    b->setButtonSize(iconOnly ? ButtonSize::IconSm : ButtonSize::Sm);
    if (!icon.isEmpty()) b->setIcon(werkIcon(icon));
    if (iconOnly) b->setToolTip(label);
    return b;
}

template<class T>
int indexOfId(const QList<T>& items, const QString& id) {
    const auto it = std::ranges::find(items, id, &T::id);
    return it == items.end() ? -1 : static_cast<int>(it - items.begin());
}

bool validItems(const auto& items, auto label) {
    QSet<QString> ids;
    for (const auto& item : items) {
        if (item.id.trimmed().isEmpty() || ids.contains(item.id) || (item.*label).trimmed().isEmpty()) return false;
        ids.insert(item.id);
    }
    return true;
}

QString statusText(AgentLanes::Status status) {
    using enum AgentLanes::Status;
    switch (status) {
    case Running: return AgentLanes::tr("Running");
    case Waiting: return AgentLanes::tr("Needs you");
    case Done: return AgentLanes::tr("Done");
    case Failed: return AgentLanes::tr("Failed");
    }
    return {};
}

QString duration(qint64 ms) {
    return ms < 60'000 ? AgentLanes::tr("%1s").arg(ms / 1000) : AgentLanes::tr("%1m").arg(ms / 60'000);
}

bool needsReview(const AutonomyDial::Action& action, AutonomyDial::Level level) {
    using enum AutonomyDial::Level;
    return action.pinned || level == AlwaysAsk || (level == IfRisky && action.risk != AutonomyDial::Risk::Safe);
}
} // namespace

// Only the time axis and its marks are custom painted. The inspector also
// reaches very short, overlapping or older tasks without precise pointing.
class AgentLanes::Timeline final : public QWidget {
public:
    explicit Timeline(AgentLanes& owner) : QWidget(&owner), lanes(owner) {
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(tr("Task timeline"));
        setAccessibleDescription(tr("Use arrow keys to browse tasks and F2 to rename."));
        new detail::FocusRing(*this);
        connect(&tick, &QTimer::timeout, this, [this] { update(); });
    }
    QSize sizeHint() const override { return {560, 32 + rowHeight * static_cast<int>(lanes.agents_.size())}; }
    QSize minimumSizeHint() const override { return {120, sizeHint().height()}; }
    qint64 now() const { return fixed ? *fixed : QDateTime::currentMSecsSinceEpoch(); }
    void syncClock() {
        const auto* style = Style::resolve(*this);
        if (fixed || !isVisible() || lanes.tasks_.isEmpty() || (style && style->motion() == MotionPolicy::Reduced))
            tick.stop();
        else if (!tick.isActive()) tick.start(1000);
        update();
    }
    std::optional<qint64> fixed;
    qint64 span = 30 * 60'000;
private:
    static constexpr int rowHeight = 52;
    AgentLanes& lanes;
    QTimer tick;
    QList<QRect> blocks;

    bool event(QEvent* event) override {
        const bool result = QWidget::event(event);
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::StyleChange)
            syncClock();
        return result;
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            for (auto i = blocks.size(); i-- > 0;) {
                if (blocks.at(i).contains(event->position().toPoint()) && i < lanes.tasks_.size()) {
                    lanes.selectTask(lanes.tasks_.at(i).id);
                    return;
                }
            }
        }
        QWidget::mousePressEvent(event);
    }
    void paintEvent(QPaintEvent*) override {
        const auto& theme = ringTheme(*this);
        const bool dark = theme.mode() == ColorMode::Dark;
        const auto muted = ringColor(theme, Role::MutedForeground);
        const auto ink = ringColor(theme, Role::CardForeground);
        const auto rule = ringColor(theme, Role::Border);
        const QColor live = dark ? QColor(122, 186, 255) : QColor(28, 98, 196);
        const QColor waiting = dark ? QColor(255, 183, 95) : QColor(157, 82, 9);
        const int left = width() < 460 ? 44 : std::min(178, width() / 4);
        const int track = std::max(1, width() - left - 8);
        const auto visual = [this](QRect r) { return QStyle::visualRect(layoutDirection(), rect(), r); };
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto f = font();
        const auto text = [&](QRect area, const QString& value, QColor color, int px, bool bold = false) {
            f.setPixelSize(px);
            f.setWeight(bold ? QFont::DemiBold : QFont::Normal);
            p.setFont(f);
            p.setPen(color);
            p.drawText(visual(area), Qt::AlignLeading | Qt::AlignVCenter,
                       p.fontMetrics().elidedText(value, Qt::ElideRight, area.width()));
        };
        const int ticks = track < 360 ? 3 : 6;
        for (int i = 0; i <= ticks; ++i) {
            const int x = left + track * i / ticks;
            const auto axis = visual({x, 24, 1, height() - 28});
            p.fillRect(axis, i == ticks ? live : rule);
            if (i == ticks) text({x - 26, 0, 32, 20}, tr("Now"), live, 11, true);
            else text({x, 0, track / ticks - 4, 20}, QStringLiteral("−") + duration(span / ticks * (ticks - i)), muted, 11);
        }
        for (int i = 0; i < lanes.agents_.size(); ++i) {
            const auto& agent = lanes.agents_.at(i);
            const int y = 24 + rowHeight * i;
            const auto tile = visual({4, y + 11, 30, 30});
            p.setPen(Qt::NoPen);
            p.setBrush(ringColor(theme, Role::Muted));
            p.drawRoundedRect(tile, 9, 9);
            f.setPixelSize(12);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(ink);
            p.drawText(tile, Qt::AlignCenter, agent.name.simplified().left(2).toUpper());
            if (left > 44) {
                text({42, y + (agent.model.isEmpty() ? 16 : 7), left - 48, 20}, agent.name, ink, 13, true);
                text({42, y + 27, left - 48, 17}, agent.model, muted, 11);
            }
            if (i) p.fillRect(0, y, width(), 1, rule);
        }
        const auto instant = now();
        const auto at = [&](qint64 time) {
            const auto age = (static_cast<double>(instant) - static_cast<double>(time)) / static_cast<double>(span);
            return left + qRound(track * std::clamp(1.0 - age, 0.0, 1.0));
        };
        const auto& tasks = lanes.tasks_;
        blocks.fill({}, tasks.size());
        for (int i = 0; i < tasks.size(); ++i) {
            const auto& task = tasks.at(i);
            const auto end = task.endMs.value_or(instant);
            if (task.startMs > instant || static_cast<double>(instant) - static_cast<double>(end) >= static_cast<double>(span)) continue;
            const int x = std::min(at(task.startMs) + 2, left + track - 10);
            const int y = 34 + rowHeight * indexOfId(lanes.agents_, task.agentId);
            blocks[i] = visual({x, y, std::max(8, at(end) - x - 2), 32});
        }
        const bool rtl = isRightToLeft();
        for (int i = 0; i < tasks.size(); ++i) {
            if (blocks.at(i).isEmpty() || tasks.at(i).handoffTo.isEmpty()) continue;
            const int j = indexOfId(tasks, tasks.at(i).handoffTo);
            if (j < 0 || blocks.at(j).isEmpty()) continue;
            const auto a = blocks.at(i), b = blocks.at(j);
            const QPoint start(rtl ? a.left() : a.right(), a.center().y());
            const QPoint end(rtl ? b.right() : b.left(), b.center().y());
            const QPoint bend(rtl ? -26 : 26, 0);
            QPainterPath path(start);
            path.cubicTo(start + bend, end - bend, end);
            p.setPen(QPen(muted, 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        }
        for (int i = 0; i < tasks.size(); ++i) {
            const auto box = blocks.at(i);
            if (box.isEmpty()) continue;
            const auto& task = tasks.at(i);
            const auto color = task.status == Status::Waiting ? waiting : task.status == Status::Running ? live :
                               task.status == Status::Failed ? ringColor(theme, Role::Destructive) : muted;
            p.setPen(i == lanes.current_ ? QPen(color, 1.5) : QPen(Qt::NoPen));
            p.setBrush(ringAlpha(color, dark ? .21 : .12));
            p.drawRoundedRect(box, 7, 7);
            if (box.width() < 24) continue;
            const auto icon = task.status == Status::Waiting ? "shield" : task.status == Status::Running ? "play" :
                              task.status == Status::Failed ? "circle-x" : "check";
            p.setPen(color);
            werkIcon(icon).paint(&p, {rtl ? box.right() - 18 : box.left() + 5, box.y() + 9, 14, 14});
            if (box.width() > 46) text(visual(box).adjusted(24, 0, -5, 0), task.title, color, 12, true);
        }
    }
};

AgentLanes::AgentLanes(QWidget* parent) : Card(parent) {
    setTitle(tr("Agent activity"));
    summary_ = line(this);
    content().addWidget(summary_);
    timeline_ = new Timeline(*this);
    content().addWidget(timeline_);
    setFocusProxy(timeline_);
    inspector_ = new QWidget(this);
    auto* panel = new QVBoxLayout(inspector_);
    panel->setContentsMargins(0, 0, 0, 0);
    panel->setSpacing(5);
    auto* nav = new QHBoxLayout;
    context_ = line(inspector_);
    previous_ = button(inspector_, tr("Previous task"), "chevron-left", Variant::Outline, true);
    next_ = button(inspector_, tr("Next task"), "chevron-right", Variant::Outline, true);
    nav->addWidget(context_, 1);
    nav->addWidget(previous_);
    nav->addWidget(next_);
    panel->addLayout(nav);
    auto* title = new QHBoxLayout;
    name_ = line(inspector_, {}, true);
    editor_ = new Input(inspector_);
    editor_->setAccessibleName(tr("Task title"));
    edit_ = button(inspector_, tr("Rename task"), "pencil", Variant::Ghost, true);
    title->addWidget(name_, 1);
    title->addWidget(editor_, 1);
    title->addWidget(edit_);
    panel->addLayout(title);
    detail_ = line(inspector_);
    panel->addWidget(detail_);
    auto* actions = new QHBoxLayout;
    reject_ = button(inspector_, tr("Reject"), "x", Variant::Outline);
    approve_ = button(inspector_, tr("Approve"), "check", Variant::Default);
    actions->addStretch();
    actions->addWidget(reject_);
    actions->addWidget(approve_);
    panel->addLayout(actions);
    content().addWidget(inspector_);
    connect(previous_, &Button::clicked, this, [this] { browse(-1); });
    connect(next_, &Button::clicked, this, [this] { browse(1); });
    connect(approve_, &Button::clicked, this, [this] { decide(currentTaskId(), true); });
    connect(reject_, &Button::clicked, this, [this] { decide(currentTaskId(), false); });
    connect(edit_, &Button::clicked, this, [this] {
        if (editor_->isHidden()) edit(true);
        else if (!renameTask(currentTaskId(), editor_->text())) editor_->setError(tr("Enter a task title"));
    });
    connect(editor_, &Input::returnPressed, edit_, &Button::click);
    refresh();
}

bool AgentLanes::setLanes(const QList<Agent>& agents, const QList<Task>& tasks) {
    if (!validItems(agents, &Agent::name) || !validItems(tasks, &Task::title)) return false;
    for (const auto& t : tasks)
        if (indexOfId(agents, t.agentId) < 0 || (t.endMs && *t.endMs < t.startMs)) return false;
    const auto previous = currentTaskId();
    agents_ = agents;
    tasks_ = tasks;
    current_ = indexOfId(tasks_, previous);
    if (current_ < 0 && !tasks_.isEmpty()) {
        const auto waiting = std::ranges::find(tasks, Status::Waiting, &Task::status);
        current_ = waiting == tasks.end() ? 0 : static_cast<int>(waiting - tasks.begin());
    }
    refresh();
    return true;
}

void AgentLanes::setNow(std::optional<qint64> nowMs) {
    timeline_->fixed = nowMs;
    timeline_->syncClock();
}
void AgentLanes::setSpan(qint64 milliseconds) {
    if (milliseconds <= 0) return;
    timeline_->span = milliseconds;
    refresh();
}
QString AgentLanes::currentTaskId() const { return current_ < 0 ? QString{} : tasks_.at(current_).id; }

bool AgentLanes::selectTask(const QString& id) {
    const int index = indexOfId(tasks_, id);
    if (index < 0) return false;
    if (index == current_) return true;
    current_ = index;
    refresh();
    emit taskSelected(currentTaskId());
    return true;
}
void AgentLanes::browse(int delta) {
    const int target = current_ + delta;
    if (target >= 0 && target < tasks_.size()) selectTask(tasks_.at(target).id);
}
void AgentLanes::keyPressEvent(QKeyEvent* event) {
    if (!editor_->isHidden()) {
        if (event->key() == Qt::Key_Escape) { edit(false); timeline_->setFocus(); return; }
    } else if (current_ >= 0) {
        switch (event->key()) {
        case Qt::Key_F2: edit(true); return;
        case Qt::Key_Left: browse(isRightToLeft() ? 1 : -1); return;
        case Qt::Key_Right: browse(isRightToLeft() ? -1 : 1); return;
        case Qt::Key_Home: selectTask(tasks_.first().id); return;
        case Qt::Key_End: selectTask(tasks_.last().id); return;
        }
    }
    Card::keyPressEvent(event);
}
void AgentLanes::edit(bool enabled) {
    const bool waiting = current_ >= 0 && tasks_.at(current_).status == Status::Waiting;
    approve_->setVisible(waiting && !enabled);
    reject_->setVisible(waiting && !enabled);
    edit_->setIcon(werkIcon(enabled ? "check" : "pencil"));
    edit_->setAccessibleName(enabled ? tr("Save title") : tr("Rename task"));
    edit_->setToolTip(edit_->accessibleName());
    editor_->setVisible(enabled);
    name_->setVisible(!enabled);
    if (enabled) {
        editor_->setError({});
        editor_->setText(name_->text());
        editor_->selectAll();
        editor_->setFocus();
    }
}
bool AgentLanes::renameTask(const QString& id, const QString& title) {
    const int index = indexOfId(tasks_, id);
    const auto clean = title.trimmed();
    if (index < 0 || clean.isEmpty()) return false;
    const bool changed = tasks_.at(index).title != clean;
    tasks_[index].title = clean;
    refresh();
    if (changed) emit taskRenamed(id, clean);
    return true;
}
bool AgentLanes::decide(const QString& id, bool approve) {
    const int index = indexOfId(tasks_, id);
    if (index < 0 || tasks_.at(index).status != Status::Waiting) return false;
    auto& task = tasks_[index];
    task.status = approve ? Status::Running : Status::Failed;
    if (approve) task.endMs.reset();
    else task.endMs = std::max(task.startMs, timeline_->now());
    refresh();
    if (approve) emit taskApproved(id);
    else emit taskRejected(id);
    return true;
}
void AgentLanes::refresh() {
    const auto running = std::ranges::count(tasks_, Status::Running, &Task::status);
    const auto waiting = std::ranges::count(tasks_, Status::Waiting, &Task::status);
    summary_->setText(tasks_.isEmpty() ? tr("No tasks in the queue") :
                      tr("%1 running  ·  %2 waiting  ·  Last %3").arg(running).arg(waiting).arg(duration(timeline_->span)));
    timeline_->setVisible(!agents_.isEmpty());
    timeline_->updateGeometry();
    timeline_->syncClock();
    inspector_->setVisible(current_ >= 0);
    edit(false);
    if (current_ < 0) return;
    const auto& t = tasks_.at(current_);
    const auto& a = agents_.at(indexOfId(agents_, t.agentId));
    context_->setText(tr("%1 / %2  ·  %3  ·  %4").arg(current_ + 1).arg(tasks_.size()).arg(a.name, statusText(t.status)));
    previous_->setEnabled(current_ > 0);
    next_->setEnabled(current_ + 1 < tasks_.size());
    name_->setText(t.title);
    detail_->setText(t.detail);
    detail_->setVisible(!t.detail.isEmpty());
    timeline_->setAccessibleName(context_->text() + ": " + t.title);
}

AutonomyDial::AutonomyDial(QWidget* parent) : Card(parent), levels_(new QButtonGroup(this)) {
    setTitle(tr("Agent permissions"));
    auto* segments = new QHBoxLayout;
    segments->setSpacing(4);
    const QStringList labels{tr("Always ask"), tr("If risky"), tr("Full auto")};
    const QStringList names{"alwaysAsk", "ifRisky", "fullAuto"};
    for (int i = 0; i < labels.size(); ++i) {
        auto* b = button(this, labels.at(i), {}, Variant::Ghost);
        b->setObjectName(names.at(i));
        b->setCheckable(true);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setMinimumHeight(32);
        b->installEventFilter(this);
        levels_->addButton(b, i);
        segments->addWidget(b, 1);
    }
    connect(levels_, &QButtonGroup::idClicked, this, [this](int n) { setLevel(static_cast<Level>(n)); });
    content().addLayout(segments);
    hint_ = line(this);
    content().addWidget(hint_);
    for (int i = 0; i < 2; ++i) {
        auto& group = groups_[i];
        auto* head = new QHBoxLayout;
        head->addWidget(line(this, i ? tr("Asks you first") : tr("Runs on its own"), true), 1);
        group.count = new Badge({}, this);
        group.count->setVariant(Variant::Secondary);
        head->addWidget(group.count);
        content().addLayout(head);
        group.rows = new QVBoxLayout;
        group.rows->setSpacing(5);
        content().addLayout(group.rows);
        group.empty = line(this, i ? tr("No actions need review.") : tr("No automatic actions."));
        group.rows->addWidget(group.empty);
    }
    regroup();
}

bool AutonomyDial::setActions(const QList<Action>& actions) {
    if (!validItems(actions, &Action::label)) return false;
    for (auto* pin : std::as_const(pins_)) {
        pin->disconnect(this);
        pin->parentWidget()->hide();
        pin->parentWidget()->deleteLater();
    }
    pins_.clear();
    actions_ = actions;
    for (const auto& action : actions) {
        auto* card = new Card(this);
        card->layout()->setContentsMargins(0, 8, 0, 8);
        card->content().setContentsMargins(10, 0, 6, 0);
        auto* row = new QHBoxLayout;
        row->setSpacing(7);
        auto* labels = new QVBoxLayout;
        labels->setSpacing(2);
        labels->addWidget(line(card, action.label, true));
        if (!action.detail.isEmpty()) labels->addWidget(line(card, action.detail));
        row->addLayout(labels, 1);
        if (action.risk != Risk::Safe) {
            const bool danger = action.risk == Risk::Destructive;
            auto* risk = new Badge(danger ? tr("Destructive") : tr("Risky"), card);
            risk->setVariant(danger ? Variant::Destructive : Variant::Secondary);
            row->addWidget(risk);
        }
        auto* pin = button(card, tr("Always ask"), "pin", Variant::Ghost, true);
        pin->setCheckable(true);
        connect(pin, &Button::clicked, this, [this, id = action.id](bool checked) { setPinned(id, checked); });
        pins_.append(pin);
        row->addWidget(pin);
        card->content().addLayout(row);
        if (!action.icon.isEmpty()) {
            auto* glyph = new QLabel(card);
            glyph->setPixmap(werkIcon(action.icon).pixmap(16, 16));
            glyph->setFixedSize(16, 16);
            row->insertWidget(0, glyph);
        }
    }
    regroup();
    return true;
}

bool AutonomyDial::asksFirst(const QString& id) const {
    const int i = indexOfId(actions_, id);
    return i < 0 || needsReview(actions_.at(i), level_);
}
bool AutonomyDial::setPinned(const QString& id, bool pinned) {
    const int i = indexOfId(actions_, id);
    if (i < 0) return false;
    if (actions_.at(i).pinned != pinned) {
        actions_[i].pinned = pinned;
        regroup();
        emit pinnedChanged(id, pinned);
    }
    return true;
}
void AutonomyDial::setLevel(Level level) {
    if (level == level_ || level < Level::AlwaysAsk || level > Level::FullAuto) return;
    level_ = level;
    regroup();
    emit levelChanged(level);
}
bool AutonomyDial::moveLevel(int key) {
    int n = static_cast<int>(level_);
    switch (key) {
    case Qt::Key_Home: n = 0; break;
    case Qt::Key_End: n = 2; break;
    case Qt::Key_Left: n += isRightToLeft() ? 1 : -1; break;
    case Qt::Key_Right: n += isRightToLeft() ? -1 : 1; break;
    case Qt::Key_Up: --n; break;
    case Qt::Key_Down: ++n; break;
    default: return false;
    }
    n = std::clamp(n, 0, 2);
    levels_->button(n)->setFocus(Qt::TabFocusReason);
    setLevel(static_cast<Level>(n));
    return true;
}
bool AutonomyDial::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress && moveLevel(static_cast<QKeyEvent*>(event)->key())) return true;
    return Card::eventFilter(watched, event);
}
void AutonomyDial::keyPressEvent(QKeyEvent* event) {
    if (!moveLevel(event->key())) Card::keyPressEvent(event);
}
void AutonomyDial::regroup() {
    const int selected = static_cast<int>(level_);
    for (int i = 0; i < 3; ++i) {
        auto* b = static_cast<Button*>(levels_->button(i));
        b->setVariant(selected == i ? Variant::Default : Variant::Secondary);
        b->setFocusPolicy(selected == i ? Qt::StrongFocus : Qt::ClickFocus);
    }
    levels_->button(selected)->setChecked(true);
    setFocusProxy(levels_->button(selected));
    hint_->setText(level_ == Level::AlwaysAsk ? tr("Review every action before it runs.") :
                   level_ == Level::IfRisky ? tr("Review risky and pinned actions first.") :
                                             tr("Only pinned actions wait for your approval."));
    int counts[2]{};
    for (int i = 0; i < actions_.size(); ++i) {
        const auto& action = actions_.at(i);
        auto* pin = pins_.at(i);
        pin->setChecked(action.pinned);
        pin->setVariant(action.pinned ? Variant::Default : Variant::Ghost);
        pin->setToolTip(action.pinned ? tr("Unpin and follow the level") : tr("Pin to always ask"));
        pin->setAccessibleName(pin->toolTip() + ": " + action.label);
        const int group = needsReview(action, level_) ? 1 : 0;
        auto* row = pin->parentWidget();
        groups_[1 - group].rows->removeWidget(row);
        groups_[group].rows->insertWidget(counts[group]++, row);
        row->show();
    }
    for (int i = 0; i < 2; ++i) {
        groups_[i].count->setText(QString::number(counts[i]));
        groups_[i].empty->setVisible(!counts[i]);
    }
}

DecisionInbox::DecisionInbox(QWidget* parent) : Card(parent) {
    heading_ = line(this, {}, true);
    content().addWidget(heading_);
    list_ = new Accordion(this);
    list_->setAllowsMultiple(true);
    content().addWidget(list_);
    receipt_ = line(this);
    receipt_->hide();
    content().addWidget(receipt_);
    refresh();
}

bool DecisionInbox::setDecisions(const QList<Decision>& decisions) {
    if (!validItems(decisions, &Decision::title)) return false;
    for (const auto& d : decisions)
        if (d.primary.trimmed().isEmpty() || d.secondary.trimmed().isEmpty()) return false;
    for (auto* item : list_->items()) {
        list_->removeItem(*item);
        item->hide();
        item->deleteLater();
    }
    decisions_ = decisions;
    receipt_->hide();
    for (const auto& d : decisions) {
        auto& item = list_->addItem(QString(d.title).replace('&', "&&"));
        item.trigger().setAccessibleName(d.title);
        item.trigger().setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        if (!d.detail.isEmpty()) item.content().addWidget(line(&item, d.detail));
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        for (bool positive : {true, false}) {
            const auto& label = positive ? d.primary : d.secondary;
            auto* b = button(&item, fontMetrics().elidedText(label, Qt::ElideRight, 94), positive ? "check" : "x",
                             positive ? Variant::Default : Variant::Outline);
            b->setAccessibleName(label + ": " + d.title);
            connect(b, &Button::clicked, &item, [this, id = d.id, positive] { answer(id, positive); });
            row->addWidget(b);
        }
        row->addStretch();
        item.content().addLayout(row);
        item.setExpanded(!d.collapsed);
        connect(&item, &AccordionItem::expandedChanged, this, [this, id = d.id](bool open) {
            const int i = indexOfId(decisions_, id);
            if (i < 0) return;
            decisions_[i].collapsed = !open;
            if (open) emit previewed(id);
        });
    }
    refresh();
    return true;
}

bool DecisionInbox::preview(const QString& id) {
    const int i = indexOfId(decisions_, id);
    if (i < 0) return false;
    auto* item = list_->items().at(i);
    if (item->isExpanded()) emit previewed(id);
    else item->setExpanded(true);
    return true;
}
bool DecisionInbox::approve(const QString& id) { return answer(id, true); }
bool DecisionInbox::reject(const QString& id) { return answer(id, false); }
bool DecisionInbox::answer(QString id, bool approve) {
    const int i = indexOfId(decisions_, id);
    if (i < 0) return false;
    const auto decision = decisions_.takeAt(i);
    auto* item = list_->items().at(i);
    const bool focused = item->isAncestorOf(QApplication::focusWidget());
    list_->removeItem(*item);
    item->hide();
    item->deleteLater();
    receipt_->setText(tr("%1  ·  %2").arg(approve ? decision.primary : decision.secondary, decision.title));
    receipt_->show();
    const auto remaining = list_->items();
    for (int j = 0; j < decisions_.size(); ++j) {
        if (!decisions_.at(j).collapsed) continue;
        decisions_[j].collapsed = false;
        const QSignalBlocker quiet(remaining.at(j));
        remaining.at(j)->setExpanded(true);
        break;
    }
    if (focused && !remaining.isEmpty()) remaining.at(std::min(i, static_cast<int>(remaining.size()) - 1))->trigger().setFocus();
    refresh();
    if (approve) emit approved(id);
    else emit rejected(id);
    return true;
}
void DecisionInbox::refresh() {
    heading_->setText(decisions_.isEmpty() ? tr("All caught up") :
                      decisions_.size() == 1 ? tr("1 decision pending") : tr("%1 decisions pending").arg(decisions_.size()));
    list_->setVisible(!decisions_.isEmpty());
}

} // namespace shadcn
