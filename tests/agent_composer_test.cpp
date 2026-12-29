// SPDX-License-Identifier: MIT
#include <shadcn/agent_composer.hpp>
#include <shadcn/widgets.hpp>
#include <QApplication>
#include <QJsonArray>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QSettings>
#include <QUuid>

using namespace shadcn;

class AgentComposerTest : public QObject {
    Q_OBJECT
private slots:
    void init() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void layoutIsolation() {
        const auto key = QUuid::createUuid().toString();
        const auto group = "shadcn/composer/" + QString::fromLatin1(key.toUtf8().toHex());
        QSettings settings;
        settings.setValue(group + "/hidden", QStringList{"repo"});
        AgentComposer first, second;
        first.setLayoutSettingsKey(key);
        second.setLayoutSettingsKey(key + "/other");
        first.show();
        second.show();
        settings.remove(group);
        QVERIFY(!first.cardVisible("repo"));
        QVERIFY(second.cardVisible("repo"));
        first.setLayoutSettingsKey({});
        QVERIFY(first.cardVisible("repo"));
    }

    void runtimeControlsAreIndependent() {
        AgentComposer ui;
        ui.resize(1200, 847);
        ui.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ui));
        auto click = [&](QPoint pt) { ui.repaint(); QTest::mouseClick(&ui, Qt::LeftButton, {}, pt); };
        ui.editor().setPlainText("Keep this draft");
        QSignalSpy submitted(&ui, &AgentComposer::submitted);
        QCOMPARE(ui.cardPosition("repo"), QPointF(124, 362));
        QCOMPARE(ui.cardPosition("folders"), QPointF(76, 509));
        QVERIFY(!ui.cardVisible("skills"));
        QVERIFY(!ui.cardVisible("refs"));
        click({452, 576}); // Only the cards picker appears.
        QCOMPARE(ui.activePicker(), QString("cards"));
        click({451, 310});
        QVERIFY(!ui.cardVisible("repo"));
        QVERIFY(ui.cardVisible("folders"));
        click({451, 310});
        QVERIFY(ui.cardVisible("repo"));
        click({452, 576});
        QVERIFY(ui.activePicker().isEmpty());
        click({512, 576});
        QVERIFY(!ui.cardVisible("research"));
        QVERIFY(!ui.inspectorVisible());
        QVERIFY(!ui.runOptions()["context"].toBool());
        click({512, 576});
        QVERIFY(ui.cardVisible("research"));
        QCOMPARE(ui.roles().size(), 3);
        click({639, 576});
        QCOMPARE(ui.roles().size(), 4);
        click({578, 576});
        QCOMPARE(ui.roles().size(), 3);
        click({950, 385});
        QVERIFY(ui.isAgentExpanded(0));
        QVERIFY(!ui.isAgentExpanded(1));
        click({950, 385});
        QVERIFY(!ui.isAgentExpanded(0));
        click({1092, 360});
        QCOMPARE(ui.roles().size(), 2);
        QCOMPARE(ui.editor().toPlainText(), QString("Keep this draft"));
        QVERIFY(submitted.isEmpty());
    }
    void skillPickerAndEffort() {
        AgentComposer ui;
        ui.resize(1200, 847);
        ui.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ui));
        ui.setWorkspace("studio", {"src/", "src/main.cpp", "README.md"});
        ui.acceptEvent({{"type", "choices"}, {"kind", "skills"}, {"items", QJsonArray{
            QJsonObject{{"id", "review"}, {"label", "review"}},
            QJsonObject{{"id", "tests"}, {"label", "tests"}}}}});
        auto click = [&](QPoint pt) { ui.repaint(); QTest::mouseClick(&ui, Qt::LeftButton, {}, pt); };
        click({160, 597});
        QCOMPARE(ui.activePicker(), QString("folders"));
        QTest::keyClick(&ui, Qt::Key_Return);
        QCOMPARE(ui.runOptions()["focus"].toArray(), QJsonArray{"src"});
        QTest::keyClick(&ui, Qt::Key_Escape);
        ui.editor().setFocus();
        QTest::keyClicks(&ui.editor(), "Please /te");
        QCOMPARE(ui.activePicker(), QString("slash"));
        QTest::keyClick(&ui.editor(), Qt::Key_Return);
        QCOMPARE(ui.editor().toPlainText(), QString("Please /tests "));
        QVERIFY(ui.cardVisible("skills"));
        QCOMPARE(ui.runOptions()["skills"].toArray(), QJsonArray{"tests"});
        const auto skill = ui.cardPosition("skills").toPoint();
        click(skill + QPoint(-20, 31));
        QVERIFY(!ui.cardVisible("skills"));
        QVERIFY(ui.runOptions()["skills"].toArray().isEmpty());
        QCOMPARE(ui.runOptions()["effort"].toString(), QString("medium"));
        QTest::mousePress(&ui, Qt::LeftButton, {}, {716, 437});
        QTest::mouseMove(&ui, {790, 437});
        QTest::mouseRelease(&ui, Qt::LeftButton, {}, {790, 437});
        QCOMPARE(ui.runOptions()["effort"].toString(), QString("ultracode"));
        QCOMPARE(ui.mode(), QString("Build"));
        click({485, 437});
        QCOMPARE(ui.activePicker(), QString("model"));
        QTest::keyClick(&ui, Qt::Key_Escape);
        QVERIFY(ui.activePicker().isEmpty());
    }
    void cardsAndCamera() {
        AgentComposer ui;
        ui.resize(1200, 847);
        ui.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ui));
        QCOMPARE(ui.zoom(), 1.);
        QCOMPARE(ui.cardPosition("composer"), QPointF(388, 417));
        QSignalSpy moved(&ui, &AgentComposer::cardMoved);
        QTest::mousePress(&ui, Qt::LeftButton, {}, {415, 437});
        QTest::mouseMove(&ui, {455, 457});
        QTest::mouseRelease(&ui, Qt::LeftButton, {}, {455, 457});
        QCOMPARE(moved.count(), 1);
        QCOMPARE(ui.cardPosition("composer"), QPointF(428, 437));
        QCOMPARE(ui.cardPosition("repo"), QPointF(164, 382));
        QCOMPARE(ui.cardPosition("agent0"), QPointF(907, 345));
        ui.setZoom(1.5);
        QCOMPARE(ui.zoom(), 1.5);
        ui.fitView();
        QCOMPARE(ui.zoom(), 1.);
    }

    void promptAndApproval() {
        AgentComposer ui;
        ui.resize(1200, 847);
        ui.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ui));
        QSignalSpy submitted(&ui, &AgentComposer::submitted);
        ui.submit();
        QCOMPARE(submitted.count(), 0);
        ui.editor().setPlainText("Review my changes");
        QTest::keyClick(&ui.editor(), Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(submitted.count(), 1);
        QVERIFY(ui.running());
        ui.acceptEvent({{"type", "agent_start"}, {"role", "Explorer"}});
        ui.acceptEvent({{"type", "delta"}, {"role", "Explorer"}, {"text", "Testing"}});
        QSignalSpy approvals(&ui, &AgentComposer::approvalRequested);
        ui.acceptEvent({{"type", "approval"}, {"id", "once"}, {"command", "Review the sample"}});
        QVERIFY(ui.inspectorVisible());
        QVERIFY(approvals.isEmpty());
        for (auto* button : ui.findChildren<QPushButton*>())
            if (button->text() == "Approve once") { button->click(); button->click(); }
        QCOMPARE(approvals.count(), 1);
        QCOMPARE(approvals.first().at(0).toString(), "once");
        ui.acceptEvent({{"type", "approval_resolved"}, {"id", "once"}});
        ui.acceptEvent({{"type", "complete"}, {"answer", "Done"}});
        QVERIFY(!ui.running());
        ui.showInspector(AgentComposer::Panel::History);
        QCOMPARE(ui.panel(), AgentComposer::Panel::History);
        ui.closeInspector();
        ui.replay();
        QCOMPARE(submitted.count(), 1);
        QVERIFY(!ui.inspectorVisible());
    }

    void referencesAndRoles() {
        AgentComposer ui;
        ui.resize(1200, 847);
        ui.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ui));
        ui.repaint();
        QTest::mouseClick(&ui, Qt::LeftButton, {}, {414, 576});
        QCOMPARE(ui.activePicker(), QString("refs"));
        QVERIFY(!ui.cardVisible("refs"));
        ui.repaint();
        QTest::mouseClick(&ui, Qt::LeftButton, {}, {416, 666});
        QVERIFY(ui.cardVisible("refs"));
        QCOMPARE(ui.selectedReferences().size(), 1);
        QVERIFY(!ui.selectedReferences().first().isNull());
        QImage tile(12, 12, QImage::Format_RGB32);
        tile.fill(Qt::blue);
        for (int i = 0; i < 3; ++i) QVERIFY(ui.addReference(tile));
        QVERIFY(!ui.addReference(tile));
        QCOMPARE(ui.selectedReferences().size(), 4);
        ui.setRoles({"Builder", "Tester", "Builder"});
        QCOMPARE(ui.roles(), QStringList({"Builder", "Tester"}));
        QSignalSpy stopped(&ui, &AgentComposer::stopRequested);
        ui.editor().setPlainText("Stop this demo");
        ui.submit();
        ui.stop();
        ui.stop();
        QCOMPARE(stopped.count(), 1);
    }

    void recenterDoesNotReplayEntrance() {
        install(*qApp, Theme::neutral(), MotionPolicy::Full);
        AgentComposer ui;
        ui.resize(1200, 847);
        ui.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ui));
        QTRY_VERIFY_WITH_TIMEOUT(ui.editor().isVisible(), 1800);
        ui.editor().setPlainText("Keep editing");
        QSignalSpy finished(&ui, &AgentComposer::replayFinished);
        ui.setZoom(1.25);
        ui.replay();
        QVERIFY(ui.editor().isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1200);
        QCOMPARE(ui.zoom(), 1.);
        QCOMPARE(ui.editor().toPlainText(), QStringLiteral("Keep editing"));
        QVERIFY(ui.editor().isVisible());
    }
};
QTEST_MAIN(AgentComposerTest)
#include "agent_composer_test.moc"
