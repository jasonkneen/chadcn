// SPDX-License-Identifier: MIT
#include <shadcn/overlays.hpp>
#include <shadcn/werk_controls.hpp>

#include <QApplication>
#include <QClipboard>
#include <QListWidget>
#include <QSignalSpy>
#include <QTest>
#include <QVariantAnimation>

using namespace shadcn;

class WerkControlsTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void splitKeepsPrimaryAndAlternativesDistinct() {
        SplitMenu split("Run & inspect");
        QVERIFY(!split.menuButton().isEnabled());
        split.setItems({{"Unavailable", "Not on this machine", {}, false},
                        {"Dry run", "Preview <b>without</b> saving"}, {"Run later"}});
        split.setButtonSize(ButtonSize::Sm);
        split.setVariant(Variant::Outline);
        QCOMPARE(split.menuButton().buttonSize(), ButtonSize::IconSm);
        QCOMPARE(split.primaryButton().accessibleName(), "Run & inspect");
        QSignalSpy primary(&split, &SplitMenu::primaryTriggered);
        QSignalSpy picked(&split, &SplitMenu::itemTriggered);
        QSignalSpy opened(&split, &SplitMenu::openChanged);
        split.show();
        QTest::keyClick(&split.primaryButton(), Qt::Key_Return);
        QCOMPARE(primary.size(), 1);
        QTest::keyClick(&split.primaryButton(), Qt::Key_Down);
        QVERIFY(split.isOpen());
        auto* list = split.findChild<QListWidget*>();
        QVERIFY(list);
        QCOMPARE(list->currentRow(), 1);
        QCOMPARE(list->currentItem()->data(Qt::AccessibleDescriptionRole).toString(), "Preview <b>without</b> saving");
        QTest::keyClick(list, Qt::Key_Return);
        QVERIFY(!split.isOpen());
        QCOMPARE(picked.size(), 1);
        QCOMPARE(picked.constFirst().at(0).toInt(), 1);
        QCOMPARE(primary.size(), 1);
        QCOMPARE(opened.size(), 2);
        split.menuButton().click();
        QTest::keyClick(list, Qt::Key_Escape);
        QVERIFY(!split.isOpen());
        QCOMPARE(picked.size(), 1);
        split.setItems({});
        split.showMenu();
        QVERIFY(!split.isOpen());
    }

    void choiceTriggerReservesShadowSpace() {
        auto theme = Theme::neutral();
        install(*qApp, theme, MotionPolicy::Reduced);
        SettingsSelect picker;
        picker.setOptions({{"ask", "Ask first"}});
        picker.setValue("ask");
        const auto plain = picker.sizeHint();
        SurfaceStyle surfaces;
        surfaces.sm = {5, 5, {0,0,0}, true};
        surfaces.focus = {8, 8, {0,0,0}, true};
        theme.setSurfaces(surfaces);
        install(*qApp, theme, MotionPolicy::Reduced);
        QCOMPARE(picker.sizeHint(), plain + QSize(8,5));
        picker.setVariant(Variant::Ghost);
        QCOMPARE(picker.sizeHint(), plain);
        install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
    }

    void choicePopupFollowsThemeSwitch() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        SettingsSelect picker;
        picker.setOptions({{"12", "12 px"}, {"14", "14 px"}, {"16", "16 px"}});
        picker.setValue("14");
        picker.show();
        auto* list = picker.findChild<QListWidget*>();
        QVERIFY(list);
        for (const auto mode : {ColorMode::Dark, ColorMode::Light}) {
            if (mode == ColorMode::Light) install(*qApp, Theme::neutral(mode), MotionPolicy::Reduced);
            picker.showPopup();
            QTRY_VERIFY(list->isVisible());
            // Sample blank space in an unselected row, not its text or the check mark.
            const auto row = list->visualItemRect(list->item(0));
            auto* popup = list->window();
            const auto point = list->viewport()->mapTo(popup, row.center());
            const auto image = popup->grab().toImage();
            const auto background = image.pixelColor(point * image.devicePixelRatio());
            QCOMPARE(background.lightness() > 128, mode == ColorMode::Light);
            picker.hidePopup();
        }
    }

    void groupedSettingsAndChip() {
        SettingsSelect picker;
        picker.setAccessibleName("Access");
        picker.setValue("review");
        picker.setHeading("Policy");
        picker.setOptions({{"read", "Read"}});
        picker.setGroups({{"Advanced", {{.value = "blocked", .label = "Offline", .enabled = false},
                                        {.value = "review", .label = "Ask & review", .badge = "Default",
                                         .hint = "Confirm edits"}}}});
        QCOMPARE(picker.currentLabel(), "Ask & review");
        QCOMPARE(picker.accessibleName(), "Access");
        QCOMPARE(picker.popupAlign(), PopupAlign::End);
        QCOMPARE(picker.variant(), Variant::Secondary);
        QSignalSpy changes(&picker, &SettingsSelect::valueChanged);
        QSignalSpy picks(&picker, &SettingsSelect::activated);
        picker.show();
        picker.click();
        auto* list = picker.findChild<QListWidget*>();
        QVERIFY(list && list->currentItem());
        QCOMPARE(list->currentItem()->text(), "Ask & review");
        QTest::keyClick(list, Qt::Key_Up);
        QCOMPARE(list->currentItem()->text(), "Read");
        QTest::keyClick(list, Qt::Key_Escape);
        QCOMPARE(picker.value(), "review");
        QCOMPARE(changes.size(), 0);
        picker.showPopup();
        QTest::keyClick(list, Qt::Key_Return);
        QCOMPARE(picks.size(), 1);
        QCOMPARE(changes.size(), 0);
        picker.showPopup();
        QTest::keyClick(list, Qt::Key_Up);
        QTest::keyClick(list, Qt::Key_Space);
        QCOMPARE(picker.value(), "read");
        QCOMPARE(changes.size(), 1);
        QCOMPARE(picks.size(), 2);
        picker.setDisabled(true);
        picker.showPopup();
        QVERIFY(!picker.isOpen());

        ChipSelect chip;
        chip.setOptions({{"local", "Local"}, {"shared", "Shared"}});
        chip.setValue("shared");
        QCOMPARE(chip.currentLabel(), "Shared");
        QCOMPARE(chip.variant(), Variant::Ghost);
        QCOMPARE(chip.buttonSize(), ButtonSize::Sm);
        QCOMPARE(chip.popupAlign(), PopupAlign::Start);
        chip.setIconOnly(true);
        QCOMPARE(chip.accessibleName(), "Shared");
        chip.setOptions({});
        QCOMPARE(chip.value(), "shared");
        QVERIFY(chip.currentLabel().isEmpty());
    }

    void searchDescriptionAndPersistentFallback() {
        SearchSelect picker;
        picker.setSearchPlaceholder("Find project");
        picker.setLook(SearchSelect::Look::Command);
        picker.setGroups({{"Recent", {{"one", "One", {}, "Blue notes"}}},
                          {"Team", {{"two", "Two", {}, "Shared notes", "default"}}},
                          {{}, {{.value = "other", .label = "Other…", .alwaysShown = true}}}});
        picker.setValue("one");
        QSignalSpy changed(&picker, &SearchSelect::valueChanged);
        picker.show();
        QTest::keyClick(&picker, Qt::Key_Down);
        QVERIFY(picker.isOpen());
        auto* list = picker.findChild<QListWidget*>();
        QVERIFY(list);
        QCOMPARE(picker.search().accessibleName(), "Find project");
        picker.search().setText("  ShAReD  ");
        QVERIFY(list->item(0)->isHidden());
        QVERIFY(!list->item(2)->isHidden());
        QVERIFY(!list->item(4)->isHidden());
        QCOMPARE(list->currentRow(), 3);
        QTest::keyClick(&picker.search(), Qt::Key_Return);
        QVERIFY(!picker.isOpen());
        QCOMPARE(picker.value(), "two");
        QCOMPARE(changed.size(), 1);
        picker.showPopup();
        QVERIFY(picker.search().text().isEmpty());
        picker.search().setText("default"); // Metadata is not a searchable label.
        QCOMPARE(list->currentRow(), 4);
        QTest::keyClick(&picker.search(), Qt::Key_Return);
        QCOMPARE(picker.value(), "other");
        picker.setGroups({});
        picker.setEmptyText("<b>Nothing here</b>");
        picker.showPopup();
        QVERIFY(!list->isVisible());
        QTest::keyClick(&picker.search(), Qt::Key_Return);
        QVERIFY(picker.isOpen());
        QTest::keyClick(&picker.search(), Qt::Key_Escape);
        QVERIFY(!picker.isOpen());
        QCOMPARE(changed.size(), 2);
    }

    void compactLabelsAndPlainHints() {
        InfoHint info("<a href='bad'>literal & safe</a>");
        info.setLabel("Read help");
        QCOMPARE(info.accessibleName(), "Read help");
        QCOMPARE(info.hint(), "<a href='bad'>literal & safe</a>");
        info.show();
        QTest::keyClick(&info, Qt::Key_Return);
        auto* tip = info.findChild<Tooltip*>();
        QVERIFY(tip && tip->isVisible());
        QCOMPARE(tip->findChild<QLabel*>()->textFormat(), Qt::PlainText);
        QTest::keyClick(&info, Qt::Key_Escape);
        QVERIFY(!tip->isVisible());
        KeyHint key("↵", "Switch");
        key.setKey("esc");
        key.setLabel("<b>Close</b>");
        QCOMPARE(key.accessibleName(), "esc <b>Close</b>");
        QCOMPARE(key.findChild<Kbd*>()->accessibleName(), "esc");
        for (auto* label : key.findChildren<QLabel*>()) QCOMPARE(label->textFormat(), Qt::PlainText);
        StatusDot dot(StatusTone::Good);
        dot.setPulse(true);
        dot.show();
        QCOMPARE(dot.tone(), StatusTone::Good);
        QVERIFY(dot.pulse());
        auto* animation = dot.findChild<QVariantAnimation*>();
        QVERIFY(animation);
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        dot.setTone(StatusTone::Bad);
        QVERIFY(!dot.accessibleName().isEmpty());
    }

    void linksAndCents() {
        const QUrl url("https://www.example.org/start/Project%20A?view=1#notes");
        LinkChip chip(url);
        QCOMPARE(chip.accessibleName(), "example.org/…/Project A");
        QCOMPARE(LinkChip::linkLabel(QUrl("https://www.example.org")), "example.org");
        QCOMPARE(LinkChip::linkLabel(QUrl("https://example.org/12345678901234567890123456789")),
                 "example.org/123456789012345678901234567…");
        chip.setTitle(" A & B ");
        QCOMPARE(chip.accessibleName(), "A & B");
        QSignalSpy activated(&chip, &LinkChip::activated);
        chip.click();
        QCOMPARE(activated.size(), 1);
        QCOMPARE(activated.constFirst().at(0).toUrl(), url);
        QCOMPARE(CostTag::formatUsd(0), "$0.00");
        QCOMPARE(CostTag::formatUsd(.0049), "<$0.01");
        QCOMPARE(CostTag::formatUsd(.005), "$0.01");
        QCOMPARE(CostTag::formatUsd(1367.914), "$1,367.91");
        CostTag cost(.08);
        cost.setSubscription(true);
        cost.setHint("Included in plan");
        QVERIFY(!cost.icon().isNull());
        QCOMPARE(cost.text(), "$0.08");
        QCOMPARE(cost.accessibleDescription(), cost.hint());
        QSignalSpy clicked(&cost, &CostTag::clicked);
        QTest::keyClick(&cost, Qt::Key_Return);
        QCOMPARE(clicked.size(), 1);
    }

    void copyFeedbackAndReplacement() {
        CopyButton button("one\n<b>two</b>");
        button.setLabel("Copy details");
        QSignalSpy changed(&button, &CopyButton::copiedChanged);
        QSignalSpy copied(&button, &CopyButton::copied);
        button.click();
        QCOMPARE(QGuiApplication::clipboard()->text(), button.copyText());
        QVERIFY(button.isCopied());
        button.click();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(copied.size(), 2);
        button.setCopyText("three");
        QVERIFY(!button.isCopied());
        QCOMPARE(button.accessibleDescription(), "Copy details");
        button.copy();
        QTRY_VERIFY_WITH_TIMEOUT(!button.isCopied(), 2500);
        QCOMPARE(changed.size(), 4);
    }

    void noticeDetailsActionsAndReuse() {
        Notice notice("<b>Conflict</b>");
        notice.setTone(NoticeTone::Warning);
        notice.setLines({"Review both versions"});
        notice.setConflicts({"draft/<i>index</i>.md", "readme"});
        notice.setCount(3);
        notice.setCode("First line\n<b>more</b>");
        notice.setActions({{"Retry", Variant::Default, {{"Later", "Defer the retry"}}},
                           {"Discard", Variant::Destructive}});
        QSignalSpy expanded(&notice, &Notice::detailsExpandedChanged);
        QSignalSpy primary(&notice, &Notice::actionTriggered);
        QSignalSpy menu(&notice, &Notice::menuItemTriggered);
        QSignalSpy dismissed(&notice, &Notice::dismissed);
        notice.show();
        QCOMPARE(notice.count(), 3);
        QCOMPARE(notice.conflicts().size(), 2);
        QCOMPARE(notice.findChild<CopyButton*>()->copyText(), notice.code());
        for (auto* label : notice.findChildren<QLabel*>()) QCOMPARE(label->textFormat(), Qt::PlainText);
        QVERIFY(!notice.detailsExpanded());
        notice.setDetailsExpanded(true);
        QCOMPARE(expanded.size(), 1);
        auto* details = notice.findChild<QPlainTextEdit*>();
        QVERIFY(details && details->isReadOnly() && details->isVisible());
        QCOMPARE(details->toPlainText(), notice.code());
        auto* split = notice.findChild<SplitMenu*>();
        QVERIFY(split);
        split->primaryButton().click();
        QCOMPARE(primary.size(), 1);
        QCOMPARE(primary.constFirst().at(0).toInt(), 0);
        split->showMenu();
        QTest::keyClick(split->findChild<QListWidget*>(), Qt::Key_Return);
        QCOMPARE(menu.size(), 1);
        QCOMPARE(menu.constFirst().at(1).toInt(), 0);
        notice.setActions({});
        notice.setCode({});
        QVERIFY(!notice.detailsExpanded());
        notice.setTone(NoticeTone::Busy);
        QVERIFY(notice.findChild<Spinner*>()->isVisible());
        notice.dismiss();
        notice.dismiss();
        QCOMPARE(dismissed.size(), 1);
        QVERIFY(notice.isHidden());
        notice.show();
        QTest::keyClick(&notice, Qt::Key_Escape);
        QCOMPARE(dismissed.size(), 2);
    }

    void countdownPausesRestartsAndExpiresWithoutAnimation() {
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        Button focus("Outside", &host);
        Notice notice("Saved", &host);
        layout->addWidget(&focus);
        layout->addWidget(&notice);
        notice.setDuration(90);
        notice.setPaused(true);
        QSignalSpy spy(&notice, &Notice::dismissed);
        host.show();
        focus.setFocus();
        QTest::qWait(115);
        QVERIFY(notice.isVisible());
        QCOMPARE(notice.remainingTime(), 90);
        notice.setDuration(140);
        notice.setPaused(false);
        // Offscreen platforms can synthesize a hover under the initial cursor.
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&notice, &leave);
        notice.restartCountdown();
        QVERIFY(notice.remainingTime() > 90);
        QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 1, 1000);
        QVERIFY(!notice.isVisible());
        notice.setDuration(0);
        notice.show();
        QVERIFY(notice.isVisible());
        QCOMPARE(notice.remainingTime(), 0);
    }
};

QTEST_MAIN(WerkControlsTest)
#include "werk_controls_test.moc"
