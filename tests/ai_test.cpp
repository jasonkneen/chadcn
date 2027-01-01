// SPDX-License-Identifier: MIT
#include <QTextBlock>
#include <QVBoxLayout>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTest>
#include <shadcn/ai.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/feedback.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/rows.hpp>

#include <functional>
#include <memory>

using namespace shadcn;

namespace {
// AssistantMessage now renders each markdown paragraph/list/table as its own
// RichText QLabel (so streaming only re-renders the still-growing one); tests
// that want to check the whole reply's prose concatenate every such label's
// HTML, in document order.
QString assistantMessageProseHtml(const QObject& msg) {
    QString html;
    for (auto* label : msg.findChildren<QLabel*>()) {
        if (label->textFormat() == Qt::RichText) html += label->text();
    }
    return html;
}
} // namespace

class AiTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void shimmerLabelRespectsReducedMotion() {
        ShimmerLabel label(QStringLiteral("Thinking..."));
        QCOMPARE(label.text(), QStringLiteral("Thinking..."));
        QVERIFY(label.isShimmering());
        label.setDuration(1000);
        QCOMPARE(label.duration(), 1000);
        label.setPlayOnce(true);
        QVERIFY(label.playOnce());
        label.setReversed(true);
        QVERIFY(label.isReversed());
        label.resize(200, 24);
        label.show();
        QTest::qWait(10);
        QVERIFY(!label.grab().isNull());
    }

    void fileTreeRebuildHidesStaleRows() {
        // Regression: FileTree::rebuild() used to take rows out of the layout and
        // schedule them with deleteLater() without hiding them first, so between
        // successive addFile() calls (each rebuilding synchronously) the previous
        // rebuild's row widgets stayed visible at their old position until the
        // event loop ran, producing overlapping/garbled rows on screen.
        FileTree tree;
        tree.addFile(QStringLiteral("include/shadcn/ai.hpp"), FileChangeStatus::Added);
        const auto firstRowWidgets = tree.findChildren<QPushButton*>();
        QVERIFY(!firstRowWidgets.isEmpty());
        for (auto* w : firstRowWidgets) QVERIFY(!w->isHidden());

        tree.addFile(QStringLiteral("include/shadcn/shadcn.hpp"), FileChangeStatus::Modified);

        // The first rebuild's row widgets must be hidden immediately, even before
        // the event loop processes their deferred deletion.
        for (auto* w : firstRowWidgets) QVERIFY(w->isHidden());
    }

    void stackTraceRebuildHidesStaleRows() {
        // Regression: StackTrace::rebuildFrames() used to take rows out of the
        // Trace content layout and schedule them with deleteLater() without
        // hiding them first, so between successive addFrame() calls (each
        // rebuilding synchronously) the previous rebuild's row widgets stayed
        // visible at their old position, producing overlapping/garbled frames.
        StackTrace st;
        st.setError(QStringLiteral("TypeError"), QStringLiteral("boom"));
        st.addFrame({QStringLiteral("renderButton"), QStringLiteral("button.tsx"), 42, 11, false});

        auto findLabel = [&](const QString& text) -> QWidget* {
            for (auto* label : st.findChildren<TraceTitle*>()) {
                if (label->text().contains(text)) return label;
            }
            return nullptr;
        };
        auto* firstFrameLabel = findLabel(QStringLiteral("renderButton"));
        QVERIFY(firstFrameLabel != nullptr);
        // Walk up to the row QPushButton added to the Trace content layout
        // (TraceTitle -> TraceLine -> row button) -- that's the widget
        // rebuildFrames() takes out of the layout and hides/deletes.
        auto* firstRow = firstFrameLabel->parentWidget()->parentWidget();
        QVERIFY(firstRow != nullptr);
        QVERIFY(!firstRow->isHidden());

        st.addFrame({QStringLiteral("Toolbar"), QStringLiteral("toolbar.tsx"), 18, 5, false});

        // The first rebuild's row widget must be hidden immediately, even
        // before the event loop processes its deferred deletion.
        QVERIFY(firstRow->isHidden());
    }

    void codeBlockAndCopyButton() {
        CodeBlock block;
        block.setTitle(QStringLiteral("main.cpp"));
        block.setLineNumbersVisible(true);
        block.setStartLine(10);
        block.setLines({
            {QStringLiteral("int a = 1;"), CodeBlockLineVariant::Removed},
            {QStringLiteral("int a = 2;"), CodeBlockLineVariant::Added},
            {QStringLiteral("return a;"), CodeBlockLineVariant::Highlighted},
        }, QStringLiteral("cpp"));
        QCOMPARE(block.title(), QStringLiteral("main.cpp"));
        QCOMPARE(block.language(), QStringLiteral("cpp"));
        QVERIFY(block.content().hasDiffMarkers());
        QVERIFY(block.content().gutterWidth() > 0);
        QVERIFY(block.code().contains(QStringLiteral("int a = 2;")));

        block.setVariant(CodeBlockVariant::Destructive);
        QCOMPARE(block.variant(), CodeBlockVariant::Destructive);

        QSignalSpy spy(&block.copyButton(), &CodeBlockCopyButton::copiedChanged);
        QTest::mouseClick(&block.copyButton(), Qt::LeftButton);
        QVERIFY(block.copyButton().isCopied());
        QCOMPARE(spy.count(), 1);
        QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("int a = 2;")));

        // Regression: a single short line with no height cap must never show a
        // vertical scrollbar (this used to appear even for content that fully
        // fit, pushing the copy button visibly off-centre -- e.g. Confirmation's
        // one-line command preview).
        CodeBlock oneLiner;
        oneLiner.resize(400, 200);
        oneLiner.show();
        QVERIFY(QTest::qWaitForWindowExposed(&oneLiner));
        oneLiner.setCode(QStringLiteral("Write hi.cpp"), QStringLiteral("bash"));
        QCOMPARE(oneLiner.content().verticalScrollBar()->maximum(), 0);

        // A capped height with content that overflows it must still scroll.
        CodeBlock capped;
        capped.resize(300, 200);
        capped.setMaxContentHeight(40);
        capped.show();
        QVERIFY(QTest::qWaitForWindowExposed(&capped));
        QStringList manyLines;
        for (int i = 0; i < 20; ++i) manyLines << QStringLiteral("line %1").arg(i);
        capped.setCode(manyLines.join(QLatin1Char('\n')));
        QVERIFY(capped.content().verticalScrollBar()->maximum() > 0);
    }

    // Regression: AssistantMessage's markdown renderer used to leave headings,
    // lists, tables and links as raw text, and its fenced code blocks were not
    // monospace, and links to a non-http(s) target (e.g. a local file path)
    // still showed up as raw, clickable, or unclickable-but-still-styled text.
    // Qt's own GitHub-flavoured markdown importer now does the structural
    // work; AssistantMessage post-processes headings, links and inline code.
    void assistantMessageRendersMarkdownProse() {
        AssistantMessage msg;
        msg.setMarkdown(QStringLiteral(
            "# Title\n\n"
            "## Summary\n\n"
            "Added **bold** text and a [docs link](https://example.com/docs).\n\n"
            "- first item\n"
            "  - nested item\n"
            "- [x] done task\n"
            "- [ ] open task\n\n"
            "1. step one\n"
            "2. step two\n\n"
            "> a quote\n\n"
            "---\n\n"
            "| A | B |\n"
            "| --- | --- |\n"
            "| 1 | 2 |\n\n"
            "See [primes.cpp](/path/primes.cpp) for the source.\n\n"
            "Unsafe: [bad](javascript:alert(1)) and ![alt](https://example.com/x.png)"));

        const QString html = assistantMessageProseHtml(msg);

        // Headings are demi-bold (weight 600), inline **bold** text is a full
        // bold (weight 700) -- distinct so the heading doesn't look as heavy
        // as emphasis within the body text.
        QVERIFY(html.contains(QStringLiteral("font-weight:600;\">Summary")));
        QVERIFY(html.contains(QStringLiteral("font-weight:700;\">bold</span>")));
        QVERIFY(html.contains(QStringLiteral("<a href=\"https://example.com/docs\"")));
        QVERIFY(html.contains(QStringLiteral("<ul")));
        QVERIFY(html.contains(QStringLiteral("<ol")));
        QVERIFY(html.contains(QStringLiteral("first item")));
        QVERIFY(html.contains(QStringLiteral("nested item"))); // nested list survives
        QVERIFY(html.contains(QStringLiteral("li.checked")) || html.contains(QStringLiteral("done task")));
        QVERIFY(html.contains(QStringLiteral("step one")) && html.contains(QStringLiteral("step two")));
        QVERIFY(html.contains(QStringLiteral("a quote")));
        QVERIFY(html.contains(QStringLiteral("<hr")));
        QVERIFY(html.contains(QStringLiteral("<table")));
        QVERIFY(html.contains(QStringLiteral(">A<")));

        // Upstream renders replies with Streamdown, whose first heading is text-3xl.
        static const QRegularExpression titleSize(QStringLiteral("font-size:(\\d+)px;[^>]*>Title"));
        QCOMPARE(titleSize.match(html).captured(1), QStringLiteral("30"));
        // And must not also still be wrapped in a semantic <h1> (Qt's own
        // generic-HTML importer applies an *additional* size multiplier when
        // it re-parses an <h1>/<h2> tag, which would silently double the
        // scale on top of the explicit font-size above); the heading must
        // round-trip as a plain paragraph once rendered.
        QVERIFY(!html.contains(QStringLiteral("<h1")));
        QVERIFY(!html.contains(QStringLiteral("<h2")));

        // A local file-path link must show only its label -- no href and no
        // leftover underline -- rather than staying a raw, or an
        // unclickable-but-still-styled-as-a-link, link.
        QVERIFY(!html.contains(QStringLiteral("href=\"/path/primes.cpp\"")));
        QVERIFY(html.contains(QStringLiteral("primes.cpp")));
        static const QRegularExpression primesSpan(
            QStringLiteral("<span[^>]*>(?:(?!</span>).)*primes\\.cpp(?:(?!</span>).)*</span>"),
            QRegularExpression::DotMatchesEverythingOption);
        const auto primesMatch = primesSpan.match(html);
        QVERIFY(primesMatch.hasMatch());
        QVERIFY(!primesMatch.captured(0).contains(QStringLiteral("text-decoration: underline")));

        // A non-http(s) scheme must never become a clickable <a> either.
        QVERIFY(!html.contains(QStringLiteral("href=\"javascript:")));
        // Images must never become an <img> tag (no network load).
        QVERIFY(!html.contains(QStringLiteral("<img")));
        QVERIFY(html.contains(QStringLiteral("[image:")));
    }

    // Regression: fenced code used to render as an unhighlighted grey <pre>
    // strip inside the same prose QLabel. It must become a real CodeBlock
    // child widget instead, with the language set and a resolved (non-generic)
    // monospace font.
    void assistantMessageRendersFencedCodeAsCodeBlock() {
        AssistantMessage msg;
        msg.setMarkdown(QStringLiteral("Before.\n\n```cpp\nint x = 1;\n```\n\nAfter."));

        CodeBlock* block = msg.findChild<CodeBlock*>();
        QVERIFY(block != nullptr);
        QCOMPARE(block->code(), QStringLiteral("int x = 1;"));
        QCOMPARE(block->language(), QStringLiteral("cpp"));

        // The code widget's own font must be a real, resolved monospace font,
        // not the unresolved generic family name.
        bool foundMonospaceContent = false;
        for (auto* edit : block->findChildren<QPlainTextEdit*>()) {
            if (edit->toPlainText().contains(QStringLiteral("int x = 1"))) {
                QVERIFY(edit->font().family().compare(QStringLiteral("monospace"), Qt::CaseInsensitive) != 0);
                foundMonospaceContent = true;
            }
        }
        QVERIFY(foundMonospaceContent);

        // Prose before and after the fence must still render as separate
        // QLabel segments, in order, around the CodeBlock in the layout.
        int proseCount = 0;
        for (auto* label : msg.findChildren<QLabel*>()) {
            if (label->textFormat() == Qt::RichText) ++proseCount;
        }
        QCOMPARE(proseCount, 2);
    }

    // Regression: raw HTML embedded in a reply (e.g. a pasted <script> or a
    // stray onclick-bearing tag) used to only be handled by a hand-rolled
    // regex pass; it must always render as literal escaped text, never be
    // interpreted.
    void assistantMessageEscapesRawHtml() {
        AssistantMessage msg;
        msg.setMarkdown(QStringLiteral("<script>alert(1)</script> and <b onclick=\"x()\">hi</b>"));
        QLabel* body = nullptr;
        for (auto* label : msg.findChildren<QLabel*>()) {
            if (label->textFormat() == Qt::RichText) body = label;
        }
        QVERIFY(body != nullptr);
        const QString html = body->text();
        QVERIFY(html.contains(QStringLiteral("&lt;script&gt;")));
        // The whole <b onclick="..."> tag must show as literal escaped text,
        // never as a real tag/attribute Qt's rich-text engine would parse.
        QVERIFY(html.contains(QStringLiteral("&lt;b onclick=&quot;x()&quot;&gt;")));
        QVERIFY(!html.contains(QStringLiteral("<b onclick=")));
    }

    // Regression: appendText() used to call setMarkdown(rawText_ + chunk),
    // fully re-rendering (and so fully rebuilding/flickering) the entire
    // reply on every streamed chunk. A finished segment's widget must now be
    // left untouched once later chunks move on to a new segment, and the
    // final rendered result for a reply streamed in arbitrary chunk sizes
    // must match one-shot setMarkdown() on the same full text.
    void transcriptTypographyKeepsBodyScaleAcrossListsAndHeadings() {
        AssistantMessage msg;
        msg.setProperty("shadcnTranscriptTypography", true);
        auto font = msg.font();
        font.setPixelSize(14);
        msg.setFont(font);
        const auto source = QStringLiteral("# Primary\n\n## Secondary\n\n### Tertiary\n\nParagraph\n\n- **Entry** with `sample.cpp`");
        for (const auto c : source) msg.appendText(QString(c));
        auto pixels = [&](const QString& word) {
            for (auto* label : msg.findChildren<QLabel*>()) {
                if (label->textFormat() != Qt::RichText) continue;
                QTextDocument doc;
                doc.setDefaultFont(label->font());
                doc.setHtml(label->text());
                const auto found = doc.find(word);
                if (!found.isNull()) return found.charFormat().font().resolve(doc.defaultFont()).pixelSize();
            }
            return -1;
        };
        QCOMPARE(pixels("Primary"), 18);
        QCOMPARE(pixels("Secondary"), 16);
        QCOMPARE(pixels("Tertiary"), 15);
        QCOMPARE(pixels("Paragraph"), 14);
        QCOMPARE(pixels("Entry"), 14);
        QCOMPARE(pixels("sample.cpp"), 14);
        AssistantMessage complete;
        complete.setProperty("shadcnTranscriptTypography", true);
        complete.setFont(font);
        complete.setMarkdown(source);
        QCOMPARE(assistantMessageProseHtml(msg), assistantMessageProseHtml(complete));
        msg.setProperty("shadcnInlineCodePixels", 12);
        msg.setProperty("shadcnLineHeightPercent", 130);
        msg.refreshTypography();
        QCOMPARE(pixels("sample.cpp"), 12);
        QCOMPARE(pixels("Entry"), 14);
        QTextDocument formatted;
        formatted.setHtml(assistantMessageProseHtml(msg));
        QCOMPARE(formatted.find("Paragraph").blockFormat().lineHeight(), 130.0);
        QCOMPARE(formatted.find("Entry").blockFormat().lineHeight(), 130.0);
    }

    void transcriptKeepsCompletedListsBetweenStreamingUpdates() {
        QScrollArea area;
        area.setWidgetResizable(true);
        area.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        auto* page = new QWidget;
        page->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
        auto* rows = new QVBoxLayout(page);
        auto* turn = new QWidget;
        auto* content = new QVBoxLayout(turn);
        auto* msg = new AssistantMessage;
        msg->setProperty("shadcnTranscriptTypography", true);
        msg->setActionsVisible(false);
        msg->setMarkdown("# Title\n\n- One\n- Two\n- Three\n- Four\n- Five\n\n## Stable\n\n- First");
        content->addWidget(msg);
        rows->addWidget(turn, 0, Qt::AlignTop);
        rows->addStretch();
        area.setWidget(page);
        area.resize(380, 172);
        area.show();
        QCoreApplication::processEvents();
        auto find = [&](const QString& word) -> QLabel* {
            for (auto* label : msg->findChildren<QLabel*>())
                if (label->textFormat() == Qt::RichText && label->text().contains(word)) return label;
            return nullptr;
        };
        auto* heading = find("Stable");
        auto* list = find("Five");
        QVERIFY(heading && list);
        const int top = heading->mapTo(msg, QPoint()).y();
        const int firstHeight = list->heightForWidth(list->width());
        const int initialRange = area.verticalScrollBar()->maximum();
        for (int i = 0; i < 8; ++i) {
            msg->appendText(QStringLiteral("\n- **Item %1** · additional text that wraps onto another line").arg(i));
            // Check before Qt drains the next set of posted LayoutRequests.
            // Waiting for the settled state alone hid a one-frame clip.
            QCOMPARE(heading->mapTo(msg, QPoint()).y(), top);
            QCOMPARE(list->height(), firstHeight);
            auto* tail = find("additional text");
            QVERIFY(tail);
            QVERIFY(tail->height() >= tail->heightForWidth(tail->width()));
            QVERIFY(tail->mapTo(msg, QPoint()).y() + tail->height() <= msg->height());
            QCoreApplication::processEvents();
            QCOMPARE(heading->mapTo(msg, QPoint()).y(), top);
        }
        QVERIFY(area.verticalScrollBar()->maximum() > initialRange);
    }

    void assistantMessageStreamingMatchesOneShotAndReusesFinishedWidgets() {
        auto codeBlocksOf = [](const QObject& msg) {
            QList<QPair<QString, QString>> out;
            for (auto* block : msg.findChildren<CodeBlock*>()) out << qMakePair(block->code(), block->language());
            return out;
        };

        const QString full = QStringLiteral(
            "# Title\n\nFirst paragraph.\n\n```py\nprint(1)\n```\n\nSecond paragraph with **bold**.");

        AssistantMessage oneShot;
        oneShot.setMarkdown(full);
        const QString oneShotHtml = assistantMessageProseHtml(oneShot);
        const auto oneShotCode = codeBlocksOf(oneShot);

        for (int chunkSize : {1, 3, 7}) {
            AssistantMessage streamed;
            for (qsizetype i = 0; i < full.size(); i += chunkSize) streamed.appendText(full.mid(i, chunkSize));
            QCOMPARE(assistantMessageProseHtml(streamed), oneShotHtml);
            QCOMPARE(codeBlocksOf(streamed), oneShotCode);
        }

        // A reply with NO fences at all (the common case) must still only
        // re-render its still-growing last paragraph, not the whole reply,
        // on each streamed chunk -- segmentMarkdown() also splits prose at
        // blank lines for exactly this reason.
        const QString noFence = QStringLiteral("First paragraph.\n\nSecond paragraph.\n\nThird paragraph.");
        AssistantMessage noFenceOneShot;
        noFenceOneShot.setMarkdown(noFence);
        const QString noFenceOneShotHtml = assistantMessageProseHtml(noFenceOneShot);
        for (int chunkSize : {1, 3, 7}) {
            AssistantMessage streamed;
            for (qsizetype i = 0; i < noFence.size(); i += chunkSize) streamed.appendText(noFence.mid(i, chunkSize));
            QCOMPARE(assistantMessageProseHtml(streamed), noFenceOneShotHtml);
        }

        // The first paragraph's QLabel must be the SAME widget once it (and
        // the fenced code block after it) have sealed and later chunks only
        // grow the final paragraph -- i.e. neither is ever torn down and
        // rebuilt once finished.
        AssistantMessage incremental;
        incremental.appendText(QStringLiteral("# Title\n\nFirst paragraph.\n\n"));
        QLabel* firstLabelBefore = nullptr;
        for (auto* label : incremental.findChildren<QLabel*>()) {
            if (label->textFormat() == Qt::RichText) {
                firstLabelBefore = label;
                break;
            }
        }
        QVERIFY(firstLabelBefore != nullptr);
        incremental.appendText(QStringLiteral("```py\nprint(1)\n```\n\nSecond paragraph."));
        CodeBlock* codeBefore = incremental.findChild<CodeBlock*>();
        QVERIFY(codeBefore != nullptr);
        incremental.appendText(QStringLiteral(" More text."));
        QLabel* firstLabelAfter = nullptr;
        for (auto* label : incremental.findChildren<QLabel*>()) {
            if (label->textFormat() == Qt::RichText) {
                firstLabelAfter = label;
                break;
            }
        }
        QCOMPARE(firstLabelAfter, firstLabelBefore);
        QCOMPARE(incremental.findChild<CodeBlock*>(), codeBefore);
    }

    // Regression: a strict opening-fence pattern rejected any info string
    // beyond a single simple word, so e.g. "```c#" or a fence with a trailing
    // title attribute was left as plain prose -- and the real closing ``` was
    // then wrongly read as a NEW opener, inverting code/prose for the rest of
    // the reply.
    void assistantMessageToleratesFenceInfoStrings() {
        AssistantMessage msg;
        msg.setMarkdown(QStringLiteral("```c#\nvar x = 1;\n```\n\nAfter."));
        CodeBlock* block = msg.findChild<CodeBlock*>();
        QVERIFY(block != nullptr);
        QCOMPARE(block->code(), QStringLiteral("var x = 1;"));
        QCOMPARE(block->language(), QStringLiteral("c#"));
        QVERIFY(assistantMessageProseHtml(msg).contains(QStringLiteral("After.")));

        AssistantMessage withTitle;
        withTitle.setMarkdown(QStringLiteral("```ts title=\"x.ts\"\nconst x = 1;\n```\n\nAfter."));
        CodeBlock* titled = withTitle.findChild<CodeBlock*>();
        QVERIFY(titled != nullptr);
        QCOMPARE(titled->code(), QStringLiteral("const x = 1;"));
        QCOMPARE(titled->language(), QStringLiteral("ts"));
        QVERIFY(assistantMessageProseHtml(withTitle).contains(QStringLiteral("After.")));
    }

    // An unterminated trailing fence (still streaming, no closing ```) must be
    // tolerated the same way Qt's own markdown importer tolerates it: the
    // open code so far still renders in a CodeBlock rather than being
    // swallowed into prose or dropped.
    void assistantMessageToleratesUnclosedFence() {
        AssistantMessage msg;
        msg.setMarkdown(QStringLiteral("Before.\n\n```cpp\nint x = 1;"));
        CodeBlock* block = msg.findChild<CodeBlock*>();
        QVERIFY(block != nullptr);
        QCOMPARE(block->code(), QStringLiteral("int x = 1;"));
    }

    // A link whose target is http(s) must still be clickable and must emit
    // AssistantMessage::linkActivated(); only this scheme may ever reach it.
    void assistantMessageOnlyHttpLinksActivate() {
        // handleLinkActivated() also calls QDesktopServices::openUrl(); under
        // a real (non-offscreen) platform that would launch an actual
        // browser, so intercept it for the life of this test.
        QStringList opened;
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "recordOpenedUrl");
        openedUrls_ = &opened;

        AssistantMessage msg;
        msg.setMarkdown(QStringLiteral("[docs](https://example.com/docs)"));
        QSignalSpy spy(&msg, &AssistantMessage::linkActivated);
        QLabel* body = nullptr;
        for (auto* label : msg.findChildren<QLabel*>()) {
            if (label->textFormat() == Qt::RichText) body = label;
        }
        QVERIFY(body != nullptr);
        emit body->linkActivated(QStringLiteral("https://example.com/docs"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(opened, QStringList{QStringLiteral("https://example.com/docs")});

        // A file path or a javascript: link must never reach openUrl() at
        // all -- renderProseMarkdown() never lets them stay clickable.
        opened.clear();
        emit body->linkActivated(QStringLiteral("/path/primes.cpp"));
        emit body->linkActivated(QStringLiteral("javascript:alert(1)"));
        QCOMPARE(opened, QStringList{});

        QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        openedUrls_ = nullptr;
    }

    void realInputDrivesCollapsibleAndDecisions() {
        // Exercise real behaviour (not just getters) under full motion: clicking
        // a TraceCollapsible trigger must actually expand/collapse its content
        // widget, and Confirmation/Checkpoint must react to real mouse clicks
        // on their buttons, not only to setState()/API calls.
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Full);

        ChainOfThought cot;
        cot.addStep(QStringLiteral("Searching"), TraceStatus::Running);
        cot.resize(300, 200);
        cot.show();
        QVERIFY(QTest::qWaitForWindowExposed(&cot));
        QVERIFY(!cot.isOpen());
        QVERIFY(!cot.collapsibleContent().isOpen());

        QTest::mouseClick(&cot.trigger(), Qt::LeftButton);
        QTRY_VERIFY(cot.isOpen());
        QTRY_VERIFY(cot.collapsibleContent().isOpen());
        QTRY_VERIFY(cot.collapsibleContent().height() > 0);

        QTest::mouseClick(&cot.trigger(), Qt::LeftButton);
        QTRY_VERIFY(!cot.isOpen());
        QTRY_COMPARE(cot.collapsibleContent().height(), 0);

        Confirmation confirmation;
        confirmation.setTitle(QStringLiteral("Run build script?"));
        confirmation.resize(400, 160);
        confirmation.show();
        QVERIFY(QTest::qWaitForWindowExposed(&confirmation));
        auto* approveBtn = confirmation.findChild<QPushButton*>(QStringLiteral("confirmationApprove"));
        auto* denyBtn = confirmation.findChild<QPushButton*>(QStringLiteral("confirmationDeny"));
        if (!approveBtn || !denyBtn) {
            for (auto* btn : confirmation.findChildren<QPushButton*>()) {
                if (btn->text().contains(QStringLiteral("Approve"), Qt::CaseInsensitive)) approveBtn = btn;
                if (btn->text().contains(QStringLiteral("Deny"), Qt::CaseInsensitive) ||
                    btn->text().contains(QStringLiteral("Reject"), Qt::CaseInsensitive)) denyBtn = btn;
            }
        }
        QVERIFY(approveBtn != nullptr);
        QVERIFY(denyBtn != nullptr);
        QSignalSpy approvedSpy(&confirmation, &Confirmation::approved);
        QTest::mouseClick(approveBtn, Qt::LeftButton);
        QCOMPARE(approvedSpy.count(), 1);
        QCOMPARE(confirmation.state(), ConfirmationState::Approved);
        QVERIFY(!approveBtn->isVisible() || !approveBtn->isEnabled()); // decided: actions must not stay live

        Confirmation confirmation2;
        confirmation2.setTitle(QStringLiteral("Delete file?"));
        confirmation2.resize(400, 160);
        confirmation2.show();
        QVERIFY(QTest::qWaitForWindowExposed(&confirmation2));
        QPushButton* denyBtn2 = nullptr;
        for (auto* btn : confirmation2.findChildren<QPushButton*>()) {
            if (btn->text().contains(QStringLiteral("Deny"), Qt::CaseInsensitive) ||
                btn->text().contains(QStringLiteral("Reject"), Qt::CaseInsensitive)) denyBtn2 = btn;
        }
        QVERIFY(denyBtn2 != nullptr);
        QSignalSpy deniedSpy(&confirmation2, &Confirmation::denied);
        QTest::mouseClick(denyBtn2, Qt::LeftButton);
        QCOMPARE(deniedSpy.count(), 1);
        QCOMPARE(confirmation2.state(), ConfirmationState::Denied);
        QVERIFY(!denyBtn2->isVisible() || !denyBtn2->isEnabled());

        // ContextUsage: hovering the trigger must really open the HoverCard popover.
        ContextUsage context;
        context.setUsage(8420, 1260, 980, 128000);
        context.resize(200, 40);
        // Keep well away from the offscreen platform's default (0,0) cursor
        // position, or Qt's own synthetic hover tracking can re-enter the
        // trigger right after our explicit Leave and mask the close behaviour.
        context.move(900, 900);
        context.show();
        QVERIFY(QTest::qWaitForWindowExposed(&context));
        auto* contextTrigger = context.findChild<QPushButton*>();
        QVERIFY(contextTrigger != nullptr);
        auto* card = context.findChild<HoverCard*>();
        QVERIFY(card != nullptr);
        QVERIFY(!card->isVisible());
        QEvent enter(QEvent::Enter);
        QApplication::sendEvent(contextTrigger, &enter);
        QTRY_VERIFY(card->isVisible());
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(contextTrigger, &leave);
        QTRY_VERIFY(!card->isVisible());

        Checkpoint checkpoint(QStringLiteral("Turn 1"));
        checkpoint.resize(300, 60);
        checkpoint.show();
        QVERIFY(QTest::qWaitForWindowExposed(&checkpoint));
        auto* restoreBtn = checkpoint.findChild<QPushButton*>();
        if (!restoreBtn) {
            for (auto* btn : checkpoint.findChildren<QPushButton*>()) {
                if (btn->text().contains(QStringLiteral("Restore"), Qt::CaseInsensitive)) restoreBtn = btn;
            }
        }
        QVERIFY(restoreBtn != nullptr);
        QSignalSpy restoreSpy(&checkpoint, &Checkpoint::restoreRequested);
        QTest::mouseClick(restoreBtn, Qt::LeftButton);
        QCOMPARE(restoreSpy.count(), 1);

        PromptInput prompt;
        prompt.resize(400, 120);
        prompt.show();
        QVERIFY(QTest::qWaitForWindowExposed(&prompt));
        auto* input = prompt.findChild<QPlainTextEdit*>();
        QVERIFY(input != nullptr);
        auto findSendButton = [&] {
            for (auto* btn : prompt.findChildren<QPushButton*>()) {
                if (btn->text().contains(QStringLiteral("Send"), Qt::CaseInsensitive)) return btn;
            }
            return static_cast<QPushButton*>(nullptr);
        };
        auto* sendBtn = findSendButton();
        QVERIFY(sendBtn != nullptr);
        QVERIFY(!sendBtn->isEnabled()); // empty prompt: Send must start disabled

        QSignalSpy submittedSpy(&prompt, &PromptInput::submitted);
        QTest::mouseClick(input, Qt::LeftButton);
        QTest::keyClicks(input, QStringLiteral("Hello there"));
        QTRY_VERIFY(sendBtn->isEnabled()); // typing must enable Send
        QTest::mouseClick(sendBtn, Qt::LeftButton);
        QCOMPARE(submittedSpy.count(), 1);
        QCOMPARE(submittedSpy.at(0).at(0).toString(), QStringLiteral("Hello there"));
        QVERIFY(prompt.text().isEmpty()); // submitting must clear the input

        // Growth + Shift+Enter: the textarea must start compact and grow with
        // multi-line content, and Shift+Enter must insert a newline rather than
        // submit (only bare Enter submits).
        PromptInput growPrompt;
        growPrompt.resize(400, 300);
        growPrompt.show();
        QVERIFY(QTest::qWaitForWindowExposed(&growPrompt));
        auto* growInput = growPrompt.findChild<QPlainTextEdit*>();
        QVERIFY(growInput != nullptr);
        const int emptyHeight = growInput->height();
        QTest::mouseClick(growInput, Qt::LeftButton);
        QTest::keyClicks(growInput, QStringLiteral("line one"));
        QSignalSpy growSubmittedSpy(&growPrompt, &PromptInput::submitted);
        // The minimum height (64px, matching upstream's min-h-16) already
        // accommodates a couple of wrapped lines, so push well past it with
        // several Shift+Enter breaks to reliably force real growth.
        for (int i = 0; i < 6; ++i) {
            QTest::keyClick(growInput, Qt::Key_Enter, Qt::ShiftModifier);
            QTest::keyClicks(growInput, QStringLiteral("line %1").arg(i));
        }
        QCOMPARE(growSubmittedSpy.count(), 0); // Shift+Enter must not submit
        QVERIFY(growPrompt.text().contains(QLatin1Char('\n')));
        QTRY_VERIFY(growInput->height() > emptyHeight);

        // Busy state: the Send button becomes a Stop button that emits
        // stopRequested() instead of submitting.
        growPrompt.setBusy(true);
        QSignalSpy stopSpy(&growPrompt, &PromptInput::stopRequested);
        QPushButton* stopBtn = nullptr;
        for (auto* btn : growPrompt.findChildren<QPushButton*>()) {
            if (btn->text().contains(QStringLiteral("Stop"), Qt::CaseInsensitive)) stopBtn = btn;
        }
        QVERIFY(stopBtn != nullptr);
        QTest::mouseClick(stopBtn, Qt::LeftButton);
        QCOMPARE(stopSpy.count(), 1);
        QCOMPARE(growSubmittedSpy.count(), 0); // busy-click must stop, not submit

        // Pressing Enter in the shown, focused editor while busy must not
        // submit either -- a deliberate, documented divergence from
        // prompt-input.tsx itself, which always calls onSubmit() on Enter
        // regardless of status and leaves blocking entirely to the app's
        // own onSubmit wiring; this port enforces it once, here, instead.
        growPrompt.setText(QStringLiteral("still typing"));
        growInput->setFocus();
        QTest::keyClick(growInput, Qt::Key_Return);
        QCOMPARE(growSubmittedSpy.count(), 0);
        QCOMPARE(growPrompt.text(), QStringLiteral("still typing")); // not cleared either

        // Upstream (prompt-input.tsx): "max-h-48 min-h-16", i.e. 192px/64px at
        // a 16px root font -- match those exactly, and once content exceeds
        // the cap the box must stop growing and scroll internally instead.
        PromptInput capPrompt;
        capPrompt.resize(400, 300);
        capPrompt.show();
        QVERIFY(QTest::qWaitForWindowExposed(&capPrompt));
        auto* capInput = qobject_cast<QPlainTextEdit*>(capPrompt.findChild<QPlainTextEdit*>());
        QVERIFY(capInput != nullptr);
        QCOMPARE(capInput->height(), 64);
        QStringList manyLines;
        for (int i = 0; i < 40; ++i) manyLines << QStringLiteral("line %1").arg(i);
        capPrompt.setText(manyLines.join(QLatin1Char('\n')));
        QTRY_COMPARE(capInput->height(), 192);
        QVERIFY(capInput->verticalScrollBar()->maximum() > 0);

        SuggestionBar bar;
        bar.setSuggestions({QStringLiteral("Explain this code"), QStringLiteral("Write unit tests")});
        bar.resize(400, 60);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        auto* firstSuggestion = bar.findChild<QPushButton*>();
        QVERIFY(firstSuggestion != nullptr);
        QSignalSpy suggestionSpy(&bar, &SuggestionBar::suggestionClicked);
        QTest::mouseClick(firstSuggestion, Qt::LeftButton);
        QCOMPARE(suggestionSpy.count(), 1);

        // FileTree: clicking a file row must emit fileActivated(), and clicking a
        // folder's own row (which calls rebuild() from inside the very click
        // handler that owns the button being clicked) must collapse its children
        // without crashing or leaving stale rows.
        FileTree tree;
        tree.addFile(QStringLiteral("src/main.cpp"), FileChangeStatus::Added);
        tree.addFile(QStringLiteral("README.md"), FileChangeStatus::Unchanged);
        tree.resize(300, 200);
        tree.show();
        QVERIFY(QTest::qWaitForWindowExposed(&tree));
        QPushButton* folderBtn = nullptr;
        QPushButton* fileBtn = nullptr;
        for (auto* btn : tree.findChildren<QPushButton*>()) {
            if (btn->findChild<QLabel*>() && btn->findChild<QLabel*>()->text() == QStringLiteral("src"))
                folderBtn = btn;
            if (btn->findChild<QLabel*>() && btn->findChild<QLabel*>()->text() == QStringLiteral("main.cpp"))
                fileBtn = btn;
        }
        QVERIFY(folderBtn != nullptr);
        QVERIFY(fileBtn != nullptr);
        QSignalSpy activatedSpy(&tree, &FileTree::fileActivated);
        QTest::mouseClick(fileBtn, Qt::LeftButton);
        QCOMPARE(activatedSpy.count(), 1);
        QCOMPARE(activatedSpy.at(0).at(0).toString(), QStringLiteral("src/main.cpp"));

        QCOMPARE(tree.fileCount(), 2);
        QTest::mouseClick(folderBtn, Qt::LeftButton); // collapse "src"
        QVERIFY(fileBtn->isHidden()); // main.cpp row must be hidden once "src" collapses
        QCOMPARE(tree.fileCount(), 2); // collapsing must not drop data, only hide it

        // Hardening: setSuggestions() must hide the previous buttons immediately.
        auto* staleSuggestion = firstSuggestion;
        bar.setSuggestions({QStringLiteral("Summarize changes")});
        QVERIFY(staleSuggestion->isHidden());

        // Hardening: clearAttachments() must hide the chip row widgets immediately.
        PromptInput withAttachments;
        withAttachments.addAttachment(QStringLiteral("notes.md"));
        Badge* staleChip = nullptr;
        for (auto* badge : withAttachments.findChildren<Badge*>()) {
            if (badge->text().contains(QStringLiteral("notes.md"))) staleChip = badge;
        }
        QVERIFY(staleChip != nullptr);
        QVERIFY(!staleChip->isHidden());
        withAttachments.clearAttachments();
        QVERIFY(withAttachments.attachments().isEmpty());
        QVERIFY(staleChip->isHidden());

        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void traceAndCollapsible() {
        Trace trace;
        auto& line = trace.addLine(QStringLiteral("Reading"), TraceStatus::Running, TraceGlyph::Search, QStringLiteral("12ms"));
        QCOMPARE(line.status(), TraceStatus::Running);
        QCOMPARE(line.description(), QStringLiteral("12ms"));

        auto& col = trace.addCollapsible(QStringLiteral("Details"), TraceStatus::Idle, TraceGlyph::Terminal);
        QVERIFY(!col.isOpen());
        QSignalSpy openSpy(&col, &TraceCollapsible::openChanged);
        QTest::mouseClick(&col.trigger(), Qt::LeftButton);
        QVERIFY(col.isOpen());
        QCOMPARE(openSpy.count(), 1);
        col.toggle();
        QVERIFY(!col.isOpen());

        QSignalSpy linkSpy(&trace, &Trace::linkActivated);
        auto& link = trace.addLink(QStringLiteral("Docs"), QUrl(QStringLiteral("https://ui.shadcn.com")));
        QTest::mouseClick(&link, Qt::LeftButton);
        QCOMPARE(linkSpy.count(), 1);
    }

    void aiElementsCoreFlows() {
        Reasoning reasoning;
        reasoning.setStreaming(true);
        QVERIFY(reasoning.isStreaming());
        reasoning.appendReasoningText(QStringLiteral("Step 1. "));
        reasoning.setStreaming(false);
        reasoning.setDurationSeconds(3);
        QVERIFY(reasoning.title() == QStringLiteral("Thought for 3s"));

        ToolCall tool(QStringLiteral("run_command"));
        tool.setState(ToolCallState::Running);
        tool.setInput(QStringLiteral("{\"cmd\":\"ls\"}"));
        tool.setErrorText(QStringLiteral("permission denied"));
        QCOMPARE(tool.state(), ToolCallState::Error);

        ChainOfThought cot;
        const int idx = cot.addStep(QStringLiteral("Step A"), TraceStatus::Pending, {}, TraceGlyph::Search, QStringLiteral("ok"));
        cot.setStepStatus(idx, TraceStatus::Idle);
        QCOMPARE(cot.stepCount(), 1);

        AgentPlan plan(QStringLiteral("Build"));
        const int p0 = plan.addStep(QStringLiteral("Configure"), TraceStatus::Pending);
        plan.addStep(QStringLiteral("Compile"), TraceStatus::Pending);
        QCOMPARE(plan.completedCount(), 0);
        plan.setStepStatus(p0, TraceStatus::Idle);
        QCOMPARE(plan.completedCount(), 1);
        QCOMPARE(plan.stepCount(), 2);

        AgentQueue queue;
        const int q0 = queue.addTodo(QStringLiteral("A"), false);
        queue.addTodo(QStringLiteral("B"), true);
        QCOMPARE(queue.pendingCount(), 1);
        QCOMPARE(queue.completedCount(), 1);
        queue.setTodoDone(q0, true);
        QCOMPARE(queue.pendingCount(), 0);
        QCOMPARE(queue.completedCount(), 2);

        AgentTask task(QStringLiteral("Deploy"));
        const int t0 = task.addStep(QStringLiteral("Upload"));
        task.setStepStatus(t0, TraceStatus::Idle);
        QCOMPARE(task.stepCount(), 1);

        Subagent sub(QStringLiteral("Worker"));
        sub.setRoleBadge(QStringLiteral("research"));
        sub.setState(TraceStatus::Idle);
        sub.addStep(QStringLiteral("Inspect"));
        sub.setResult(QStringLiteral("Done"));

        Sources sources;
        sources.addSource(QStringLiteral("shadcn"), QUrl(QStringLiteral("https://ui.shadcn.com")));
        QCOMPARE(sources.sourceCount(), 1);

        TerminalOutput term(QStringLiteral("echo hi"));
        term.setRunning(true);
        term.appendOutput(QStringLiteral("hi"));
        term.setExitCode(2);
        QCOMPARE(term.exitCode(), 2);
        QCOMPARE(term.status(), TraceStatus::Error);

        StackTrace st;
        st.setError(QStringLiteral("Error"), QStringLiteral("boom"));
        st.addFrame({QStringLiteral("main"), QStringLiteral("main.cpp"), 12, 1, false});
        st.addFrame({QStringLiteral("internal"), QStringLiteral("qt.cpp"), 99, 1, true});
        st.setShowInternalFrames(true);
        QVERIFY(st.showInternalFrames());

        TestResults tr;
        const int suite = tr.addSuite(QStringLiteral("suite"));
        tr.addTest(suite, QStringLiteral("pass"), TestStatus::Passed);
        tr.addTest(suite, QStringLiteral("fail"), TestStatus::Failed, QStringLiteral("1ms"), QStringLiteral("err"));
        tr.addTest(suite, QStringLiteral("skip"), TestStatus::Skipped);
        QCOMPARE(tr.passedCount(), 1);
        QCOMPARE(tr.failedCount(), 1);
        QCOMPARE(tr.skippedCount(), 1);

        Confirmation confirm;
        QSignalSpy approveSpy(&confirm, &Confirmation::approved);
        confirm.setCommandPreview(QStringLiteral("rm -rf build"));
        confirm.setState(ConfirmationState::Approved);
        QCOMPARE(confirm.state(), ConfirmationState::Approved);
        Q_UNUSED(approveSpy);

        ContextUsage ctx;
        ctx.setUsage(8420, 1260, 980, 128000);
        QCOMPARE(ctx.usedTokens(), 10660);
        QCOMPARE(ctx.percent(), 8);
        QCOMPARE(ContextUsage::formatTokens(950), QStringLiteral("950"));
        QCOMPARE(ContextUsage::formatTokens(128000), QStringLiteral("128k"));

        Checkpoint cp(QStringLiteral("Saved"));
        QCOMPARE(cp.label(), QStringLiteral("Saved"));
        cp.setRestoreEnabled(false);
        QVERIFY(!cp.restoreEnabled());

        PromptInput prompt;
        QSignalSpy subSpy(&prompt, &PromptInput::submitted);
        prompt.addAttachment(QStringLiteral("notes.md"));
        prompt.setText(QStringLiteral("Hello"));
        QTest::keyClick(prompt.findChild<Textarea*>(), Qt::Key_Return);
        QCOMPARE(subSpy.count(), 1);
        QCOMPARE(subSpy.first().at(0).toString(), QStringLiteral("Hello"));

        ModelSelector selector;
        QSignalSpy modelSpy(&selector, &ModelSelector::modelChanged);
        selector.setCurrentModel(QStringLiteral("claude-sonnet-4-5"));
        QCOMPARE(selector.currentModel(), QStringLiteral("claude-sonnet-4-5"));
        QCOMPARE(modelSpy.count(), 1);
        selector.setCurrentEffort(QStringLiteral("High"));
        QCOMPARE(selector.currentEffort(), QStringLiteral("High"));

        SuggestionBar bar;
        bar.setSuggestions({QStringLiteral("One"), QStringLiteral("Two")});
        QCOMPARE(bar.count(), 2);

        InlineCitation cite;
        cite.setSources({
            {QStringLiteral("A"), QUrl(QStringLiteral("https://example.com/a")), QStringLiteral("first")},
            {QStringLiteral("B"), QUrl(QStringLiteral("https://example.com/b")), QStringLiteral("second")},
        });
        QCOMPARE(cite.sourceCount(), 2);
        cite.setCurrentIndex(1);
        QCOMPARE(cite.currentIndex(), 1);

        FileTree tree;
        tree.addFile(QStringLiteral("src/ai_elements.cpp"), FileChangeStatus::Added);
        tree.addFile(QStringLiteral("CMakeLists.txt"), FileChangeStatus::Modified);
        QCOMPARE(tree.fileCount(), 2);
        tree.setExpanded(QStringLiteral("src"), false);

        AssistantMessage msg;
        msg.setAuthor(QStringLiteral("Bot"));
        msg.setMarkdown(QStringLiteral("Hello **world**"));
        QCOMPARE(msg.text(), QStringLiteral("Hello **world**"));

        Chat chat;
        chat.addUserMessage(QStringLiteral("Hi"));
        (void)chat.addAssistantMessage(QStringLiteral("Hello!"));
        (void)chat.addCheckpoint(QStringLiteral("Turn 1"));
        QCOMPARE(chat.messageCount(), 2);

        // Ensure dark theme switch works cleanly without crashing.
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        chat.resize(520, 400);
        chat.show();
        QTest::qWait(10);
        QVERIFY(!chat.grab().isNull());
    }

    /// Every icon under a reply is named, explained and does something when clicked.
    void replyActionsWork() {
        AssistantMessage reply;
        reply.setMarkdown(QStringLiteral("Hello **world**"));
        reply.resize(400, 120);
        reply.show();
        QVERIFY(QTest::qWaitForWindowExposed(&reply));
        const auto action = [&](const char* name) -> Button* {
            for (auto* button : reply.findChildren<Button*>())
                if (button->accessibleName() == QLatin1String(name)) return button;
            return nullptr;
        };
        for (const char* name : {"Retry", "Like", "Dislike", "Copy"}) {
            auto* button = action(name);
            QVERIFY2(button && button->isVisible(), name);
            QVERIFY2(button->text().isEmpty() && !button->toolTip().isEmpty(), name);
            QCOMPARE(button->width(), button->height());
        }
        QSignalSpy retried(&reply, &AssistantMessage::regenerateRequested);
        QSignalSpy rated(&reply, &AssistantMessage::feedbackGiven);
        QTest::mouseClick(action("Retry"), Qt::LeftButton);
        QTest::mouseClick(action("Like"), Qt::LeftButton);
        QTest::mouseClick(action("Dislike"), Qt::LeftButton);
        QTest::mouseClick(action("Copy"), Qt::LeftButton);
        QCOMPARE(retried.count(), 1);
        QCOMPARE(rated.count(), 2);
        QCOMPARE(rated.at(0).at(0).toBool(), true);
        QCOMPARE(rated.at(1).at(0).toBool(), false);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Hello **world**"));
        reply.setFeedbackVisible(false);
        QVERIFY(!action("Like")->isVisible() && !action("Dislike")->isVisible() && action("Retry")->isVisible());
    }

    /// A real click on TerminalOutput's (inherited from CodeBlock) copy
    /// button must really copy the command's output to the clipboard, and
    /// a real click on its trigger must really reveal that output -- not
    /// just setOutput()/isOpen() in isolation.
    void realInputDrivesTerminalOutputCopyAndExpand() {
        TerminalOutput term(QStringLiteral("echo hi"));
        term.setOutput(QStringLiteral("hello from the terminal"));
        term.setExitCode(0);
        QCOMPARE(term.status(), TraceStatus::Idle);
        term.resize(400, 300);
        term.show();
        QVERIFY(QTest::qWaitForWindowExposed(&term));

        QVERIFY(!term.isOpen());
        auto* trigger = term.findChild<TraceCollapsibleTrigger*>();
        QVERIFY(trigger != nullptr);
        QTest::mouseClick(trigger, Qt::LeftButton);
        QTRY_VERIFY(term.isOpen());

        auto* block = term.findChild<CodeBlock*>();
        QVERIFY(block != nullptr);
        QTRY_VERIFY(block->isVisible());
        QTest::mouseClick(&block->copyButton(), Qt::LeftButton);
        QVERIFY(block->copyButton().isCopied());
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("hello from the terminal"));
    }

    /// Matches test-results.tsx: each TestSuite is its own real
    /// CollapsibleTrigger -- a real click on one must reveal/hide that
    /// suite's own test rows, not just the next suite's.
    void realClickExpandsTestSuite() {
        TestResults tr;
        tr.resize(400, 400);
        const int suiteAIdx = tr.addSuite(QStringLiteral("Suite A"));
        tr.addTest(suiteAIdx, QStringLiteral("a passes"), TestStatus::Passed);
        const int suiteBIdx = tr.addSuite(QStringLiteral("Suite B"));
        tr.addTest(suiteBIdx, QStringLiteral("b passes"), TestStatus::Passed);
        tr.show();
        QVERIFY(QTest::qWaitForWindowExposed(&tr));

        // TestResults is itself a TraceCollapsible (title "Test results"),
        // so its own suites are only shown once it is open -- real click,
        // not setOpen(), since that's exactly the kind of thing this test
        // exists to catch.
        QVERIFY(!tr.isOpen());
        QTest::mouseClick(&tr.trigger(), Qt::LeftButton);
        QTRY_VERIFY(tr.isOpen());

        const auto suites = tr.findChildren<TraceCollapsible*>();
        QCOMPARE(suites.size(), 2);
        auto findLine = [&](const QString& text) -> TraceLine* {
            for (auto* line : tr.findChildren<TraceLine*>())
                if (line->title() == text) return line;
            return nullptr;
        };
        QVERIFY(findLine(QStringLiteral("a passes")) == nullptr ||
                !findLine(QStringLiteral("a passes"))->isVisible());

        QTRY_VERIFY(suites[0]->trigger().height() > 0);
        QTest::mouseClick(&suites[0]->trigger(), Qt::LeftButton);
        QTRY_VERIFY(findLine(QStringLiteral("a passes")) != nullptr);
        QTRY_VERIFY(findLine(QStringLiteral("a passes"))->isVisible());
        // The other suite must not have been affected by the first click.
        QVERIFY(findLine(QStringLiteral("b passes")) == nullptr ||
                !findLine(QStringLiteral("b passes"))->isVisible());

        QTest::mouseClick(&suites[0]->trigger(), Qt::LeftButton);
        QTRY_VERIFY(!findLine(QStringLiteral("a passes"))->isVisible());
    }

    /// A failure opens the run, its suite and its message, and says so in the title. A suite
    /// the person closes stays closed when more results arrive.
    void failedTestsOpenAndAreCounted() {
        QWidget window;
        window.resize(500, 400);
        auto* layout = new QVBoxLayout(&window);
        auto& tr = *new TestResults;
        layout->addWidget(&tr);
        layout->addStretch(1);
        const int good = tr.addSuite(QStringLiteral("auth.test.ts"));
        const int bad = tr.addSuite(QStringLiteral("db.test.ts"));
        tr.addTest(good, QStringLiteral("logs in"), TestStatus::Passed);
        QVERIFY(!tr.isOpen());
        QCOMPARE(tr.title(), QStringLiteral("Ran 1 test"));
        tr.addTest(bad, QStringLiteral("times out"), TestStatus::Failed, {}, QStringLiteral("Expected TraceStatus::Error, got TraceStatus::Idle"));
        tr.addTest(bad, QStringLiteral("reconnects"), TestStatus::Skipped);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto items = tr.findChildren<TraceCollapsible*>();
        const auto item = [&](const QString& title) -> TraceCollapsible* {
            for (auto* i : items) if (i->title() == title) return i;
            return nullptr;
        };
        QCOMPARE(tr.title(), QStringLiteral("Ran 3 tests, 1 failed, 1 skipped"));
        auto* suite = item(QStringLiteral("db.test.ts, 2 tests, 1 failed, 1 skipped"));
        auto* passed = item(QStringLiteral("auth.test.ts, 1 test"));
        auto* failure = item(QStringLiteral("times out"));
        QVERIFY(suite && passed && failure);
        QVERIFY(tr.isOpen() && suite->isOpen() && failure->isOpen() && !passed->isOpen());
        auto* message = failure->findChild<QPlainTextEdit*>();
        QTRY_VERIFY(message->isVisible());
        QTRY_VERIFY2(message->height() < 60, qPrintable(QString::number(message->height())));
        QTest::mouseClick(&suite->trigger(), Qt::LeftButton);
        tr.addTest(bad, QStringLiteral("drops rows"), TestStatus::Failed);
        QVERIFY(!suite->isOpen());
    }

    /// The task's own icon follows its steps, spinning while one runs.
    void taskIconFollowsItsSteps() {
        AgentTask task;
        const int first = task.addStep(QStringLiteral("Build"), TraceStatus::Idle);
        QCOMPARE(task.glyph(), TraceGlyph::CircleCheck);
        const int second = task.addStep(QStringLiteral("Link"), TraceStatus::Running);
        QVERIFY(task.trigger().line().icon().isSpinning());
        task.setStepStatus(second, TraceStatus::Idle);
        QVERIFY(!task.trigger().line().icon().isSpinning());
        QCOMPARE(task.glyph(), TraceGlyph::CircleCheck);
        task.setStepStatus(first, TraceStatus::Error);
        QCOMPARE(task.status(), TraceStatus::Error);

        AgentPlan plan;
        plan.addStep(QStringLiteral("One"), TraceStatus::Pending);
        plan.setStepStatus(0, TraceStatus::Running);
        for (auto* icon : plan.findChildren<TraceIcon*>()) QVERIFY(!icon->isSpinning());
    }

    /// The description and arrow follow the title, in the faint grey, and a title too long
    /// for the row is cut so that both stay in view.
    /// Switching the theme must give what opening in that theme gives, also inside a
    /// ScrollArea, whose stylesheet puts old colours back on everything in it.
    void themeSwitchReachesEveryText() {
        using Make = std::function<QWidget*()>;
        const QList<std::pair<const char*, Make>> cases{
            {"checkpoint", [] { return new Checkpoint(QStringLiteral("Saved")); }},
            {"file tree", [] {
                 auto* tree = new FileTree;
                 tree->addFile(QStringLiteral("src/main.cpp"), FileChangeStatus::Added);
                 return tree;
             }},
            {"breadcrumb", [] {
                 auto* crumbs = new Breadcrumb;
                 crumbs->addLink(QStringLiteral("Home"));
                 crumbs->addSeparator();
                 crumbs->addPage(QStringLiteral("Here"));
                 return crumbs;
             }},
            {"alert", [] {
                 auto* alert = new Alert;
                 alert->setTitle(QStringLiteral("Title"));
                 alert->setDescription(QStringLiteral("Description"));
                 return alert;
             }},
            {"questionnaire", [] {
                 auto* asks = new Questionnaire;
                 asks->addQuestion(QStringLiteral("Which one?"), QStringLiteral("Choose."),
                                   QuestionnaireType::Single);
                 return asks;
             }},
            {"command", [] {
                 auto* command = new Command;
                 command->addGroup(QStringLiteral("Group"));
                 command->addItem(QStringLiteral("Item"));
                 return command;
             }},
            {"combobox", [] {
                 auto* box = new Combobox;
                 box->addItems({QStringLiteral("One"), QStringLiteral("Two")});
                 box->lineEdit()->setClearButtonEnabled(false); // it fades in over time
                 return box;
             }},
            {"table footer", [] {
                 auto* footer = new TableFooter;
                 footer->setText(QStringLiteral("Total"));
                 footer->addWidget(*new QLabel(QStringLiteral("750"), footer));
                 return footer;
             }},
            {"prose", [] {
                 auto* prose = new Prose;
                 prose->setHtml(QStringLiteral(
                     "<h1>Head</h1>Plain<p>Text <a href='x'>link</a></p><pre>code</pre>"
                     "<table><tr><th>A</th></tr><tr><td>B</td></tr></table>"));
                 return prose;
             }},
        };
        const int blink = QApplication::cursorFlashTime();
        QApplication::setCursorFlashTime(0); // a blinking caret would differ between captures
        const auto restore = qScopeGuard([blink] {
            QApplication::setCursorFlashTime(blink);
            install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
        });
        const auto shot = [](const Make& make, bool nested, ColorMode first, ColorMode second) {
            install(*qApp, Theme::neutral(first), MotionPolicy::Reduced);
            std::unique_ptr<QWidget> shown(make());
            if (nested) {
                auto area = std::make_unique<ScrollArea>();
                area->setWidgetResizable(true);
                area->setWidget(shown.release());
                shown = std::move(area);
            }
            shown->setAttribute(Qt::WA_ShowWithoutActivating);
            shown->resize(320, 240);
            shown->show();
            QCoreApplication::processEvents();
            if (first != second) install(*qApp, Theme::neutral(second), MotionPolicy::Reduced);
            QCoreApplication::processEvents();
            shown->resize(320, 240); // without a screen, a window now and then opens at its smallest size
            return shown->grab().toImage();
        };
        for (const auto& [name, make] : cases)
            for (const bool nested : {false, true})
                for (const auto to : {ColorMode::Dark, ColorMode::Light}) {
                    const auto from = to == ColorMode::Dark ? ColorMode::Light : ColorMode::Dark;
                    QVERIFY2(shot(make, nested, from, to) == shot(make, nested, to, to),
                             qPrintable(QStringLiteral("%1 keeps old colours, nested %2, dark %3")
                                            .arg(QLatin1String(name)).arg(nested).arg(to == ColorMode::Dark)));
                }
    }

    void traceRowsAreAsWideAsTheirText() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        QWidget host;
        host.setFixedSize(500, 120);
        auto* layout = new QVBoxLayout(&host);
        auto* row = new TraceCollapsible(QStringLiteral("Read file"));
        row->setDescription(QStringLiteral("5s"));
        layout->addWidget(row);
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        auto& line = row->trigger().line();
        QVERIFY(row->trigger().width() < 200);
        QVERIFY(line.descriptionLabel().x() - line.titleLabel().geometry().right() < 12);
        const auto shot = line.descriptionLabel().grab().toImage();
        int darkest = 255;
        for (int y = 0; y < shot.height(); ++y)
            for (int x = 0; x < shot.width(); ++x) darkest = std::min(darkest, qGray(shot.pixel(x, y)));
        QVERIFY2(darkest > 90, qPrintable(QString::number(darkest)));
        row->setTitle(QString(200, QLatin1Char('m')));
        QTRY_VERIFY(row->trigger().width() > 400);
        QVERIFY(row->trigger().width() <= row->width());
        QVERIFY(line.descriptionLabel().geometry().right() <= line.width());
        QCOMPARE(line.descriptionLabel().width(), line.descriptionLabel().sizeHint().width());
    }

    /// The trace starts open with one row for each of your own frames, and the framework's
    /// frames folded into a box of plain lines.
    void realInputDrivesStackTrace() {
        StackTrace st;
        st.setError(QStringLiteral("TypeError"), QStringLiteral("boom"));
        const StackFrame own{QStringLiteral("seedUsers"), QStringLiteral("seed.ts"), 27, 34, false};
        st.addFrame(own);
        st.addFrame({QStringLiteral("Module.load"), QStringLiteral("node:internal/loader"), 1289, 32, true});
        st.addFrame({QStringLiteral("processTicks"), QStringLiteral("node:internal/process/task_queues_with_a_long_name"), 105, 5, true});
        st.resize(320, 400);
        st.show();
        QVERIFY(QTest::qWaitForWindowExposed(&st));
        QVERIFY(st.isOpen());
        QCOMPARE(st.title(), QStringLiteral("Failed: TypeError: boom"));
        QCOMPARE(st.glyph(), TraceGlyph::Terminal);

        QPushButton* row = nullptr;
        for (auto* button : st.findChildren<QPushButton*>())
            if (auto* line = button->findChild<TraceLine*>(); line && line->title() == QStringLiteral("seedUsers in seed.ts:27"))
                row = button;
        QVERIFY(row != nullptr);
        QTRY_VERIFY(row->height() > 0);
        QStringList activated;
        connect(&st, &StackTrace::frameActivated, &st, [&](const StackFrame& frame) { activated.append(frame.function); });
        QTest::mouseClick(row, Qt::LeftButton);
        QCOMPARE(activated, QStringList{QStringLiteral("seedUsers")});

        TraceCollapsible* framework = nullptr;
        for (auto* item : st.findChildren<TraceCollapsible*>())
            if (item->title() == QStringLiteral("2 framework frames")) framework = item;
        QVERIFY(framework != nullptr);
        auto* box = framework->findChild<QScrollArea*>();
        QVERIFY(box != nullptr);
        QVERIFY(!box->isVisible());
        QTRY_VERIFY(framework->trigger().height() > 0);
        QTest::mouseClick(&framework->trigger(), Qt::LeftButton);
        QVERIFY(st.showInternalFrames());
        QTRY_VERIFY(box->isVisible() && box->height() > 0);
        auto* lines = box->findChild<QLabel*>();
        QVERIFY(lines != nullptr);
        QVERIFY(lines->text().startsWith(QStringLiteral("at Module.load (node:internal/loader:1289:32)\nat processTicks (")));
        // The long line scrolls sideways, and the box is tall enough to show every line.
        QTRY_VERIFY(box->horizontalScrollBar()->maximum() > 0);
        QCOMPARE(box->verticalScrollBar()->maximum(), 0);
        QTest::mouseClick(&framework->trigger(), Qt::LeftButton);
        QTRY_VERIFY(!box->isVisible());
    }

    /// Finishing a todo moves it to the other group, in its place, and empty groups disappear.
    void queueMovesTodosBetweenGroups() {
        AgentQueue queue;
        queue.resize(320, 300);
        queue.show();
        QVERIFY(QTest::qWaitForWindowExposed(&queue));
        for (const char* title : {"A", "B", "C"}) queue.addTodo(QString::fromLatin1(title));
        const auto shown = [&] {
            QStringList out;
            for (auto* group : queue.findChildren<TraceCollapsible*>()) {
                if (!group->isVisible()) continue;
                out.append(group->title());
                auto& rows = group->findChild<Trace*>()->content();
                for (int i = 0; i < rows.count(); ++i) {
                    auto* line = qobject_cast<TraceLine*>(rows.itemAt(i)->widget());
                    out.append(line->isVisible() ? line->title() : QStringLiteral("hidden"));
                }
            }
            return out.join(QLatin1Char('|'));
        };
        QTRY_COMPARE(shown(), QStringLiteral("3 to do|A|B|C"));
        queue.setTodoStatus(1, TraceStatus::Running);
        QTRY_COMPARE(shown(), QStringLiteral("3 to do|A|B|C"));
        queue.setTodoDone(2, true);
        queue.setTodoDone(0, true);
        QTRY_COMPARE(shown(), QStringLiteral("1 to do|B|2 completed|A|C"));
        queue.setTodoDone(1, true);
        QTRY_COMPARE(shown(), QStringLiteral("3 completed|A|B|C"));
        queue.setTodoDone(0, false);
        QTRY_COMPARE(shown(), QStringLiteral("1 to do|A|2 completed|B|C"));
        auto* group = queue.findChildren<TraceCollapsible*>().first();
        QVERIFY(group->isOpen());
        QTest::mouseClick(&group->trigger(), Qt::LeftButton);
        QVERIFY(!group->isOpen());
    }

    /// The output shows itself while the command runs, once there is some.
    void terminalOpensWithItsFirstOutput() {
        TerminalOutput term(QStringLiteral("pnpm lint"));
        term.show();
        QVERIFY(QTest::qWaitForWindowExposed(&term));
        term.setRunning(true);
        QVERIFY(!term.isOpen());
        term.appendOutput(QStringLiteral("> eslint .\n"));
        QVERIFY(term.isOpen());
        term.setExitCode(0);
        QVERIFY(!term.isOpen());

        TerminalOutput closed(QStringLiteral("pnpm test"));
        closed.show();
        QVERIFY(QTest::qWaitForWindowExposed(&closed));
        closed.setRunning(true);
        closed.appendOutput(QStringLiteral("one\n"));
        QTest::mouseClick(&closed.trigger(), Qt::LeftButton);
        closed.appendOutput(QStringLiteral("two\n"));
        QVERIFY(!closed.isOpen()); // closed by hand, it stays closed
    }

    /// Clicking ModelSelector's model button must really pop the menu open
    /// (QPushButton::setMenu()'s native behaviour -- QMenu::popup(), a
    /// non-blocking real top-level window, not exec()) extending past a
    /// small clipped host -- satisfying "popups render above everything
    /// else" -- and clicking an entry in it must really select that model,
    /// not just setCurrentModel() through the API.
    void realClickOpensModelSelectorPopup() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        // A small, clipping host: if the popup were just a clipped child
        // widget instead of a real top-level window, it couldn't extend
        // past these bounds.
        QWidget host;
        host.setFixedSize(120, 40);
        host.move(200, 200);
        auto* hostLay = new QVBoxLayout(&host);
        hostLay->setContentsMargins(0, 0, 0, 0);
        auto* selector = new ModelSelector(&host);
        hostLay->addWidget(selector);
        selector->setModels({
            {QStringLiteral("gpt-5"), QStringLiteral("GPT-5"), QStringLiteral("OpenAI")},
            {QStringLiteral("claude-opus-5"), QStringLiteral("Claude Opus 5"), QStringLiteral("Anthropic")},
        });
        selector->setCurrentModel(QStringLiteral("gpt-5"));
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));

        Button* modelButton = nullptr;
        for (auto* btn : selector->findChildren<Button*>())
            if (btn->accessibleName().startsWith(QStringLiteral("Model:"))) modelButton = btn;
        QVERIFY(modelButton != nullptr);
        auto* menu = modelButton->menu();
        QVERIFY(menu != nullptr);
        QVERIFY(!menu->isVisible());

        QSignalSpy modelSpy(selector, &ModelSelector::modelChanged);
        QTest::mouseClick(modelButton, Qt::LeftButton);
        QTRY_VERIFY(menu->isVisible());

        // The real "popups render above everything" check: a true
        // top-level window whose global rect extends past the small host
        // that a merely-clipped child widget would be confined to.
        QVERIFY(menu->isWindow());
        const QRect hostGlobalRect(host.mapToGlobal(QPoint(0, 0)), host.size());
        QVERIFY(!hostGlobalRect.contains(menu->geometry()));

        // Real mouse input at the open menu's own action geometry -- not
        // action->trigger() -- same as a user clicking the entry.
        QAction* opus = nullptr;
        for (auto* action : menu->actions())
            if (action->text() == QStringLiteral("Claude Opus 5")) opus = action;
        QVERIFY(opus != nullptr);
        QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(opus).center());

        QCOMPARE(modelSpy.count(), 1);
        QCOMPARE(selector->currentModel(), QStringLiteral("claude-opus-5"));
        QCOMPARE(modelButton->text(), QStringLiteral("Claude Opus 5"));
        QTRY_VERIFY(!menu->isVisible());
    }

    /// Hovering InlineCitation's trigger must really open its HoverCard
    /// (same Enter/Leave pattern as ContextUsage), and its prev/next/open
    /// buttons inside the card must react to real clicks, not just
    /// setCurrentIndex()/the signal in isolation.
    void realInputDrivesInlineCitationHover() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        InlineCitation cite;
        cite.setSources({
            {QStringLiteral("Docs"), QUrl(QStringLiteral("https://example.com/a")), QStringLiteral("first source")},
            {QStringLiteral("Blog"), QUrl(QStringLiteral("https://example.com/b")), QStringLiteral("second source")},
        });
        cite.resize(200, 40);
        // Keep well away from the offscreen platform's default (0,0) cursor
        // position, as ContextUsage's test comments: Qt's own synthetic
        // hover tracking can re-enter the trigger right after our explicit
        // Leave and mask the close behaviour.
        cite.move(900, 900);
        cite.show();
        QVERIFY(QTest::qWaitForWindowExposed(&cite));

        auto* trigger = cite.findChild<Button*>();
        QVERIFY(trigger != nullptr);
        auto* card = cite.findChild<HoverCard*>();
        QVERIFY(card != nullptr);
        QVERIFY(!card->isVisible());

        QEvent enter(QEvent::Enter);
        QApplication::sendEvent(trigger, &enter);
        QTRY_VERIFY(card->isVisible());

        // The concrete "popups render above everything else" check: the
        // HoverCard must be a genuine top-level window, not a child widget
        // clipped to InlineCitation's own small bounds.
        QVERIFY(card->isWindow());
        const QRect citeGlobalRect(cite.mapToGlobal(QPoint(0, 0)), cite.size());
        QVERIFY(!citeGlobalRect.contains(card->geometry()));

        Button* nextBtn = nullptr;
        for (auto* btn : card->findChildren<Button*>())
            if (btn->accessibleName() == QStringLiteral("Next source")) nextBtn = btn;
        QVERIFY(nextBtn != nullptr);
        QCOMPARE(cite.currentIndex(), 0);
        QTest::mouseClick(nextBtn, Qt::LeftButton);
        QCOMPARE(cite.currentIndex(), 1);

        Button* openBtn = nullptr;
        for (auto* btn : card->findChildren<Button*>())
            if (btn->text() == QStringLiteral("example.com")) openBtn = btn;
        QVERIFY(openBtn != nullptr);
        QSignalSpy activatedSpy(&cite, &InlineCitation::sourceActivated);
        QTest::mouseClick(openBtn, Qt::LeftButton);
        QCOMPARE(activatedSpy.count(), 1);
        QCOMPARE(activatedSpy.at(0).at(0).toUrl(), QUrl(QStringLiteral("https://example.com/b")));

        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(trigger, &leave);
        QTRY_VERIFY(!card->isVisible());

        // One source needs no arrows and no count.
        cite.setSources({{QStringLiteral("Docs"), QUrl(QStringLiteral("https://www.example.com/a")), QStringLiteral("only")}});
        QCOMPARE(trigger->text(), QStringLiteral("example.com"));
        QApplication::sendEvent(trigger, &enter);
        QTRY_VERIFY(card->isVisible());
        QVERIFY(!nextBtn->isVisible());
        for (auto* label : card->findChildren<QLabel*>()) QVERIFY(!label->isVisible() || label->text() != QStringLiteral("1/1"));
    }

    /// The thinking is open while its text streams and closes when it stops. With no text yet
    /// there is nothing to open, so the row is a plain line that ignores clicks.
    void reasoningIsOpenWhileItStreams() {
        Reasoning reasoning;
        reasoning.resize(320, 200);
        reasoning.show();
        QVERIFY(QTest::qWaitForWindowExposed(&reasoning));
        reasoning.setStreaming(true);
        QVERIFY(!reasoning.isOpen());
        QVERIFY(reasoning.trigger().testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(reasoning.trigger().focusPolicy(), Qt::NoFocus);
        reasoning.appendReasoningText(QStringLiteral("Install takes 38s."));
        QVERIFY(reasoning.isOpen());
        QVERIFY(!reasoning.trigger().testAttribute(Qt::WA_TransparentForMouseEvents));
        QTest::qWait(5);
        reasoning.setStreaming(false);
        QVERIFY(!reasoning.isOpen());
        QCOMPARE(reasoning.title(), QStringLiteral("Thought for 1s"));
        // Opened by hand afterwards, it stays open.
        QTest::mouseClick(&reasoning.trigger(), Qt::LeftButton);
        QVERIFY(reasoning.isOpen());
        reasoning.setStreaming(true);
        reasoning.setStreaming(false);
        QVERIFY(reasoning.isOpen());
    }

    /// Thinking that starts again opens again.
    void reasoningReopensWhenItRestarts() {
        Reasoning reasoning;
        reasoning.setReasoningText(QStringLiteral("First thought."));
        for (int round = 0; round < 2; ++round) {
            reasoning.setStreaming(true);
            QVERIFY(reasoning.isOpen());
            reasoning.setStreaming(false);
            QVERIFY(!reasoning.isOpen());
        }
    }

    /// The same through Chat::applyMessage(), which is how an application drives it.
    void chatOpensStreamingReasoning() {
        Chat chat;
        chat.setStatus(ai::ChatStatus::Streaming);
        ai::UIMessage msg;
        msg.role = ai::MessageRole::Assistant;
        ai::UIMessagePart part;
        part.kind = ai::UIMessagePartKind::Reasoning;
        part.text = "Thinking it through...";
        part.streamState = ai::PartStreamState::Streaming;
        msg.parts.push_back(part);
        chat.applyMessage(msg);
        auto* reasoning = chat.findChild<Reasoning*>();
        QVERIFY(reasoning != nullptr);
        QVERIFY(reasoning->isOpen());
        reasoning->setStreaming(false);
        QVERIFY(!reasoning->isOpen());
    }

    /// Opened by the application, it stays open when the streaming stops.
    void messagesQueueWhileTheAgentWorks() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Chat chat;
        chat.resize(600, 600);
        chat.show();
        QVERIFY(QTest::qWaitForWindowExposed(&chat));
        auto* input = chat.promptInput().findChild<QPlainTextEdit*>();
        const auto button = [&](const QString& name) -> QPushButton* {
            for (auto* b : chat.findChildren<QPushButton*>()) if (b->accessibleName().startsWith(name) && b->isVisible()) return b;
            return nullptr;
        };
        const auto type = [&](const char* text, Qt::KeyboardModifiers with = Qt::NoModifier) {
            QTest::keyClicks(input, QLatin1String(text));
            QTest::keyClick(input, Qt::Key_Return, with);
        };
        QStringList sent, steered;
        connect(&chat, &Chat::messageSubmitted, &chat, [&](const QString& text) { sent << text; chat.setStatus(ai::ChatStatus::Streaming); });
        connect(&chat, &Chat::steerRequested, &chat, [&](const QString& text) { steered << text; });

        // As before unless asked for: nothing is sent or queued while busy.
        chat.setStatus(ai::ChatStatus::Streaming);
        type("kept");
        QCOMPARE(chat.promptInput().text(), QStringLiteral("kept"));
        QCOMPARE(chat.queue().count(), 0);
        QVERIFY(!chat.queue().isVisible());
        chat.promptInput().setText({});

        chat.setQueueing(true);
        const auto shown = chat.messageCount();
        input->setFocus();
        QVERIFY(!button(QStringLiteral("Queue message")));
        type("one");
        QTest::keyClicks(input, QStringLiteral("two"));
        QVERIFY(button(QStringLiteral("Stop response")));
        QTest::mouseClick(button(QStringLiteral("Queue message")), Qt::LeftButton);
        type("three");
        type("four");
        QCOMPARE(chat.queue().texts(), (QStringList{"one", "two", "three", "four"}));
        QVERIFY(chat.queue().isVisible());
        QCOMPARE(chat.messageCount(), shown);
        QVERIFY(sent.isEmpty());

        // Each turn that ends sends one.
        chat.setStatus(ai::ChatStatus::Ready);
        QCOMPARE(sent, QStringList{"one"});
        QCOMPARE(chat.messageCount(), shown + 1);

        QTest::mouseClick(button(QStringLiteral("Remove from queue: two")), Qt::LeftButton);
        QCOMPARE(chat.queue().texts(), (QStringList{"three", "four"}));
        QVERIFY(input->hasFocus());
        QTest::mouseClick(button(QStringLiteral("Send now: four")), Qt::LeftButton);
        QVERIFY(input->hasFocus());
        QCOMPARE(steered, QStringList{"four"});
        type("five", Qt::ControlModifier);
        QCOMPARE(steered, (QStringList{"four", "five"}));
        QCOMPARE(chat.queue().texts(), QStringList{"three"});

        // An edited message joins what is already in the box.
        QTest::keyClicks(input, QStringLiteral("draft"));
        QTest::mouseClick(button(QStringLiteral("Edit: three")), Qt::LeftButton);
        QCOMPARE(chat.promptInput().text(), QStringLiteral("three\n\ndraft"));
        QVERIFY(!chat.queue().isVisible());
        chat.promptInput().setText({});

        // Stop holds the queue until Resume.
        type("six");
        type("seven");
        QTest::mouseClick(button(QStringLiteral("Stop response")), Qt::LeftButton);
        chat.setStatus(ai::ChatStatus::Ready);
        QCOMPARE(sent, QStringList{"one"});
        QVERIFY(chat.queue().isPaused());
        for (auto* b : chat.queue().findChildren<QPushButton*>()) if (b->text() == QLatin1String("Resume")) QTest::mouseClick(b, Qt::LeftButton);
        QCOMPARE(sent, (QStringList{"one", "six"}));

        // So does an error, until another message is sent.
        chat.setStatus(ai::ChatStatus::Error);
        QCOMPARE(chat.queue().texts(), QStringList{"seven"});
        type("eight");
        chat.setStatus(ai::ChatStatus::Ready);
        QCOMPARE(sent, (QStringList{"one", "six", "eight", "seven"}));

        // A message that could not steer goes ahead of the queue, or straight out.
        type("nine");
        chat.submitNext({QStringLiteral("first"), {}});
        QCOMPARE(chat.queue().texts(), (QStringList{"first", "nine"}));
        chat.setStatus(ai::ChatStatus::Ready);
        QCOMPARE(sent.last(), QStringLiteral("first"));
        chat.setStatus(ai::ChatStatus::Ready);
        chat.setStatus(ai::ChatStatus::Ready);
        chat.submitNext({QStringLiteral("now"), {}});
        QCOMPARE(sent.last(), QStringLiteral("now"));
    }

    void chainOfThoughtIconsFollowTheStatus() {
        ChainOfThought chain;
        ToolCall tool(QStringLiteral("Read"));
        tool.setState(ToolCallState::Running);
        QVERIFY(tool.findChild<TraceLine*>()->findChild<TraceIcon*>()->isSpinning());
        chain.addStep(QStringLiteral("Check"), TraceStatus::Running);
        chain.addStep(QStringLiteral("Read docs"), TraceStatus::Running, {}, TraceGlyph::Globe);
        const auto step = [&](const QString& title) {
            for (auto* line : chain.findChildren<TraceLine*>()) if (line->title() == title) return line;
            return static_cast<TraceLine*>(nullptr);
        };
        QVERIFY(step(QStringLiteral("Check"))->findChild<TraceIcon*>()->isSpinning());
        QVERIFY(!step(QStringLiteral("Read docs"))->findChild<TraceIcon*>()->isSpinning());
        chain.setStepStatus(0, TraceStatus::Idle);
        QCOMPARE(step(QStringLiteral("Check"))->glyph(), TraceGlyph::CircleCheck);
        QVERIFY(!step(QStringLiteral("Check"))->findChild<TraceIcon*>()->isSpinning());
        chain.setStepStatus(0, TraceStatus::Error);
        QCOMPARE(step(QStringLiteral("Check"))->glyph(), TraceGlyph::Alert);
        chain.setStepStatus(1, TraceStatus::Idle);
        QCOMPARE(step(QStringLiteral("Read docs"))->glyph(), TraceGlyph::Globe);
    }

    void reasoningShowsMarkdown() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Reasoning reasoning;
        reasoning.setStreaming(true);
        reasoning.appendReasoningText(QStringLiteral("**Checking"));
        reasoning.appendReasoningText(QStringLiteral(" primes**\n\n- one\n- two"));
        QCOMPARE(reasoning.reasoningText(), QStringLiteral("**Checking primes**\n\n- one\n- two"));
        const auto paragraphs = [&] {
            QList<QLabel*> out;
            for (auto* label : reasoning.findChildren<QLabel*>()) if (label->text().contains(QLatin1String("<p")) || label->text().contains(QLatin1String("<li"))) out << label;
            return out;
        };
        QTextDocument shown;
        QCOMPARE(paragraphs().size(), 2);
        shown.setHtml(paragraphs().first()->text());
        QCOMPARE(shown.firstBlock().text(), QStringLiteral("Checking primes"));
        QCOMPARE(shown.firstBlock().begin().fragment().charFormat().fontWeight(), int(QFont::Bold));

        // More text leaves finished paragraphs alone, and code gets a code block.
        auto* first = paragraphs().first();
        const auto before = first->text();
        reasoning.appendReasoningText(QStringLiteral("\n\nThen:\n\n```cpp\nint x;\n```\n\nDone."));
        QCOMPARE(paragraphs().first(), first);
        QCOMPARE(first->text(), before);
        QCOMPARE(paragraphs().size(), 4);
        QCOMPARE(reasoning.findChild<CodeBlock*>()->code().trimmed(), QStringLiteral("int x;"));
        reasoning.setReasoningText(QStringLiteral("Short."));
        QCOMPARE(paragraphs().size(), 1);
        QVERIFY(reasoning.findChild<CodeBlock*>() == nullptr);
    }

    void reasoningKeepsTheApplicationsChoice() {
        Reasoning reasoning;
        reasoning.setReasoningText(QStringLiteral("A thought."));
        reasoning.setOpen(true);
        reasoning.setStreaming(true);
        reasoning.setStreaming(false);
        QVERIFY(reasoning.isOpen());
    }

    /// Once the person opens or closes the thinking, it stays that way.
    void reasoningKeepsThePersonsChoice() {
        Reasoning kept, closed;
        for (auto* r : {&kept, &closed}) {
            r->show();
            QVERIFY(QTest::qWaitForWindowExposed(r));
            r->setStreaming(true);
            r->appendReasoningText(QStringLiteral("A thought."));
            QCOMPARE(r->title(), QStringLiteral("Thinking"));
            QTest::mouseClick(&r->trigger(), Qt::LeftButton);
        }
        QTest::mouseClick(&kept.trigger(), Qt::LeftButton);
        for (auto* r : {&kept, &closed}) r->setStreaming(false);
        closed.setStreaming(true);
        QVERIFY(kept.isOpen());
        QVERIFY(!closed.isOpen());
    }

    /// Tab stops at reply text only when it holds a link, and marks the link.
    void tabStopsAtLinksInReplies() {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* plain = new AssistantMessage;
        auto* linked = new AssistantMessage;
        layout->addWidget(plain);
        layout->addWidget(linked);
        plain->setMarkdown(QStringLiteral("No links here."));
        linked->setMarkdown(QStringLiteral("See [the site](https://example.com) first."));
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        const auto body = [](AssistantMessage* reply, const QString& text) -> QLabel* {
            for (auto* label : reply->findChildren<QLabel*>())
                if (label->text().contains(text)) return label;
            return nullptr;
        };
        auto* plainLabel = body(plain, QStringLiteral("No links"));
        auto* linkLabel = body(linked, QStringLiteral("the site"));
        QVERIFY(plainLabel && linkLabel);
        QVERIFY(!(plainLabel->focusPolicy() & Qt::TabFocus));
        window.setFocusPolicy(Qt::ClickFocus);
        window.setFocus();
        const auto before = linkLabel->grab().toImage();
        for (int i = 0; i < 12 && !linkLabel->hasFocus(); ++i)
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QVERIFY(linkLabel->hasFocus());
        QCOMPARE(linkLabel->selectedText(), QStringLiteral("the site"));
        QVERIFY(linkLabel->grab().toImage() != before);
    }

    /// Tab goes down the chat as it reads: the reply's link, its buttons, then the prompt, even
    /// though the prompt was made first and a tool card gets its output late.
    void tabFollowsTheChatDownThePage() {
        Chat chat;
        chat.addUserMessage(QStringLiteral("Hello"));
        auto& reply = chat.addAssistantMessage();
        auto* tool = new ToolCall(QStringLiteral("Read"), &reply);
        reply.addTraceWidget(*tool);
        reply.appendText(QStringLiteral("See [the site](https://example.com)."));
        auto* late = new Button(QStringLiteral("Late"), tool);
        tool->addContentWidget(*late);
        tool->setOpen(true);
        chat.resize(600, 600);
        chat.show();
        QVERIFY(QTest::qWaitForWindowActive(&chat));
        QTRY_VERIFY(late->isVisible() && late->height() > 0);
        tool->trigger().setFocus(Qt::TabFocusReason);
        QStringList visited;
        for (int i = 0; i < 20 && !chat.promptInput().isAncestorOf(QApplication::focusWidget()); ++i) {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
            auto* now = QApplication::focusWidget();
            if (now == late) visited << QStringLiteral("late");
            else if (auto* label = qobject_cast<QLabel*>(now)) visited << label->selectedText();
            else if (qobject_cast<Button*>(now) && reply.isAncestorOf(now)) visited << QStringLiteral("action");
        }
        visited.removeDuplicates();
        QCOMPARE(visited, QStringList({QStringLiteral("late"), QStringLiteral("the site"), QStringLiteral("action")}));
        QVERIFY(chat.promptInput().isAncestorOf(QApplication::focusWidget()));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab);
        QVERIFY(!chat.promptInput().isAncestorOf(QApplication::focusWidget()));
    }

    /// A code block in a streamed reply ends up exactly as tall as its code.
    void streamedCodeFitsItsBox() {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* reply = new AssistantMessage;
        layout->addWidget(reply);
        layout->addStretch(1);
        window.resize(500, 500);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto text = QStringLiteral("Before\n\n```cpp\nint x;\n%1\n}\n```\n\nAfter\n")
                              .arg(QStringLiteral("auto value = compute(").repeated(12) + QStringLiteral("\n    step();").repeated(30));
        for (qsizetype i = 0; i < text.size(); i += 4) {
            reply->appendText(text.mid(i, 4));
            if (i % 12 == 0) QTest::qWait(1);
        }
        auto* code = reply->findChild<QPlainTextEdit*>();
        QVERIFY(code);
        const auto spare = [code] {
            return code->viewport()->height() - code->cursorRect(QTextCursor(code->document()->lastBlock())).bottom();
        };
        QTRY_VERIFY(code->horizontalScrollBar()->isVisible());
        QTRY_COMPARE(code->verticalScrollBar()->maximum(), 0);
        QTRY_VERIFY2(spare() >= 0 && spare() < code->fontMetrics().lineSpacing(), qPrintable(QString::number(spare())));
    }

private slots:
    void recordOpenedUrl(const QUrl& url) {
        if (openedUrls_) *openedUrls_ << url.toString();
    }

private:
    QStringList* openedUrls_ = nullptr;
};

QTEST_MAIN(AiTest)
#include "ai_test.moc"
