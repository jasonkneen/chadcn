// SPDX-License-Identifier: MIT
#include <shadcn/werk_tools.hpp>

#include <QApplication>
#include <QKeyEvent>
#include <QSignalSpy>
#include <QTest>
#include <QTextDocument>

using namespace shadcn;

namespace {

QTextCharFormat formatAt(const InteractiveTerminal& terminal, int position) {
    QTextCursor cursor(terminal.view().document());
    cursor.setPosition(position);
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
    return cursor.charFormat();
}

QList<ShortcutEntry> shortcuts() {
    return {{"find", "Find", QKeySequence(Qt::CTRL | Qt::Key_F), "Editor", "Search in this file", {QKeySequence(Qt::Key_F3)}},
            {"save", "Save <file>", QKeySequence(Qt::CTRL | Qt::Key_S), "Editor"},
            {"fold", "Collapse", QKeySequence(Qt::ALT | Qt::Key_F), "View", "Fold the current section"}};
}

} // namespace

class WerkToolsTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void outputCarriesAnsiAcrossChunksAndSkipsControlStrings() {
        InteractiveTerminal terminal;
        terminal.setThemeName("ghostty");
        terminal.appendOutput("\033[1;3");
        terminal.appendOutput("1mA\033[0mB\033[38;5;46mC\033[48;2;7;8;9mD\033[0m");
        terminal.appendOutput("\033]0;not content\033");
        terminal.appendOutput("\\<b>literal</b>\r");
        terminal.appendOutput("\nworking 10%\r\033[Kdone");
        QCOMPARE(terminal.output(), QStringLiteral("ABCD<b>literal</b>\ndone"));
        QVERIFY(terminal.view().isReadOnly());
        QCOMPARE(formatAt(terminal, 0).foreground().color(), QColor("#cc6666"));
        QCOMPARE(formatAt(terminal, 0).fontWeight(), int(QFont::Bold));
        QCOMPARE(formatAt(terminal, 1).foreground().style(), Qt::NoBrush);
        QCOMPARE(formatAt(terminal, 2).foreground().color(), QColor(0, 255, 0));
        QCOMPARE(formatAt(terminal, 3).background().color(), QColor(7, 8, 9));
        terminal.appendOutput("\033[3");
        terminal.clearOutput();
        terminal.appendOutput("1m");
        QCOMPARE(terminal.output(), QStringLiteral("1m"));
    }

    void inputIsSignalOnlyAndHistoryRestoresDraft() {
        InteractiveTerminal terminal;
        QSignalSpy submitted(&terminal, &InteractiveTerminal::lineSubmitted);
        QSignalSpy interrupt(&terminal, &InteractiveTerminal::interruptRequested);
        QSignalSpy cleared(&terminal, &InteractiveTerminal::outputCleared);
        terminal.setOutput("host only");
        auto* input = &terminal.input();
        for (const auto& line : QStringList{"first", "  second  ", "  second  "}) {
            input->setText(line);
            QTest::keyClick(input, Qt::Key_Return);
        }
        QCOMPARE(submitted.size(), 3);
        QCOMPARE(submitted.last().first().toString(), QStringLiteral("  second  "));
        QCOMPARE(terminal.output(), QStringLiteral("host only"));
        QCOMPARE(terminal.history(), (QStringList{"first", "  second  "}));
        input->setText("draft");
        QTest::keyClick(input, Qt::Key_Up);
        QCOMPARE(input->text(), QStringLiteral("  second  "));
        QTest::keyClick(input, Qt::Key_Up);
        QTest::keyClick(input, Qt::Key_Up);
        QCOMPARE(input->text(), QStringLiteral("first"));
        QTest::keyClick(input, Qt::Key_Down);
        QTest::keyClick(input, Qt::Key_Down);
        QCOMPARE(input->text(), QStringLiteral("draft"));
        QTest::keyClick(input, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(interrupt.size(), 1);
        QVERIFY(input->text().isEmpty());
        QTest::keyClick(input, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(cleared.size(), 1);
        QVERIFY(terminal.output().isEmpty());
        QCOMPARE(terminal.history().size(), 2);
    }

    void incrementalSearchCyclesAndClearsStaleDecorations() {
        InteractiveTerminal terminal;
        terminal.setOutput("Build 1\nbuild 2\nBuild 3");
        QTest::keyClick(&terminal.input(), Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        auto& search = terminal.search();
        QVERIFY(!search.isHidden());
        search.setQuery("Build");
        QCOMPARE(search.matchCount(), 3);
        QCOMPARE(search.currentMatch(), 0);
        QCOMPARE(terminal.view().extraSelections().size(), 3);
        QTest::keyClick(&search.input(), Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(search.currentMatch(), 2);
        QTest::keyClick(&search.input(), Qt::Key_Return);
        QCOMPARE(search.currentMatch(), 0);
        search.setCaseSensitive(true);
        QCOMPARE(search.matchCount(), 2);
        search.setRegularExpression(true);
        search.setQuery("Build [");
        QVERIFY(search.input().isInvalid());
        QCOMPARE(search.currentMatch(), -1);
        QVERIFY(terminal.view().extraSelections().isEmpty());
        search.setQuery("Build [3-9]");
        QVERIFY(!search.input().isInvalid());
        QCOMPARE(search.matchCount(), 1);
        terminal.appendOutput("\nBuild 4");
        QCOMPARE(search.matchCount(), 2);
        QTest::keyClick(&search.input(), Qt::Key_Escape);
        QCOMPARE(search.matchCount(), 0);
        QVERIFY(terminal.view().extraSelections().isEmpty());
        search.open();
        QCOMPARE(search.matchCount(), 2);
    }

    void borrowedSearchTargetCanChangeOrDisappear() {
        TerminalSearch search;
        search.setQuery("word");
        QPlainTextEdit first;
        first.setPlainText("word");
        QTextEdit::ExtraSelection annotation;
        annotation.cursor = first.textCursor();
        annotation.cursor.select(QTextCursor::WordUnderCursor);
        first.setExtraSelections({annotation});
        search.setTarget(&first);
        QCOMPARE(first.extraSelections().size(), 2);
        {
            QPlainTextEdit second;
            second.setPlainText("word word");
            search.setTarget(&second);
            QCOMPARE(first.extraSelections().size(), 1);
            QCOMPARE(search.matchCount(), 2);
        }
        QVERIFY(!search.target());
        QCOMPARE(search.matchCount(), 0);
    }

    void lightOverrideRecolorsExistingScrollback() {
        InteractiveTerminal terminal;
        TerminalThemePicker picker;
        connect(&picker, &TerminalThemePicker::themeChanged, &terminal, &InteractiveTerminal::setThemeName);
        QSignalSpy changes(&picker, &TerminalThemePicker::themeChanged);
        picker.setThemeName("ghostty");
        terminal.appendOutput("\033[31mA");
        QCOMPARE(formatAt(terminal, 0).foreground().color(), QColor("#cc6666"));
        picker.setLightThemeName("tango");
        QCOMPARE(picker.effectiveThemeName(), QStringLiteral("tango"));
        QCOMPARE(formatAt(terminal, 0).foreground().color(), QColor("#cc0000"));
        picker.setThemeName("not a palette");
        QCOMPARE(picker.themeName(), QStringLiteral("ghostty"));
        picker.setLightThemeName({});
        terminal.appendOutput("B");
        QCOMPARE(terminal.output(), QStringLiteral("AB"));
        QCOMPARE(formatAt(terminal, 1).foreground().color(), QColor("#cc6666"));
        QCOMPARE(changes.size(), 3);
    }

    void recorderIgnoresModifiersAndCanCancelOrClear() {
        ShortcutRecorder recorder;
        QSignalSpy changes(&recorder, &ShortcutRecorder::sequenceChanged);
        QTest::keyClick(&recorder, Qt::Key_Return);
        QVERIFY(recorder.isRecording());
        QKeyEvent modifier(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier);
        QApplication::sendEvent(&recorder, &modifier);
        QVERIFY(recorder.isRecording());
        QKeyEvent overrideEvent(QEvent::ShortcutOverride, Qt::Key_K, Qt::ControlModifier);
        QApplication::sendEvent(&recorder, &overrideEvent);
        QVERIFY(overrideEvent.isAccepted());
        QTest::keyClick(&recorder, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(!recorder.isRecording());
        QCOMPARE(recorder.sequence(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K));
        recorder.click();
        QTest::keyClick(&recorder, Qt::Key_Escape);
        QVERIFY(!recorder.isRecording());
        QCOMPARE(changes.size(), 1);
        QTest::keyClick(&recorder, Qt::Key_Backspace);
        QCOMPARE(changes.size(), 2);
        QVERIFY(recorder.sequence().isEmpty());
    }

    void keyboardAndCatalogShareFiltersAndPreview() {
        KeyboardMap map;
        ShortcutList list;
        map.setShortcuts(shortcuts());
        list.setShortcuts(shortcuts());
        connect(&map, &KeyboardMap::selectedKeyChanged, &list, &ShortcutList::setKeyFilter);
        connect(&list, &ShortcutList::previewChanged, &map, &KeyboardMap::setPreview);
        connect(&list, &ShortcutList::filtersCleared, &map, &KeyboardMap::clearSelection);
        QSignalSpy pressed(&map, &KeyboardMap::shortcutPressed);
        QTest::keyClick(map.keyButton(Qt::Key_S), Qt::Key_F, Qt::ControlModifier);
        QCOMPARE(pressed.size(), 1);
        QCOMPARE(map.selectedKey(), Qt::Key_F);
        QCOMPARE(list.visibleIds(), (QStringList{"find", "fold"}));
        list.setCategory("View");
        QCOMPARE(list.visibleIds(), QStringList{"fold"});
        QTest::keyClick(&list.filterInput(), Qt::Key_Return);
        QCOMPARE(list.selectedId(), QStringLiteral("fold"));
        QCOMPARE(map.keyButton(Qt::Key_Alt)->variant(), Variant::Default);
        QTest::keyClick(&list.view(), Qt::Key_Space);
        QVERIFY(list.selectedId().isEmpty());
        list.clearFilters();
        QCOMPARE(map.selectedKey(), Qt::Key_unknown);
        map.keyButton(Qt::Key_F3)->click();
        QCOMPARE(list.visibleIds(), QStringList{"find"});
        map.keyButton(Qt::Key_F3)->click();
        list.setFilter("save <file>");
        QCOMPARE(list.visibleIds(), QStringList{"save"});
        list.setKeyFilter(Qt::Key_Alt);
        QVERIFY(list.visibleIds().isEmpty());
    }

    void vimPrefixIsConsumedAndDisabledHintsTakeNoSpace() {
        VimKeyHint hint("gg");
        hint.setVimEnabled(false);
        QVERIFY(hint.isHidden());
        hint.setKeys("<b>");
        QCOMPARE(hint.textFormat(), Qt::PlainText);
        hint.setVimEnabled(true);
        QVERIFY(!hint.isHidden());
        hint.setKeys({});
        QVERIFY(hint.isHidden());
        VimIndicator indicator;
        QSignalSpy activated(&indicator, &VimIndicator::hintActivated);
        indicator.setPending("g", {{"g", "Go to top"}, {"e", "End"}});
        QTest::keyClick(&indicator, Qt::Key_E);
        QCOMPARE(activated.size(), 1);
        QCOMPARE(activated.first().first().toString(), QStringLiteral("e"));
        QVERIFY(indicator.pending().isEmpty());
        QTest::keyClick(&indicator, Qt::Key_I);
        QCOMPARE(indicator.mode(), VimIndicator::Mode::Insert);
        QTest::keyClick(&indicator, Qt::Key_Escape);
        QCOMPARE(indicator.mode(), VimIndicator::Mode::Normal);
        indicator.setProblem("<b>bad keymap</b>");
        QCOMPARE(indicator.problem(), QStringLiteral("<b>bad keymap</b>"));
    }

    void portSelectionUsesSnapshotIndexesNotHeadingRows() {
        PortList ports;
        ports.setPorts({{8080, "Preview", "::1", "TCP", 55, "<b>preview</b>", true},
                        {3030, "Other app", "127.0.0.1", "TCP", 42},
                        {4040, "Preview", "127.0.0.1", "TCP", 70, "sample", true}});
        QCOMPARE(ports.visibleIndexes(), (QList<int>{1, 2, 0}));
        ports.setScope(PortList::Scope::Checkout);
        ports.setGrouped(true);
        QCOMPARE(ports.visibleIndexes(), (QList<int>{2, 0}));
        ports.setFilter("55 PREVIEW");
        QCOMPARE(ports.visibleIndexes(), QList<int>{0});
        QSignalSpy selection(&ports, &PortList::selectedIndexChanged);
        QTest::keyClick(&ports.filterInput(), Qt::Key_Return);
        QCOMPARE(ports.selectedIndex(), 0);
        const auto* details = ports.findChild<Textarea*>();
        QVERIFY(details);
        QVERIFY(details->toPlainText().contains("[::1]:8080"));
        QVERIFY(details->toPlainText().contains("<b>preview</b>"));
        ports.setScope(PortList::Scope::Other);
        QCOMPARE(ports.selectedIndex(), -1);
        QCOMPARE(selection.size(), 2);
        QVERIFY(ports.visibleIndexes().isEmpty());
        QTest::keyClick(&ports.filterInput(), Qt::Key_Escape);
        QCOMPARE(ports.visibleIndexes(), QList<int>{1});
    }

    void toolGroupsIntersectSearchAndRankNameMatchesFirst() {
        ToolList tools;
        tools.setTools({{"list_issues", "Project issues"}, {"getIssue", "<b>issue details</b>"},
                        {"list_files", "Includes issue metadata"}, {"read_file", "Contents"},
                        {"about", "Version"}, {"custom", "Project issue", "Extras"}});
        QVERIFY(tools.groups().contains("Issue"));
        QVERIFY(tools.groups().contains("File"));
        QVERIFY(tools.groups().contains("Other"));
        QSignalSpy groups(&tools, &ToolList::groupChanged);
        QSignalSpy selected(&tools, &ToolList::selectedNameChanged);
        tools.setFilter("ISSUE");
        QCOMPARE(tools.visibleNames(), (QStringList{"getIssue", "list_issues", "custom", "list_files"}));
        tools.setGroup("Issue");
        QCOMPARE(tools.visibleNames(), (QStringList{"getIssue", "list_issues"}));
        QTest::keyClick(&tools.filterInput(), Qt::Key_Return);
        QCOMPARE(tools.selectedName(), QStringLiteral("getIssue"));
        const auto* details = tools.findChild<Textarea*>();
        QVERIFY(details);
        QCOMPARE(details->toPlainText(), QStringLiteral("<b>issue details</b>"));
        tools.setFilter("project ISSue");
        QCOMPARE(tools.visibleNames(), QStringList{"list_issues"});
        QVERIFY(tools.selectedName().isEmpty());
        QCOMPARE(selected.size(), 2);
        tools.setTools({{"fresh", "new"}});
        QVERIFY(tools.group().isEmpty());
        QCOMPARE(groups.size(), 2);
        QTest::keyClick(&tools.filterInput(), Qt::Key_Escape);
        QCOMPARE(tools.visibleNames(), QStringList{"fresh"});
    }
};

QTEST_MAIN(WerkToolsTest)
#include "werk_tools_test.moc"
