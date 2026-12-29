// SPDX-License-Identifier: MIT
#include <shadcn/knowledge.hpp>
#include <shadcn/controls.hpp>
#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class KnowledgeTest : public QObject {
    Q_OBJECT
    static Button* action(QWidget& host, const QString& name) {
        for (auto* b : host.findChildren<Button*>())
            if (b->accessibleName() == name && b->isVisibleTo(&host)) return b;
        return nullptr;
    }
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void substitutionIsLiteralAndPreservesDrafts() {
        PromptLibrary library;
        library.setTemplates({{"a", "Repeat", "{who}: {topic-1} / {who}", "Brief", {{"topic-1", "maps"}}},
                              {"b", "Static", "No fields", "Notes"}});
        QSignalSpy used(&library, &PromptLibrary::used);
        auto* who = library.variableInput("who");
        QVERIFY(who);
        who->setText(" ");
        QVERIFY(!library.isReady());
        QCOMPARE(library.prompt(), "{who}: maps / {who}");
        QTest::keyClick(who, Qt::Key_Return);
        QCOMPARE(used.size(), 0);
        who->setText("<b>{topic-1}</b>");
        QVERIFY(library.isReady());
        QTest::keyClick(who, Qt::Key_Return);
        QCOMPARE(used.size(), 1);
        QCOMPARE(used.first(), QVariantList({"a", "<b>{topic-1}</b>: maps / <b>{topic-1}</b>"}));
        library.search().setText("NOTES");
        QCOMPARE(library.currentId(), "b");
        QVERIFY(library.isReady());
        library.search().setText("missing");
        QVERIFY(!library.isReady());
        QVERIFY(library.prompt().isEmpty());
        library.setCurrentId("a");
        QCOMPARE(library.prompt(), used.first().at(1).toString());
        QVERIFY(library.minimumSizeHint().width() <= 320);
    }

    void memoryActionsRespectScopeAndSearch() {
        MemoryPanel panel;
        panel.setMemories({{"a", "Plant beans", "Home"}, {"b", "Plant trees", "Work", true}});
        QCOMPARE(panel.visibleIds(), QStringList({"b", "a"}));
        QSignalSpy pinned(&panel, &MemoryPanel::pinnedChanged);
        QSignalSpy edited(&panel, &MemoryPanel::memoryEdited);
        QSignalSpy removed(&panel, &MemoryPanel::memoryRemoved);
        panel.setScope("Home");
        panel.search().setText("PLANT");
        QCOMPARE(panel.visibleIds(), QStringList{"a"});
        QVERIFY(action(panel, "Pin"));
        action(panel, "Pin")->click();
        QCOMPARE(pinned.size(), 1);
        QCOMPARE(pinned.first(), QVariantList({"a", true}));
        QVERIFY(action(panel, "Edit"));
        action(panel, "Edit")->click();
        auto* edit = panel.findChild<Textarea*>();
        QVERIFY(edit);
        edit->setPlainText(" ");
        QVERIFY(action(panel, "Save"));
        QVERIFY(!action(panel, "Save")->isEnabled());
        edit->setPlainText("<b>Sow seeds</b>");
        action(panel, "Save")->click();
        QCOMPARE(edited.size(), 1);
        QCOMPARE(edited.first(), QVariantList({"a", "<b>Sow seeds</b>"}));
        QVERIFY(panel.visibleIds().isEmpty());
        panel.search().clear();
        QVERIFY(action(panel, "Delete"));
        action(panel, "Delete")->click();
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed.first().first().toString(), "a");
        QCOMPARE(panel.visibleIds(), QStringList{"b"});
        QVERIFY(panel.scope().isEmpty());
        QVERIFY(panel.minimumSizeHint().width() <= 320);
    }

    void recordedRunsAndMetricDirection() {
        EvaluationRun baseline{"base", "Baseline", {{"one", 3, 90}, {"two", 4, 10}}};
        QCOMPARE(baseline.passPercent(), 75.0);
        QCOMPARE(baseline.averageScore(), 3.5);
        QCOMPARE(baseline.medianLatencyMs(), 50.0);
        ExperimentCard card;
        card.setRuns({baseline, {"best", "Revised", {{"one", 5, 140}, {"two", 4, 130}}}, {"none", "Empty", {}}});
        QCOMPARE(card.leaderId(), "best");
        QSignalSpy changed(&card, &ExperimentCard::runChanged);
        QSignalSpy picked(&card, &ExperimentCard::winnerChosen);
        card.setCurrentRunId("best");
        card.setMetric(ExperimentCard::Metric::Latency);
        QCOMPARE(card.leaderId(), "base");
        QCOMPARE(card.currentRunId(), "best");
        QCOMPARE(changed.size(), 1);
        QVERIFY(action(card, "Choose winner"));
        action(card, "Choose winner")->click();
        QCOMPARE(picked.size(), 1);
        QCOMPARE(picked.first().first().toString(), "best");
        card.setCurrentRunId("none");
        QVERIFY(!action(card, "Choose winner")->isEnabled());
        card.setRuns({});
        QVERIFY(card.currentRunId().isEmpty());
        QVERIFY(card.leaderId().isEmpty());
        QVERIFY(card.minimumSizeHint().width() <= 320);
    }
};

QTEST_MAIN(KnowledgeTest)
#include "knowledge_test.moc"
