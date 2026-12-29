// SPDX-License-Identifier: MIT
#include <shadcn/werk_editor.hpp>

#include <QSignalSpy>
#include <QTest>
#include <QTextBlock>
#include <QTextList>
#include <QTextTable>

using namespace shadcn;

namespace {

CommentData comment(const QString& id, int number, const QPointF& point, const QString& text) {
    CommentData result;
    result.id = id;
    result.number = number;
    result.anchor.point = point;
    result.messages.append({"draft", text, {}, false});
    return result;
}

Button* buttonNamed(QWidget& root, const QString& name) {
    for (auto* button : root.findChildren<Button*>()) {
        if (button->accessibleName() == name && button->isVisibleTo(&root)) return button;
    }
    return nullptr;
}

} // namespace

class WerkEditorTest : public QObject {
    Q_OBJECT
private slots:
    void richEditingAndSourceSync() {
        DocumentEditor editor;
        QSignalSpy changes(&editor, &DocumentEditor::markdownChanged);
        QSignalSpy saves(&editor, &DocumentEditor::saveRequested);
        const auto text = QStringLiteral("# First\n\nHello world\n\n## Last\n");
        editor.setMarkdown(text);
        QCOMPARE(editor.markdown(), text);
        QCOMPARE(changes.count(), 0);
        auto* prose = editor.prose();
        QVERIFY(!prose->readerMode());
        QCOMPARE(prose->headingLevels(), QList<int>({1, 2}));
        prose->setTextCursor(prose->document()->find("world"));
        QVERIFY(!editor.toolbar()->isHidden());
        editor.toggleMark(FloatingFormattingToolbar::Mark::Bold);
        QVERIFY(prose->currentCharFormat().fontWeight() >= QFont::DemiBold);
        QVERIFY(editor.markdown().contains("**world**"));
        QVERIFY(!changes.isEmpty());
        const auto position = prose->textCursor().position();
        editor.setMarkdown(editor.markdown());
        QCOMPARE(prose->textCursor().position(), position);
        QVERIFY(prose->textCursor().hasSelection());
        editor.setLink("https://example.org/hello");
        QCOMPARE(prose->currentCharFormat().anchorHref(), "https://example.org/hello");
        editor.setLink({});
        QVERIFY(!prose->currentCharFormat().isAnchor());
        QTest::keyClick(prose, Qt::Key_S, Qt::ControlModifier);
        QCOMPARE(saves.count(), 1);
        QCOMPARE(saves.first().first().toString(), editor.markdown());
        editor.setReadOnly(true);
        const auto before = editor.markdown();
        QVERIFY(!editor.runCommand("h3"));
        editor.toggleMark(FloatingFormattingToolbar::Mark::Italic);
        QCOMPARE(editor.markdown(), before);
        QVERIFY(editor.gutter()->isHidden());
    }

    void headingNavigationAndBlockCommands() {
        DocumentEditor editor;
        editor.setMarkdown("# First\n\nBody\n\n## Last");
        auto* prose = editor.prose();
        QCOMPARE(editor.outline()->headings().size(), 2);
        editor.outline()->jumpTo(1);
        QCOMPARE(prose->textCursor().block().text(), "Last");
        QCOMPARE(editor.outline()->activeIndex(), 1);
        QCOMPARE(editor.gutter()->blockNumber(), prose->textCursor().blockNumber());
        QVERIFY(!editor.runCommand("down"));
        QVERIFY(editor.runCommand("up"));
        QCOMPARE(prose->textCursor().block().text(), "Last");
        QCOMPARE(prose->textCursor().blockFormat().headingLevel(), 2);
        QCOMPARE(prose->textCursor().block().next().text(), "Body");
        QVERIFY(editor.runCommand("duplicate"));
        QCOMPARE(editor.outline()->headings().size(), 3);
        QVERIFY(editor.runCommand("delete"));
        QCOMPARE(editor.outline()->headings().size(), 2);
        QVERIFY(editor.goToBlock(0));
        editor.setHeadingLevel(4);
        QCOMPARE(prose->headingLevels().first(), 4);
        editor.setHeadingLevel(0);
        QCOMPARE(prose->headingLevels(), QList<int>({2}));
        QVERIFY(!editor.goToBlock(-1));
        QVERIFY(!editor.goToBlock(999));
        QVERIFY(!editor.runCommand("not-a-command"));
    }

    void slashCommandsAndUndo() {
        DocumentEditor editor;
        auto* prose = editor.prose();
        auto* menu = editor.slashMenu();
        QTest::keyClicks(prose, "/h2");
        QCOMPARE(menu->query(), "h2");
        QCOMPARE(menu->currentCommand(), "h2");
        QVERIFY(!menu->isHidden());
        QTest::keyClick(prose, Qt::Key_Return);
        QVERIFY(menu->isHidden());
        QCOMPARE(prose->toPlainText(), "");
        QCOMPARE(prose->textCursor().blockFormat().headingLevel(), 2);
        QTest::keyClicks(prose, "Section");
        QTest::keyClick(prose, Qt::Key_Return);
        QCOMPARE(prose->textCursor().blockFormat().headingLevel(), 0);
        QCOMPARE(prose->headings(), QStringList{"Section"});
        QTest::keyClicks(prose, "text /todo");
        QTest::keyClick(prose, Qt::Key_Return);
        QCOMPARE(prose->textCursor().block().text(), "text ");
        QVERIFY(prose->textCursor().currentList());
        QCOMPARE(prose->textCursor().blockFormat().marker(), QTextBlockFormat::MarkerType::Unchecked);
        prose->undo();
        QCOMPARE(prose->textCursor().block().text(), "text /todo");
        QTest::keyClick(prose, Qt::Key_Escape);
        QVERIFY(menu->isHidden());
        QVERIFY(editor.runCommand("add"));
        QVERIFY(!menu->isHidden());
        QTest::keyClick(prose, Qt::Key_Down);
        QCOMPARE(menu->currentCommand(), "h1");
        QTest::keyClick(prose, Qt::Key_Up);
        QCOMPARE(menu->currentCommand(), "paragraph");
        QTest::keyClick(prose, Qt::Key_Escape);
        QVERIFY(editor.runCommand("table"));
        auto* table = prose->textCursor().currentTable();
        QVERIFY(table);
        QCOMPARE(table->columns(), 3);
        QCOMPARE(table->rows(), 3);
    }

    void slashBoundariesAndResources() {
        DocumentEditor editor;
        auto* prose = editor.prose();
        QTest::keyClicks(prose, "https://example.org/path");
        QVERIFY(editor.slashMenu()->isHidden());
        QVERIFY(editor.runCommand("code"));
        QTest::keyClicks(prose, " /h1");
        QVERIFY(editor.slashMenu()->isHidden());
        editor.setMarkdown("<b>literal</b>");
        QVERIFY(prose->toPlainText().contains("<b>"));
        QSignalSpy requested(&editor, &DocumentEditor::imageRequested);
        QVERIFY(editor.runCommand("image"));
        QCOMPARE(requested.count(), 1);
        QImage pixels(24, 12, QImage::Format_RGB32);
        pixels.fill(Qt::green);
        editor.insertImage("test.png", "Diagram", pixels);
        QCOMPARE(prose->document()->resource(QTextDocument::ImageResource, QUrl("test.png")).value<QImage>(), pixels);
        QVERIFY(editor.markdown().contains("test.png"));
        MarkdownImage preview;
        QSignalSpy requests(&preview, &MarkdownImage::imageRequested);
        QSignalSpy opens(&preview, &MarkdownImage::openRequested);
        preview.setSource("test.png", "Diagram");
        QCOMPARE(preview.state(), MarkdownImage::State::Pending);
        preview.setError("missing");
        preview.click();
        QCOMPARE(requests.count(), 2);
        preview.setImage(pixels);
        preview.click();
        QCOMPARE(opens.first().first().toString(), "test.png");
        MentionChip chip;
        chip.setMention(MentionChip::Kind::Folder, "docs/a (b)/", "notes");
        QCOMPARE(chip.mentionText(), "[@notes](docs/a%20%28b%29/)");
        editor.insertMention(chip);
        QVERIFY(prose->toPlainText().contains("@notes"));
    }

    void composerKeyboardAndPlainQuote() {
        CommentEditor editor;
        CommentAnchor anchor;
        anchor.quote = "<img src='a'>";
        anchor.code = true;
        editor.setQuote(anchor);
        auto* excerpt = editor.findChild<QuoteExcerpt*>();
        QCOMPARE(excerpt->quote(), anchor.quote);
        QCOMPARE(excerpt->findChild<QLabel*>()->textFormat(), Qt::PlainText);
        QSignalSpy submitted(&editor, &CommentEditor::submitted);
        QSignalSpy cancelled(&editor, &CommentEditor::cancelled);
        editor.setText("   ");
        QVERIFY(!editor.submit());
        editor.setText("  first");
        QTest::keyClick(editor.input(), Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClicks(editor.input(), "second   ");
        QCOMPARE(submitted.count(), 0);
        QTest::keyClick(editor.input(), Qt::Key_Return);
        QCOMPARE(submitted.first().at(0).toString(), "first\nsecond");
        QCOMPARE(submitted.first().at(1).toBool(), false);
        QVERIFY(editor.text().isEmpty());
        editor.setText("discard");
        QTest::keyClick(editor.input(), Qt::Key_Escape);
        QCOMPARE(cancelled.count(), 1);
        QVERIFY(editor.text().isEmpty());
    }

    void pinsDraftsAndReplies() {
        CommentLayer layer;
        layer.resize(600, 350);
        layer.setCommenting(true);
        CommentTray tray(layer);
        QSignalSpy added(&layer, &CommentLayer::commentAdded);
        QSignalSpy sent(&layer, &CommentLayer::sendRequested);
        QSignalSpy resolved(&layer, &CommentLayer::resolvedChanged);
        QTest::mouseClick(&layer, Qt::LeftButton, {}, QPoint(150, 175));
        QVERIFY(layer.drafting());
        layer.composer()->setText("  Check date  ");
        QVERIFY(layer.composer()->submit());
        QVERIFY(!layer.drafting());
        QCOMPARE(added.count(), 1);
        const auto id = added.first().first().toString();
        QCOMPARE(layer.threads().first().anchor.point, QPointF(.25, .5));
        QCOMPARE(tray.count(), 1);
        QVERIFY(layer.pin(id));
        QCOMPARE(layer.pin(id)->x(), 150);
        layer.pin(id)->click();
        QCOMPARE(layer.activeId(), id);
        auto* thread = layer.threadView();
        const auto first = thread->thread().messages.first().id;
        QVERIFY(thread->editMessage(first));
        QCOMPARE(thread->editor()->text(), "Check date");
        thread->editor()->setText("Check time zone");
        QVERIFY(thread->editor()->submit());
        QCOMPARE(layer.threads().first().messages.first().text, "Check time zone");
        thread->editor()->setText("Please reply");
        QVERIFY(thread->editor()->submit(true));
        QVERIFY(layer.activeId().isEmpty());
        QCOMPARE(layer.threads().first().messages.size(), 2);
        QCOMPARE(sent.count(), 1);
        QCOMPARE(tray.count(), 0);
        QVERIFY(!layer.editMessage(id, first, "overwrite"));
        QVERIFY(!layer.removeThread(id));
        QVERIFY(layer.setResolved(id, true));
        QVERIFY(layer.pin(id)->isHidden());
        layer.setShowResolved(true);
        QVERIFY(!layer.pin(id)->isHidden());
        QVERIFY(layer.reveal(id));
        auto* reopen = buttonNamed(*thread, "Reopen");
        QVERIFY(reopen);
        reopen->click();
        QCOMPARE(resolved.count(), 2);
        QVERIFY(!layer.threads().first().resolved);
    }

    void positionalQuotesTrackDocumentEdits() {
        DocumentEditor editor;
        editor.setMarkdown("Find this phrase here.");
        auto* layer = editor.comments();
        auto* prose = editor.prose();
        QVERIFY(!layer->quoteSelection());
        prose->setTextCursor(prose->document()->find("this phrase"));
        QVERIFY(layer->quoteSelection());
        layer->composer()->setText("Use a shorter phrase");
        QVERIFY(layer->composer()->submit());
        const auto before = layer->threads().first();
        QCOMPARE(before.anchor.quote, "this phrase");
        QCOMPARE(before.anchor.start, 5);
        QCOMPARE(prose->extraSelections().size(), 1);
        QTextCursor start(prose->document());
        start.insertText("Now ");
        QCOMPARE(layer->threads().first().anchor.start, before.anchor.start + 4);
        QCOMPARE(prose->extraSelections().first().cursor.selectedText(), "this phrase");
        QVERIFY(layer->reveal(before.id));
        QCOMPARE(prose->textCursor().position(), before.anchor.start + 4);
        QVERIFY(layer->removeThread(before.id));
        QVERIFY(!layer->pin(before.id));
        QVERIFY(layer->activeId().isEmpty());
        QVERIFY(prose->extraSelections().isEmpty());
    }

    void trayActionsAndCollision() {
        CommentLayer layer;
        layer.resize(480, 300);
        auto a = comment("a", 1, {.5, .5}, "Draft one");
        auto b = comment("b", 2, {.5, .5}, "Draft two");
        b.messages.prepend({"from-other", "Already sent", "Sam", true});
        layer.setThreads({a, b});
        QVERIFY(!layer.pin("a")->geometry().intersects(layer.pin("b")->geometry()));
        CommentTray tray(layer);
        QCOMPARE(tray.count(), 2);
        tray.setExpanded(false);
        QVERIFY(layer.removeMessage("a", "draft"));
        QVERIFY(!layer.pin("a"));
        QCOMPARE(tray.count(), 1);
        QVERIFY(!tray.isExpanded());
        QVERIFY(!layer.removeMessage("b", "from-other"));
        QSignalSpy sent(&layer, &CommentLayer::sendRequested);
        layer.sendDrafts();
        QCOMPARE(sent.count(), 1);
        QCOMPARE(sent.first().first().toStringList(), QStringList{"b"});
        QCOMPARE(tray.count(), 0);
        layer.sendDrafts();
        QCOMPARE(sent.count(), 1);
    }

    void reviewFiltersAndDecisions() {
        ReviewThread review;
        review.setThreads({{"a", "src/file.cpp", 8, {{"Ana", "<b>literal</b>", "now", {}}}, false, {}},
                           {"b", "other.cpp", 3, {}, true, {}}});
        QSignalSpy changed(&review, &ReviewThread::resolvedChanged);
        QCOMPARE(review.count(ReviewThread::Filter::Open), 1);
        auto* resolve = buttonNamed(review, "Resolve");
        QVERIFY(resolve);
        resolve->click();
        QCOMPARE(review.count(ReviewThread::Filter::Resolved), 2);
        QCOMPARE(changed.count(), 1);
        review.setFilter(ReviewThread::Filter::All);
        QVERIFY(review.setResolved("b", false));
        QVERIFY(!review.setResolved("b", false));
        QCOMPARE(review.count(ReviewThread::Filter::Open), 1);
        FindingNotes notes;
        using Decision = FindingNotes::Decision;
        notes.setPath("src/file.cpp");
        notes.setFindings({{"a", notes.path(), 7, 8, "First", "Note", "Low", Decision::Pending, "change"},
                           {"b", "other.cpp", 1, 2, "Other", {}, {}, Decision::Pending, {}},
                           {"c", notes.path(), 3, 4, "Earlier", {}, {}, Decision::Pending, {}}});
        QSignalSpy decisions(&notes, &FindingNotes::decisionChanged);
        QCOMPARE(notes.notes().size(), 2);
        QCOMPARE(notes.notes().first().id, "c");
        QVERIFY(notes.decide("a", Decision::Added));
        QCOMPARE(notes.notes().last().decision, Decision::Added);
        auto* undo = buttonNamed(notes, "Undo");
        QVERIFY(undo);
        undo->click();
        QCOMPARE(notes.notes().last().decision, Decision::Pending);
        QVERIFY(notes.decide("a", Decision::Dismissed));
        QCOMPARE(decisions.count(), 3);
        notes.setPath("other.cpp");
        QCOMPARE(notes.notes().size(), 1);
        QCOMPARE(notes.notes().first().id, "b");
    }
};

QTEST_MAIN(WerkEditorTest)
#include "werk_editor_test.moc"
