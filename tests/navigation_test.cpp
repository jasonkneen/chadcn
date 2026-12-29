// SPDX-License-Identifier: MIT
// Interaction tests for navigation controls: clicking a trigger must really
// expand content, not just flip a flag, and it must settle (not get stuck
// mid-animation) once MotionPolicy::Full is exercised with real QTest input.
#include <QVBoxLayout>
#include <QApplication>
#include <QContextMenuEvent>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QSignalSpy>
#include <QTest>

#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/navigation.hpp>

using namespace shadcn;

class NavigationTest : public QObject {
    Q_OBJECT
  private slots:
    void init() { install(*qApp, Theme::neutral(), MotionPolicy::Full); }
    void cleanup() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    /// The focus outline is for keyboard users: Tab shows it and a click does not. The
    /// containers around the controls are not stops of their own.
    void focusOutlineIsForTheKeyboard() {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* accordion = new Accordion;
        auto* tabs = new Tabs;
        auto* toggle = new Toggle("Bold");
        auto* radio = new RadioGroupItem("Default");
        auto* slider = new Slider;
        auto* select = new Select;
        select->addItem("One");
        auto* table = new Table;
        for (QWidget* widget : std::initializer_list<QWidget*>{accordion, tabs, toggle, radio, slider, select, table})
            layout->addWidget(widget);
        auto& trigger = accordion->addItem("Is it accessible?").trigger();
        auto& tab = tabs->addTab("account", "Account");
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        // Qt focuses the first control when a window opens. Nobody pressed a key for that.
        QTRY_COMPARE(QApplication::focusWidget(), toggle);
        QVERIFY(!toggle->property("shadcnFocusVisible").toBool());
        // Focus the program moves is outlined after a key press and not after a click.
        QTest::mouseClick(toggle, Qt::LeftButton);
        window.setFocus();
        select->setFocus(Qt::PopupFocusReason);
        QVERIFY(!select->property("shadcnFocusVisible").toBool());
        toggle->setFocus();
        QTest::keyClick(toggle, Qt::Key_Space);
        select->setFocus(Qt::PopupFocusReason);
        QVERIFY(select->property("shadcnFocusVisible").toBool());
        // Any click counts, also on something that draws no outline itself.
        QLabel plain;
        toggle->setFocus();
        QTest::keyClick(toggle, Qt::Key_Space);
        QTest::mouseClick(&plain, Qt::LeftButton);
        select->setFocus(Qt::PopupFocusReason);
        QVERIFY(!select->property("shadcnFocusVisible").toBool());
        for (QWidget* widget : std::initializer_list<QWidget*>{&trigger, &tab, toggle, radio, slider, select, table}) {
            window.setFocus();
            widget->setFocus(Qt::MouseFocusReason);
            QVERIFY2(!widget->property("shadcnFocusVisible").toBool(), widget->metaObject()->className());
            window.setFocus();
            widget->setFocus(Qt::TabFocusReason);
            QVERIFY2(widget->property("shadcnFocusVisible").toBool(), widget->metaObject()->className());
        }
        QCOMPARE(accordion->focusPolicy(), Qt::NoFocus);
        QCOMPARE(tabs->focusPolicy(), Qt::NoFocus);
    }

    /// Vertical tabs stack in a column, whether the orientation is set first or later. In dark
    /// mode the selected tab is lighter than the list it sits in.
    void verticalTabsStackAndTheSelectedTabIsLighterInDark() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        Tabs built(Qt::Vertical);
        Tabs turned;
        turned.setOrientation(Qt::Vertical);
        for (auto* tabs : {&built, &turned}) {
            auto& first = tabs->addTab("one", "One");
            auto& second = tabs->addTab("two", "Two");
            tabs->resize(300, 200);
            tabs->show();
            QVERIFY(QTest::qWaitForWindowExposed(tabs));
            QTRY_VERIFY(second.y() >= first.y() + first.height());
            QCOMPARE(second.x(), first.x());
            const auto selected = first.grab().toImage().pixelColor(5, first.height() / 2);
            const auto other = second.grab().toImage().pixelColor(5, second.height() / 2);
            QVERIFY(selected.lightness() > other.lightness());
        }
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    /// Clicking a closed accordion trigger must expand it and show its content;
    /// clicking again must collapse it, with the signal firing exactly once
    /// per click (not stuck mid-transition forever).
    void accordionTriggerExpandsAndCollapsesOnClick() {
        Accordion accordion;
        auto& item = accordion.addItem("Is it accessible?");
        auto* body = new QWidget;
        body->setFixedHeight(40);
        item.setContentWidget(*body);
        accordion.resize(320, 200);
        accordion.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&accordion));
        QVERIFY(!item.isExpanded());

        QSignalSpy expanded(&item, &AccordionItem::expandedChanged);
        QTest::mouseClick(&item.trigger(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(item.isExpanded(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(body->isVisible(), 2000);
        QCOMPARE(expanded.size(), 1);
        QCOMPARE(expanded.at(0).at(0).toBool(), true);

        QTest::mouseClick(&item.trigger(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!item.isExpanded(), 2000);
        QCOMPARE(expanded.size(), 2);
    }

    /// Single-open accordions must close the previously open item when another
    /// one is opened, matching upstream's default (non-multiple) behaviour.
    void accordionClosesOthersWhenNotMultiple() {
        Accordion accordion;
        auto& first = accordion.addItem("First");
        auto& second = accordion.addItem("Second");
        accordion.setAllowsMultiple(false);
        accordion.resize(320, 240);
        accordion.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&accordion));

        QTest::mouseClick(&first.trigger(), Qt::LeftButton);
        QTRY_VERIFY(first.isExpanded());
        QTest::mouseClick(&second.trigger(), Qt::LeftButton);
        QTRY_VERIFY(second.isExpanded());
        QTRY_VERIFY_WITH_TIMEOUT(!first.isExpanded(), 2000);
    }

    /// Collapsible toggles open and closed on trigger click and emits once per
    /// state change.
    void collapsibleTogglesOnClick() {
        Collapsible collapsible("Notes");
        auto* body = new QWidget;
        body->setFixedHeight(30);
        collapsible.setContentWidget(*body);
        collapsible.resize(260, 120);
        collapsible.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&collapsible));
        QVERIFY(!collapsible.isOpen());

        QSignalSpy opened(&collapsible, &Collapsible::openChanged);
        QTest::mouseClick(&collapsible.trigger(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(collapsible.isOpen(), 2000);
        QCOMPARE(opened.size(), 1);
        QTest::mouseClick(&collapsible.trigger(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!collapsible.isOpen(), 2000);
        QCOMPARE(opened.size(), 2);
    }

    /// A menu-style navigation entry must carry a dropdown affordance (upstream's
    /// NavigationMenuTrigger always shows a chevron) painted as a real glyph, not
    /// appended to the button's text or accessible name, which must stay clean.
    /// Clicking it must still open its registered content and report it as the
    /// current value.
    void navigationMenuTriggerPaintsChevronWithCleanTextAndOpensContent() {
        NavigationMenu menu;
        auto& link = menu.addLink("Home");
        auto& trigger = menu.addMenu("Components", "components");
        auto& reference = menu.addLink("Components");
        QCOMPARE(trigger.text(), QString("Components"));
        QVERIFY2(trigger.accessibleName().isEmpty() || trigger.accessibleName() == trigger.text(),
                  "the menu trigger's accessible name was polluted by a chevron character");
        QCOMPARE(link.text(), QString("Home"));

        trigger.setFixedSize(160, 36);
        reference.setFixedSize(160, 36);
        auto* page = new QWidget;
        page->setFixedHeight(40);
        menu.setMenuContent("components", *page);
        menu.resize(500, 60);
        menu.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&menu));

        // Same text, same size, same styling path apart from being a menu trigger:
        // the only way these can render differently is a real painted glyph.
        const QImage triggerImage = trigger.grab().toImage();
        const QImage referenceImage = reference.grab().toImage();
        QVERIFY2(triggerImage != referenceImage,
                  "a menu trigger renders pixel-identical to a plain link with the same text");

        QSignalSpy changed(&menu, &NavigationMenu::currentChanged);
        QTest::mouseClick(&trigger, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(menu.currentValue(), QString("components"), 2000);
        QCOMPARE(changed.size(), 1);
    }

    /// Opening a DropdownMenu and clicking an item must trigger that item's
    /// callback and close the popup, the same as a real user driving it.
    void dropdownMenuOpensAndClickSelectsItem() {
        QWidget owner;
        owner.resize(200, 80);
        owner.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&owner));

        auto* menu = new DropdownMenu(&owner);
        bool activated = false;
        auto& item = menu->addItem("Copy", [&activated] { activated = true; });
        QVERIFY(!menu->isVisible());
        menu->popup(owner.mapToGlobal(QPoint(10, 10)));
        QTRY_VERIFY_WITH_TIMEOUT(menu->isVisible(), 2000);
        QVERIFY(item.isEnabled());

        QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(&item).center());
        QTRY_VERIFY_WITH_TIMEOUT(activated, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!menu->isVisible(), 2000);
    }

    /// Right-clicking a target attached to a ContextMenu must pop it up at
    /// the cursor, above everything else (a top-level popup window).
    void contextMenuAttachesAndOpensOnRightClick() {
        QWidget owner;
        owner.resize(200, 120);
        owner.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&owner));

        ContextMenu menu(&owner);
        menu.addItem("Delete");
        menu.attach(owner);
        QVERIFY(!menu.isVisible());

        // A real right-click delivers a QContextMenuEvent (synthesized by the
        // platform), not a plain right QMouseEvent; QTest has no "right click"
        // helper that produces one, so send the same event a real right-click
        // would, the way ContextMenu's own eventFilter expects to receive it.
        QContextMenuEvent context(QContextMenuEvent::Mouse, QPoint(50, 50),
                                  owner.mapToGlobal(QPoint(50, 50)));
        QApplication::sendEvent(&owner, &context);
        QTRY_VERIFY_WITH_TIMEOUT(menu.isVisible(), 2000);
        QVERIFY2(menu.windowFlags() & Qt::Popup, "a context menu must be a popup so it stacks above everything else");
        menu.hide();
    }

    /// Clicking a Menubar's top-level action must open its menu.
    /// NOTE: QMenuBar's own native mouse-tracked popup loop cannot be driven
    /// reliably through synthetic QTest mouse events under the offscreen QPA
    /// platform this suite runs under (a known Qt/offscreen limitation, not a
    /// shadcn-cpp behaviour); this instead confirms the action is wired into
    /// the bar at a real clickable position and that showing its menu through
    /// the same QMenu API QMenuBar itself uses produces a real popup window
    /// that stacks above everything else.
    void menubarMenuActionIsClickableAndPopsUpAboveEverything() {
        Menubar bar;
        auto* fileMenu = new DropdownMenu(&bar);
        fileMenu->setTitle("File");
        fileMenu->addItem("New");
        bar.addMenu(fileMenu);
        bar.resize(300, 28);
        bar.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&bar));

        const auto rect = bar.actionGeometry(fileMenu->menuAction());
        QVERIFY2(rect.isValid() && bar.rect().contains(rect.center()),
                  "the File action has no clickable geometry inside the menu bar");
        QVERIFY(!fileMenu->isVisible());

        fileMenu->popup(bar.mapToGlobal(rect.bottomLeft()));
        QTRY_VERIFY_WITH_TIMEOUT(fileMenu->isVisible(), 2000);
        QVERIFY2(fileMenu->windowFlags() & Qt::Popup,
                  "a menubar's dropdown must be a popup so it stacks above everything else");
        fileMenu->hide();
    }

    /// Tab lands on a carousel's buttons, so the arrow keys must work from there, and keep
    /// working after the button in use turns off at either end.
    void carouselArrowKeysWorkFromItsButtons() {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* carousel = new Carousel;
        layout->addWidget(carousel);
        layout->addWidget(new Button(QStringLiteral("After")));
        for (int i = 0; i < 3; ++i) carousel->addSlide(*new QLabel(QString::number(i)));
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        carousel->nextButton().setFocus(Qt::TabFocusReason);
        const auto press = [](Qt::Key key) { QTest::keyClick(QApplication::focusWidget(), key); };
        press(Qt::Key_Right);
        QCOMPARE(carousel->currentIndex(), 1);
        press(Qt::Key_Right);
        QCOMPARE(carousel->currentIndex(), 2);
        QVERIFY(carousel->previousButton().hasFocus());
        QVERIFY(carousel->previousButton().property("shadcnFocusVisible").toBool());
        press(Qt::Key_Left);
        press(Qt::Key_Left);
        QCOMPARE(carousel->currentIndex(), 0);
        QVERIFY(carousel->nextButton().hasFocus());
        press(Qt::Key_Right);
        QCOMPARE(carousel->currentIndex(), 1);
    }

    /// The next/previous buttons and arrow keys must both move a Carousel's
    /// current slide, clamped at the ends with canScrollPrevious/Next.
    void carouselAdvancesWithButtonsAndArrowKeys() {
        Carousel carousel;
        auto* first = new QWidget;
        auto* second = new QWidget;
        auto* third = new QWidget;
        carousel.addSlide(*first);
        carousel.addSlide(*second);
        carousel.addSlide(*third);
        carousel.resize(300, 120);
        carousel.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&carousel));
        QCOMPARE(carousel.currentIndex(), 0);
        QVERIFY(!carousel.canScrollPrevious());
        QVERIFY(carousel.canScrollNext());

        QSignalSpy changed(&carousel, &Carousel::currentChanged);
        QTest::mouseClick(&carousel.nextButton(), Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(carousel.currentIndex(), 1, 2000);
        carousel.setFocus();
        QTest::keyClick(&carousel, Qt::Key_Right);
        QTRY_COMPARE_WITH_TIMEOUT(carousel.currentIndex(), 2, 2000);
        QVERIFY(!carousel.canScrollNext());
        QTest::keyClick(&carousel, Qt::Key_Left);
        QTRY_COMPARE_WITH_TIMEOUT(carousel.currentIndex(), 1, 2000);
        QVERIFY(changed.size() >= 3);
    }

    /// Clicking a page number button in Pagination must change the current
    /// page and emit pageChanged with the real page number.
    void paginationClickChangesPage() {
        Pagination pagination;
        pagination.setPageCount(5);
        pagination.resize(360, 40);
        pagination.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&pagination));
        QCOMPARE(pagination.currentPage(), 1);

        QSignalSpy changed(&pagination, &Pagination::pageChanged);
        QPushButton* pageThree = nullptr;
        for (auto* button : pagination.findChildren<QPushButton*>())
            if (button->accessibleName() == QStringLiteral("Go to page 3")) pageThree = button;
        QVERIFY2(pageThree != nullptr, "page 3 button not found");
        QTest::mouseClick(pageThree, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(pagination.currentPage(), 3, 2000);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(changed.at(0).at(0).toInt(), 3);
    }

    /// Dragging a ResizablePanelGroup's handle with the mouse must actually
    /// redistribute panel sizes, not just report a drag happened.
    void resizableHandleDragChangesPanelSizes() {
        ResizablePanelGroup group(Qt::Horizontal);
        auto* left = new ResizablePanel;
        auto* right = new ResizablePanel;
        group.addPanel(*left);
        group.addPanel(*right);
        group.resize(400, 200);
        group.setPanelSizes({200, 200});
        group.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&group));

        auto* handle = group.handle(1);
        QVERIFY(handle != nullptr);
        const auto before = group.panelSizes();
        const QPoint start(handle->width() / 2, handle->height() / 2);
        QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(handle, start + QPoint(60, 0));
        QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, start + QPoint(60, 0));
        const auto after = group.panelSizes();
        QVERIFY2(after != before, "dragging the splitter handle did not change panel sizes");
    }
};

QTEST_MAIN(NavigationTest)
#include "navigation_test.moc"
