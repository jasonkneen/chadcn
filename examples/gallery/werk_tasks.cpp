// SPDX-License-Identifier: MIT
#include <shadcn/werk_icons.hpp>
#include <shadcn/werk_tasks.hpp>

#include <QPainter>
#include <QStyledItemDelegate>
#include <QTimer>
#include <algorithm>

namespace gallery {
namespace {
using namespace shadcn;

QLabel* heading(const QString& title, QWidget* parent) {
    auto* label = new Label(title, parent);
    auto font = label->font();
    font.setPixelSize(14);
    font.setWeight(QFont::DemiBold);
    label->setFont(font);
    label->setMinimumHeight(20);
    label->setWordWrap(true);
    return label;
}

QLabel* muted(const QString& text, QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    auto font = label->font();
    font.setPixelSize(12);
    label->setFont(font);
    return label;
}

Card* taskBox(QWidget* parent) {
    auto* card = new Card(parent);
    auto font = card->font();
    font.setPixelSize(13);
    card->setFont(font);
    card->layout()->setContentsMargins(0, 15, 0, 15);
    card->layout()->setSpacing(12);
    card->content().setContentsMargins(15, 0, 15, 0);
    return card;
}

// Route Escape, outside click and the sheet's close button through the same
// unsaved-changes check as the editor's own close action.
class DetailSheet final : public Sheet {
  public:
    explicit DetailSheet(QWidget* parent) : Sheet(Side::Right, parent), editor(new TaskDetailPanel(&panel())) {
        setTitle(tr("Task details"));
        setContentWidth(420);
        setCloseButtonVisible(false);
        content().addWidget(editor);
        connect(editor, &TaskDetailPanel::closeRequested, this, &Sheet::accept);
    }
    void reject() override { editor->requestClose(); }
    TaskDetailPanel* editor;
};

QWidget* boardDemo(QWidget* parent) {
    auto* root = new QWidget(parent);
    auto* layout = new QVBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);
    auto* link = new Button(QObject::tr("Link tasks"), root);
    auto font = link->font();
    font.setPixelSize(13);
    link->setFont(font);
    link->setIcon(werkIcon("plus"));
    link->setVariant(Variant::Outline);
    link->setButtonSize(ButtonSize::Sm);
    actions->addWidget(heading(QObject::tr("Release board"), root));
    actions->addStretch();
    actions->addWidget(link);
    layout->addLayout(actions);
    auto* board = new KanbanBoard(root);
    board->setCardFields({.source = false});
    board->setStages({{"prepare", "Prepare"}, {"review", "Review", true}, {"done", "Done", false, true}});
    WerkTask docs{"DOC-7", "Update the release notes", "prepare"};
    docs.assignee = "Lou";
    docs.plannedFor = QDate::currentDate().addDays(1);
    docs.checklist = {{"1", "Collect changes", true}, {"2", "Check links"}};
    WerkTask review{"UI-8", "Review keyboard shortcuts", "review", WerkTask::Status::Waiting};
    review.source = "Linear";
    review.key = review.id;
    board->setTasks({docs, review, {"QA-2", "Verify the preview", "done", WerkTask::Status::Done}});
    layout->addWidget(board);

    auto* drawer = new TaskDrawer(root);
    drawer->setWorkspaceName(QObject::tr("Release"));
    WerkTask ticket{"UI-32", "Refresh app icons", "prepare"};
    ticket.source = "Linear";
    ticket.key = ticket.id;
    const QList<WerkTask> tasks{review, ticket, {"DOC-9", "Publish the guide", "prepare"},
                                {"QA-3", "Test upgrades", "prepare"}};
    drawer->setTasks(tasks);
    QObject::connect(link, &Button::clicked, root, [board, drawer] {
        QSet<QString> linked;
        for (const auto& item : board->tasks()) linked.insert(item.id);
        drawer->setLinkedTaskIds(linked);
        drawer->open();
    });
    QObject::connect(drawer, &TaskDrawer::linkRequested, root, [board, drawer, tasks](const QStringList& ids) {
        for (const auto& item : tasks) if (ids.contains(item.id)) board->addTask(item);
        drawer->finishLink();
    });

    auto* sheet = new DetailSheet(root);
    auto* detail = sheet->editor;
    detail->setWorkspaces({"Release", "Design"});
    QObject::connect(board, &KanbanBoard::taskActivated, sheet, [board, sheet, detail](const QString& id) {
        detail->setTask(board->card(id)->task());
        sheet->open();
    });
    QObject::connect(detail, &TaskDetailPanel::saveRequested, root, [board, detail](const WerkTask& task) {
        QTimer::singleShot(250, detail, [board, detail, task] {
            detail->finishSave(board->updateTask(task) ? QString{} : QObject::tr("This task no longer exists."));
        });
    });
    QObject::connect(detail, &TaskDetailPanel::startThreadRequested, sheet, [board, detail](const QString& id) {
        auto item = board->card(id)->task();
        item.threadId = QStringLiteral("demo-") + id;
        item.status = WerkTask::Status::Working;
        board->updateTask(item);
        detail->setTask(item);
    });
    QObject::connect(detail, &TaskDetailPanel::openThreadRequested, sheet, [sheet, detail] {
        auto* preview = new Dialog(sheet);
        preview->setAttribute(Qt::WA_DeleteOnClose);
        preview->setTitle(detail->task().title);
        preview->setDescription(QObject::tr("Demo thread · Working on this task"));
        preview->open();
    });
    QObject::connect(detail, &TaskDetailPanel::deleteRequested, sheet, [board, sheet](const QString& id) {
        board->removeTask(id);
        sheet->accept();
    });
    return root;
}

// Keep list selection and keyboard navigation native. Each message is a
// two-line radio option rather than a highlighted line of concatenated text.
class ScheduleOption final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        return {0, index.row() ? 58 : 52};
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const auto& palette = option.palette;
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const auto box = option.rect.adjusted(0, index.row() ? 6 : 0, 0, 0);
        painter->setPen(selected ? palette.placeholderText().color() : palette.mid().color());
        painter->setBrush(selected ? palette.alternateBase() : palette.base());
        painter->drawRoundedRect(QRectF(box).adjusted(.5, .5, -.5, -.5), 6, 6);
        const bool rtl = option.direction == Qt::RightToLeft;
        const QPoint center(rtl ? box.right() - 17 : box.left() + 17, box.center().y());
        painter->setPen(selected ? palette.highlight().color() : palette.placeholderText().color());
        painter->setBrush(palette.base());
        painter->drawEllipse(center, 6, 6);
        if (selected) {
            painter->setBrush(palette.highlight());
            painter->drawEllipse(center, 3, 3);
        }
        const auto content = box.adjusted(rtl ? 10 : 34, 8, rtl ? -34 : -10, -8);
        auto font = option.font;
        for (int line = 0; line < 2; ++line) {
            font.setPixelSize(line ? 12 : 13);
            painter->setFont(font);
            painter->setPen(line ? palette.placeholderText().color() : palette.text().color());
            const auto text = index.data(line ? Qt::UserRole + 1 : Qt::DisplayRole).toString();
            painter->drawText(QRect(content.left(), content.top() + 18 * line, content.width(), 18),
                              Qt::AlignLeading | Qt::AlignVCenter, painter->fontMetrics().elidedText(text, Qt::ElideRight, content.width()));
        }
        painter->restore();
    }
};

QWidget* scheduleDemo(QWidget* parent) {
    auto* card = taskBox(parent);
    auto* title = new QVBoxLayout;
    title->setSpacing(0);
    title->addWidget(heading(QObject::tr("Thread schedules"), card));
    auto* description = muted(QObject::tr("Choose a local reminder or a repeating message. Ctrl+Enter adds it here."), card);
    title->addWidget(description);
    card->content().addLayout(title);
    auto* picker = new SchedulePicker(WerkTaskLayout::Inline, card);
    picker->pick(SchedulePicker::Preset::In1Hour);
    picker->messageInput().setPlainText(QObject::tr("Check whether the deploy finished"));
    card->content().addWidget(picker);
    card->content().addWidget(new Separator(Qt::Horizontal, card));
    card->content().addWidget(heading(QObject::tr("Upcoming messages"), card));
    auto* upcoming = new QListWidget(card);
    upcoming->setAccessibleName(QObject::tr("Upcoming messages"));
    upcoming->setFrameShape(QFrame::NoFrame);
    upcoming->setItemDelegate(new ScheduleOption(upcoming));
    upcoming->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    upcoming->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* empty = muted(QObject::tr("No upcoming messages."), card);
    auto refresh = [upcoming, empty] {
        const int count = upcoming->count();
        upcoming->setFixedHeight(std::clamp(58 * count - 6, 0, 135));
        upcoming->setVisible(count > 0);
        empty->setVisible(count == 0);
    };
    QObject::connect(upcoming->model(), &QAbstractItemModel::rowsInserted, card, refresh);
    QObject::connect(upcoming->model(), &QAbstractItemModel::rowsRemoved, card, refresh);
    auto* run = new Button(QObject::tr("Run now"), card);
    auto* remove = new Button(QObject::tr("Cancel schedule"), card);
    run->setVariant(Variant::Outline);
    run->setButtonSize(ButtonSize::Sm);
    run->setIcon(werkIcon("play"));
    remove->setVariant(Variant::Ghost);
    remove->setButtonSize(ButtonSize::Sm);
    auto* result = muted({}, card);
    result->hide();
    card->content().addWidget(upcoming);
    card->content().addWidget(empty);
    card->content().addWidget(result);
    card->footer().setContentsMargins(15, 0, 15, 0);
    card->footer().addStretch();
    card->footer().addWidget(remove);
    card->footer().addWidget(run);
    auto insert = [upcoming](const WerkSchedule& value) {
        const auto when = upcoming->locale().toString(value.nextRun(), QLocale::ShortFormat);
        const QStringList kinds{QObject::tr("Once"), QObject::tr("Hourly"), QObject::tr("Daily"),
                                QObject::tr("Weekdays"), QObject::tr("Weekly")};
        const auto detail = kinds.at(static_cast<int>(value.kind)) + QStringLiteral(" · ") + when;
        auto* item = new QListWidgetItem(value.message);
        item->setData(Qt::UserRole, QVariant::fromValue(value));
        item->setData(Qt::UserRole + 1, detail);
        item->setData(Qt::AccessibleDescriptionRole, detail);
        upcoming->insertItem(0, item);
        upcoming->setCurrentItem(item);
    };
    QObject::connect(upcoming, &QListWidget::currentRowChanged, card, [run, remove](int index) {
        run->setEnabled(index >= 0);
        remove->setEnabled(index >= 0);
    });
    insert({QObject::tr("Summarize the release queue"), WerkSchedule::Kind::Weekdays});
    QObject::connect(picker, &SchedulePicker::scheduleRequested, card, [insert, picker, result](const WerkSchedule& value) {
        insert(value);
        picker->finishSave();
        result->setText(QObject::tr("Added to this demo’s schedule."));
        result->show();
    });
    QObject::connect(remove, &Button::clicked, card, [upcoming, result] {
        delete upcoming->takeItem(upcoming->currentRow());
        result->setText(QObject::tr("Schedule cancelled."));
        result->show();
    });
    QObject::connect(run, &Button::clicked, card, [upcoming, result] {
        if (!upcoming->currentItem()) return;
        const auto draft = upcoming->currentItem()->data(Qt::UserRole).value<WerkSchedule>();
        result->setText(QObject::tr("Demo message: %1").arg(draft.message));
        result->show();
        if (draft.kind == WerkSchedule::Kind::Once) delete upcoming->takeItem(upcoming->currentRow());
    });
    return card;
}

QWidget* onboardingDemo(QWidget* parent) {
    auto* card = taskBox(parent);
    auto* setup = new OnboardingStepper(WerkTaskLayout::Inline, card);
    setup->setProviders({{"Managed · automatic model"}, {"Local", {"Small", "Balanced", "Large"}}});
    setup->setApps({"Calendar", "Issues", "Notes"});
    setup->setImportSources({"Editor preferences", "Workspace shortcuts"});
    card->content().addWidget(setup);
    auto* title = heading(QObject::tr("Workspace setup"), card);
    title->hide();
    card->content().addWidget(title);
    auto* result = new Label({}, card);
    result->setWordWrap(true);
    result->hide();
    auto* restart = new Button(QObject::tr("Start over"), card);
    restart->setVariant(Variant::Outline);
    restart->setButtonSize(ButtonSize::Sm);
    restart->setIcon(werkIcon("retry"));
    restart->hide();
    card->content().addWidget(result);
    card->content().addWidget(restart, 0, Qt::AlignLeading);
    QObject::connect(setup, &OnboardingStepper::completed, card, [setup, title, result, restart] {
        title->show();
        QStringList choices{setup->appearanceSelect().currentText(), setup->provider(), setup->model()};
        choices << setup->selectedApps() << setup->selectedImports();
        choices.removeAll(QString{});
        result->setText(QObject::tr("Setup complete: %1").arg(choices.join(QStringLiteral(" · "))));
        result->show();
        setup->hide();
        restart->show();
        restart->setFocus();
    });
    QObject::connect(restart, &Button::clicked, card, [setup, title, result, restart] {
        title->hide();
        restart->hide();
        result->hide();
        setup->show();
        setup->restart();
    });
    return card;
}
} // namespace

QWidget* werkTasks(const QString& name, QWidget* parent) {
    if (name == "werk-board") return boardDemo(parent);
    if (name == "werk-schedule") return scheduleDemo(parent);
    if (name == "werk-onboarding") return onboardingDemo(parent);
    return nullptr;
}
} // namespace gallery
