// SPDX-License-Identifier: MIT
#include <shadcn/ai.hpp>
#include <shadcn/werk_search.hpp>
#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class WerkSearchTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void findWrapsAndPreservesEditorDecorations() {
        QPlainTextEdit editor;
        editor.setPlainText("abc ABC\nabc");
        QTextEdit::ExtraSelection decoration;
        decoration.cursor = editor.textCursor();
        decoration.format.setFontUnderline(true);
        editor.setExtraSelections({decoration});
        FindBar bar;
        bar.attach(editor);
        bar.open();
        QTest::keyClicks(&bar.search(), "abc");
        QCOMPARE(bar.matchCount(), 3);
        QCOMPARE(bar.currentMatch(), 1);
        QTest::keyClick(&bar.search(), Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(bar.currentMatch(), 3);
        QCOMPARE(editor.textCursor().selectionStart(), 8);
        QCOMPARE(editor.extraSelections().size(), 4);
        bar.setCaseSensitive(true);
        QCOMPARE(bar.matchCount(), 2);
        QTest::keyClick(&bar.search(), Qt::Key_Escape);
        QVERIFY(!bar.isVisible());
        QCOMPARE(editor.extraSelections().size(), 1);
        QVERIFY(editor.extraSelections().first().format.fontUnderline());
        editor.setPlainText("other");
        QCOMPARE(bar.matchCount(), 0);
        auto* rich = new Prose;
        rich->setPlainText("abc");
        bar.attach(*rich);
        QCOMPARE(bar.matchCount(), 1);
        delete rich;
        QCOMPARE(bar.matchCount(), 0);
    }

    void quickOpenKeepsFullPathsAndRecentOrdering() {
        QuickOpen palette;
        palette.setFiles({"a/main.cpp", "b/main.cpp", "README.md"});
        palette.setRecentFiles({"README.md", "b/main.cpp", "b/main.cpp"});
        QSignalSpy files(&palette, &QuickOpen::fileRequested);
        QTest::keyClick(&palette.search(), Qt::Key_Return);
        QCOMPARE(files.takeFirst().first().toString(), "b/main.cpp");
        QCOMPARE(palette.list().count(), 3); // heading and two unique paths
        QTest::keyClicks(&palette.search(), "A/main");
        QTest::keyClick(&palette.search(), Qt::Key_Return);
        QCOMPARE(files.takeFirst().first().toString(), "a/main.cpp");
        palette.search().clear();
        palette.setWorkspaces({{"Design", "workspace-1", {}, {}, "current"}});
        palette.setBranches({{"Fixes", "branch-1"}});
        QSignalSpy workspaces(&palette, &QuickOpen::workspaceRequested);
        QTest::keyClick(&palette.search(), Qt::Key_Return);
        QTest::keyClick(&palette.search(), Qt::Key_Return);
        QCOMPARE(workspaces.takeFirst().first().toString(), "workspace-1");
        QTest::keyClick(&palette.search(), Qt::Key_Escape);
        QTest::keyClicks(&palette.search(), "readme");
        QTest::keyClick(&palette.search(), Qt::Key_Return);
        QCOMPARE(files.takeFirst().first().toString(), "README.md");
    }

    void contentSearchFiltersGroupsAndReportsPositions() {
        ContentSearch search;
        search.setDocuments({{"a.cpp", "ONE only\n one one"}, {"b.md", "one"}, {"build/c.cpp", "one"}});
        search.setQuery({"one", false, true, false, "*.cpp", "build/*"});
        search.searchNow();
        QCOMPARE(search.matchCount(), 3);
        QCOMPARE(search.results().topLevelItemCount(), 1);
        auto* file = search.results().topLevelItem(0);
        QCOMPARE(file->text(0), "a.cpp");
        search.results().setCurrentItem(file->child(2));
        QSignalSpy opened(&search, &ContentSearch::openRequested);
        QTest::keyClick(&search.results(), Qt::Key_Return);
        QCOMPARE(opened.takeFirst(), QVariantList({"a.cpp", 2, 6}));
        search.setQuery({"o.e", true, false, true});
        search.searchNow();
        QCOMPARE(search.matchCount(), 4);
        search.setQuery({"(", false, false, true});
        search.searchNow();
        QCOMPARE(search.matchCount(), 0);
        QVERIFY(!search.status().isEmpty());
    }

    void ignoresStaleSearchRepliesDuringDebounce() {
        ContentSearch search;
        quint64 request = 0;
        connect(&search, &ContentSearch::searchRequested, this, [&](quint64 id, const ContentQuery&) { request = id; });
        search.setQuery({"first"});
        search.searchNow();
        const auto stale = request;
        search.search().setText("second");
        search.setResults(stale, {{"old", 1, 2, "first"}});
        QCOMPARE(search.matchCount(), 0);
        search.searchNow();
        QVERIFY(request > stale);
        search.setResults(request, {{"new", 2, 3, "second"}});
        search.setResults(stale, {}, "old error");
        QCOMPARE(search.matchCount(), 1);
        QCOMPARE(search.results().topLevelItem(0)->text(0), "new");
    }

    void inlinePickersOwnOnlyTheirKeys() {
        PromptInput prompt;
        MentionPicker mentions(&prompt);
        SkillPicker skills(&prompt);
        auto& edit = prompt.editor();
        mentions.attach(edit);
        skills.attach(edit);
        mentions.setEntries({{"src/main.cpp", "main.cpp", "Files", "Main", "src", "src/main.cpp"},
                             {"src/data.cpp", "data.cpp", "Files", {}, "src", "src/data.cpp"}});
        skills.setEntries({{"s1", "review", "Skills"}});
        QSignalSpy sent(&prompt, &PromptInput::submitted);
        QSignalSpy picked(&mentions, &MentionPicker::picked);
        prompt.resize(480, 140);
        prompt.show();
        prompt.activateWindow();
        edit.setFocus();
        QTRY_VERIFY(edit.hasFocus());
        QTest::keyClicks(&edit, "mail@example.org @src/");
        QTRY_VERIFY(mentions.isVisible());
        QVERIFY(edit.hasFocus());
        QCOMPARE(mentions.currentId(), "src/main.cpp");
        QTest::keyClick(&edit, Qt::Key_Down);
        QTest::keyClick(&edit, Qt::Key_Return);
        QCOMPARE(picked.count(), 1);
        QCOMPARE(picked.first().first().toString(), "src/data.cpp");
        QCOMPARE(sent.count(), 0);
        QCOMPARE(prompt.text(), "mail@example.org @src/data.cpp ");
        edit.undo();
        QCOMPARE(prompt.text(), "mail@example.org @src/");
        edit.redo();
        QTest::keyClicks(&edit, "/re");
        QTRY_VERIFY(skills.isVisible());
        QTest::keyClick(&edit, Qt::Key_Tab);
        QCOMPARE(prompt.text(), "mail@example.org @src/data.cpp /review ");
        QTest::keyClicks(&edit, "@src/");
        QTest::keyClick(&edit, Qt::Key_Escape);
        QTest::keyClicks(&edit, "main");
        QVERIFY(!mentions.isVisible());
        QTest::keyClick(&edit, Qt::Key_Return);
        QCOMPARE(sent.count(), 1);
    }
};

QTEST_MAIN(WerkSearchTest)
#include "werk_search_test.moc"
