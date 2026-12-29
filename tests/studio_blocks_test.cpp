// SPDX-License-Identifier: MIT
#include <shadcn/studio_blocks.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/overlays.hpp>
#include <QJsonArray>
#include <QtTest>

using namespace shadcn;

class StudioBlocksTest : public QObject {
    Q_OBJECT
private slots:
    void nestedSchema() {
        SchemaBuilder builder;
        QSignalSpy changes(&builder, &SchemaBuilder::schemaChanged);
        QVERIFY(builder.setJson(R"({"type":"object","required":["rows"],"properties":{
          "rows":{"type":"array","items":{"type":"object","properties":{
            "status":{"type":"string","enum":["open","closed"]}}}}}})"));
        for (auto* field : builder.findChildren<Input*>())
            if (field->text() == "open") field->setText("pending");
        const auto valid = builder.schema();
        QCOMPARE(valid["properties"]["rows"]["items"]["properties"]["status"]["enum"][0].toString(), "pending");
        QCOMPARE(valid["required"][0].toString(), "rows");
        QCOMPARE(changes.size(), 2);
        QVERIFY(!builder.setJson(R"({"type":"object","properties":{"x":{"type":"number","min":1}}})"));
        QVERIFY(!builder.setJson(R"({"type":"object","properties":{},"required":["x"]})"));
        QVERIFY(!builder.setJson("{"));
        QVERIFY(!builder.validationError().isEmpty());
        QCOMPARE(builder.schema(), valid);
        QCOMPARE(changes.size(), 2);
        QVERIFY(builder.setSchema(valid));
    }
    void contextPicker() {
        AIChatBar bar;
        bar.resize(320, 240);
        bar.show();
        for (auto* button : bar.findChildren<Button*>())
            if (button->accessibleName() == "Add context") button->click();
        auto* popup = bar.findChild<Popover*>();
        QVERIFY(popup && popup->isVisible());
        auto pick = [popup](const QString& query) {
            for (auto* menu : popup->findChildren<Command*>()) {
                if (!menu->isVisible()) continue;
                menu->search().setText(query);
                QTest::keyClick(&menu->search(), Qt::Key_Return);
                return true;
            }
            return false;
        };
        QVERIFY(pick("Flow"));
        QVERIFY(pick("Incident"));
        QCOMPARE(bar.draft().context.size(), 1);
        QCOMPARE(bar.draft().context.first().label, "Incident escalation");
    }
    void sendAndQueue() {
        AIChatBar bar;
        QList<AIChatBar::Message> sent;
        connect(&bar, &AIChatBar::submitted, this, [&](const auto& msg) { sent.append(msg); });
        bar.submit();
        QVERIFY(sent.isEmpty());
        bar.addContext({"Flow", "Incident escalation"});
        bar.addContext({"Flow", "Incident escalation"});
        bar.editor().setPlainText("  first  ");
        QTest::keyClick(&bar.editor(), Qt::Key_Return);
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent.first().text, "first");
        QCOMPARE(sent.first().context.size(), 1);
        QVERIFY(bar.draft().context.isEmpty());
        bar.setBusy(true);
        QVERIFY(bar.selectModel("kimi-k3", "Max"));
        bar.addFiles({"notes.txt"});
        bar.submit();
        QCOMPARE(bar.queuedCount(), 1);
        QVERIFY(bar.selectModel("fable-5"));
        bar.setBusy(false);
        QCOMPARE(sent.size(), 2);
        QCOMPARE(sent.last().model, "kimi-k3");
        QCOMPARE(sent.last().effort, "Max");
        QCOMPARE(sent.last().files, QStringList{"notes.txt"});
    }
    void taskProgress() {
        AITodoList tasks;
        tasks.setAutoPlay(false);
        QSignalSpy completed(&tasks, &AITodoList::completed);
        tasks.setFolded(true);
        QVERIFY(tasks.isFolded());
        tasks.setCompletedCount(2);
        QCOMPARE(completed.size(), 0);
        tasks.setCompletedCount(3);
        tasks.setCompletedCount(4);
        QCOMPARE(completed.size(), 1);
        tasks.restart();
        QCOMPARE(tasks.completedCount(), 0);
        QVERIFY(!tasks.isFolded());
    }
};
QTEST_MAIN(StudioBlocksTest)
#include "studio_blocks_test.moc"
