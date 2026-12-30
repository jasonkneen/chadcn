// SPDX-License-Identifier: MIT
#include <shadcn/werk_layout.hpp>

#include <QApplication>
#include <QMenu>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class WerkLayoutTest : public QObject {
    Q_OBJECT
private slots:
    void artifactsCoalesceAndResume() {
        struct Fixture : WebArtifact {
            int frames = 0, value = 0, stops = 0;
            void present(const QJsonObject& state) override { ++frames; value = state["n"].toInt(); }
            void suspend() override { ++stops; }
        } widget;
        widget.show();
        for (int n = 1; n <= 20; ++n) widget.publish({{"n", n}});
        QTRY_COMPARE(widget.value, 20);
        QCOMPARE(widget.frames, 1);
        widget.hide();
        widget.publish({{"n", 25}});
        QCOMPARE(widget.stops, 1);
        QCOMPARE(widget.frames, 1);
        widget.show();
        QTRY_COMPARE(widget.value, 25);
    }

    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void railTracksIdsNotPositions() {
        AppRail rail;
        auto* footer = new Button("Account", &rail);
        rail.footer().addWidget(footer);
        rail.setItems({{"a", "First"}, {"b", "Second"}, {"b", "Duplicate"}, {"", "Invalid"}});
        QCOMPARE(rail.items().size(), 2);
        QCOMPARE(rail.currentValue(), "a");
        auto* second = rail.button("b");
        QVERIFY(second);
        QSignalSpy changed(&rail, &AppRail::currentChanged);
        QSignalSpy activated(&rail, &AppRail::activated);
        second->click();
        second->click();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(activated.size(), 2);
        QVERIFY(second->isChecked());
        rail.setItems({{"b", "Renamed", {}, 6, "Pending review"}, {"a", "First"}});
        QCOMPARE(rail.button("b"), second);
        QCOMPARE(second->accessibleName(), "Renamed");
        QVERIFY(second->accessibleDescription().contains("Pending review"));
        QCOMPARE(changed.size(), 1);
        const int before = rail.width();
        rail.setLabelsVisible(true);
        QVERIFY(rail.width() > before);
        QVERIFY(second->sizeHint().height() >= 70);
        rail.setItemEnabled("b", false);
        QCOMPARE(rail.currentValue(), "a");
        rail.setCurrentValue("b");
        QCOMPARE(rail.currentValue(), "a");
        rail.removeItem("a");
        QVERIFY(rail.currentValue().isEmpty());
        rail.setItemEnabled("b", true);
        QCOMPARE(rail.currentValue(), "b");
        QCOMPARE(footer->parentWidget(), &rail);
    }

    void iconTabsKeepNamesAndTextFallback() {
        PanelSubTabs tabs;
        tabs.setIconsOnly(true);
        QPixmap glyph(16, 16);
        glyph.fill(Qt::black);
        tabs.setItems({{"chat", "Conversation", QIcon(glyph)}, {"other", "Other"}});
        tabs.show();
        QCoreApplication::processEvents();
        auto* chat = tabs.button("chat");
        QCOMPARE(chat->accessibleName(), "Conversation");
        QVERIFY(chat->toolTip().contains("Conversation"));
        const int compact = chat->sizeHint().width();
        QVERIFY(tabs.button("other")->sizeHint().width() > compact);
        tabs.setIconsOnly(false);
        QVERIFY(chat->sizeHint().width() > compact);
    }

    void manualTabsSkipDisabledWrapAndMirror() {
        PanelSubTabs tabs;
        tabs.addTab("first", "First", 0);
        tabs.addTab("middle", "Middle");
        tabs.addTab("last", "Last", 8);
        auto* first = tabs.button("first");
        auto* middle = tabs.button("middle");
        auto* last = tabs.button("last");
        QVERIFY(first && middle && last);
        QCOMPARE(first->accessibleDescription(), "0");
        auto* badge = new Badge("OK");
        tabs.extra("last")->addWidget(badge);
        tabs.setCount("last", 9);
        QCOMPARE(badge->parentWidget(), last);
        tabs.resize(380, 36);
        tabs.show();
        QCoreApplication::processEvents();
        QSignalSpy changed(&tabs, &PanelSubTabs::currentChanged);
        first->setFocus();
        QTest::keyClick(first, Qt::Key_Right);
        QCOMPARE(tabs.focusWidget(), middle);
        QVERIFY(first->isChecked());
        QCOMPARE(changed.size(), 0);
        QTest::keyClick(middle, Qt::Key_End);
        QCOMPARE(tabs.focusWidget(), last);
        QTest::keyClick(last, Qt::Key_Right);
        QCOMPARE(tabs.focusWidget(), first);
        tabs.setLayoutDirection(Qt::RightToLeft);
        QTest::keyClick(first, Qt::Key_Left);
        QCOMPARE(tabs.focusWidget(), middle);
        QTest::keyClick(middle, Qt::Key_Home);
        tabs.setItemEnabled("middle", false);
        QTest::keyClick(first, Qt::Key_Left);
        QCOMPARE(tabs.focusWidget(), last);
        QTest::keyClick(last, Qt::Key_Return);
        QCOMPARE(tabs.currentValue(), "last");
        QCOMPARE(changed.size(), 1);
        QVERIFY(last->isChecked());
        QVERIFY(last->focusPolicy() & Qt::TabFocus);
        QVERIFY(!(first->focusPolicy() & Qt::TabFocus));
    }

    void panelAndPageSlotsAndPlainText() {
        const QString userText = "<b>Files & tools</b>";
        PanelHeader panel;
        panel.setTitle(userText);
        panel.setCount(0);
        QVERIFY(panel.accessibleDescription().isEmpty());
        panel.setCount(7);
        QCOMPARE(panel.accessibleDescription(), "7");
        auto& action = panel.addAction(userText, panel.style()->standardIcon(QStyle::SP_BrowserReload));
        QCOMPARE(action.accessibleName(), userText);
        QCOMPARE(action.buttonSize(), ButtonSize::IconSm);
        QVERIFY(!action.toolTip().contains("<b>"));
        QSignalSpy pressed(&action, &Button::clicked);
        action.click();
        QCOMPARE(pressed.size(), 1);
        panel.setTitle({});
        auto* picker = new WorkspaceSwitcher;
        panel.titleSlot().addWidget(picker);
        auto* tabs = new PanelSubTabs;
        panel.content().addWidget(tabs);
        QCOMPARE(picker->parentWidget(), &panel);
        QCOMPARE(tabs->parentWidget(), &panel);
        PageHeader header;
        header.setTitle(userText);
        header.setDescription("<a href='file'>Link</a>");
        for (const auto* label : header.findChildren<QLabel*>()) QCOMPARE(label->textFormat(), Qt::PlainText);
        header.setBackVisible(true);
        QSignalSpy back(&header, &PageHeader::backRequested);
        header.backButton().click();
        QCOMPARE(back.size(), 1);
        PageActions actions;
        auto& save = actions.addButton("Save & close");
        QCOMPARE(save.accessibleName(), "Save & close");
        QCOMPARE(save.variant(), Variant::Default);
        QVERIFY(save.shortcut().isEmpty());
    }

    void labelledSettingsFollowUpdatesAndRespectOverrides() {
        SettingsGroup group;
        group.setTitle("Notifications");
        group.setHint("Per workspace");
        group.setCount(2);
        auto& card = group.addCard();
        auto& row = card.addRow("Builds & reviews", "Notify me");
        auto* toggle = new Switch;
        row.addControl(*toggle);
        QCOMPARE(toggle->accessibleName(), "Builds & reviews");
        QCOMPARE(toggle->accessibleDescription(), "Notify me");
        auto* title = row.findChild<Label*>();
        QVERIFY(title);
        QCOMPARE(title->buddy(), toggle);
        QCOMPARE(title->textFormat(), Qt::PlainText);
        auto* custom = new Switch;
        custom->setAccessibleName("Explicit");
        card.addRow("Other").addControl(*custom);
        QCOMPARE(custom->accessibleName(), "Explicit");
        group.resize(480, 240);
        group.show();
        QCoreApplication::processEvents();
        QTest::mouseClick(title, Qt::LeftButton);
        QVERIFY(toggle->isChecked());
        row.setTitle("<i>Builds</i>");
        QCOMPARE(toggle->accessibleName(), "<i>Builds</i>");
        toggle->setAccessibleDescription("External description");
        row.setDescription("New hint");
        QCOMPARE(toggle->accessibleDescription(), "External description");
    }

    void sectionAndRowRespondToTheirOwnWidth() {
        SettingsSection section;
        section.setTitle("Account");
        section.setHint("On this device");
        auto& card = section.addCard();
        auto& row = card.addRow("Name");
        auto* input = new Input;
        input->setFixedWidth(160);
        row.addControl(*input);
        auto* title = row.findChild<Label*>();
        QVERIFY(title);
        section.resize(850, 320);
        section.show();
        QCoreApplication::processEvents();
        QVERIFY(card.x() >= 220);
        QVERIFY(input->x() > title->x());
        section.resize(320, 320);
        QCoreApplication::processEvents();
        QCOMPARE(card.x(), 0);
        QVERIFY(input->y() >= title->geometry().bottom());
        section.setLayoutDirection(Qt::RightToLeft);
        section.resize(850, 320);
        QCoreApplication::processEvents();
        QCOMPARE(card.x(), 0);
        QVERIFY(input->x() < title->x());
    }

    void multipleFieldsUseTheFullRowWhenNarrow() {
        SettingsSection section;
        auto& card = section.addCard();
        auto& row = card.addRow("Add a secret", "A name and its value.");
        auto* name = new Input;
        auto* value = new Input;
        auto* save = new Button("Save");
        row.addControl(*name);
        row.addControl(*value);
        row.addControl(*save);
        auto& next = card.addRow("After");
        section.resize(360, 530);
        section.show();
        QTRY_VERIFY(name->width() >= 290);
        QVERIFY(value->y() > name->geometry().bottom());
        QCOMPARE(name->geometry().left(), value->geometry().left());
        QCOMPARE(name->width(), value->width());
        QVERIFY(save->y() > value->geometry().bottom());
        QVERIFY(save->mapTo(&card, save->rect().bottomLeft()).y() + 8 < next.y());
        section.resize(1050, 530);
        QTRY_COMPARE(name->y(), value->y());
        QVERIFY(name->geometry().right() < value->x());
        QVERIFY(value->geometry().right() < save->x());
        section.setLayoutDirection(Qt::RightToLeft);
        section.resize(320, 530);
        QTRY_VERIFY(save->y() > value->geometry().bottom());
        QCOMPARE(save->geometry().right(), value->geometry().right());
    }

    void visitsBranchAndRestoreWithoutFeedbackLoops() {
        NavigationHistory history;
        QSignalSpy restore(&history, &NavigationHistory::navigationRequested);
        connect(&history, &NavigationHistory::navigationRequested, &history, &NavigationHistory::visit);
        history.visit("a");
        history.visit("a");
        history.visit("b");
        history.visit("c");
        QCOMPARE(history.count(), 3);
        history.back();
        QCOMPARE(restore.first().at(0).toString(), "b");
        QVERIFY(history.canGoForward());
        history.replaceCurrent("other-pane");
        QCOMPARE(history.count(), 3);
        history.forward();
        QCOMPARE(history.currentValue(), "c");
        history.back();
        history.visit("d");
        QVERIFY(!history.canGoForward());
        history.forward();
        QCOMPARE(restore.size(), 3);
        QCOMPARE(history.currentValue(), "d");
        history.clear();
        QVERIFY(!history.canGoForward() && !history.canGoBack());
        for (int i = 0; i < 104; ++i) history.visit(QString::number(i));
        QCOMPARE(history.count(), 100);
        for (int i = 0; i < 105; ++i) history.back();
        QCOMPARE(history.currentValue(), "4");
    }

    void windowChromeReflectsHistoryAndAttention() {
        WindowBar bar;
        QVERIFY(!bar.backButton().isEnabled());
        QVERIFY(!bar.forwardButton().isEnabled());
        bar.history().visit("one");
        bar.history().visit("two");
        QVERIFY(bar.backButton().isEnabled());
        bar.backButton().click();
        QVERIFY(bar.forwardButton().isEnabled());
        QCOMPARE(bar.history().currentValue(), "one");
        bar.forwardButton().click();
        QCOMPARE(bar.history().currentValue(), "two");
        bar.setPanelDock(WindowBar::PanelDock::Bottom);
        bar.setPanelAttention("2 reviews");
        QCOMPARE(bar.panelButton().accessibleDescription(), "2 reviews");
        QSignalSpy changes(&bar, &WindowBar::panelToggled);
        bar.panelButton().click();
        QVERIFY(bar.panelOpen());
        QVERIFY(bar.panelButton().attention().isEmpty());
        bar.setPanelOpen(false);
        QCOMPARE(changes.size(), 2);
        QCOMPARE(bar.panelButton().attention(), "2 reviews");
        bar.sidebarButton().click();
        QVERIFY(bar.sidebarOpen());
    }

    void workspaceMenuReportsOnlyOtherNeeds() {
        WorkspaceSwitcher picker;
        QVERIFY(!picker.isEnabled());
        picker.setWorkspaces({{"local", "Local"}, {"cloud", "<Cloud>", {}, 2, "Review needed"}});
        QCOMPARE(picker.currentValue(), "local");
        QVERIFY(picker.accessibleDescription().contains("Review needed"));
        auto choices = picker.menu()->actions();
        QCOMPARE(choices.size(), 2);
        QVERIFY(choices.front()->isChecked());
        QSignalSpy changed(&picker, &WorkspaceSwitcher::currentChanged);
        choices.back()->trigger();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(picker.currentValue(), "cloud");
        QVERIFY(picker.accessibleDescription().isEmpty());
        QVERIFY(choices.back()->isChecked());
        picker.setWorkspaces({{"cloud", "Cloud"}, {"local", "Local"}});
        QCOMPARE(changed.size(), 1);
        picker.setWorkspaces({});
        QVERIFY(picker.currentValue().isEmpty());
        QVERIFY(!picker.isEnabled());
    }

    void mobileDestinationsAndIndependentRowActions() {
        MobileNavigation nav;
        nav.setItems({{"one", "First"}, {"two", "Inbox", {}, 103}});
        nav.setBottomInset(16);
        QVERIFY(nav.sizeHint().height() >= 64);
        auto* inbox = nav.button("two");
        QVERIFY(inbox);
        QCOMPARE(inbox->accessibleDescription(), "103");
        nav.setAttention("two", "Unread");
        QVERIFY(inbox->accessibleDescription().contains("Unread"));
        inbox->click();
        QCOMPARE(nav.currentValue(), "two");
        MobileListRow row;
        row.setTitle("<b>Inbox</b>");
        row.setDescription("Yesterday");
        row.setAttention("Needs review");
        auto& more = row.addAction("More", row.style()->standardIcon(QStyle::SP_DialogHelpButton));
        QCOMPARE(row.button().accessibleName(), "<b>Inbox</b>");
        QVERIFY(row.button().accessibleDescription().contains("Needs review"));
        QVERIFY(row.button().sizeHint().height() >= 48);
        QSignalSpy selected(&row, &MobileListRow::clicked);
        more.click();
        QCOMPARE(selected.size(), 0);
        QTest::keyClick(&row.button(), Qt::Key_Return);
        QCOMPARE(selected.size(), 1);
    }

    void mobileWorkspaceQuickActionDoesNotNavigate() {
        MobileWorkspaceSwitcher picker;
        QSignalSpy add(&picker, &MobileWorkspaceSwitcher::addRequested);
        picker.addButton().click();
        QCOMPARE(add.size(), 1);
        picker.setWorkspaces({{"a", "First"}, {"b", "Second", {}, 1}});
        auto* second = picker.row("b");
        QVERIFY(second);
        QSignalSpy open(&picker, &MobileWorkspaceSwitcher::activated);
        QSignalSpy create(&picker, &MobileWorkspaceSwitcher::newThreadRequested);
        auto* quick = second->findChild<PanelAction*>();
        QVERIFY(quick);
        quick->click();
        QCOMPARE(create.size(), 1);
        QCOMPARE(create.first().at(0).toString(), "b");
        QCOMPARE(open.size(), 0);
        QCOMPARE(picker.currentValue(), "a");
        second->button().click();
        QCOMPARE(picker.currentValue(), "b");
        QCOMPARE(open.size(), 1);
        picker.setWorkspaces({{"b", "New name", {}, 5}});
        QCOMPARE(picker.row("b"), second);
        QVERIFY(quick->accessibleName().contains("New name"));
        picker.setWorkspaces({});
        QVERIFY(picker.currentValue().isEmpty());
    }

    void sheetDismissalAndActionPolicy() {
        QWidget owner;
        owner.resize(400, 620);
        owner.show();
        MobileActionSheet sheet(&owner);
        sheet.setTitle("<i>Actions</i>");
        sheet.setDescription("Test workspace");
        auto& row = sheet.addAction("archive", "Archive", {}, "Remove from inbox");
        auto& disabled = sheet.addAction("remove", "Remove", {}, {}, true);
        disabled.setEnabled(false);
        QSignalSpy triggered(&sheet, &MobileActionSheet::triggered);
        sheet.setTall(true);
        sheet.setCloseOnAction(false);
        sheet.open();
        QCoreApplication::processEvents();
        QCOMPARE(sheet.panel().width(), sheet.width());
        QCOMPARE(sheet.panel().geometry().bottom(), sheet.rect().bottom());
        QCOMPARE(sheet.panel().height(), qRound(.9 * sheet.height()));
        QCOMPARE(sheet.accessibleName(), "<i>Actions</i>");
        disabled.button().click();
        QCOMPARE(triggered.size(), 0);
        row.button().click();
        QCOMPARE(triggered.size(), 1);
        QCOMPARE(triggered.first().at(0).toString(), "archive");
        QVERIFY(sheet.isVisible());
        sheet.setCloseOnAction(true);
        row.button().click();
        QVERIFY(!sheet.isVisible());
        QCOMPARE(sheet.result(), int(QDialog::Accepted));
        sheet.open();
        QTest::keyClick(&sheet, Qt::Key_Escape);
        QVERIFY(!sheet.isVisible());
        QCOMPARE(sheet.result(), int(QDialog::Rejected));
    }
};

QTEST_MAIN(WerkLayoutTest)
#include "werk_layout_test.moc"
