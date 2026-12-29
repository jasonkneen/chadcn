// SPDX-License-Identifier: MIT
#include <shadcn/werk_changes.hpp>

#include <shadcn/controls.hpp>
#include <shadcn/rows.hpp>

#include <QSignalSpy>
#include <QTableView>
#include <QTextBlock>
#include <QTextLayout>
#include <QtTest>

#include <limits>

using namespace shadcn;

class WerkChangesTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        shadcn::install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
    }

    void codeExcerptNavigationAndHighlight() {
        CodeEditor editor;
        editor.setPlainText(QStringLiteral("const int n = 42;\n<b>literal</b>\nreturn n;"));
        editor.setFilePath(QStringLiteral("src/test.CPP"));
        editor.setStartLine(9999);
        QCOMPARE(editor.effectiveLanguage(), CodeEditor::Language::Cpp);
        QVERIFY(!editor.document()->firstBlock().layout()->formats().isEmpty());
        QCOMPARE(editor.document()->findBlockByNumber(1).text(), QStringLiteral("<b>literal</b>"));
        editor.highlightLines(10000, 10003);
        QCOMPARE(editor.extraSelections().size(), 2);
        QVERIFY(!editor.goToLine(9998));
        QVERIFY(editor.goToLine(10001));
        QVERIFY(!editor.goToLine(10002));
        QCOMPARE(editor.currentLine(), 10001);
        QSignalSpy activated(&editor, &CodeEditor::lineActivated);
        editor.setReadOnly(true);
        QTest::keyClick(&editor, Qt::Key_Return);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.first().first().toInt(), 10001);
        editor.setLineNumbersVisible(false);
        QVERIFY(!editor.lineNumbersVisible());
        editor.setLanguage(CodeEditor::Language::PlainText);
        QVERIFY(editor.document()->firstBlock().layout()->formats().isEmpty());
        editor.highlightLines(0, 0);
        QVERIFY(editor.extraSelections().isEmpty());
    }

    void comparisonAndSplitPairing() {
        DiffViewer diff;
        diff.setDiff(QStringLiteral("x\nold\nsame\nold2\nend\n"),
                     QStringLiteral("x\nnew\nextra\nsame\nnew2\nend\n"));
        QCOMPARE(diff.changeCount(), 2);
        QCOMPARE(diff.additions(), 3);
        QCOMPARE(diff.deletions(), 2);
        QCOMPARE(diff.lines().size(), 8);
        QCOMPARE(diff.lines().at(1).kind, DiffViewer::Kind::Removed);
        QCOMPARE(diff.lines().at(1).newLine, 0);
        QCOMPARE(diff.lines().at(4).kind, DiffViewer::Kind::Context);
        QCOMPARE(diff.lines().at(4).oldLine, 3);
        QCOMPARE(diff.lines().at(4).newLine, 4);
        auto& view = diff.view();
        QCOMPARE(view.model()->columnCount(), 3);
        DiffLayout selector;
        connect(&selector, &DiffLayout::modeChanged, &diff, &DiffViewer::setMode);
        const auto toggles = selector.findChildren<Toggle*>();
        QCOMPARE(toggles.size(), 2);
        QTest::keyClick(toggles.last(), Qt::Key_Space);
        QCOMPARE(diff.mode(), DiffLayout::Mode::SideBySide);
        QTest::keyClick(toggles.last(), Qt::Key_Space);
        QVERIFY(toggles.last()->isChecked());
        QCOMPARE(view.model()->columnCount(), 4);
        QCOMPARE(view.model()->rowCount(), 6);
        QCOMPARE(view.model()->index(1, 0).data().toInt(), 2);
        QCOMPARE(view.model()->index(1, 2).data().toInt(), 2);
        QVERIFY(!view.model()->index(2, 0).data().isValid());
        QSignalSpy activated(&diff, &DiffViewer::lineActivated);
        view.setCurrentIndex(view.model()->index(2, 3));
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.first().at(0).toInt(), 0);
        QCOMPARE(activated.first().at(1).toInt(), 3);
        QTest::keyClick(&view, Qt::Key_F7);
        QCOMPARE(view.currentIndex().row(), 4);
        diff.nextChange();
        QCOMPARE(view.currentIndex().row(), 1);
        diff.previousChange();
        QCOMPARE(view.currentIndex().row(), 4);
    }

    void physicalLinesAndContextExpansion() {
        DiffViewer diff;
        diff.setDiff({}, QStringLiteral("one\r\n\r\n"));
        QCOMPARE(diff.additions(), 2);
        QCOMPARE(diff.deletions(), 0);
        diff.setDiff(QStringLiteral("gone"), {});
        QCOMPARE(diff.additions(), 0);
        QCOMPARE(diff.deletions(), 1);
        QVERIFY(diff.lines().first().noFinalNewline);
        diff.setDiff(QStringLiteral("a\n"), QStringLiteral("a"));
        QCOMPARE(diff.additions(), 1);
        QCOMPARE(diff.deletions(), 1);
        diff.setDiff(QStringLiteral("a\r\n"), QStringLiteral("a\n"));
        QCOMPARE(diff.changeCount(), 0);
        const auto common = QStringLiteral("same\n").repeated(20);
        diff.setContextLines(1);
        diff.setDiff(common, common + QStringLiteral("last\n"));
        auto& view = diff.view();
        QCOMPARE(view.model()->rowCount(), 3);
        view.setCurrentIndex(view.model()->index(0, 2));
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(view.model()->rowCount(), 21);
        diff.setLineNumbersVisible(false);
        QVERIFY(view.isColumnHidden(0));
        diff.setMode(DiffLayout::Mode::SideBySide);
        QVERIFY(!view.isColumnHidden(1));
        QVERIFY(view.isColumnHidden(2));
        diff.setDiff({}, {});
        QCOMPARE(view.model()->rowCount(), 0);
    }

    void repeatedLinesKeepInteriorMatchesAndBoundWork() {
        DiffViewer diff;
        const auto common = QStringLiteral("repeat\n").repeated(8000);
        diff.setDiff(QStringLiteral("old\n") + common + QStringLiteral("before\n"),
                     QStringLiteral("new\n") + common + QStringLiteral("after\n"));
        QCOMPARE(diff.changeCount(), 2);
        QCOMPARE(diff.additions(), 2);
        QCOMPARE(diff.deletions(), 2);
        QCOMPARE(diff.lines().size(), 8004);
        QVERIFY(diff.view().model()->rowCount() < 20);
    }

    void meterAndStat() {
        DiffMeter meter;
        QSignalSpy clicked(&meter, &DiffMeter::clicked);
        meter.setCounts(-5, 0);
        QCOMPARE(meter.litBlocks(), 0);
        meter.setCounts(3, 5);
        QCOMPARE(meter.litBlocks(), 1);
        meter.setCounts(4, 5);
        QCOMPARE(meter.litBlocks(), 2);
        meter.setCounts(80, 1);
        QCOMPARE(meter.litBlocks(), 4);
        meter.setCounts(std::numeric_limits<int>::max(), 2);
        QCOMPARE(meter.litBlocks(), 5);
        const auto width = meter.sizeHint().width();
        meter.setShowCounts(true);
        QVERIFY(meter.sizeHint().width() > width);
        QTest::keyClick(&meter, Qt::Key_Return);
        QCOMPARE(clicked.count(), 1);
        DiffStat stat;
        stat.setCounts(4, 2);
        const auto full = stat.sizeHint().width();
        stat.setCompact(true);
        QVERIFY(stat.sizeHint().width() < full);
        QCOMPARE(stat.accessibleName(), QStringLiteral("+4 −2"));
        stat.setSquaresVisible(false);
        QVERIFY(stat.sizeHint().width() > 10);
    }

    void cardEditsAreIndependent() {
        ChangeCard card;
        card.setEdits(QStringLiteral("<b>x</b>"), {{QStringLiteral("old"), QStringLiteral("new")},
                                                     {{}, QStringLiteral("1\n2\n")}});
        QCOMPARE(card.stat().additions(), 3);
        QCOMPARE(card.stat().deletions(), 1);
        QVERIFY(!card.viewer().lineNumbersVisible());
        card.setCurrentEdit(1);
        card.setCurrentEdit(10);
        QCOMPARE(card.currentEdit(), 1);
        QCOMPARE(card.viewer().lines().first().text, QStringLiteral("1"));
        card.setViewed(true);
        card.setExpanded(false);
        QVERIFY(card.viewer().isHidden());
        card.setChange(QStringLiteral("other"), {}, QStringLiteral("a"));
        QVERIFY(!card.isViewed());
        QVERIFY(card.viewer().lineNumbersVisible());
        card.setEdits({}, {});
        QCOMPARE(card.currentEdit(), -1);
        QCOMPARE(card.stat().additions(), 0);
    }

    void filteredCommitLogKeepsBaseBoundary() {
        CommitTimeline timeline;
        timeline.setCommits({{QStringLiteral("abcd"), QStringLiteral("Edit"), QStringLiteral("Ali"), {}, {}},
                             {QStringLiteral("bcde"), QStringLiteral("Sync"), QStringLiteral("Pat"), {}, {QStringLiteral("origin/main")}},
                             {QStringLiteral("cdef"), QStringLiteral("Start"), QStringLiteral("Ali"), {}, {}}},
                            QStringLiteral("origin/main"), 3);
        timeline.setFilter(QStringLiteral("ali"));
        QCOMPARE(timeline.visibleCommitCount(), 2);
        auto* model = timeline.tree().model();
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(model->index(0, 0, model->index(1, 0)).data().toString(), QStringLiteral("Start"));
        timeline.setFilter(QStringLiteral("BCD"));
        QCOMPARE(timeline.visibleCommitCount(), 2);
        timeline.setFilter(QStringLiteral("nothing"));
        QCOMPARE(timeline.visibleCommitCount(), 0);
    }

    void barQueuesOnceAndCancelsStaleRequests() {
        ChangesBar bar;
        bar.setChanges(2, 12, 5);
        bar.setRunning(true);
        QSignalSpy commits(&bar, &ChangesBar::commitRequested);
        bar.startCommit();
        bar.messageInput().setText(QStringLiteral("   "));
        bar.submitCommit();
        QVERIFY(!bar.hasQueuedCommit());
        bar.messageInput().setText(QStringLiteral("  preserve this  "));
        QTest::keyClick(&bar.messageInput(), Qt::Key_Return);
        QVERIFY(bar.hasQueuedCommit());
        bar.setBusy(true);
        bar.setRunning(false);
        QCOMPARE(commits.count(), 0);
        bar.setBusy(false);
        bar.setRunning(false);
        QCOMPARE(commits.count(), 1);
        QCOMPARE(commits.first().first().toString(), QStringLiteral("preserve this"));
        bar.setRunning(true);
        bar.startCommit();
        bar.messageInput().setText(QStringLiteral("stale"));
        bar.submitCommit();
        bar.setChanges(0, 0, 0);
        bar.setRunning(false);
        QVERIFY(!bar.hasQueuedCommit());
        QCOMPARE(commits.count(), 1);
    }

    void conflictChoicesRespectBaseEndingsAndUndo() {
        using Choice = ConflictResolver::Choice;
        const auto source = QStringLiteral("start\r\n<<<<<<< HEAD\r\nA\r\n||||||| base\r\nbase\r\n=======\r\nB\r\n>>>>>>> other\r\n"
                                           "between\r\n<<<<<<< HEAD\r\n=======\r\nC\r\n>>>>>>> other\r\nend");
        ConflictResolver resolver;
        QSignalSpy accepted(&resolver, &ConflictResolver::resolveRequested);
        resolver.setConflict(QStringLiteral("test.cpp"), source, ConflictResolver::Operation::Rebase);
        QCOMPARE(resolver.conflictCount(), 2);
        resolver.markResolved();
        QCOMPARE(accepted.count(), 0);
        QVERIFY(resolver.choose(Choice::Both));
        QCOMPARE(resolver.conflictCount(), 1);
        QVERIFY(resolver.choose(Choice::Ours));
        QCOMPARE(resolver.result(), QStringLiteral("start\r\nA\r\nB\r\nbetween\r\nend"));
        QVERIFY(resolver.canResolve());
        resolver.markResolved();
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(accepted.first().last().toString(), resolver.result());
        resolver.reset();
        resolver.setLocked(true);
        QVERIFY(!resolver.chooseAll(Choice::Theirs));
        QVERIFY(resolver.editor().isReadOnly());
        resolver.setLocked(false);
        QVERIFY(resolver.chooseAll(Choice::Theirs));
        QCOMPARE(resolver.result(), QStringLiteral("start\r\nB\r\nbetween\r\nC\r\nend"));
        resolver.editor().undo();
        QCOMPARE(resolver.result(), source);
        QCOMPARE(resolver.conflictCount(), 2);
    }

    void malformedConflictNeedsManualRepair() {
        ConflictResolver resolver;
        resolver.setConflict(QStringLiteral("x"), QStringLiteral("<<<<<<< HEAD\nA\n=======\nB\n"));
        QVERIFY(resolver.hasMalformedMarkers());
        QVERIFY(!resolver.canResolve());
        resolver.editor().moveCursor(QTextCursor::End);
        resolver.editor().insertPlainText(QStringLiteral(">>>>>>> incoming"));
        QVERIFY(!resolver.hasMalformedMarkers());
        QVERIFY(resolver.choose(ConflictResolver::Choice::Theirs));
        QCOMPARE(resolver.result(), QStringLiteral("B\n"));
        QVERIFY(resolver.canResolve());
    }

    void pullRequestAndChecksUpdateTogether() {
        PullRequestCard pr;
        PullRequestCard::PullRequest request;
        request.title = QStringLiteral("<b>Not HTML</b>");
        request.body = QStringLiteral("<img src='file'>");
        request.checks = {{QStringLiteral("test"), ChecksList::Status::Failed, {}, 61, QUrl(QStringLiteral("https://example.org"))},
                          {QStringLiteral("build"), ChecksList::Status::Passed, {}, 20, {}}};
        pr.setPullRequest(request);
        pr.setExpanded(true);
        QVERIFY(pr.needsAttention());
        auto& checks = pr.checksList();
        QCOMPARE(checks.summary(), QStringLiteral("1 failing · 1 passing"));
        QSignalSpy fixes(&checks, &ChecksList::fixRequested);
        for (auto* button : checks.findChildren<Button*>()) {
            if (button->text() == u"Fix") QTest::keyClick(button, Qt::Key_Return);
        }
        QCOMPARE(fixes.count(), 1);
        QCOMPARE(fixes.first().first().toInt(), 0);
        for (const auto* label : pr.findChildren<QLabel*>()) {
            if (label->text().startsWith(u'<')) QCOMPARE(label->textFormat(), Qt::PlainText);
        }
        checks.setCollapsed(true);
        checks.setChecks({request.checks.last()});
        QVERIFY(checks.isCollapsed());
        QVERIFY(!pr.needsAttention());
        QCOMPARE(pr.pullRequest().checks.size(), 1);
    }

    void branchSelectionDirtyAndHeldWorktree() {
        BranchPicker picker;
        picker.setBranches({{QStringLiteral("dev"), false, {}}, {QStringLiteral("main"), true, {}},
                            {QStringLiteral("held"), false, QStringLiteral("docs")}}, QStringLiteral("main"));
        picker.setDirtyCount(1);
        QSignalSpy switches(&picker, &BranchPicker::switchRequested);
        QSignalSpy goTo(&picker, &BranchPicker::goToWorktreeRequested);
        QSignalSpy worktrees(&picker, &BranchPicker::worktreeRequested);
        QSignalSpy created(&picker, &BranchPicker::createRequested);
        auto& input = picker.searchInput();
        QCOMPARE(picker.results().model()->index(0, 0).data().toString(), QStringLiteral("main"));
        input.setText(QStringLiteral("dev"));
        QTest::keyClick(&input, Qt::Key_Return);
        QCOMPARE(switches.count(), 0);
        QTest::keyClick(&input, Qt::Key_Down);
        QTest::keyClick(&input, Qt::Key_Return);
        QCOMPARE(switches.count(), 1);
        QCOMPARE(switches.first().last().value<BranchPicker::SwitchAction>(), BranchPicker::SwitchAction::StashFirst);
        QCOMPARE(picker.currentBranch(), QStringLiteral("main"));
        input.setText(QStringLiteral("held"));
        QTest::keyClick(&input, Qt::Key_Return);
        QTest::keyClick(&input, Qt::Key_Down);
        QTest::keyClick(&input, Qt::Key_Return);
        QCOMPARE(goTo.count(), 1);
        QCOMPARE(goTo.first().first().toString(), QStringLiteral("docs"));
        picker.setBusy(true);
        input.setText(QStringLiteral("dev"));
        QTest::keyClick(&input, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(worktrees.count(), 1);
        picker.setBusy(false);
        input.setText(QStringLiteral("feature/a"));
        QTest::keyClick(&input, Qt::Key_Return);
        QCOMPARE(created.count(), 1);
        QVERIFY(!BranchPicker::validBranchName(QStringLiteral("bad..name")));
        QVERIFY(!BranchPicker::validBranchName(QStringLiteral("a/.b")));
        QVERIFY(!BranchPicker::validBranchName(QStringLiteral("-n")));
        QVERIFY(!BranchPicker::validBranchName(QStringLiteral("a.lock")));
    }
};

QTEST_MAIN(WerkChangesTest)
#include "werk_changes_test.moc"
