// SPDX-License-Identifier: MIT
#include <shadcn/workbench.hpp>
#include <shadcn/ai.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_editor.hpp>
#include <shadcn/werk_files.hpp>

#include <QApplication>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTest>

#include <limits>

using namespace shadcn;

class WorkbenchTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void selectionAndLiveEditsShareGraphHistory() {
        Canvas canvas;
        CanvasNodeData agent{"a", "Scout"};
        agent.data = {{"Active", true}, {"Limit", 4}, {"Source", "notes"},
                      {"Meta", QJsonObject{{"nested", true}}}};
        canvas.addNode(agent);
        canvas.addNode({"b", "Writer"});
        canvas.setSelectedNode("a");
        canvas.clearHistory();
        PropertyInspector inspector(canvas);
        QSignalSpy changes(&inspector, &PropertyInspector::propertyChanged);
        QCOMPARE(inspector.nameEditor().text(), QStringLiteral("Scout"));
        inspector.nameEditor().selectAll();
        QTest::keyClicks(&inspector.nameEditor(), "Finder");
        QCOMPARE(canvas.graph().node("a")->title, QStringLiteral("Finder"));
        auto* toggle = inspector.findChild<Switch*>();
        QVERIFY(toggle);
        QTest::keyClick(toggle, Qt::Key_Space);
        QCOMPARE(canvas.graph().node("a")->data.value("Active"), QJsonValue(false));
        QVERIFY(inspector.setPropertyValue("Limit", 1.5));
        QVERIFY(inspector.setPropertyValue("Source", "docs"));
        QCOMPARE(changes.count(), 3);
        const auto state = QJsonDocument::fromJson(inspector.stateViewer().toPlainText().toUtf8()).object();
        QCOMPARE(state, inspector.state());
        QCOMPARE(state.value("data").toObject(), canvas.graph().node("a")->data);
        QVERIFY(inspector.stateViewer().isReadOnly());
        canvas.undo();
        QCOMPARE(inspector.state().value("data").toObject().value("Source"), QJsonValue("notes"));
        canvas.redo();
        QCOMPARE(inspector.state(), state);
        QCOMPARE(changes.count(), 3); // Model refreshes must not feed edits back to Canvas.
        canvas.setSelectedNode("b");
        QCOMPARE(inspector.selectedNode(), QStringLiteral("b"));
        QVERIFY(!inspector.setPropertyValue("Source", "wrong node"));
        canvas.removeNode("b");
        QVERIFY(!inspector.nameEditor().isEnabled());
        QVERIFY(inspector.state().isEmpty());
        canvas.undo();
        QCOMPARE(inspector.nameEditor().text(), QStringLiteral("Writer"));
    }

    void invalidValuesAndDetachedCanvases() {
        PropertyInspector inspector;
        Canvas other;
        other.addNode({"other", "Other"});
        other.setSelectedNode("other");
        inspector.setCanvas(&other);
        {
            Canvas canvas;
            CanvasNodeData node{"n", "Reader"};
            node.data = {{"Limit", 5}};
            canvas.addNode(node);
            canvas.setSelectedNode("n");
            canvas.clearHistory();
            inspector.setCanvas(&canvas);
            other.clearNodes();
            QCOMPARE(inspector.selectedNode(), QStringLiteral("n"));
            QVERIFY(!inspector.setName("  "));
            QVERIFY(!inspector.setPropertyValue("Limit", "6"));
            QVERIFY(!inspector.setPropertyValue("Limit", std::numeric_limits<double>::infinity()));
            QVERIFY(!canvas.canUndo());
            QVERIFY(canvas.setNodeData("n", {{"Limit", 0.5}, {"Enabled", true}}));
            QCOMPARE(inspector.state().value("data").toObject(), canvas.graph().node("n")->data);
        }
        QVERIFY(!inspector.canvas());
        QVERIFY(inspector.stateViewer().toPlainText().isEmpty());
        QVERIFY(!inspector.setName("Detached"));
    }

    void tabsReviewAndLocalActions() {
        CodeWorkspace workspace;
        workspace.setFiles({{"src/index.js", "first"}, {"test/index.js", "second"}}, "src/index.js");
        QSignalSpy saved(&workspace, &CodeWorkspace::fileSaved);
        QSignalSpy reverted(&workspace, &CodeWorkspace::fileReverted);
        workspace.setReviewVisible(true);
        auto* first = workspace.editor();
        QVERIFY(first);
        first->setPlainText("draft");
        QVERIFY(workspace.isModified("src/index.js"));
        QCOMPARE(workspace.review().additions(), 1);
        QCOMPARE(workspace.review().deletions(), 1);
        QVERIFY(workspace.fileTree().reveal("test/index.js"));
        QTest::keyClick(&workspace.fileTree(), Qt::Key_Return);
        QCOMPARE(workspace.currentFile(), QStringLiteral("test/index.js"));
        QCOMPARE(workspace.review().changeCount(), 0);
        QCOMPARE(workspace.editor()->toPlainText(), QStringLiteral("second"));
        workspace.tabs().setCurrentIndex(0);
        QCOMPARE(workspace.editor(), first);
        workspace.closeCurrentFile();
        QVERIFY(workspace.openFile("src/index.js"));
        QCOMPARE(workspace.editor()->toPlainText(), QStringLiteral("draft"));
        workspace.saveCurrentFile();
        QCOMPARE(saved.count(), 1);
        QVERIFY(!workspace.isModified("src/index.js"));
        workspace.editor()->setPlainText("new draft");
        workspace.revertCurrentFile();
        QCOMPARE(reverted.count(), 1);
        QCOMPARE(workspace.content("src/index.js"), QStringLiteral("draft"));
        QVERIFY(!workspace.openFile("missing"));
        workspace.setFiles({});
        QVERIFY(!workspace.editor());
        QVERIFY(!workspace.prompt().isEnabled());
        QCOMPARE(workspace.tabs().count(), 0);
    }

    void promptUsesActiveDraftAtNarrowWidth() {
        CodeWorkspace workspace;
        workspace.setFiles({{"src/clock.cpp", "initial"}});
        workspace.setReviewVisible(true);
        workspace.resize(320, 700);
        workspace.show();
        QApplication::processEvents();
        QVERIFY(workspace.width() <= 320);
        workspace.editor()->setPlainText("unsaved");
        QSignalSpy submitted(&workspace, &CodeWorkspace::promptSubmitted);
        workspace.prompt().setText("Explain this");
        QTest::keyClick(&workspace.prompt().editor(), Qt::Key_Return);
        QCOMPARE(submitted.count(), 1);
        QCOMPARE(submitted.first().at(0).toString(), QStringLiteral("src/clock.cpp"));
        QCOMPARE(submitted.first().at(1).toString(), QStringLiteral("Explain this"));
        QCOMPARE(submitted.first().at(2).toString(), QStringLiteral("unsaved"));
        QVERIFY(workspace.isModified("src/clock.cpp"));
        workspace.resize(1100, 540);
        QVERIFY(workspace.fileTree().geometry().right() < workspace.review().geometry().left());
    }
};

QTEST_MAIN(WorkbenchTest)
#include "workbench_test.moc"
