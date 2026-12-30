// SPDX-License-Identifier: MIT
#include <shadcn/werk_tasks.hpp>

#include <QApplication>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QSignalSpy>
#include <memory>
#include <QTest>

using namespace shadcn;

class WerkTasksTest : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void emptyLaneKeepsDropPadding() {
        KanbanBoard board;
        board.resize(1100, 420);
        board.show();
        QCoreApplication::processEvents();
        int hints = 0;
        for (auto* label : board.findChildren<QLabel*>()) {
            if (!label->isVisible() || label->text() != "Drop a task here") continue;
            ++hints;
            QVERIFY(label->height() >= label->fontMetrics().height() + 24);
            QVERIFY(label->height() >= 44);
        }
        QCOMPARE(hints, board.stages().size());
    }

    void fieldVisibilityPreservesCardsAndRecords() {
        KanbanBoard board;
        WerkTask task{"task-1", "Plan", board.stages().first().id};
        task.assignee = "Morgan";
        QVERIFY(board.addTask(task));
        auto* card = board.card(task.id);
        const auto records = board.tasks();
        auto visible = [card](const QString& text) {
            for (auto* label : card->findChildren<QLabel*>())
                if (label->text() == text && !label->isHidden()) return true;
            return false;
        };
        QVERIFY(visible(task.id) && visible(task.assignee));
        QSignalSpy changes(&board, &KanbanBoard::tasksChanged);
        QCOMPARE(card->property("inspectPart").toString(), "card");
        QLabel* title = nullptr;
        for (auto* label : card->findChildren<QLabel*>())
            if (label->property("inspectPart").toString() == "title" && label->text() == task.title) title = label;
        QVERIFY(title && title->text() == task.title);
        board.setCardFields({.key = false, .assignee = false, .titleSize = 18, .cardGap = 3});
        QCOMPARE(title->font().pixelSize(), 18);
        QCOMPARE(card->content().spacing(), 3);
        QVERIFY(!visible(task.id) && !visible(task.assignee));
        QCOMPARE(card, board.card(task.id));
        QVERIFY(records == board.tasks());
        QCOMPARE(changes.count(), 0);
        board.setCardFields({});
        QCOMPARE(title->font().pixelSize(), 13);
        QVERIFY(visible(task.id) && visible(task.assignee));
    }

    void snapshotsAreAtomicAndPreserveIds() {
        KanbanBoard board;
        QVERIFY(board.setStages({{"a", "Queue"}, {"b", "Build"}}));
        QVERIFY(board.setTasks({{"1", "First", "retired"}, {"2", "Second", "b"}}));
        const auto before = board.tasks();
        QCOMPARE(before[0].stageId, QStringLiteral("a"));
        QSignalSpy changes(&board, &KanbanBoard::tasksChanged);
        QVERIFY(!board.setStages({}));
        QVERIFY(!board.setStages({{"a", "First"}, {"a", "Other"}}));
        QVERIFY(!board.setTasks({{"1", "First"}, {"1", "Second"}}));
        QVERIFY(!board.addTask({"2", "Duplicate"}));
        QVERIFY(!board.moveTask("1", "unknown"));
        QVERIFY(!board.moveTask("2", "a", 5));
        QVERIFY(board.tasks() == before);
        QCOMPARE(changes.count(), 0);
        auto updated = before.last();
        updated.title = "<b>Not HTML</b>";
        updated.checklist.append(WerkTask::Step{"s", "Step"});
        QVERIFY(board.updateTask(updated));
        QVERIFY(board.card("2")->task() == updated);
        QCOMPARE(board.card("2")->accessibleName(), updated.title);
        for (auto* label : board.card("2")->findChildren<QLabel*>())
            if (label->text() == updated.title) QCOMPARE(label->textFormat(), Qt::PlainText);
        QVERIFY(board.setStages({{"a", "Archive"}}));
        QCOMPARE(board.card("2")->task().stageId, QStringLiteral("a"));
        QCOMPARE(changes.count(), 2);
        QVERIFY(board.removeTask("1"));
        QVERIFY(!board.card("1"));
        QCOMPARE(board.tasks().size(), 1);
    }

    void cardActivationAndCompletion() {
        TaskCard card({"1", "Check the release"});
        QSignalSpy opened(&card, &TaskCard::activated);
        QSignalSpy completed(&card, &TaskCard::completionRequested);
        QTest::keyClick(&card, Qt::Key_Space);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.first().first().toString(), QStringLiteral("1"));
        auto* complete = card.findChild<Button*>(QStringLiteral("werkTaskAdvance"));
        QVERIFY(complete);
        complete->click();
        QCOMPARE(completed.count(), 1);
        QCOMPARE(card.task().status, WerkTask::Status::Done);
        complete->click();
        QCOMPARE(card.task().status, WerkTask::Status::InStage);
    }

    void keyboardMovesAndReordersInBothDirections() {
        KanbanBoard board;
        QVERIFY(board.setStages({{"a", "Queue"}, {"b", "Review", true}, {"c", "Done", false, true}}));
        QVERIFY(board.setTasks({{"1", "First", "a"}, {"2", "Second", "a"}}));
        QSignalSpy moved(&board, &KanbanBoard::taskMoved);
        QSignalSpy opened(&board, &KanbanBoard::taskActivated);
        auto* card = board.card("1");
        QVERIFY(card);
        QTest::keyClick(card, Qt::Key_Return);
        QCOMPARE(opened.count(), 1);
        QTest::keyClick(card, Qt::Key_Up, Qt::ControlModifier);
        QTest::keyClick(card, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(moved.count(), 1);
        QCOMPARE(board.tasks().first().id, QStringLiteral("2"));
        QCOMPARE(moved.last().last().toInt(), 1);
        QTest::keyClick(card, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(board.card("1"), card);
        QCOMPARE(card->task().stageId, QStringLiteral("b"));
        QCOMPARE(card->task().status, WerkTask::Status::Waiting);
        board.setLayoutDirection(Qt::RightToLeft);
        QTest::keyClick(card, Qt::Key_Left, Qt::ControlModifier);
        QCOMPARE(card->task().status, WerkTask::Status::Done);
        QTest::keyClick(card, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(card->task().status, WerkTask::Status::SentBack);
        QCOMPARE(moved.count(), 4);
        QSignalSpy created(&board, &KanbanBoard::taskAdded);
        board.newTaskInput().setText("  Third task  ");
        QTest::keyClick(&board.newTaskInput(), Qt::Key_Return);
        QCOMPARE(created.count(), 1);
        const auto added = qvariant_cast<WerkTask>(created.first().first());
        QCOMPARE(added.title, QStringLiteral("Third task"));
        QVERIFY(!added.id.isEmpty());
        QCOMPARE(added.stageId, QStringLiteral("a"));
    }

    void dropInsertsBeforeTargetAndRejectsForeignCards() {
        KanbanBoard board;
        QVERIFY(board.setStages({{"a", "Queue"}, {"b", "Build"}}));
        QVERIFY(board.setTasks({{"1", "First", "a"}, {"2", "Second", "b"}}));
        board.resize(660, 420);
        board.show();
        QCoreApplication::processEvents();
        auto* target = board.card("2");
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        const auto pos = target->mapTo(&board, QPointF(10, 4));
#else
        const auto pos = target->mapTo(&board, QPoint(10, 4));
#endif
        TaskCard foreign({"1", "Same id"});
        std::unique_ptr<QMimeData> wrong(foreign.createDragData());
        QDragEnterEvent bad(pos, Qt::MoveAction, wrong.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&board, &bad);
        QVERIFY(!bad.isAccepted());
        std::unique_ptr<QMimeData> mime(board.card("1")->createDragData());
        QDragEnterEvent enter(pos, Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&board, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(pos, Qt::MoveAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&board, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(board.card("1")->task().stageId, QStringLiteral("b"));
        QCOMPARE(board.tasks().first().id, QStringLiteral("1"));
    }

    void draftEditsCommitOnlyOnSuccess() {
        TaskDetailPanel editor;
        WerkTask original{"id", "Plan"};
        original.workspace = "Unlisted";
        original.checklist = {{"s1", "First"}, {"s2", "Old"}};
        editor.setTask(original);
        editor.setWorkspaces({"Studio", "Team"});
        QVERIFY(editor.draft() == original);
        QSignalSpy requests(&editor, &TaskDetailPanel::saveRequested);
        QSignalSpy saved(&editor, &TaskDetailPanel::saved);
        editor.titleInput().setText("   ");
        editor.save();
        QVERIFY(requests.isEmpty());
        QVERIFY(editor.titleInput().isInvalid());
        editor.titleInput().setText("  Ship it  ");
        editor.notesInput().setPlainText("<a>task</a>\nSecond line");
        editor.plannedDate().setDate(QDate(2030, 3, 2));
        editor.statusSelect().setCurrentIndex(editor.statusSelect().findData(int(WerkTask::Status::Done)));
        editor.checklist().item(0)->setCheckState(Qt::Checked);
        QVERIFY(editor.removeStep("s2"));
        QVERIFY(!editor.removeStep("s2"));
        QVERIFY(!editor.addStep("  "));
        QVERIFY(editor.addStep("  Next  "));
        QVERIFY(editor.isDirty());
        editor.save();
        editor.discard();
        editor.save();
        QVERIFY(editor.isPending());
        QVERIFY(!editor.addStep("Too late"));
        QCOMPARE(requests.count(), 1);
        QVERIFY(editor.task() == original);
        const auto sent = qvariant_cast<WerkTask>(requests.at(0).first());
        QCOMPARE(sent.title, QStringLiteral("Ship it"));
        QCOMPARE(sent.notes, QStringLiteral("<a>task</a>\nSecond line"));
        QCOMPARE(sent.plannedFor, QDate(2030, 3, 2));
        QCOMPARE(sent.status, WerkTask::Status::Done);
        QCOMPARE(sent.checklist.size(), 2);
        QVERIFY(sent.checklist.first().done);
        QCOMPARE(sent.checklist.last().text, QStringLiteral("Next"));
        QVERIFY(!sent.checklist.last().id.isEmpty());
        editor.finishSave("Offline");
        QVERIFY(editor.isDirty());
        QCOMPARE(editor.saveError(), QStringLiteral("Offline"));
        QVERIFY(editor.task() == original);
        editor.save();
        editor.finishSave();
        QVERIFY(editor.task() == sent);
        QVERIFY(!editor.isDirty());
        QCOMPARE(saved.count(), 1);
        editor.titleInput().setText("New draft");
        editor.discard();
        QVERIFY(editor.draft() == sent);
    }

    void closeDirtyTaskRequiresAChoice() {
        TaskDetailPanel editor;
        editor.setTask({"1", "Original"});
        editor.resize(540, 640);
        editor.show();
        QSignalSpy closed(&editor, &TaskDetailPanel::closeRequested);
        editor.titleInput().setText("Changed");
        editor.requestClose();
        auto* confirm = editor.findChild<UnsavedChangesDialog*>();
        QVERIFY(confirm && confirm->isVisible());
        confirm->cancelButton().click();
        QVERIFY(editor.isDirty());
        QVERIFY(closed.isEmpty());
        editor.requestClose();
        confirm->save();
        QVERIFY(editor.isPending());
        editor.finishSave("Retry");
        QCOMPARE(confirm->saveError(), QStringLiteral("Retry"));
        QVERIFY(closed.isEmpty());
        confirm->discard();
        QVERIFY(!editor.isDirty());
        QCOMPARE(editor.draft().title, QStringLiteral("Original"));
        QCOMPARE(closed.count(), 1);
    }

    void linkPickerPreservesFilteredSelectionAndExcludesLinkedRows() {
        TaskDrawer drawer;
        WerkTask remote{"2", "Review changes"};
        remote.source = "Linear";
        remote.key = "PR-42";
        WerkTask hidden{"3", "Hidden"};
        hidden.dismissed = true;
        drawer.setTasks({{"1", "Design"}, remote, hidden, {"4", "Existing"}});
        drawer.setLinkedTaskIds({"4"});
        drawer.open();
        QCOMPARE(drawer.list().count(), 3);
        QVERIFY(!drawer.linkButton().isEnabled());
        drawer.searchInput().setText(" pr-42 ");
        auto* current = drawer.list().currentItem();
        QVERIFY(current);
        QCOMPARE(current->data(Qt::UserRole).toString(), QStringLiteral("2"));
        QTest::keyClick(&drawer.list(), Qt::Key_Return);
        drawer.searchInput().clear();
        drawer.sourceSelect().setCurrentIndex(drawer.sourceSelect().findData("Local"));
        QVERIFY(current->isHidden());
        QTest::keyClick(&drawer.list(), Qt::Key_Space);
        QCOMPARE(drawer.selectedTaskIds(), QStringList({"1", "2"}));
        for (int i = 0; i < drawer.list().count(); ++i) {
            auto* row = drawer.list().item(i);
            if (row->data(Qt::UserRole) == "4") {
                QVERIFY(!(row->flags() & Qt::ItemIsEnabled));
                QCOMPARE(row->checkState(), Qt::Checked);
            }
        }
        drawer.setLinkedTaskIds({"4", "1"});
        QCOMPARE(drawer.selectedTaskIds(), QStringList{"2"});
        QSignalSpy requested(&drawer, &TaskDrawer::linkRequested);
        drawer.linkButton().click();
        drawer.link();
        drawer.reject();
        QCOMPARE(requested.count(), 1);
        QCOMPARE(requested.first().first().toStringList(), QStringList{"2"});
        QVERIFY(drawer.isPending());
        QVERIFY(drawer.isVisible());
        drawer.finishLink("Failed");
        QCOMPARE(drawer.linkError(), QStringLiteral("Failed"));
        QVERIFY(drawer.linkButton().isEnabled());
        drawer.link();
        drawer.finishLink();
        QVERIFY(!drawer.isVisible());
        QVERIFY(drawer.selectedTaskIds().isEmpty());
    }

    void localRecurrenceUsesStrictlyFutureWallTimes() {
        const QDate friday(2027, 1, 8);
        const QDateTime now(friday, QTime(17, 30));
        WerkSchedule draft{"Check", WerkSchedule::Kind::Once, friday, QTime(17, 30)};
        QVERIFY(!draft.nextRun(now).isValid());
        draft.kind = WerkSchedule::Kind::Hourly;
        draft.minute = 30;
        QCOMPARE(draft.nextRun(now), QDateTime(friday, QTime(18, 30)));
        draft.minute = 45;
        QCOMPARE(draft.nextRun(now), QDateTime(friday, QTime(17, 45)));
        draft.kind = WerkSchedule::Kind::Daily;
        QCOMPARE(draft.nextRun(now), QDateTime(friday.addDays(1), QTime(17, 30)));
        draft.kind = WerkSchedule::Kind::Weekdays;
        QCOMPARE(draft.nextRun(now), QDateTime(friday.addDays(3), QTime(17, 30)));
        draft.kind = WerkSchedule::Kind::Weekly;
        draft.day = Qt::Friday;
        QCOMPARE(draft.nextRun(now), QDateTime(friday.addDays(7), QTime(17, 30)));
    }

    void presetsAndScheduleValidation() {
        SchedulePicker picker;
        const QDate monday(2027, 1, 11);
        const QDateTime now(monday, QTime(23, 33, 5));
        picker.pick(SchedulePicker::Preset::In30Minutes, now);
        QCOMPARE(picker.schedule().date, monday.addDays(1));
        QCOMPARE(picker.schedule().time, QTime(0, 5));
        picker.pick(SchedulePicker::Preset::NextMondayNine, now);
        QCOMPARE(picker.schedule().date, monday.addDays(7));
        QCOMPARE(picker.schedule().time, QTime(9, 0));
        QSignalSpy sent(&picker, &SchedulePicker::scheduleRequested);
        picker.submit();
        QVERIFY(!picker.error().isEmpty());
        picker.messageInput().setPlainText("   Check logs  ");
        picker.datePicker().setDate(QDate::currentDate().addDays(-2));
        picker.submit();
        QVERIFY(!picker.error().isEmpty());
        QVERIFY(sent.isEmpty());
        picker.repeatSelect().setCurrentIndex(int(WerkSchedule::Kind::Hourly));
        QVERIFY(picker.timeEdit().isHidden());
        QVERIFY(!picker.minuteSelect().isHidden());
        picker.minuteSelect().setCurrentIndex(5);
        QCOMPARE(picker.schedule().minute, 25);
        picker.repeatSelect().setCurrentIndex(int(WerkSchedule::Kind::Weekly));
        QVERIFY(!picker.daySelect().isHidden());
        QVERIFY(!picker.timeEdit().isHidden());
        QVERIFY(picker.minuteSelect().isHidden());
        picker.daySelect().setCurrentIndex(6);
        picker.timeEdit().setTime(QTime(12, 35));
        picker.submit();
        picker.cancel();
        picker.submit();
        QVERIFY(picker.isPending());
        QCOMPARE(sent.count(), 1);
        const auto draft = qvariant_cast<WerkSchedule>(sent.first().first());
        QCOMPARE(draft.day, Qt::Sunday);
        QCOMPARE(draft.time, QTime(12, 35));
        QCOMPARE(draft.message, QStringLiteral("Check logs"));
        picker.finishSave("Try again");
        QVERIFY(!picker.isPending());
        QCOMPARE(picker.error(), QStringLiteral("Try again"));
        QCOMPARE(picker.schedule().message.trimmed(), draft.message);
        picker.submit();
        picker.finishSave();
        QCOMPARE(sent.count(), 2);
        QVERIFY(picker.schedule().message.isEmpty());
    }

    void onboardingValidatesConditionalStepsAndCompletesOnce() {
        using Step = OnboardingStepper::Step;
        OnboardingStepper setup;
        setup.setProviders({{"Automatic"}, {"Custom", {"Small", "Large"}}});
        setup.setApps({"Calendar", "Notes"});
        setup.setImportSources({"Local workspace"});
        QSignalSpy complete(&setup, &OnboardingStepper::completed);
        QSignalSpy visited(&setup, &OnboardingStepper::stepCompleted);
        QCOMPARE(setup.steps().size(), 5);
        QVERIFY(!setup.goBackTo(Step::Import));
        QVERIFY(!setup.skip());
        QTest::keyClick(&setup, Qt::Key_Return);
        QCOMPARE(setup.currentStep(), Step::Appearance);
        setup.appearanceSelect().setCurrentIndex(2);
        QCOMPARE(setup.appearance(), QStringLiteral("dark"));
        QVERIFY(setup.next());
        QVERIFY(!setup.next());
        QVERIFY(!setup.error().isEmpty());
        setup.providerSelect().setCurrentIndex(2);
        QVERIFY(setup.error().isEmpty());
        QCOMPARE(setup.steps().size(), 6);
        QVERIFY(setup.next());
        QCOMPARE(setup.currentStep(), Step::Model);
        QVERIFY(!setup.skip());
        QVERIFY(!setup.next());
        setup.modelSelect().setCurrentIndex(2);
        QVERIFY(setup.next());
        QCOMPARE(setup.model(), QStringLiteral("Large"));
        QCOMPARE(setup.currentStep(), Step::Apps);
        QVERIFY(!setup.next());
        setup.appList().item(0)->setCheckState(Qt::Checked);
        QVERIFY(setup.next());
        QCOMPARE(setup.selectedApps(), QStringList{"Calendar"});
        QVERIFY(!setup.next());
        setup.importList().item(0)->setCheckState(Qt::Checked);
        QVERIFY(setup.next());
        QVERIFY(setup.isComplete());
        QVERIFY(!setup.next());
        QCOMPARE(visited.count(), 6);
        QCOMPARE(complete.count(), 1);
        setup.restart();
        QCOMPARE(setup.currentStep(), Step::Welcome);
        QVERIFY(!setup.isComplete());
        QVERIFY(setup.selectedImports().isEmpty());
        QVERIFY(setup.provider().isEmpty());
    }

    void busyBackValidationAndSkip() {
        using Step = OnboardingStepper::Step;
        OnboardingStepper setup;
        setup.setProviders({{"Local", {"A", "B"}}});
        setup.setValidator([](Step step) {
            return step == Step::Appearance ? QStringLiteral("Choose another style") : QString{};
        });
        QVERIFY(setup.next());
        QVERIFY(!setup.next());
        QCOMPARE(setup.error(), QStringLiteral("Choose another style"));
        setup.setValidator({});
        QVERIFY(setup.next());
        setup.providerSelect().setCurrentIndex(1);
        QVERIFY(setup.next());
        QCOMPARE(setup.currentStep(), Step::Model);
        setup.setBusy(true);
        QVERIFY(!setup.next());
        QVERIFY(!setup.goBackTo(Step::Welcome));
        QVERIFY(!setup.back());
        setup.setBusy(false);
        QTest::keyClick(&setup, Qt::Key_Escape);
        QCOMPARE(setup.currentStep(), Step::Provider);
        QVERIFY(setup.goBackTo(Step::Appearance));
        QVERIFY(setup.next());
        QVERIFY(setup.skip());
        QVERIFY(setup.isComplete());
        QVERIFY(setup.provider().isEmpty());
        QVERIFY(!setup.steps().contains(Step::Model));
    }

    void failedSaveCanRetryButPendingCannotBeDismissed() {
        UnsavedChangesDialog dialog;
        QSignalSpy requested(&dialog, &UnsavedChangesDialog::saveRequested);
        QSignalSpy saved(&dialog, &UnsavedChangesDialog::saved);
        QSignalSpy finished(&dialog, &QDialog::finished);
        dialog.open();
        dialog.saveButton().click();
        QVERIFY(dialog.isPending());
        QVERIFY(!dialog.cancelButton().isEnabled());
        QVERIFY(!dialog.discardButton().isEnabled());
        dialog.save();
        dialog.discard();
        QTest::keyClick(&dialog, Qt::Key_Escape);
        QCOMPARE(requested.count(), 1);
        QVERIFY(dialog.isVisible());
        QVERIFY(finished.isEmpty());
        dialog.finishSave("<b>Not written</b>");
        QVERIFY(!dialog.isPending());
        QCOMPARE(dialog.saveError(), QStringLiteral("<b>Not written</b>"));
        QVERIFY(dialog.isVisible());
        QVERIFY(saved.isEmpty());
        dialog.saveButton().click();
        QCOMPARE(requested.count(), 2);
        QVERIFY(dialog.saveError().isEmpty());
        dialog.finishSave();
        dialog.finishSave("late result");
        QCOMPARE(saved.count(), 1);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(!dialog.isVisible());
    }

    void discardAndEscapeAreDistinct() {
        UnsavedChangesDialog dialog;
        QSignalSpy discarded(&dialog, &UnsavedChangesDialog::discarded);
        QSignalSpy cancelled(&dialog, &UnsavedChangesDialog::cancelled);
        dialog.open();
        dialog.discardButton().click();
        QCOMPARE(discarded.count(), 1);
        QCOMPARE(cancelled.count(), 0);
        QCOMPARE(dialog.result(), int(UnsavedChangesDialog::Discarded));
        dialog.open();
        QTest::keyClick(&dialog, Qt::Key_Escape);
        QCOMPARE(cancelled.count(), 1);
        QCOMPARE(discarded.count(), 1);
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
    }
};

QTEST_MAIN(WerkTasksTest)
#include "werk_tasks_test.moc"
