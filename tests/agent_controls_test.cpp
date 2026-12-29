// SPDX-License-Identifier: MIT
#include <shadcn/agent_controls.hpp>
#include <shadcn/navigation.hpp>

#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class AgentControlsTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void laneSnapshotsAndEditing() {
        using enum AgentLanes::Status;
        AgentLanes lanes;
        lanes.setNow(1000);
        lanes.setSpan(500);
        QVERIFY(lanes.setLanes({{"a", "<b>Agent</b>"}},
                               {{"first", "a", "Archived", Done, 0, 200},
                                {"last", "a", "Check", Waiting, 700}}));
        const auto before = lanes.tasks();
        QVERIFY(!lanes.setTasks({before.first(), before.first()}));
        QVERIFY(!lanes.setTasks({{"other", "unknown", "Missing agent"}}));
        QVERIFY(!lanes.setTasks({{"bad", "a", "Reversed", Done, 800, 700}}));
        QVERIFY(lanes.tasks() == before);
        QCOMPARE(lanes.currentTaskId(), QStringLiteral("last"));
        lanes.resize(320, lanes.sizeHint().height());
        lanes.show();
        QCoreApplication::processEvents();
        QVERIFY(lanes.minimumSizeHint().width() <= 320);
        QSignalSpy selected(&lanes, &AgentLanes::taskSelected);
        QTest::keyClick(&lanes, Qt::Key_Left);
        QCOMPARE(lanes.currentTaskId(), QStringLiteral("first"));
        QCOMPARE(selected.size(), 1);
        QSignalSpy edits(&lanes, &AgentLanes::taskRenamed);
        QTest::keyClick(&lanes, Qt::Key_F2);
        auto* editor = lanes.findChild<Input*>();
        QVERIFY(editor && editor->isVisible());
        editor->setText("  <i>Title</i>  ");
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(edits.size(), 1);
        QCOMPARE(lanes.tasks().first().title, QStringLiteral("<i>Title</i>"));
        QVERIFY(!lanes.renameTask("first", "  "));
        QVERIFY(lanes.setTasks({lanes.tasks().last(), lanes.tasks().first()}));
        QCOMPARE(lanes.currentTaskId(), QStringLiteral("first"));
        QVERIFY(lanes.setTasks({}));
        QVERIFY(lanes.currentTaskId().isEmpty());
    }

    void waitingTasksOnly() {
        using enum AgentLanes::Status;
        AgentLanes lanes;
        lanes.setNow(900);
        QVERIFY(lanes.setLanes({{"a", "Editor"}, {"b", "Publisher"}},
                               {{"review", "a", "Proof", Waiting, 500},
                                {"ship", "b", "Post", Waiting, 800}}));
        QSignalSpy resumed(&lanes, &AgentLanes::taskApproved);
        QSignalSpy stopped(&lanes, &AgentLanes::taskRejected);
        QVERIFY(lanes.decide("review", true));
        QVERIFY(!lanes.decide("review", false));
        QVERIFY(lanes.decide("ship", false));
        QVERIFY(!lanes.decide("missing", true));
        QCOMPARE(lanes.tasks().first().status, Running);
        QCOMPARE(lanes.tasks().last().status, Failed);
        QCOMPARE(lanes.tasks().last().endMs.value_or(-1), 900);
        QCOMPARE(resumed.size(), 1);
        QCOMPARE(stopped.size(), 1);
        QCOMPARE(stopped.first().first().toString(), QStringLiteral("ship"));
    }

    void levelKeysAndPersistentPins() {
        using enum AutonomyDial::Level;
        using enum AutonomyDial::Risk;
        AutonomyDial dial;
        QVERIFY(dial.setActions({{"a", "Read", Safe}, {"b", "Post", Risky}, {"c", "Erase", Destructive}}));
        QVERIFY(!dial.asksFirst("a"));
        QVERIFY(dial.asksFirst("b"));
        QVERIFY(dial.asksFirst("c"));
        dial.resize(320, dial.sizeHint().height());
        dial.show();
        QCoreApplication::processEvents();
        QVERIFY(dial.minimumSizeHint().width() <= 320);
        QSignalSpy changed(&dial, &AutonomyDial::levelChanged);
        QSignalSpy pinned(&dial, &AutonomyDial::pinnedChanged);
        QVERIFY(dial.setPinned("c", true));
        QVERIFY(!dial.setPinned("unknown", true));
        QVERIFY(dial.focusProxy());
        QTest::keyClick(dial.focusProxy(), Qt::Key_Right);
        QCOMPARE(dial.level(), FullAuto);
        QVERIFY(!dial.asksFirst("b"));
        QVERIFY(dial.asksFirst("c"));
        QTest::keyClick(dial.focusProxy(), Qt::Key_Right);
        QCOMPARE(changed.size(), 1);
        auto* first = dial.findChild<Button*>("alwaysAsk");
        QVERIFY(first);
        QTest::mouseClick(first, Qt::LeftButton);
        QCOMPARE(dial.level(), AlwaysAsk);
        QVERIFY(dial.asksFirst("a"));
        dial.setLayoutDirection(Qt::RightToLeft);
        QTest::keyClick(first, Qt::Key_Left);
        QCOMPARE(dial.level(), IfRisky);
        dial.setLevel(FullAuto);
        QVERIFY(dial.setPinned("c", false));
        QVERIFY(!dial.asksFirst("c"));
        QCOMPARE(pinned.size(), 2);
    }

    void previewAndAnswerOnce() {
        DecisionInbox inbox;
        QVERIFY(inbox.setDecisions({{"a", "<b>Post?</b>", "<i>Plain</i>", "Post", "Skip", true},
                                    {"b", "Discard?", {}, "Discard", "Keep", true}}));
        QVERIFY(!inbox.setDecisions({{"x", "One"}, {"x", "Two"}}));
        QSignalSpy preview(&inbox, &DecisionInbox::previewed);
        QSignalSpy yes(&inbox, &DecisionInbox::approved);
        QSignalSpy no(&inbox, &DecisionInbox::rejected);
        QVERIFY(inbox.preview("a"));
        QCOMPARE(preview.size(), 1);
        QCOMPARE(inbox.decisions().size(), 2);
        QVERIFY(!inbox.decisions().first().collapsed);
        QVERIFY(yes.isEmpty() && no.isEmpty());
        bool plainDetail = false;
        for (auto* label : inbox.findChildren<QLabel*>())
            if (label->text() == "<i>Plain</i>") plainDetail = label->textFormat() == Qt::PlainText;
        QVERIFY(plainDetail);
        QVERIFY(inbox.minimumSizeHint().width() <= 320);
        QVERIFY(inbox.approve("a"));
        QVERIFY(!inbox.reject("a"));
        QCOMPARE(yes.size(), 1);
        QCOMPARE(yes.first().first().toString(), QStringLiteral("a"));
        QCOMPARE(inbox.decisions().size(), 1);
        QVERIFY(!inbox.decisions().first().collapsed);
        QVERIFY(inbox.reject("b"));
        QCOMPARE(no.size(), 1);
        QVERIFY(inbox.decisions().isEmpty());
        QVERIFY(!inbox.preview("b"));
    }
};

QTEST_MAIN(AgentControlsTest)
#include "agent_controls_test.moc"
