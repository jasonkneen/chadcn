// SPDX-License-Identifier: MIT
#include <shadcn/werk_composer.hpp>
#include <shadcn/werk_files.hpp>
#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class WerkComposerTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void boundedHistoryPreservesDraftAndDoesNotRecallAttachments() {
        PromptInput prompt;
        auto& editor = prompt.editor();
        prompt.setHistoryLimit(2);
        for (const auto& text : {"one", "two", "three", "three"}) {
            prompt.setText(text);
            QTest::keyClick(&editor, Qt::Key_Return);
        }
        QCOMPARE(prompt.history(), QStringList({"two", "three"}));
        prompt.setText("draft");
        QTest::keyClick(&editor, Qt::Key_Up);
        QCOMPARE(prompt.text(), "three");
        QTest::keyClick(&editor, Qt::Key_Up);
        QCOMPARE(prompt.text(), "two");
        QTest::keyClick(&editor, Qt::Key_Down);
        QTest::keyClick(&editor, Qt::Key_Down);
        QCOMPARE(prompt.text(), "draft");
        prompt.setText("first\nsecond");
        editor.moveCursor(QTextCursor::End);
        QTest::keyClick(&editor, Qt::Key_Up);
        QCOMPARE(prompt.text(), "first\nsecond");
        prompt.setHistoryLimit(0);
        QVERIFY(prompt.history().isEmpty());
        prompt.setText({});
        prompt.addAttachment("photo");
        auto* send = prompt.findChildren<Button*>().last();
        QCOMPARE(send->text(), "Send");
        QVERIFY(send->isEnabled());
        QSignalSpy sent(&prompt, &PromptInput::submitted);
        send->click();
        QCOMPARE(sent.count(), 1);
        QVERIFY(!send->isEnabled());
    }

    void modelPickerFiltersAndUpdatesCapabilities() {
        ComposerControls controls;
        auto& models = controls.modelSelector();
        models.setModels({{"b", "Beta", "Local", {"Basic"}, "Basic", "Offline", {false, true}},
                          {"a", "Alpha", "Team", {"Low", "High"}, "High", "Plan", {true, false, true}}});
        QCOMPARE(models.currentModel(), "b");
        QCOMPARE(models.currentEffort(), "Basic");
        QCOMPARE(controls.authBadge().authLabel(), "Offline");
        QVERIFY(controls.capabilities().accessibleName().contains("No tool"));
        controls.favoriteButton().click();
        QCOMPARE(models.favoriteModels(), QStringList({"b"}));
        controls.show();
        Button* trigger = nullptr;
        for (auto* button : models.findChildren<Button*>())
            if (button->text() == "Beta") trigger = button;
        QVERIFY(trigger);
        trigger->click();
        auto* command = models.findChild<Command*>();
        QVERIFY(command && command->isVisible());
        QTest::keyClicks(&command->search(), "team");
        QTest::keyClick(&command->search(), Qt::Key_Return);
        QCOMPARE(models.currentModel(), "a");
        QCOMPARE(models.currentEffort(), "High");
        QCOMPARE(controls.authBadge().authLabel(), "Plan");
        QVERIFY(!controls.favoriteButton().isChecked());
        QVERIFY(controls.capabilities().capabilities().reasoning);
        models.setSearchEnabled(false);
        QVERIFY(trigger->menu());
        models.setModels({});
        QVERIFY(models.currentModel().isEmpty());
        QVERIFY(!controls.favoriteButton().isEnabled());
    }

    void explicitAndInheritedChoices() {
        ApprovalsPicker approvals;
        NetworkPicker network;
        QCOMPARE(approvals.effectivePolicy(), "ask");
        QCOMPARE(network.effectiveAccess(), "off");
        const auto choices = ApprovalsPicker::standardOptions();
        QCOMPARE(choices.first().value, "plan");
        QCOMPARE(choices[1].value, "accept-writes");
        QCOMPARE(choices[2].value, "yolo");
        QCOMPARE(choices[2].label, "YOLO");
        QVERIFY(choices[2].danger);
        approvals.setInheritedPolicy("auto");
        QCOMPARE(approvals.effectivePolicy(), "ask");
        approvals.setValue({});
        QCOMPARE(approvals.effectivePolicy(), "auto");
        approvals.setInheritedPolicy("plan");
        QCOMPARE(approvals.effectivePolicy(), "plan");
        approvals.setInheritedPolicy("accept-writes");
        QCOMPARE(approvals.effectivePolicy(), "accept-writes");
        approvals.setInheritedPolicy("read-only");
        QCOMPARE(approvals.effectivePolicy(), "read-only");
        approvals.setInheritedPolicy({});
        QCOMPARE(approvals.value(), "ask");
        network.setInheritedAccess("git");
        network.setValue({});
        QCOMPARE(network.effectiveAccess(), "git");
    }

    void previewUsesSuppliedContentAndDoesNotReadSource() {
        Attachment file;
        file.setFilePath("/no/file.txt");
        QVERIFY(!file.openPreview());
        file.setTextPreview("<b>verbatim</b>");
        file.show();
        QVERIFY(file.openPreview());
        auto* viewer = file.findChild<FileViewer*>();
        QVERIFY(viewer);
        QCOMPARE(viewer->editor().toPlainText(), "<b>verbatim</b>");
        QVERIFY(viewer->editor().isReadOnly());
        QVERIFY(file.openPreview());
        QCOMPARE(file.findChildren<FileViewer*>().size(), 1);
    }

    void voiceAndComposerActions() {
        ComposerTab tab;
        QSignalSpy actions(&tab, &ComposerTab::actionTriggered);
        tab.addAction("Review").click();
        QCOMPARE(actions.takeFirst().first().toString(), "Review");
        VoiceHUD hud;
        QSignalSpy mute(&hud, &VoiceHUD::mutedChanged);
        hud.setState(VoiceHUD::State::Listening);
        hud.setLevel(2);
        QCOMPARE(hud.findChild<Progress*>()->value(), 100);
        hud.setMuted(true);
        QCOMPARE(mute.count(), 1);
        QCOMPARE(hud.accessibleName(), "Muted");
        QVERIFY(hud.findChild<Progress*>()->isHidden());
        hud.setState(VoiceHUD::State::Error, "Offline");
        QSignalSpy retry(&hud, &VoiceHUD::retryRequested);
        for (auto* button : hud.findChildren<Button*>())
            if (button->text() == "Retry") button->click();
        QCOMPARE(retry.count(), 1);
    }
};

QTEST_MAIN(WerkComposerTest)
#include "werk_composer_test.moc"
