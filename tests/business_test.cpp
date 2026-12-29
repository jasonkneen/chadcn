// SPDX-License-Identifier: MIT
#include <shadcn/business.hpp>
#include <shadcn/controls.hpp>

#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class BusinessTest : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void pipelineMovesAndUndo() {
        CrmPipeline crm;
        const CrmPipeline::Deal deal{"a", "<b>Forma</b>", "Alex", "alex@example.com", 12345};
        QVERIFY(crm.setDeals({deal}));
        QVERIFY(!crm.setDeals({deal, deal}));
        QCOMPARE(crm.totalCents(), 12345);
        QSignalSpy moved(&crm, &CrmPipeline::dealMoved);
        QAbstractButton* card = nullptr;
        for (auto* button : crm.findChildren<QAbstractButton*>())
            if (button->accessibleName().startsWith(deal.name)) card = button;
        QVERIFY(card);
        QTest::keyClick(card, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(moved.count(), 1);
        QCOMPARE(crm.deals().first().stage, CrmPipeline::Stage::Proposal);
        QTest::keyClick(card, Qt::Key_Return);
        QCOMPARE(crm.selectedId(), deal.id);
        for (auto* label : crm.findChildren<QLabel*>())
            if (label->text() == deal.name) QCOMPARE(label->textFormat(), Qt::PlainText);
        crm.setSearch("missing");
        QVERIFY(card->isHidden());
        crm.setSearch("ALEX@");
        QVERIFY(!card->isHidden());
        crm.setContactsVisible(true);
        QVERIFY(crm.removeDeal(deal.id));
        QCOMPARE(crm.totalCents(), 0);
        QVERIFY(crm.undoDelete());
        QVERIFY(!crm.undoDelete());
        QCOMPARE(crm.totalCents(), deal.cents);
        QCOMPARE(crm.deals().first().stage, CrmPipeline::Stage::Proposal);
    }

    void localReplyAndFolders() {
        MailWorkspace mail;
        using enum MailWorkspace::Folder;
        const MailWorkspace::Message original{"one", "Alex", "alex@example.com", "Review", "Look here", true};
        QVERIFY(mail.setMessages({original}));
        QVERIFY(!mail.setMessages({original, original}));
        QCOMPARE(mail.unreadCount(), 1);
        QVERIFY(mail.selectMessage("one"));
        QCOMPARE(mail.unreadCount(), 0);
        QVERIFY(mail.setArchived("one", true));
        QCOMPARE(mail.messages().first().folder, Archive);
        mail.setFolder(Archive);
        QVERIFY(mail.reply("one"));
        auto* editor = mail.findChild<Textarea*>();
        QVERIFY(editor);
        Button* send = nullptr;
        for (auto* button : mail.findChildren<Button*>())
            if (button->text() == "Send") send = button;
        QVERIFY(send);
        QVERIFY(!send->isEnabled());
        QSignalSpy sent(&mail, &MailWorkspace::messageAddedToSent);
        editor->setPlainText("<img> Thanks!");
        send->click();
        QCOMPARE(sent.count(), 1);
        QCOMPARE(mail.folder(), Sent);
        const auto copy = mail.messages().first();
        QCOMPARE(copy.email, original.email);
        QCOMPARE(copy.threadId, original.id);
        QCOMPARE(copy.subject, QStringLiteral("Re: Review"));
        QCOMPARE(copy.body, editor->toPlainText());
        QVERIFY(!mail.setArchived(copy.id, true));
        QVERIFY(mail.setArchived(original.id, false));
        QCOMPARE(mail.messages().last().folder, Inbox);
    }
};

QTEST_MAIN(BusinessTest)
#include "business_test.moc"
