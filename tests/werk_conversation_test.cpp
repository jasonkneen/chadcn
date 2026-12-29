// SPDX-License-Identifier: MIT
#include <shadcn/werk_conversation.hpp>

#include <QApplication>
#include <QSignalSpy>
#include <QTest>
#include <QVBoxLayout>

#include <limits>

using namespace shadcn;

namespace {

Button* button(const QWidget& host, const QString& text) {
    for (auto* candidate : host.findChildren<Button*>())
        if (candidate->text() == text && candidate->isEnabled()) return candidate;
    return nullptr;
}

QLabel* label(const QWidget& host, const QString& text) {
    for (auto* candidate : host.findChildren<QLabel*>())
        if (candidate->text() == text) return candidate;
    return nullptr;
}

SpendBucket bucket(const QString& key, double cost, int tasks) {
    SpendBucket result;
    result.key = key;
    result.label = key;
    result.cost = cost;
    result.tokens = 800;
    result.cachedTokens = 150;
    result.calls = 9;
    result.tasks = {cost, tasks, 9};
    return result;
}

} // namespace

class WerkConversationTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void activityFoldsWithoutCreatingRowsAndKeepsRunningSummary() {
        ActivityGroup group;
        group.setEntries({{"1", "Read", TraceStatus::Idle, "<b>notes</b>", "Read files"},
                          {"2", "Approve", TraceStatus::Idle, {}, "approved"},
                          {"3", "Check", TraceStatus::Error, {}, "checked"},
                          {"4", "Inspect", TraceStatus::Idle, {}, "inspected"},
                          {"5", "Build", TraceStatus::Running, {}, "building"}});
        group.setTail("Context refreshed");
        QCOMPARE(group.failedCount(), 1);
        QVERIFY(group.isRunning());
        QCOMPARE(group.status(), TraceStatus::Running);
        QVERIFY(group.title().contains("+1 more"));
        QVERIFY(group.title().contains("building"));
        QVERIFY(group.title().endsWith("Context refreshed"));
        QCOMPARE(group.content().count(), 0);
        group.trigger().click();
        QVERIFY(group.isOpen());
        QCOMPARE(group.content().count(), 1);
        auto* detail = label(group, "<b>notes</b>");
        QVERIFY(detail);
        QCOMPARE(detail->textFormat(), Qt::PlainText);
        QSignalSpy activated(&group, &ActivityGroup::entryActivated);
        auto* first = group.content().itemAt(0)->widget()->findChild<QAbstractButton*>();
        QVERIFY(first);
        first->click();
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.first().first().toString(), "1");
        auto entries = group.entries();
        entries.removeLast();
        group.setEntries(entries);
        QVERIFY(group.isOpen());
        QCOMPARE(group.status(), TraceStatus::Error);
        QCOMPARE(group.description(), "1 failed");
        group.toggle();
        QCOMPARE(group.content().count(), 0);
    }

    void editCancelSaveAndDisable() {
        EditableUserMessage message("<b>Original</b>");
        auto* original = label(message, message.text());
        QVERIFY(original);
        QCOMPARE(original->textFormat(), Qt::PlainText);
        QSignalSpy rewind(&message, &EditableUserMessage::rewindRequested);
        QSignalSpy editing(&message, &EditableUserMessage::editingChanged);
        message.beginEdit();
        QVERIFY(message.isEditing());
        QVERIFY(!message.canSave());
        message.editor().setPlainText("   ");
        message.save();
        QVERIFY(message.isEditing());
        message.editor().setPlainText("Discard this");
        QTest::keyClick(&message.editor(), Qt::Key_Escape);
        QVERIFY(!message.isEditing());
        QCOMPARE(message.text(), "<b>Original</b>");
        QCOMPARE(rewind.count(), 0);
        message.beginEdit();
        QCOMPARE(message.editor().toPlainText(), message.text());
        message.editor().setPlainText("  Hello");
        message.editor().moveCursor(QTextCursor::End);
        QTest::keyClick(&message.editor(), Qt::Key_Return, Qt::ShiftModifier);
        message.editor().insertPlainText("world  ");
        QVERIFY(message.canSave());
        QTest::keyClick(&message.editor(), Qt::Key_Return);
        QCOMPARE(message.text(), "Hello\nworld");
        QCOMPARE(rewind.count(), 1);
        QCOMPARE(rewind.first().first().toString(), message.text());
        QCOMPARE(editing.count(), 4);
        message.beginEdit();
        message.setEditable(false);
        message.beginEdit();
        QVERIFY(!message.isEditing());
    }

    void proposalRevisionsAndHistoricalTargets() {
        ProposalCard card;
        card.setProposal("p", "memory", "<i>Preference</i>", "Old");
        QSignalSpy answers(&card, &ProposalCard::answered);
        card.editor().setPlainText("  ");
        card.approve();
        QCOMPARE(answers.count(), 0);
        card.editor().setPlainText("Revised");
        card.note().setText("  yes  ");
        card.approve();
        card.reject();
        QCOMPARE(card.state(), ConfirmationState::Approved);
        QCOMPARE(answers.count(), 1);
        QCOMPARE(answers.first().at(2).toString(), "Revised");
        QCOMPARE(answers.first().at(3).toString(), "yes");
        card.setResult(TraceStatus::Error, "Not saved");
        auto* outcome = card.findChild<TraceLine*>();
        QVERIFY(outcome);
        QCOMPARE(outcome->status(), TraceStatus::Error);
        auto* target = button(card, "Open");
        QVERIFY(target);
        QSignalSpy requested(&card, &ProposalCard::targetRequested);
        target->click();
        QCOMPARE(requested.count(), 1);
        card.setLive(false);
        QVERIFY(target->isHidden());
        card.setProposal("p2", "board", "Move", "Backlog");
        card.editor().setPlainText("New place");
        card.reject();
        QCOMPARE(card.value(), "Backlog");
        QCOMPARE(card.state(), ConfirmationState::Denied);
        QCOMPARE(answers.count(), 2);
    }

    void pendingRoutesSnapshotsAndClearsOldReplies() {
        PendingCard card;
        QSignalSpy replies(&card, &PendingCard::answered);
        card.setApproval("run", "Run verification?", "verify", "Check the release", {"verify"});
        auto* rule = card.findChild<Checkbox*>();
        QVERIFY(rule);
        rule->setChecked(true);
        auto* approve = button(card, "Approve");
        QVERIFY(approve);
        approve->click();
        QCOMPARE(card.allowedRules(), QStringList{"verify"});
        QCOMPARE(replies.count(), 1);
        auto& proposal = card.setProposal("change", "board", "Move", "Todo");
        QVERIFY(card.allowedRules().isEmpty());
        proposal.editor().setPlainText("Done");
        proposal.approve();
        QCOMPARE(card.proposalValue(), "Done");
        QCOMPARE(replies.count(), 2);
        auto& questions = card.setQuestions("questions");
        QVERIFY(card.proposalValue().isEmpty());
        questions.addQuestion("Pick", {}, QuestionnaireType::Multiple);
        questions.addChoice(0, "a", "A");
        questions.addChoice(0, "b", "B");
        questions.addQuestion("Comment");
        questions.setAnswer(0, {"b", "a"});
        questions.next();
        auto* custom = qobject_cast<Input*>(card.layout()->itemAt(1)->widget());
        QVERIFY(custom);
        custom->setText("  Looks good ");
        questions.previous();
        QVERIFY(custom->text().isEmpty());
        questions.next();
        QCOMPARE(custom->text(), "Looks good");
        questions.submit();
        questions.submit();
        QCOMPARE(replies.count(), 3);
        QCOMPARE(card.answers().value(0), QStringList({"a", "b"}));
        QCOMPARE(card.textAnswers().value(1), "Looks good");
        QCOMPARE(card.state(), ConfirmationState::Approved);
    }

    void jobStopIsIdempotentUntilNextSnapshot() {
        JobBar bar;
        const auto now = QDateTime::currentDateTime();
        bar.setJobs({{"a", "preview", "Server", "Ready", now.addSecs(-86)},
                     {"b", "test", "Tests", "Running", now, true, false}});
        QSignalSpy shown(&bar, &JobBar::showRequested);
        QSignalSpy stopped(&bar, &JobBar::stopRequested);
        auto* show = button(bar, "Show");
        QVERIFY(show);
        show->click();
        QCOMPARE(shown.count(), 1);
        QCOMPARE(shown.first().first().toString(), "a");
        bar.requestStop("unknown");
        bar.requestStop("a");
        bar.requestStop("a");
        QCOMPARE(stopped.count(), 1);
        QVERIFY(bar.jobs().first().stopping);
        bar.removeJob("a");
        QCOMPARE(bar.jobs().size(), 1);
        QCOMPARE(bar.jobs().first().id, "b");
        bar.removeJob("b");
        QCOMPARE(bar.layout()->count(), 0);
    }

    void memoryTracksSummaryAtRefreshAndOffersRetryOnce() {
        using Phase = MemoryChips::Phase;
        MemoryChips memory;
        memory.setEvents({{"1", Phase::Observed, 0, 1800, false, {}}});
        QVERIFY(memory.summary().isEmpty());
        auto events = memory.events();
        events << MemoryChips::Event{"2", Phase::Resumed, 64000, 4500, true, {}}
               << MemoryChips::Event{"3", Phase::Observed, 1800, 2300, false, {}}
               << MemoryChips::Event{"4", Phase::Resumed, 45000, 2300, false, {}};
        memory.setEvents(events);
        QCOMPARE(memory.refreshCount(), 2);
        QCOMPARE(memory.summary(), "2 refreshes");
        QVERIFY(memory.details().contains("summary 1.8k"));
        QVERIFY(memory.details().contains("summary 2.3k"));
        memory.setInActivity(true);
        QVERIFY(memory.summary().contains("2×"));
        events << MemoryChips::Event{"5", Phase::Failed, -1, -1, false, "<b>Failed</b>"};
        memory.setEvents(events);
        QVERIFY(memory.canRetry());
        QSignalSpy retry(&memory, &MemoryChips::retryRequested);
        auto* retryButton = button(memory, "Retry");
        QVERIFY(retryButton);
        retryButton->click();
        retryButton->click();
        QCOMPARE(retry.count(), 1);
        QCOMPARE(retry.first().first().toString(), "5");
        QVERIFY(!memory.canRetry());
    }

    void topicScrollSpyAndSearchJump() {
        TopicRail rail;
        rail.setTopics({{"second", "Review", 5, {}}, {"first", "Plan", 1, {}}, {"third", "Ship", 9, {}}});
        QCOMPARE(rail.activeId(), "third");
        QCOMPARE(rail.search().list().item(0)->text(), "Ship");
        QSignalSpy jumps(&rail, &TopicRail::jumpRequested);
        rail.setCurrentTurn(6);
        QCOMPARE(rail.activeId(), "second");
        QCOMPARE(jumps.count(), 0);
        rail.search().search().setText("pLa");
        QCOMPARE(rail.search().list().currentItem()->text(), "Plan");
        QTest::keyClick(&rail.search().search(), Qt::Key_Return);
        QCOMPARE(jumps.count(), 1);
        QCOMPARE(jumps.first().first().toInt(), 1);
        QCOMPARE(rail.activeId(), "first");
        QVERIFY(rail.search().search().text().isEmpty());
        rail.jumpToTopic("missing");
        QCOMPARE(jumps.count(), 1);
    }

    void reportExpandsSeparatelyFromOpeningThread() {
        ThreadReportCard report;
        report.setPreviewLines(1);
        report.setReport("thread", "Review", "<b>Summary</b>\nSecond line\nThird line", true);
        QVERIFY(report.failed());
        auto* body = label(report, report.text());
        QVERIFY(body);
        QCOMPARE(body->textFormat(), Qt::PlainText);
        QSignalSpy opened(&report, &ThreadReportCard::openRequested);
        auto* more = button(report, "Show more");
        QVERIFY(more && !more->isHidden());
        more->click();
        QVERIFY(report.isExpanded());
        QCOMPARE(opened.count(), 0);
        auto* trace = report.findChild<Trace*>();
        QVERIFY(trace);
        auto* link = trace->findChild<QAbstractButton*>();
        QVERIFY(link);
        link->click();
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.first().first().toString(), "thread");
        report.setReport("other", "Another", "Done");
        QVERIFY(!report.isExpanded());
    }

    void sessionsGroupScopeAndDisambiguateAgentIds() {
        AgentSessionPanel panel;
        const auto now = QDateTime::currentDateTime();
        panel.setSessions({{"Codex", "42", "Migration", now.addDays(-9), "/projects/docs", false, "Source references"},
                           {"Claude", "42", "Theme", now, "/projects/ui", true, "High contrast", true, true},
                           {"Codex", "7", "Plan", now.addDays(-1), "/projects/ui", true, "Buttons"}});
        QCOMPARE(panel.visibleSessions().size(), 2);
        panel.setScope(AgentSessionPanel::Scope::All);
        QCOMPARE(panel.visibleSessions().size(), 3);
        QCOMPARE(panel.visibleSessions().first().title, "Theme");
        panel.setQuery("CONTRAST");
        QCOMPARE(panel.visibleSessions().size(), 1);
        QCOMPARE(panel.currentSession().agent, "Claude");
        QSignalSpy resume(&panel, &AgentSessionPanel::resumeRequested);
        auto* run = button(panel, "Resume");
        QVERIFY(run);
        run->click();
        QCOMPARE(resume.count(), 1);
        QCOMPARE(resume.first().at(0).toString(), "Claude");
        QCOMPARE(resume.first().at(1).toString(), "42");
        panel.setAgentFilter("Codex");
        QVERIFY(panel.visibleSessions().isEmpty());
        QVERIFY(!run->isEnabled());
        panel.setQuery("docs");
        QCOMPARE(panel.currentSession().title, "Migration");
        panel.setScope(AgentSessionPanel::Scope::Checkout);
        QVERIFY(panel.visibleSessions().isEmpty());
    }

    void spendPreservesSelectionAndWeightsActiveUnits() {
        SpendChart chart;
        const auto a = bucket("Monday", 3, 1);
        const auto b = bucket("Tuesday", 12, 2);
        auto c = bucket("Wednesday", 6, 0);
        c.bots = {6, 2, 9};
        QVERIFY(chart.setBuckets({a, b, c}));
        QCOMPARE(chart.rangeValue(), 21.0);
        QSignalSpy selected(&chart, &SpendChart::selectionChanged);
        chart.setSelection("Tuesday");
        QVERIFY(chart.inspection().contains("150 cached"));
        chart.setMetric(SpendChart::Metric::TaskAverage);
        QCOMPARE(chart.value(1), 6.0);
        QCOMPARE(chart.value(2), 0.0);
        QCOMPARE(chart.rangeValue(), 5.0);
        chart.setMetric(SpendChart::Metric::BotAverage);
        QCOMPARE(chart.rangeValue(), 3.0);
        QVERIFY(chart.inspection().contains("No active bots"));
        QVERIFY(chart.setBuckets({c, b}));
        QVERIFY(!chart.setBuckets({b, b}));
        QVERIFY(!chart.setBuckets({bucket("bad", std::numeric_limits<double>::quiet_NaN(), 1)}));
        QCOMPARE(chart.selection(), "Tuesday");
        QCOMPARE(selected.count(), 1);
        QVERIFY(chart.setBuckets({c}));
        QVERIFY(chart.selection().isEmpty());
        QCOMPARE(selected.count(), 2);
    }

    void spendPointerAndKeyboardInspection() {
        SpendChart chart;
        chart.resize(480, 288);
        QVERIFY(chart.setBuckets({bucket("A", 1, 1), bucket("B", 2, 1), bucket("C", 3, 1)}));
        chart.show();
        auto* plot = chart.findChild<Chart*>();
        QVERIFY(plot);
        QTest::mouseClick(plot, Qt::LeftButton);
        QCOMPARE(chart.selection(), "B");
        QTest::mouseClick(plot, Qt::LeftButton);
        QVERIFY(chart.selection().isEmpty());
        QTest::keyClick(plot, Qt::Key_End);
        QCOMPARE(chart.selection(), "C");
        QTest::keyClick(plot, Qt::Key_Left);
        QCOMPARE(chart.selection(), "B");
        QTest::keyClick(plot, Qt::Key_Escape);
        QVERIFY(chart.selection().isEmpty());
        QVERIFY(!chart.grab().isNull());
    }

    void usageCardLastFiveAndActivation() {
        UsageCard card;
        QList<SpendBucket> days;
        for (int i = 1; i <= 6; ++i) days << bucket(QString::number(i), i, 1);
        card.setDays(days);
        QCOMPARE(card.todayCost(), 6.0);
        QCOMPARE(card.recentCost(), 20.0);
        card.setActive(true);
        QSignalSpy open(&card, &UsageCard::openRequested);
        QTest::keyClick(&card, Qt::Key_Return);
        QCOMPARE(open.count(), 1);
        QVERIFY(card.isActive());
    }

    void usageFiltersKeepMissingSelectionAndResetAtomically() {
        UsageFilters filters;
        using Facet = UsageFilters::Facet;
        filters.setOptions(Facet::Workspace, {{"a", "A", 2.4}, {"a", "Duplicate"}, {"b", "B"}});
        QSignalSpy changed(&filters, &UsageFilters::filtersChanged);
        filters.setFilter(Facet::Workspace, "a");
        filters.setFilter(Facet::Model, "model-a");
        filters.setOptions(Facet::Model, {{"model-b", "New"}});
        QCOMPARE(filters.filter(Facet::Model), "model-a");
        QVERIFY(filters.matches("a", "bot", "model-a", "reply"));
        QVERIFY(!filters.matches("b", "bot", "model-a", "reply"));
        QCOMPARE(changed.count(), 2);
        filters.reset();
        filters.reset();
        QCOMPARE(changed.count(), 3);
        QVERIFY(!filters.hasFilters());
    }

    void contextSeverityUsesUnroundedShare() {
        ContextBreakdown context;
        context.setUsage(699, 0, 0, 1000);
        QCOMPARE(context.percent(), 70);
        QCOMPARE(context.level(), ContextBreakdown::Level::Normal);
        QCOMPARE(context.slices().first().label, "Conversation");
        context.setUsage(600, 50, 50, 1000, {{"Rules", 1, "Notes"}, {"Tools", 0, {}}, {"Chat", 699, {}}});
        QCOMPARE(context.slices().size(), 2);
        QCOMPARE(context.freeTokens(), 300);
        QCOMPARE(context.level(), ContextBreakdown::Level::Warning);
        auto* fresh = button(context, "New chat");
        QVERIFY(fresh && !fresh->isHidden());
        QSignalSpy newChat(&context, &ContextBreakdown::newChatRequested);
        fresh->click();
        QCOMPARE(newChat.count(), 1);
        context.setUsage(1050, 0, 0, 1000);
        QCOMPARE(context.percent(), 100);
        QCOMPARE(context.freeTokens(), 0);
        QCOMPARE(context.level(), ContextBreakdown::Level::Critical);
        context.setNewChatEnabled(false);
        QVERIFY(fresh->isHidden());
    }

    void activityLineWaitingAndAccessibleSteps() {
        ActivityLine line;
        line.setActivity("Merging", "Merge main", {"Fetch", "Apply"}, "Queued");
        QSignalSpy waiting(&line, &ActivityLine::waitingChanged);
        line.setWaiting(true);
        line.setWaiting(true);
        QCOMPARE(waiting.count(), 1);
        QCOMPARE(line.details(), "Merge main\nFetch\nApply\nQueued");
        auto* trace = line.findChild<TraceLine*>();
        QVERIFY(trace);
        QCOMPARE(trace->glyph(), TraceGlyph::Clock);
        QCOMPARE(trace->status(), TraceStatus::Pending);
        line.setWaiting(false);
        QCOMPARE(trace->status(), TraceStatus::Running);
        QCOMPARE(line.accessibleDescription(), line.details());
    }

    void syncDeterminateMetadataAndCompact() {
        SyncProgressBar sync;
        QCOMPARE(sync.percent(), -1);
        QSignalSpy changes(&sync, &SyncProgressBar::percentChanged);
        sync.setProgress({"Uploading", 1, 3, 1024, 1048576, 1});
        QCOMPARE(sync.percent(), 33);
        QCOMPARE(sync.metricText(), "1 KB / 1.0 MB");
        auto* skipped = label(sync, "Skipped 1 already-synced thread.");
        QVERIFY(skipped && !skipped->isHidden());
        sync.setCompact(true);
        QVERIFY(skipped->isHidden());
        sync.setProgress({"Finishing", 0, 0, 0, 0, 0, true});
        QCOMPARE(sync.percent(), 95);
        QCOMPARE(sync.metricText(), "95%");
        sync.setProgress({"Done", 5, 4});
        QCOMPARE(sync.percent(), 100);
        sync.setProgress({"Starting"});
        QCOMPARE(sync.percent(), -1);
        QCOMPARE(sync.findChild<Progress*>()->maximum(), 0);
        QCOMPARE(changes.count(), 4);
    }
};

QTEST_MAIN(WerkConversationTest)
#include "werk_conversation_test.moc"
