// SPDX-License-Identifier: MIT
#include <shadcn/billing.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace shadcn;

class BillingTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void organizeMetricsByKeyboard() {
        KpiBoard board;
        board.setMetrics({{"one", "<b>First</b>", {5, 10}, {4, 6}}, {"two", "Second", {2, 3}}});
        QSignalSpy order(&board, &KpiBoard::orderChanged);
        QSignalSpy visibility(&board, &KpiBoard::visibilityChanged);
        auto* picker = board.findChild<Select*>();
        auto* show = board.findChild<Checkbox*>();
        QVERIFY(picker && show);
        board.resize(320, 640);
        board.show();
        QTest::keyClick(picker, Qt::Key_Down);
        QCOMPARE(picker->currentIndex(), 1);
        QTest::keyClick(show, Qt::Key_Space);
        QCOMPARE(visibility.size(), 1);
        QVERIFY(!board.metrics().at(1).visible);
        board.moveMetric(1, 0);
        QCOMPARE(order.size(), 1);
        QCOMPARE(order.first().first().toStringList(), QStringList({"two", "one"}));
        QCOMPARE(picker->currentIndex(), 0);
        QVERIFY(!show->isChecked());
        QTest::keyClick(show, Qt::Key_Space);
        QVERIFY(board.metrics().first().visible);
        board.moveMetric(0, -1);
        QCOMPARE(order.size(), 1);
        QVERIFY(board.minimumSizeHint().width() <= 320);
        QVERIFY(board.heightForWidth(320) > board.heightForWidth(900));
    }

    void partialCreditAndRounding() {
        InvoiceCredit editor;
        editor.setLines({{"First", 3, 105, 1000}, {"Second", 2, 250, 500, 800, false}});
        QCOMPARE(editor.invoiceTotals().subtotalCents, 815);
        QCOMPARE(editor.invoiceTotals().taxCents, 57);
        QCOMPARE(editor.lines().at(1).creditCents, 500);
        QCOMPARE(editor.creditTotals().totalCents(), 347);
        editor.setLine(0, {"First", 3, 105, 1000, 125});
        QCOMPARE(editor.creditTotals().totalCents(), 138);
        QSignalSpy issued(&editor, &InvoiceCredit::creditIssued);
        editor.setCreditMode(true);
        editor.issueCredit();
        editor.issueCredit();
        QCOMPARE(issued.size(), 1);
        QCOMPARE(issued.first().first().toLongLong(), 138);
        editor.setLine(0, {"First", 1, 0});
        QCOMPARE(editor.creditTotals().totalCents(), 138);
        editor.editCredit();
        editor.setLine(0, {"First", 1, 0});
        editor.issueCredit();
        QVERIFY(!editor.isIssued());
        QCOMPARE(issued.size(), 1);
    }

    void editInvoiceAndCreditFields() {
        InvoiceCredit editor;
        editor.setLines({{"Paper", 1, 200, 2500}});
        editor.resize(320, 600);
        editor.show();
        Input* qty = nullptr;
        Input* amount = nullptr;
        for (auto* input : editor.findChildren<Input*>()) {
            if (input->accessibleName().startsWith("Qty")) qty = input;
            if (input->accessibleName() == "Credit amount for Paper") amount = input;
        }
        QVERIFY(qty && amount);
        qty->selectAll();
        QTest::keyClicks(qty, "3");
        QCOMPARE(editor.invoiceTotals().totalCents(), 750);
        editor.setCreditMode(true);
        amount->selectAll();
        QTest::keyClicks(amount, "1.25");
        QCOMPARE(editor.creditTotals().totalCents(), 156);
        auto* pick = editor.findChild<Checkbox*>();
        QVERIFY(pick);
        QTest::keyClick(pick, Qt::Key_Space);
        QCOMPARE(editor.creditTotals().totalCents(), 0);
        QVERIFY(!amount->isEnabled());
        QVERIFY(editor.minimumSizeHint().width() <= 320);
    }

    void previewDoesNotChangeSubscription() {
        BillingSettings settings;
        auto& plans = settings.pricing();
        plans.setPlans({{"a", "Small", 1000, 800}, {"b", "Large", 2000, 1500}});
        QSignalSpy changed(&plans, &PricingPlans::planChanged);
        plans.selectPlan("a");
        settings.setCanceled(true);
        plans.setCycle(BillingCycle::Yearly);
        QCOMPARE(plans.selectedCycle(), BillingCycle::Monthly);
        QVERIFY(settings.isCanceled());
        plans.selectPlan("a");
        QCOMPARE(plans.selectedCycle(), BillingCycle::Yearly);
        QVERIFY(!settings.isCanceled());
        plans.selectPlan("a");
        plans.selectPlan("missing");
        QCOMPARE(changed.size(), 2);
        plans.selectPlan("b");
        QCOMPARE(plans.selectedPlan(), "b");
        plans.setPlans({});
        QVERIFY(plans.selectedPlan().isEmpty());
        settings.setBillingEmail("  name@example.org  ");
        QCOMPARE(settings.billingEmail(), "name@example.org");
    }
};

QTEST_MAIN(BillingTest)
#include "billing_test.moc"
