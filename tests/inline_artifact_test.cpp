// SPDX-License-Identifier: MIT
#include <shadcn/inline_artifact.hpp>
#include <QSignalSpy>
#include <QSyntaxHighlighter>
#include <QTest>

using namespace shadcn;
class InlineArtifactTest final : public QObject {
    Q_OBJECT
private slots:
    void sourceAndTickets() {
        InlineArtifact card;
        QSignalSpy runs(&card,&InlineArtifact::runRequested);
        card.setSource("int main() {}", "entry.cpp");
        QCOMPARE(card.title(),QString("entry.cpp"));
        QVERIFY(runs.isEmpty());
        card.run();
        card.run();
        QCOMPARE(runs.size(),1);
        const auto ticket=runs.first().first().toULongLong();
        QVERIFY(card.isRunning());
        card.editor().appendPlainText("// changed");
        QVERIFY(!card.isRunning());
        QVERIFY(!card.finish(ticket,{"stale"}));
        card.run();
        QVERIFY(card.finish(runs.last().first().toULongLong(),{"42"}));
        QCOMPARE(card.result().output,QString("42"));
        QSignalSpy edits(&card,&InlineArtifact::sourceChanged);
        auto* highlighter=card.editor().findChild<QSyntaxHighlighter*>();
        QVERIFY(highlighter);
        highlighter->rehighlight();
        QVERIFY(edits.isEmpty());
        QCOMPARE(card.result().output,QString("42"));
        QVERIFY(!card.finish(ticket,{"late"}));
        card.setSourceVisible(false);
        QVERIFY(card.editor().isHidden());
        QVERIFY(!card.runButton().isHidden());
    }
    void renderedView() {
        InlineArtifact card;
        QSignalSpy runs(&card,&InlineArtifact::runRequested);
        card.setResult({"<div><h2>Hello</h2><Button>OK</Button></div>"});
        const auto* preview=card.findChild<JsxPreview*>();
        QVERIFY(preview && preview->error().isEmpty());
        QVERIFY(preview->findChild<Button*>());
        card.setResult({{},"missing semicolon",{},-1});
        QVERIFY(preview->isHidden());
        QVERIFY(runs.isEmpty());
    }
};
QTEST_MAIN(InlineArtifactTest)
#include "inline_artifact_test.moc"
