// SPDX-License-Identifier: MIT
#include <shadcn/werk_files.hpp>

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QTimer>
#include <QDropEvent>
#include <QMimeData>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>

using namespace shadcn;

class WerkFilesTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void identifiedTabsKeepStateAndAskBeforeClosing() {
        DocumentTabStrip tabs;
        QSignalSpy selected(&tabs, &DocumentTabStrip::currentChanged);
        QSignalSpy close(&tabs, &DocumentTabStrip::tabCloseRequested);
        QSignalSpy moved(&tabs, &DocumentTabStrip::tabMoved);
        QSignalSpy dirty(&tabs, &DocumentTabStrip::dirtyChanged);
        QVERIFY(tabs.addTab({"chat", "Conversation", {}, {}, false, false}));
        QVERIFY(tabs.addTab({"a", "app.ts", "server"}));
        QVERIFY(tabs.addTab({"b", "app.ts", "client"}));
        QVERIFY(!tabs.addTab({"b", "duplicate"}));
        QVERIFY(!tabs.addTab({{}, "missing id"}));
        QCOMPARE(selected.size(), 3);
        QVERIFY(tabs.tabBar().tabText(1).contains("server"));
        tabs.setDirty("b", true);
        tabs.setDirty("b", true);
        QCOMPARE(dirty.size(), 1);
        QVERIFY(tabs.tabBar().accessibleTabName(2).contains("Unsaved"));
        QTest::keyClick(tabs.focusProxy(), Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(moved.size(), 1);
        QCOMPARE(moved.first().first().toString(), "b");
        QCOMPARE(tabs.tabIds(), QStringList({"chat", "b", "a"}));
        QCOMPARE(tabs.currentId(), "b");
        QVERIFY(tabs.tab("b").dirty);
        QTest::keyClick(tabs.focusProxy(), Qt::Key_Delete);
        QCOMPARE(close.size(), 1);
        QCOMPARE(close.first().first().toString(), "b");
        QCOMPARE(tabs.count(), 3);
        tabs.setPinned("b", true);
        QTest::keyClick(tabs.focusProxy(), Qt::Key_Delete);
        tabs.requestClose("chat");
        QCOMPARE(close.size(), 1);
        QVERIFY(tabs.removeTab("b"));
        QVERIFY(!tabs.tabBar().tabText(1).contains("server"));
        QTest::keyClick(tabs.focusProxy(), Qt::Key_Home);
        QCOMPARE(tabs.currentId(), "chat");
        QTest::keyClick(tabs.focusProxy(), Qt::Key_Left);
        QCOMPARE(tabs.currentId(), "a");
    }

    void newTabChoicesAndRenameAreHostRequests() {
        NewTabMenu menu;
        menu.setChoices({{"term", "Terminal & shell", "Create"}, {"browser", "Browser", "Create", {}, false}});
        menu.setSplitEnabled(true);
        QSignalSpy actions(&menu, &NewTabMenu::actionRequested);
        QSignalSpy split(&menu, &NewTabMenu::splitRequested);
        QCOMPARE(menu.actions().at(1)->data().toString(), "term");
        menu.actions().at(1)->trigger();
        QCOMPARE(actions.first().first().toString(), "term");
        QVERIFY(!menu.actions().at(2)->isEnabled());
        auto* edges = menu.actions().last()->menu();
        QVERIFY(edges);
        edges->actions().first()->trigger();
        QCOMPARE(split.size(), 1);
        QCOMPARE(split.first().first().value<Qt::Edge>(), Qt::RightEdge);

        TabPath path;
        path.setAncestors({"Werk", "Docs"});
        path.setThread("thread:1", "<b>literal</b>");
        QSignalSpy renamed(&path, &TabPath::renameRequested);
        path.beginRename();
        auto* field = path.findChild<Input*>();
        QVERIFY(field);
        QCOMPARE(field->text(), "<b>literal</b>");
        field->setText("discard me");
        QTest::keyClick(field, Qt::Key_Escape);
        QCOMPARE(renamed.size(), 0);
        path.beginRename();
        field->setText("  New title  ");
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(renamed.size(), 1);
        QCOMPARE(renamed.first().at(0).toString(), "thread:1");
        QCOMPARE(renamed.first().at(1).toString(), "New title");
        QCOMPARE(path.title(), "<b>literal</b>");
    }

    void dockDragOverNativeContent() {
        if (QApplication::platformName() != "offscreen") QSKIP("Requires Qt's in-process drag loop");
        PaneManager panes;
        panes.resize(680, 520);
        const auto first = panes.activePane();
        auto* native = new QWidget;
        native->setAttribute(Qt::WA_NativeWindow);
        QVERIFY(panes.addTab({"chat", "Chat"}, new QWidget));
        QVERIFY(panes.addTab({"web", "Browser"}, native));
        panes.show();
        QTRY_VERIFY(native->isVisible() && native->width() > 400);
        auto& bar = *panes.strip(first)->findChild<QTabBar*>();
        QApplication::processEvents();
        const auto start = bar.tabRect(1).center();
        const auto target = native->mapToGlobal(QPoint(native->width()-10, native->height()/2));
        struct ObserveDock : QObject {
            PaneManager* owner{};
            QRect area;
            QPointer<QWidget> cover;
            bool eventFilter(QObject* object, QEvent* event) override {
                if (event->type() == QEvent::Show) {
                    auto* widget = qobject_cast<QWidget*>(object);
                    if (widget && widget->isWindow() && widget->parentWidget() == owner && widget->acceptDrops()) {
                        cover = widget;
                        area = QRect(widget->mapToGlobal(QPoint()), widget->size());
                    }
                }
                return false;
            }
        } observer;
        observer.owner = &panes;
        qApp->installEventFilter(&observer);
        QTest::mousePress(&bar, Qt::LeftButton, {}, start);
        QTimer::singleShot(100, &panes, []{ QDrag::cancel(); });
        const QPoint outside(start.x(), bar.height()+24);
        QMouseEvent drag(QEvent::MouseMove, outside, bar.mapToGlobal(outside),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&bar, &drag);
        QTest::mouseRelease(&bar, Qt::LeftButton, {}, outside);
        qApp->removeEventFilter(&observer);
        QVERIFY(observer.area.contains(target));
        QCOMPARE(observer.area.size(), panes.size());
        QVERIFY(!observer.cover || !observer.cover->isVisible());
        QVERIFY(panes.dockTabAt("web", panes.mapFromGlobal(target)));
        QCOMPARE(panes.paneIds().size(), 2);
        QCOMPARE(panes.page("web"), native);
        QVERIFY(panes.paneOf("web") != first);
        for (auto* top : QApplication::topLevelWidgets())
            QVERIFY(top->parentWidget() != &panes || !top->isVisible());
    }

    void splitsRespectColumnsAndReflowInsideTheirParent() {
        PaneManager panes;
        panes.setStackBelow(720, 320);
        panes.resize(1120, 800);
        panes.show();
        const auto first = panes.activePane();
        QVERIFY(panes.addTab({"a", "A"}, new QWidget));
        QVERIFY(panes.addTab({"b", "B"}, new QWidget));
        const auto second = panes.splitTab("b", first, Qt::RightEdge);
        QVERIFY(!second.isEmpty());
        auto* root = panes.findChild<ResizablePanelGroup*>(Qt::FindDirectChildrenOnly);
        QVERIFY(root);
        QTRY_COMPARE(root->orientation(), Qt::Horizontal);
        panes.setPaneFramesVisible(false);
        QTRY_COMPARE(root->handleWidth(), 1);
        QTRY_VERIFY(root->handle(1)->width() > root->handleWidth());
        root->setPanelSizes({980, 110});
        QVERIFY(root->widget(1)->width() >= 320);
        root->setPanelSizes({720, 392});
        const auto sizes = root->panelSizes();
        panes.resize(390, 800);
        QTRY_COMPARE(root->orientation(), Qt::Vertical);
        QTRY_COMPARE_WITH_TIMEOUT(panes.width(), 390, 1000);
        QTRY_COMPARE_WITH_TIMEOUT(root->widget(1)->width(), 390, 1000);
        panes.resize(1120, 800);
        QTRY_COMPARE(root->orientation(), Qt::Horizontal);
        QTRY_COMPARE_WITH_TIMEOUT(root->panelSizes(), sizes, 1000);
        const auto third = panes.splitPane(second, Qt::RightEdge);
        QVERIFY(panes.addTab({"c", "C"}, new QWidget, third));
        auto* nested = qobject_cast<ResizablePanelGroup*>(root->widget(1));
        QVERIFY(nested);
        QTRY_COMPARE(nested->orientation(), Qt::Vertical);
        root->setPanelSizes({320, 792});
        QTRY_COMPARE(nested->orientation(), Qt::Horizontal);
        QVERIFY(panes.closePane(third));
        QVERIFY(panes.closePane(second));
        panes.resize(300, 700);
        QTRY_VERIFY(panes.page(panes.currentId())->width() <= 300);
    }

    void nestedPaneMovesKeepThePageAndCollapseTheOldBranch() {
        PaneManager panes;
        const auto left = panes.activePane();
        auto* editor = new FileEditor;
        editor->setFile("a", "before");
        editor->insertPlainText("draft");
        QVERIFY(panes.addTab({"a", "A", {}, {}, true}, editor));
        QVERIFY(panes.splitTab("a", left, Qt::RightEdge).isEmpty());
        QVERIFY(panes.addTab({"b", "B"}, new QWidget));
        const auto right = panes.splitTab("a", left, Qt::RightEdge);
        QVERIFY(!right.isEmpty());
        QCOMPARE(panes.paneOf("a"), right);
        QCOMPARE(panes.page("a"), editor);
        QVERIFY(panes.strip(right)->tab("a").dirty);
        QCOMPARE(panes.strip(left)->currentId(), "b");
        const auto bottom = panes.splitPane(right, Qt::BottomEdge);
        QVERIFY(panes.addTab({"c", "C"}, new QWidget, bottom));
        QCOMPARE(panes.paneIds(), QStringList({left, right, bottom}));
        auto* root = panes.findChild<ResizablePanelGroup*>(Qt::FindDirectChildrenOnly);
        QVERIFY(root);
        QCOMPARE(root->orientation(), Qt::Horizontal);
        auto* nested = qobject_cast<ResizablePanelGroup*>(root->widget(1));
        QVERIFY(nested);
        QCOMPARE(nested->orientation(), Qt::Vertical);
        QSignalSpy closed(&panes, &PaneManager::paneClosed);
        QVERIFY(panes.moveTab("a", bottom, 0));
        QCOMPARE(closed.size(), 1);
        QCOMPARE(panes.paneIds(), QStringList({left, bottom}));
        QVERIFY(!panes.strip(right));
        QCOMPARE(panes.strip(bottom)->tabIds(), QStringList({"a", "c"}));
        QCOMPARE(panes.currentId(), "a");
        QVERIFY(editor->isDirty());
        editor->undo();
        QCOMPARE(editor->toPlainText(), "before");
        QVERIFY(panes.closePane(bottom));
        QCOMPARE(panes.paneIds(), QStringList({left}));
        QCOMPARE(panes.currentId(), "a");
        QCOMPARE(panes.page("a"), editor);
        QVERIFY(!panes.closePane(left));
        QPointer<QWidget> taken = panes.takeTab("a");
        QCOMPARE(taken.data(), editor);
        QVERIFY(!taken->parentWidget());
        QVERIFY(!panes.page("a"));
        delete taken.data();
        QPointer<QWidget> deleted = panes.page("c");
        QVERIFY(panes.closeTab("c"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(deleted.isNull());
        QCOMPARE(panes.strip(left)->tabIds(), QStringList({"b"}));
    }

    void editorAcknowledgesExactlyTheSavedSnapshot() {
        FileEditor editor;
        QSignalSpy changes(&editor, &FileEditor::dirtyChanged);
        QSignalSpy saves(&editor, &FileEditor::saveRequested);
        editor.setFile("src/main.cpp", "one\ntwo");
        QVERIFY(editor.goToLine(2, 2));
        QCOMPARE(editor.textCursor().position(), 5);
        QVERIFY(!editor.goToLine(0));
        QVERIFY(!editor.goToLine(3));
        editor.insertPlainText("!");
        QVERIFY(editor.isDirty());
        editor.undo();
        QVERIFY(!editor.isDirty());
        editor.redo();
        QCOMPARE(changes.size(), 3);
        QTest::keyClick(&editor, Qt::Key_S, Qt::ControlModifier);
        QCOMPARE(saves.size(), 1);
        QCOMPARE(saves.first().at(0).toString(), "src/main.cpp");
        const auto sent = saves.first().at(1).toString();
        QCOMPARE(sent, "one\nt!wo");
        QVERIFY(editor.isDirty());
        editor.insertPlainText("?");
        editor.markSaved(sent);
        QVERIFY(editor.isDirty());
        editor.revert();
        QCOMPARE(editor.toPlainText(), sent);
        QVERIFY(!editor.isDirty());
        editor.undo();
        QVERIFY(editor.isDirty());
        editor.setReadOnly(true);
        editor.requestSave();
        QCOMPARE(saves.size(), 1);
    }

    void viewerSwitchesWithoutLosingDraftAndRetiresPreview() {
        FileViewer viewer;
        viewer.setText("docs/index.md", "<img src='anything'>", true);
        viewer.editor().insertPlainText("# draft");
        QPointer<QWidget> preview = new QWidget;
        viewer.setPreview(preview);
        QCOMPARE(viewer.focusProxy(), preview.data());
        viewer.setSourceVisible(true);
        QCOMPARE(viewer.focusProxy(), &viewer.editor());
        QVERIFY(viewer.editor().isDirty());
        QVERIFY(viewer.editor().toPlainText().contains("<img"));
        QImage image(20, 20, QImage::Format_ARGB32);
        image.fill(Qt::red);
        viewer.setImage("art/red.png", image);
        QCOMPARE(viewer.imageViewer().image(), image);
        QVERIFY(!viewer.editor().isDirty());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!preview);
        const QString message = "<b>Binary file</b>";
        viewer.setNotice("bundle.bin", message);
        auto* notice = qobject_cast<QLabel*>(viewer.focusProxy());
        QVERIFY(notice);
        QCOMPARE(notice->textFormat(), Qt::PlainText);
        QCOMPARE(notice->text(), message);
    }

    void linkMenusClassifyTargetsWithoutOpeningAnything() {
        FileLink file;
        QSignalSpy opened(&file, &FileLink::openRequested);
        file.setPath(" src/a&b.cpp:10:2 ");
        QCOMPARE(file.path(), "src/a&b.cpp");
        QCOMPARE(FileLink::stripLocation("src/index.ts#L5-L12"), "src/index.ts");
        file.fileMenu().actions().at(1)->trigger();
        QCOMPARE(opened.first().first().toString(), file.path());
        LinkMenu link;
        QSignalSpy copies(&link, &LinkMenu::copyRequested);
        QSignalSpy thread(&link, &LinkMenu::threadRequested);
        link.setHref("#heading");
        QVERIFY(link.isEmpty());
        link.setHref("mailto:me%2Btag@example.test?subject=hi");
        link.actions().last()->trigger();
        QCOMPARE(copies.first().first().toString(), "me+tag@example.test");
        link.setHref("werk://thread/test%2Fone");
        link.actions().at(1)->trigger();
        QCOMPARE(thread.first().first().toString(), "test/one");
        link.setHref("https://example.test/a?x=1&y=2");
        QVERIFY(link.actions().at(2)->menu());
        link.setHref("other://opaque");
        QCOMPARE(link.actions().size(), 2); // label and copy, never external open
    }

    void imageRequestsUseFullImageAndIgnoreEmptyInput() {
        ImageViewer viewer;
        QSignalSpy copy(&viewer, &ImageViewer::copyRequested);
        QSignalSpy save(&viewer, &ImageViewer::saveRequested);
        viewer.imageMenu().requestCopy();
        QCOMPARE(copy.size(), 0);
        QImage full(800, 600, QImage::Format_ARGB32);
        full.fill(Qt::green);
        viewer.setImage("asset.png", full.scaled(32, 24));
        viewer.setImage("asset.png", full);
        viewer.setZoom(2.5);
        QVERIFY(!viewer.isFitting());
        QCOMPARE(viewer.zoom(), 2.5);
        QTest::keyClick(viewer.focusProxy(), Qt::Key_0);
        QVERIFY(viewer.isFitting());
        QVERIFY(viewer.zoom() <= 1.0);
        QTest::keyClick(viewer.focusProxy(), Qt::Key_C, Qt::ControlModifier);
        viewer.imageMenu().actions().last()->trigger();
        QCOMPARE(copy.size(), 1);
        QCOMPARE(copy.first().first().value<QImage>(), full);
        QCOMPARE(save.first().first().toString(), "asset.png");
        QCOMPARE(save.first().last().value<QImage>(), full);
    }

    void treeBuildsParentsAndValidatesMoves() {
        ProjectTree tree;
        using enum ProjectTree::Status;
        const QList<ProjectTree::Entry> entries{{"src/lib/a.cpp", false, Modified}, {"src/b.cpp"},
            {"docs", true}, {"README.md", false, Added}, {"../escape"}, {"src/b.cpp"}, {"/absolute"}};
        tree.setEntries(entries);
        QCOMPARE(tree.model()->rowCount(), 3);
        QCOMPARE(tree.model()->index(0, 0).data().toString(), "docs");
        const auto index = tree.indexForPath("src/lib/a.cpp");
        QVERIFY(index.isValid());
        QCOMPARE(index.data(ProjectTree::StatusRole).value<ProjectTree::Status>(), Modified);
        QCOMPARE(index.siblingAtColumn(1).data().toString(), "M");
        QVERIFY(index.parent().data(ProjectTree::DirectoryRole).toBool());
        QVERIFY(tree.reveal("src/lib/a.cpp"));
        QVERIFY(tree.isExpanded(index.parent()));
        QVERIFY(tree.isExpanded(index.parent().parent()));
        QVERIFY(!tree.canMove("src", "src/lib"));
        QVERIFY(!tree.canMove("src/lib/a.cpp", "src/lib"));
        QVERIFY(!tree.canMove("src/lib", "src/b.cpp"));
        QVERIFY(tree.canMove("src/lib", "docs"));
        QVERIFY(tree.canMove("src/b.cpp", {}));
        tree.setEntries(entries);
        QCOMPARE(tree.selectedPath(), "src/lib/a.cpp");
        QVERIFY(tree.isExpanded(tree.indexForPath("src/lib")));
        QSignalSpy activated(&tree, &ProjectTree::fileActivated);
        QTest::keyClick(&tree, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(activated.size(), 1);
        QCOMPARE(activated.first().first().toString(), "src/lib/a.cpp");
        QVERIFY(activated.first().last().toBool());
        FileIconTheme theme;
        QPixmap icon(16, 16);
        icon.fill(Qt::red);
        theme.files["*.cpp"] = QIcon(icon);
        tree.setIconTheme(theme);
        const auto custom = tree.indexForPath("src/b.cpp").data(Qt::DecorationRole).value<QIcon>();
        QCOMPARE(custom.cacheKey(), theme.files.value("*.cpp").cacheKey());
        FileThemeIcon badge;
        badge.setFile("src/B.CPP");
        badge.setIconTheme(theme);
        QCOMPARE(badge.icon().cacheKey(), custom.cacheKey());
    }

    void dropZoneRejectsMixedBatchesAndSignalsOnlyOnDrop() {
        FileDropZone zone;
        zone.setAllowedSuffixes({"*.cpp", "h"});
        QSignalSpy dropped(&zone, &FileDropZone::filesDropped);
        QSignalSpy browse(&zone, &FileDropZone::browseRequested);
        QMimeData mime;
        const auto first = QUrl::fromLocalFile("/project/Widget.CPP");
        const auto second = QUrl::fromLocalFile("/project/Widget.h");
        mime.setUrls({first, QUrl("https://example.test/Widget.h")});
        QVERIFY(zone.acceptedPaths(mime).isEmpty());
        mime.setUrls({first, QUrl::fromLocalFile("/project/ignored.png")});
        QVERIFY(zone.acceptedPaths(mime).isEmpty());
        zone.setMultiple(false);
        mime.setUrls({first, second});
        QVERIFY(zone.acceptedPaths(mime).isEmpty());
        zone.setMultiple(true);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        const QPointF point(10, 10);
#else
        const QPoint point(10, 10);
#endif
        QDragEnterEvent enter(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&zone, &enter);
        QVERIFY(enter.isAccepted());
        QVERIFY(zone.dragActive());
        QCOMPARE(dropped.size(), 0);
        QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&zone, &drop);
        QVERIFY(drop.isAccepted());
        QVERIFY(!zone.dragActive());
        QCOMPARE(dropped.size(), 1);
        QCOMPARE(dropped.first().first().toStringList(), QStringList({first.toLocalFile(), second.toLocalFile()}));
        QTest::keyClick(&zone, Qt::Key_Space);
        QCOMPARE(browse.size(), 1);
    }
};

QTEST_MAIN(WerkFilesTest)
#include "werk_files_test.moc"
