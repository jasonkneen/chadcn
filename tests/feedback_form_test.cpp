// SPDX-License-Identifier: MIT
#include <shadcn/controls.hpp>
#include <shadcn/feedback_form.hpp>

#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class FeedbackFormTest : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void validatesBeforeSubmitting() {
        FeedbackForm form;
        QSignalSpy sent(&form, &FeedbackForm::submitted);
        auto* message = form.findChild<Textarea*>();
        auto* email = form.findChild<Input*>();
        message->setPlainText("  \n ");
        form.submit();
        QCOMPARE(sent.count(), 0);
        QVERIFY(message->isInvalid());

        message->setPlainText("Nice");
        email->setText("nope");
        form.submit();
        QCOMPARE(sent.count(), 0);
        QVERIFY(!message->isInvalid());

        // Rating and email are both optional.
        email->clear();
        form.submit();
        QCOMPARE(sent.count(), 1);
        QCOMPARE(form.entry(), (FeedbackForm::Entry{0, "Nice", ""}));
    }

    void failureKeepsDraftAndSuccessResets() {
        FeedbackForm form;
        form.show();
        QSignalSpy sent(&form, &FeedbackForm::submitted);
        auto* message = form.findChild<Textarea*>();
        form.findChild<ToggleGroup*>()->toggles().at(3)->click();
        message->setPlainText(" Nice ");
        form.findChild<Input*>()->setText("ada@example.com");
        const FeedbackForm::Entry expected{4, "Nice", "ada@example.com"};

        form.submit();
        form.submit(); // Locked until finish().
        QCOMPARE(sent.count(), 1);
        QCOMPARE(sent.first().first().value<FeedbackForm::Entry>(), expected);
        QVERIFY(form.isSubmitting());
        QVERIFY(!message->isEnabled());

        form.finish("You are offline.");
        QVERIFY(message->isEnabled());
        QVERIFY(form.findChild<Alert*>()->isVisible());
        QCOMPARE(form.entry(), expected);

        form.submit();
        QCOMPARE(sent.count(), 2);
        QVERIFY(!form.findChild<Alert*>()->isVisible());
        form.finish();
        QVERIFY(!message->isVisible());
        form.submit(); // Already delivered.
        QCOMPARE(sent.count(), 2);

        form.findChild<Empty*>()->findChild<Button*>()->click();
        QVERIFY(message->isVisible());
        QCOMPARE(form.entry(), FeedbackForm::Entry{});
    }
};

QTEST_MAIN(FeedbackFormTest)
#include "feedback_form_test.moc"
