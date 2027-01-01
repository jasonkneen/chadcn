// SPDX-License-Identifier: MIT
// What a screen reader is told: roles, names, states, announcements, and where the keyboard
// goes when the control it was on is replaced.
#include <QAbstractItemView>
#include <QAccessible>
#include <QAccessibleWidget>
#include <QApplication>
#include <QButtonGroup>
#include <QCompleter>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTimer>
#include <QTest>
#include <QVBoxLayout>

#include <shadcn/ai.hpp>
#include <shadcn/ai_elements_ext.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/feedback.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/studio_blocks.hpp>
#include <shadcn/werk_files.hpp>
#include <shadcn/werk_layout.hpp>
#include <shadcn/werk_tasks.hpp>

using namespace shadcn;

namespace {
struct Said {
    QString text;
    bool urgent;
};
QList<Said> said;
int expandedChanges = 0;
QObjectList moved;

/// Looks up the interface of every event, as the platform bridges do. Qt keeps the first one it
/// finds, so a control that takes its role after its first event would keep the wrong one.
void platform(QAccessibleEvent* event) {
    if (event->type() == QAccessible::ObjectDestroyed) return; // the widget is already half gone
    for (auto* iface = event->accessibleInterface(); iface; iface = iface->parent()) static_cast<void>(iface->role());
    if (event->type() == QAccessible::Announcement) {
        const auto* spoken = static_cast<QAccessibleAnnouncementEvent*>(event);
        said.append({spoken->message(), spoken->politeness() == QAccessible::AnnouncementPoliteness::Assertive});
    } else if (event->type() == QAccessible::StateChanged) {
        if (static_cast<QAccessibleStateChangeEvent*>(event)->changedStates().expanded) ++expandedChanges;
    } else if (event->type() == QAccessible::LocationChanged) {
        moved.append(event->object());
    }
}

QStringList spoken() {
    QStringList texts;
    for (const auto& line : said) texts << line.text;
    return texts;
}

QAccessibleInterface* ax(QWidget& widget) { return QAccessible::queryAccessibleInterface(&widget); }
QString name(QWidget* widget) { return widget ? ax(*widget)->text(QAccessible::Name) : QString(); }
QString description(QWidget& widget) { return ax(widget)->text(QAccessible::Description); }
void press(QWidget& widget) { ax(widget)->actionInterface()->doAction(QAccessibleActionInterface::pressAction()); }

QPushButton* buttonNamed(const QWidget& root, const QString& wanted) {
    for (auto* button : root.findChildren<QPushButton*>())
        if (button->isVisible() && name(button) == wanted) return button;
    return nullptr;
}

/// Host with something to focus on either side, so focus that escapes has somewhere to go.
struct Host : QWidget {
    explicit Host(QWidget* content) : before("Before"), after("After") {
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(&before);
        layout->addWidget(content);
        layout->addWidget(&after);
        show();
        static_cast<void>(QTest::qWaitForWindowActive(this));
    }
    ~Host() override {
        before.setParent(nullptr);
        after.setParent(nullptr);
    }
    Button before, after;
};
} // namespace

class OwnSlider : public Slider {
    Q_OBJECT
};

class AccessibilityTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
        QAccessible::setActive(true);
        QAccessible::installUpdateHandler(platform);
    }
    void init() {
        said.clear();
        expandedChanges = 0;
    }

    void queueKeepsTheKeyboardOnRemove() {
        auto* queue = new MessageQueue;
        for (const auto* text : {"one", "two", "three"}) queue->append({QString::fromLatin1(text), {}});
        Host host(queue);
        buttonNamed(*queue, "Remove from queue: two")->setFocus();
        QTest::keyClick(host.focusWidget(), Qt::Key_Space);
        QCOMPARE(name(host.focusWidget()), "Remove from queue: three");
        QTest::keyClick(host.focusWidget(), Qt::Key_Space);
        QCOMPARE(name(host.focusWidget()), "Remove from queue: one");
        QTest::keyClick(host.focusWidget(), Qt::Key_Space);
        QCOMPARE(host.focusWidget(), &host.after);
        QCOMPARE(spoken(), QStringList({"Removed from queue: two", "Removed from queue: three", "Removed from queue: one"}));
    }
    void queueLeavesTheKeyboardElsewhereAlone() {
        auto* queue = new MessageQueue;
        for (const auto* text : {"one", "two"}) queue->append({QString::fromLatin1(text), {}});
        Host host(queue);
        host.after.setFocus();
        queue->take(0);
        QCOMPARE(host.focusWidget(), &host.after);
        QVERIFY(said.isEmpty());
    }
    void fileTreeKeepsTheKeyboardOnAFolder() {
        auto* tree = new FileTree;
        tree->addFile("src/a.cpp");
        tree->addFile("src/b.cpp");
        tree->addFile("tests/a.cpp");
        Host host(tree);
        buttonNamed(*tree, "src")->setFocus();
        for (const bool expanded : {false, true}) {
            QTest::keyClick(host.focusWidget(), Qt::Key_Space);
            QCOMPARE(name(host.focusWidget()), "src");
            QCOMPARE(bool(ax(*host.focusWidget())->state().expanded), expanded);
        }
        // New rows take the place of the old ones in the tab order too.
        QCoreApplication::processEvents(); // a layout shows what it was given on the next turn
        QTest::keyClick(host.focusWidget(), Qt::Key_Tab);
        QCOMPARE(name(host.focusWidget()), "a.cpp");
        QTest::keyClick(host.focusWidget(), Qt::Key_Backtab);
        QTest::keyClick(host.focusWidget(), Qt::Key_Backtab);
        QCOMPARE(host.focusWidget(), &host.before);
    }
    void paginationKeepsTheKeyboard() {
        auto* pages = new Pagination;
        pages->setPageCount(3);
        Host host(pages);
        buttonNamed(*pages, "Go to page 2")->setFocus();
        QTest::keyClick(host.focusWidget(), Qt::Key_Space);
        QCOMPARE(name(host.focusWidget()), "Go to page 2");
        QCoreApplication::processEvents();
        QTest::keyClick(host.focusWidget(), Qt::Key_Tab);
        QCOMPARE(name(host.focusWidget()), "Go to page 3");
        buttonNamed(*pages, "Go to next page")->setFocus();
        QTest::keyClick(host.focusWidget(), Qt::Key_Space);
        // There is no next page any more, so that button cannot keep it.
        QCOMPARE(pages->currentPage(), 3);
        QCOMPARE(name(host.focusWidget()), "Go to page 3");
        QCoreApplication::processEvents();
        QTest::keyClick(host.focusWidget(), Qt::Key_Tab);
        QCOMPARE(host.focusWidget(), &host.after);
    }

    void fileTreeRowsSayWhatTheyAre() {
        FileTree tree;
        tree.addFile("src/main.cpp", FileChangeStatus::Modified);
        tree.addFile("README.md");
        tree.show();
        QCOMPARE(ax(tree)->role(), QAccessible::Grouping);
        QCOMPARE(name(&tree), "Files");
        auto* folder = buttonNamed(tree, "src");
        QVERIFY(folder);
        QCOMPARE(ax(*folder)->role(), QAccessible::Button);
        QVERIFY(ax(*folder)->state().expandable);
        QVERIFY(ax(*folder)->state().expanded);
        QCOMPARE(description(*folder), "Level 1");
        auto* file = buttonNamed(tree, "main.cpp");
        QVERIFY(file);
        QVERIFY(!ax(*file)->state().expandable);
        QCOMPARE(description(*file), "Level 2, Modified");
        press(*folder);
        QTRY_VERIFY(!buttonNamed(tree, "main.cpp"));
    }

    void disclosures_data() {
        QTest::addColumn<QString>("kind");
        for (const auto* kind : {"accordion", "collapsible", "trace", "sandbox", "change", "pull request", "checks",
                                 "queued", "tasks"})
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void disclosures() {
        QFETCH(QString, kind);
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        QAbstractButton* trigger = nullptr;
        QString label;
        bool open = false;
        if (kind == "accordion") {
            auto* accordion = new Accordion;
            layout->addWidget(accordion);
            trigger = &accordion->addItem("Details").trigger();
        } else if (kind == "collapsible") {
            auto* collapsible = new Collapsible("Details");
            layout->addWidget(collapsible);
            trigger = &collapsible->trigger();
        } else if (kind == "trace") {
            auto* trace = new TraceCollapsible("Details");
            layout->addWidget(trace);
            trigger = &trace->trigger();
        } else if (kind == "sandbox") {
            auto* sandbox = new Sandbox("Details");
            layout->addWidget(sandbox);
            trigger = &sandbox->trigger();
            open = true;
        } else if (kind == "checks") {
            auto* checks = new ChecksList;
            ChecksList::Check build;
            build.name = "Build";
            build.status = ChecksList::Status::Failed;
            checks->setChecks({build});
            layout->addWidget(checks);
            label = "Checks, 1 failing";
            open = true;
        } else if (kind == "change") {
            auto* change = new ChangeCard;
            change->setChange("src/a & b.cpp", "one", "two");
            layout->addWidget(change);
            label = "src/a & b.cpp";
            open = true;
        } else if (kind == "pull request") {
            auto* card = new PullRequestCard;
            PullRequestCard::PullRequest request;
            request.number = 7;
            request.title = "Fish & chips";
            card->setPullRequest(request);
            layout->addWidget(card);
            label = "#7 Fish & chips";
        } else if (kind == "queued") {
            auto* chat = new AIChatBar;
            chat->setBusy(true);
            chat->editor().setPlainText("one");
            chat->submit();
            layout->addWidget(chat);
            label = "Queued 1";
            open = true;
        } else if (kind == "tasks") {
            auto* tasks = new AITodoList;
            tasks->setTasks({{"1", {{"Build"}}}});
            layout->addWidget(tasks);
            label = "Tasks";
            open = true;
        }
        host.show();
        // The name has what is on the button in it, for people who say it to press it.
        if (!trigger) trigger = buttonNamed(host, label);
        QVERIFY(trigger);
        const auto state = [&] { return ax(*trigger)->state(); };
        QCOMPARE(ax(*trigger)->role(), QAccessible::Button);
        QVERIFY(!name(trigger).isEmpty());
        QVERIFY(state().expandable);
#if !defined(Q_OS_MACOS) || QT_VERSION >= QT_VERSION_CHECK(6, 12, 0) // before that, macOS is told nothing else
        QVERIFY(!state().checkable);
#endif
        QCOMPARE(bool(state().expanded), open);
        expandedChanges = 0;
        press(*trigger);
        QTRY_COMPARE(bool(state().expanded), !open);
        QCOMPARE(expandedChanges, 1);
    }

    void tabs() {
        Tabs tabs;
        auto& account = tabs.addTab("account", "Account");
        auto& password = tabs.addTab("password", "Password");
        tabs.show();
        QCOMPARE(ax(*account.parentWidget())->role(), QAccessible::PageTabList);
        QCOMPARE(ax(account)->role(), QAccessible::PageTab);
        QCOMPARE(name(&account), "Account");
        QVERIFY(ax(account)->state().selected);
        QVERIFY(ax(account)->state().checked);
        QVERIFY(!ax(password)->state().selected);
        press(password);
        QTRY_COMPARE(tabs.currentValue(), "password");
        QVERIFY(ax(password)->state().selected);
        QVERIFY(!ax(account)->state().selected);
    }

    void navigationSaysWhereYouAre() {
        Sidebar sidebar;
        auto& home = sidebar.addMenuButton("Home", true);
        auto& inbox = sidebar.addMenuButton("Inbox");
        sidebar.show();
        QCOMPARE(ax(home)->role(), QAccessible::Button);
        QVERIFY(!ax(home)->state().checkable);
        QCOMPARE(name(&home), "Home");
        QCOMPARE(description(home), "Current");
        QCOMPARE(description(inbox), "");

        Pagination pages;
        pages.setPageCount(3);
        pages.setCurrentPage(2);
        pages.show();
        QCOMPARE(ax(pages)->role(), QAccessible::Grouping);
        QCOMPARE(name(&pages), "Pagination");
        QCOMPARE(description(*buttonNamed(pages, "Go to page 2")), "Current page");
        QCOMPARE(description(*buttonNamed(pages, "Go to page 1")), "");

        NavigationMenu menu;
        static_cast<void>(menu.addLink("Docs"));
        static_cast<void>(menu.addLink("Blog"));
        menu.setCurrentValue("Docs");
        menu.show();
        QCOMPARE(ax(menu)->role(), QAccessible::Grouping);
        QVERIFY(!name(&menu).isEmpty());
        QCOMPARE(description(*buttonNamed(menu, "Docs")), "Current page");
        QCOMPARE(description(*buttonNamed(menu, "Blog")), "");
    }

    void tabsAreOneStop() {
        QWidget window;
        auto* column = new QVBoxLayout(&window);
        auto* tabs = new Tabs(Qt::Horizontal, &window);
        column->addWidget(tabs);
        QList<QPushButton*> buttons;
        for (const auto& title : {"Account", "Password"}) {
            buttons.append(&tabs->addTab(title, title));
            auto& page = tabs->addContent(title);
            (new QVBoxLayout(&page))->addWidget(new QLineEdit(&page));
        }
        auto* after = new QLineEdit(&window);
        column->addWidget(after);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto* account = buttons.first();
        auto* password = buttons.last();
        const auto tab = [](bool back = false) {
            QTest::keyClick(QApplication::focusWidget(), back ? Qt::Key_Backtab : Qt::Key_Tab, back ? Qt::ShiftModifier : Qt::NoModifier);
            return QApplication::focusWidget();
        };
        account->setFocus(Qt::TabFocusReason);
        QVERIFY(tabs->isAncestorOf(tab()));
        QCOMPARE(tab(), after);
        account->setFocus(Qt::TabFocusReason);
        QTest::keyClick(account, Qt::Key_Right);
        QCOMPARE(tabs->currentValue(), "Password");
        QCOMPARE(QApplication::focusWidget(), password);
        QVERIFY(tabs->isAncestorOf(tab()));
        QCOMPARE(tab(), after);
        QVERIFY(tabs->isAncestorOf(tab(true)));
        QCOMPARE(tab(true), password);
        password->setEnabled(false);
        QVERIFY(account->focusPolicy() & Qt::TabFocus); // or the list would be out of reach
    }
    void controlsInsideNodesAreReached() {
        QWidget window;
        auto* column = new QVBoxLayout(&window);
        auto* canvas = new Canvas(&window);
        column->addWidget(canvas);
        auto* after = new QLineEdit(&window);
        column->addWidget(after);
        CanvasGraph graph;
        for (const auto& id : {"picture", "prompt"}) {
            CanvasNodeData node;
            node.id = node.title = id;
            node.position = {graph.nodes.isEmpty() ? 0. : 300., 0.};
            node.size = {220, 160};
            graph.nodes.append(node);
        }
        canvas->setGraph(graph);
        canvas->setNodeWidget("picture", new QWidget);
        auto* body = new QWidget;
        auto* inside = new QLineEdit(body);
        (new QVBoxLayout(body))->addWidget(inside);
        canvas->setNodeWidget("prompt", body);
        window.resize(900, 600);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        // From the field up to the canvas, and from each of those down again.
        auto* node = QAccessible::queryAccessibleInterface(inside);
        while (node && node->object() != canvas) {
            auto* parent = node->parent();
            QVERIFY(parent);
            QVERIFY(parent->indexOfChild(node) >= 0);
            QCOMPARE(parent->child(parent->indexOfChild(node))->object(), node->object());
            node = parent;
        }
        QVERIFY(node);
        // The browser places each control once, and again only when told that it has moved.
        moved.clear();
        canvas->setZoom(1.5);
        QCoreApplication::processEvents();
        // Only told while something listens, and in a test Qt 6.8 says that nothing does.
        if (QAccessible::isActive()) QVERIFY(moved.contains(inside));
        canvas->setZoom(1);
        canvas->setFocus(Qt::TabFocusReason);
        int stops = 0;
        while (QApplication::focusWidget() != after && !inside->hasFocus() && ++stops < 20)
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QVERIFY(inside->hasFocus());
        QTest::keyClicks(QApplication::focusWidget(), "a lake");
        QCOMPARE(inside->text(), "a lake");
        for (stops = 0; QApplication::focusWidget() != after && stops < 20; ++stops)
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), after);
        QTest::mouseClick(qobject_cast<QGraphicsView*>(canvas->findChildren<QGraphicsView*>().last())->viewport(), Qt::LeftButton);
        QVERIFY(inside->hasFocus());
        QTest::keyClicks(QApplication::focusWidget(), "!");
        QVERIFY(inside->text().contains('!'));
        // A click on a node with nothing in it to use is one on the canvas, and Tab goes on from there.
        auto* picture = canvas->findChildren<QGraphicsView*>().first();
        QTest::mouseClick(picture->viewport(), Qt::LeftButton);
        QCOMPARE(QApplication::focusWidget(), canvas);
        QTest::keyClick(canvas, Qt::Key_Tab);
        QVERIFY(QApplication::focusWidget() != canvas);
    }
    void aControlCanBeAWholeNode() {
        Canvas canvas;
        CanvasGraph graph;
        for (const auto& id : {"field", "button"}) {
            CanvasNodeData node;
            node.id = node.title = id;
            node.position = {graph.nodes.isEmpty() ? 0. : 300., 0.};
            node.size = {220, 160};
            graph.nodes.append(node);
        }
        canvas.setGraph(graph);
        auto* field = new QLineEdit;
        QPointer<Button> button = new Button("Run");
        canvas.setNodeWidget("field", field);
        canvas.setNodeWidget("button", button);
        canvas.resize(900, 600);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        QCOMPARE(canvas.nodeWidget("field"), field);
        for (QWidget* control : {static_cast<QWidget*>(field), static_cast<QWidget*>(button)}) {
            auto* node = ax(*control);
            while (node && node->object() != &canvas && node->object() != qApp) node = node->parent();
            QVERIFY(node);
            QCOMPARE(node->object(), &canvas);
        }
        QVERIFY(field->width() > 150); // it fills the node
        canvas.setZoom(1);
        const auto before = ax(*button)->rect();
        canvas.setZoom(2);
        QCOMPARE(ax(*button)->rect().size(), before.size() * 2);
        canvas.setNodeWidget("button", nullptr);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!button);
    }
    void whatAListOffersIsSaid() {
        Command command;
        command.setItems({{"First", {}, {}}, {"Second", {}, {}}});
        command.show();
        command.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&command));
        command.search().setFocus();
        said.clear();
        QTest::keyClick(&command.search(), Qt::Key_Down);
        QVERIFY2(spoken().contains("Second"), qPrintable(spoken().join('|')));
    }
    void popupsSayWhatTheyAreFor() {
        Button filters("Filters");
        filters.show();
        Popover popover;
        popover.showFor(filters);
        QCOMPARE(popover.accessibleName(), "Filters");
        popover.hide();
        Button sorting("Sorting");
        sorting.show();
        popover.showFor(sorting);
        QCOMPARE(popover.accessibleName(), "Sorting");
        popover.hide();
        popover.setAccessibleName("Mine");
        popover.showFor(filters);
        QCOMPARE(popover.accessibleName(), "Mine");
        popover.hide();
        NativeSelect plain;
        Select styled;
        for (QComboBox* select : {static_cast<QComboBox*>(&plain), static_cast<QComboBox*>(&styled)}) {
            select->setAccessibleName("Fruit");
            select->addItem("Apple");
            select->show();
            select->showPopup();
            QCOMPARE(select->view()->accessibleName(), "Fruit");
            select->hidePopup();
        }
    }
    void whatIsSuggestedIsSaid() {
        Combobox fruit;
        fruit.setAccessibleName("Fruit");
        fruit.addItems({"Apple", "Banana", "Blueberry"});
        fruit.show();
        fruit.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&fruit));
        fruit.lineEdit()->setFocus();
        fruit.lineEdit()->clear();
        QVERIFY(!fruit.completer()->popup()->accessibleName().isEmpty());
        QTest::keyClicks(fruit.lineEdit(), "blu");
        QTRY_VERIFY(fruit.completer()->popup()->isVisible());
        said.clear();
        QTest::keyClick(fruit.completer()->popup(), Qt::Key_Down);
        QVERIFY2(spoken().contains("Blueberry"), qPrintable(spoken().join('|')));
        fruit.completer()->popup()->hide();
    }
    void changesSayWhetherTheyAreOpen() {
        ChangesBar bar;
        bar.setChanges(2, 4, 1);
        bar.setReviewExpanded(true);
        QPushButton* review = nullptr;
        for (auto* button : bar.findChildren<QPushButton*>())
            if (button->text() == "2 files changed") review = button;
        QVERIFY(review);
        QVERIFY(ax(*review)->state().expandable);
        QVERIFY(ax(*review)->state().expanded);
        QSignalSpy requested(&bar, &ChangesBar::reviewRequested);
        review->click();
        QCOMPARE(requested.count(), 1);
        QVERIFY(ax(*review)->state().expanded); // the application has not closed it
        bar.setReviewExpanded(false);
        QVERIFY(!ax(*review)->state().expanded);
    }
    void picturesAreGroups() {
        ImageViewer viewer;
        QCOMPARE(ax(*viewer.findChild<QGraphicsView*>())->role(), QAccessible::Grouping);
    }
    void workspaceNavigationSaysWhereYouAre() {
        AppRail rail;
        rail.setItems({{"a", "Atlas"}, {"b", "Studio"}});
        rail.show();
        auto* atlas = rail.button("a");
        QCOMPARE(ax(*atlas)->role(), QAccessible::Button);
        QVERIFY(!ax(*atlas)->state().checkable);
        QCOMPARE(description(*atlas), "Current");
        QCOMPARE(description(*rail.button("b")), "");

        PanelSubTabs tabs;
        tabs.setItems({{"changes", "Changes"}, {"reviews", "Reviews"}});
        tabs.show();
        QCOMPARE(ax(tabs)->role(), QAccessible::PageTabList);
        QCOMPARE(ax(*tabs.button("changes"))->role(), QAccessible::PageTab);
        QVERIFY(ax(*tabs.button("changes"))->state().selected);

        TaskCard card;
        QCOMPARE(ax(card)->role(), QAccessible::Grouping);
        KanbanBoard board;
        QVERIFY(board.setStages({{"todo", "To do"}}));
        QVERIFY(board.addTask({"1", "Build", "todo"}));
        board.show();
        auto* task = board.findChild<TaskCard*>();
        QCOMPARE(ax(*task)->role(), QAccessible::Button);
        QSignalSpy activated(&board, &KanbanBoard::taskActivated);
        press(*task);
        QCOMPARE(activated.count(), 1);
    }

    void slidersKeepTheirOwnInterface() {
        OwnSlider own;
        for (auto* slider : std::initializer_list<Slider*>{new Slider(&own), &own}) {
            QCOMPARE(ax(*slider)->role(), QAccessible::Grouping);
            QVERIFY(ax(*slider)->childCount() > 0);
            QVERIFY(ax(*slider)->child(0)->valueInterface());
        }
    }

    void exclusiveButtonsAreRadios() {
        QWidget host;
        QButtonGroup group;
        Button one("One", &host), plain("Plain", &host), toggle("Toggle", &host);
        one.setCheckable(true);
        toggle.setCheckable(true);
        group.addButton(&one);
        QCOMPARE(ax(one)->role(), QAccessible::RadioButton);
        QCOMPARE(ax(toggle)->role(), QAccessible::CheckBox);
        QCOMPARE(ax(plain)->role(), QAccessible::Button);
        QCOMPARE(name(&plain), "Plain");
        ToggleGroup toggles;
        Toggle left("Left"), right("Right");
        toggles.addToggle(left);
        toggles.addToggle(right);
        toggles.setMode(ToggleGroupMode::Single);
        QCOMPARE(ax(left)->role(), QAccessible::RadioButton);
        toggles.setMode(ToggleGroupMode::Multiple);
        QCOMPARE(ax(left)->role(), QAccessible::CheckBox);
        toggles.removeToggle(left);
        toggles.removeToggle(right);
        plain.setText("Save && close");
        QCOMPARE(name(&plain), "Save & close");
        plain.setToolTip("Save & close");
        QCOMPARE(description(plain), "");
        plain.setToolTip("Writes the file first");
        QCOMPARE(description(plain), "Writes the file first");
    }

    void switches() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
        Switch control;
        control.setAccessibleName("Airplane mode");
        control.show();
        QCOMPARE(ax(control)->role(), QAccessible::Switch);
        QCOMPARE(name(&control), "Airplane mode");
        QVERIFY(ax(control)->state().checkable);
        press(control);
        QTRY_VERIFY(ax(control)->state().checked);
#endif
    }

    void customControlsHaveRoles() {
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        auto* attachment = new Attachment;
        attachment->setTitle("Brief.pdf");
        attachment->setSource(QUrl("https://example.org/brief.pdf"));
        auto* drop = new FileDropZone;
        const QWidgetList widgets{attachment, drop, new Heatmap, new Canvas, new Toast(1, "Saved", "Done"), new ScrollArea};
        for (auto* widget : widgets) layout->addWidget(widget);
        host.show();
        for (auto* widget : widgets) {
            const bool button = widget == attachment || widget == drop;
            const auto* type = widget->metaObject()->className();
            QVERIFY2(ax(*widget)->role() == (button ? QAccessible::Button : QAccessible::Grouping), type);
            QVERIFY2(!name(widget).isEmpty(), type);
        }
        QSignalSpy opened(attachment, &Attachment::openRequested), browse(drop, &FileDropZone::browseRequested);
        press(*attachment);
        press(*drop);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(browse.count(), 1);
        // Buttons of its own cannot be inside another button.
        static_cast<void>(attachment->addAction("Remove"));
        QCOMPARE(ax(*attachment)->role(), QAccessible::Grouping);
    }

    void headings() {
        Typography text;
#ifndef Q_OS_WASM
        QCOMPARE(ax(text.addH1("Title"))->role(), QAccessible::Heading);
        QCOMPARE(ax(text.addH3("Section"))->attributesInterface()->attributeValue(QAccessible::Attribute::Level).toInt(), 3);
#endif
        QCOMPARE(name(&text.addH2("Fish & chips")), "Fish & chips");
        QCOMPARE(ax(text.addParagraph("Body"))->role(), QAccessible::StaticText);
    }

    void editorsHaveNames() {
        PromptInput prompt;
        QCOMPARE(name(&prompt.editor()), "Message");
        CodeBlock code;
        auto* editor = code.findChild<QPlainTextEdit*>();
        code.setCode("text", {});
        QCOMPARE(name(editor), "Code");
        code.setCode("int main() {}", "cpp");
        QCOMPARE(name(editor), "Code, cpp");
    }

    void confirmationAsksAndAnswers() {
        auto* ask = new Confirmation;
        ask->setTitle("Run the tests?");
        ask->setDescription("This starts a process.");
        QVERIFY(said.isEmpty());
        ask->hide();
        Host host(ask);
        QVERIFY(said.isEmpty()); // part of the window when it opened, so it is read like the rest
        ask->hide();
        ask->show();
        QCOMPARE(ax(*ask)->role(), QAccessible::Grouping);
        QCOMPARE(name(ask), "Run the tests?");
        QCOMPARE(said.size(), 1);
        QCOMPARE(said.first().text, "Run the tests? This starts a process.");
        QVERIFY(said.first().urgent);
        press(*buttonNamed(*ask, "Approve"));
        QTRY_COMPARE(said.size(), 2);
        QCOMPARE(said.last().text, "Approved");
    }

    void alertsAreSpokenWhenTheyAppear() {
        auto* alert = new Alert;
        alert->setTitle("Payment failed");
        alert->setDescription("Try another card.");
        alert->setVariant(AlertVariant::Destructive);
        Host host(alert);
        QVERIFY(said.isEmpty());
        QCOMPARE(ax(*alert)->role(), QAccessible::Grouping);
        alert->hide();
        alert->show();
        QCOMPARE(said.size(), 1);
        QCOMPARE(said.first().text, "Payment failed. Try another card.");
        QVERIFY(said.first().urgent);
    }

    void fieldErrorsAreSpoken() {
        auto* field = new Field("Email");
        auto* input = new Input;
        field->setControl(input);
        Host host(field);
        field->setError("Enter an email address");
        QCOMPARE(spoken(), QStringList("Email: Enter an email address"));
        field->setError("Enter an email address"); // validated again, and nothing new to say
        field->setError({});
        QCOMPARE(said.size(), 1);
        input->setError("Too long");
        QCOMPARE(said.last().text, "Email: Too long");
    }

    void chatSpeaksAFinishedReplyOnce() {
        auto* chat = new Chat;
        Host host(chat);
        chat->setStatus(ai::ChatStatus::Streaming);
        auto& reply = chat->addAssistantMessage();
        reply.appendText("The **build** ");
        reply.appendText("passed.");
        QVERIFY(said.isEmpty());
        chat->setStatus(ai::ChatStatus::Ready);
        QCOMPARE(spoken(), QStringList("The build passed."));
        chat->setStatus(ai::ChatStatus::Ready);
        QCOMPARE(said.size(), 1);
        chat->setStatus(ai::ChatStatus::Submitted);
        chat->setStatus(ai::ChatStatus::Error);
        QCOMPARE(said.size(), 2);
        QVERIFY(said.last().urgent);
    }

    void selectionInsideAControlIsSpoken() {
        auto* heatmap = new Heatmap;
        const QDate day(2026, 1, 5);
        QVERIFY(heatmap->setDays({{day, 1}, {day.addDays(1), 2}}));
        auto* carousel = new Carousel;
        for (const auto* text : {"A", "B"}) carousel->addSlide(*new QLabel(text));
        auto* page = new QWidget;
        auto* layout = new QVBoxLayout(page);
        layout->addWidget(heatmap);
        layout->addWidget(carousel);
        Host host(page);
        heatmap->setFocus();
        said.clear();
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(heatmap, &leave);
        QVERIFY(said.isEmpty()); // the mouse did not move the selection
        QTest::keyClick(heatmap, Qt::Key_Up);
        QCOMPARE(said.size(), 1);
        QCOMPARE(said.first().text, heatmap->accessibleDescription());
        QCOMPARE(ax(*carousel)->role(), QAccessible::Grouping);
        QCOMPARE(name(carousel), "Carousel");
        press(*buttonNamed(*carousel, "Next slide"));
        QTRY_COMPARE(said.size(), 2);
        QCOMPARE(said.last().text, "Slide 2 of 2");
    }
};

// Qt only reports a widget from inside its own constructor while the application is running.
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    int failed = 1;
    QTimer::singleShot(0, &app, [&] {
        AccessibilityTest test;
        failed = QTest::qExec(&test, argc, argv);
        app.quit();
    });
    app.exec();
    return failed;
}
#include "accessibility_test.moc"
