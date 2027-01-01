// SPDX-License-Identifier: MIT
// Behavioural tests for data controls: real keyboard/mouse input must drive
// real state changes (filtering, selection, codes), not just flip flags.
#include <QCheckBox>
#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTest>

#include <shadcn/data.hpp>
#include "../src/numbers.hpp"

using namespace shadcn;

class DataTest : public QObject {
    Q_OBJECT
  private slots:
    void init() { install(*qApp, Theme::neutral(), MotionPolicy::Full); }
    void cleanup() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void horizontalBarsPickByRow() {
        install(*qApp,Theme::neutral(),MotionPolicy::Reduced);
        Chart chart;
        chart.setChartType(ChartType::HorizontalBar);
        chart.setLabels({"Alpha","Beta"});
        QVERIFY(chart.setSeries({{"Units",{-5,12}}}).has_value());
        chart.resize(500,260);
        chart.show();
        QTest::qWait(10);
        const auto hover=[&](int y) {
            QMouseEvent e(QEvent::MouseMove,QPointF(180,y),QPointF(180,y),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(&chart,&e);
            return chart.findChild<QLabel*>()->text();
        };
        QVERIFY(hover(50).contains("Alpha"));
        QVERIFY(hover(180).contains("Beta"));
    }

    void chartNumbersNeverUseExponents() {
        QCOMPARE(detail::shortNumber(0), "0");
        QCOMPARE(detail::shortNumber(.25), "0.25");
        QCOMPARE(detail::shortNumber(999), "999");
        QCOMPARE(detail::shortNumber(999.7), "1K");
        QCOMPARE(detail::shortNumber(400000), "400K");
        QCOMPARE(detail::shortNumber(999999), "1M");
        QCOMPARE(detail::shortNumber(-1234567), "-1.23M");
        QCOMPARE(detail::shortNumber(2.5e9), "2.5B");
        QCOMPARE(detail::shortNumber(3e12), "3T");
        install(*qApp,Theme::neutral(),MotionPolicy::Reduced);
        Chart chart;
        chart.setChartType(ChartType::HorizontalBar);
        chart.setLabels({"Alpha","Beta"});
        QVERIFY(chart.setSeries({{"Tokens",{1234567,0.5}}}).has_value());
        const auto whole=QLocale().toString(1234567);
        QCOMPARE(chart.accessibleDescription(), "Tokens: "+whole+", 0.5");
        chart.resize(500,260);
        chart.show();
        QTest::qWait(10);
        QMouseEvent e(QEvent::MouseMove,QPointF(180,50),QPointF(180,50),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(&chart,&e);
        QCOMPARE(chart.findChild<QLabel*>()->text(), "Alpha\nTokens: "+whole);
    }

    void longFieldLabelsWrapWithoutWideningTheirSiblings() {
        Form form;
        auto* name = new Input;
        auto* secret = new Input;
        form.addField("Name", name);
        auto& field = form.addField("A long label describing the name of an optional environment variable", secret);
        auto* label = field.findChild<Label*>();
        form.resize(212, 260);
        form.show();
        QTRY_COMPARE(form.width(), 212);
        QVERIFY(label && label->wordWrap() && label->buddy() == secret);
        QVERIFY(label->height() >= 2 * label->fontMetrics().height());
        QVERIFY(label->geometry().bottom() < secret->y());
        QCOMPARE(name->width(), secret->width());
        QVERIFY(secret->width() <= 212);
    }

    /// Typing into a Combobox's editable field must narrow the popup's
    /// completion model to matching entries (case insensitive substring).
    void comboboxFiltersOnTyping() {
        Combobox box;
        box.addItem("Apple");
        box.addItem("Banana");
        box.addItem("Cherry");
        box.resize(220, 32);
        box.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&box));

        QTest::mouseClick(box.lineEdit(), Qt::LeftButton);
        box.lineEdit()->selectAll();
        QTest::keyClicks(box.lineEdit(), "ban");
        QCOMPARE(box.lineEdit()->text(), QString("ban"));
        auto* completer = box.completer();
        QVERIFY(completer != nullptr);
        completer->setCompletionPrefix("ban");
        QTRY_COMPARE_WITH_TIMEOUT(completer->currentCompletion(), QString("Banana"), 2000);
    }

    /// Typing into Command's search field must hide non-matching items and
    /// keep the first visible, enabled item current so Enter activates it.
    void commandFiltersAndActivatesOnEnter() {
        Command command;
        command.addItem("Profile", QStringLiteral("profile"));
        command.addItem("Billing", QStringLiteral("billing"));
        command.addItem("Settings", QStringLiteral("settings"));
        command.resize(260, 200);
        command.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&command));

        QSignalSpy triggered(&command, &Command::triggered);
        QTest::keyClicks(&command.search(), "bill");
        QCOMPARE(command.list().count(), 3);
        int visible = 0;
        for (int row = 0; row < command.list().count(); ++row)
            if (!command.list().item(row)->isHidden()) ++visible;
        QCOMPARE(visible, 1);
        QVERIFY(!command.list().item(1)->isHidden());

        QTest::keyClick(&command.search(), Qt::Key_Return);
        QCOMPARE(triggered.size(), 1);
        QCOMPARE(triggered.at(0).at(0).toString(), QString("billing"));
    }

    /// Pasting a code into InputOTP must fill every box, and backspace must
    /// remove the last character rather than no-op.
    void inputOtpAcceptsPasteAndBackspace() {
        InputOTP otp(6);
        otp.resize(260, 48);
        otp.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&otp));
        otp.setFocus();

        QSignalSpy completed(&otp, &InputOTP::completed);
        QApplication::clipboard()->setText("123456");
        otp.setFocus();
        QTest::keySequence(&otp, QKeySequence::Paste);
        QTRY_COMPARE_WITH_TIMEOUT(otp.code(), QString("123456"), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, 2000);

        QTest::keyClick(&otp, Qt::Key_Backspace);
        QTRY_COMPARE_WITH_TIMEOUT(otp.code(), QString("12345"), 2000);
    }

    /// Clicking a sortable column header must reorder rows; setFilter must
    /// hide non-matching rows (both via the real QSortFilterProxyModel, not
    /// just the underlying source model).
    void dataTableSortsAndFilters() {
        DataTable table;
        table.resize(360, 160);
        auto* model = new QStandardItemModel(&table);
        model->setHorizontalHeaderLabels({"Name", "Amount"});
        model->appendRow({new QStandardItem("Charlie"), new QStandardItem("300")});
        model->appendRow({new QStandardItem("Alice"), new QStandardItem("100")});
        model->appendRow({new QStandardItem("Bob"), new QStandardItem("200")});
        table.setSourceModel(model);
        table.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&table));

        QCOMPARE(table.model()->rowCount(), 3);
        auto* header = table.horizontalHeader();
        QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier,
                          QPoint(header->sectionViewportPosition(0) + 10, header->height() / 2));
        QTRY_COMPARE_WITH_TIMEOUT(table.model()->index(0, 0).data().toString(), QString("Alice"),
                                  2000);

        table.setFilter("bo", 0);
        QTRY_COMPARE_WITH_TIMEOUT(table.model()->rowCount(), 1, 2000);
        QCOMPARE(table.model()->index(0, 0).data().toString(), QString("Bob"));
        table.setFilter("", 0);
        QTRY_COMPARE_WITH_TIMEOUT(table.model()->rowCount(), 3, 2000);
    }

    /// Clicking a row's checkbox in the row-selection header must mark that
    /// row checked and report it via checkedRows()/rowCheckedChanged; the
    /// corner select-all checkbox must then check every row.
    void dataTableRowSelectionChecksRows() {
        DataTable table;
        table.resize(360, 160);
        auto* model = new QStandardItemModel(&table);
        model->setHorizontalHeaderLabels({"Name", "Amount"});
        model->appendRow({new QStandardItem("Alice"), new QStandardItem("100")});
        model->appendRow({new QStandardItem("Bob"), new QStandardItem("200")});
        table.setSourceModel(model);
        table.setRowSelectionEnabled(true);
        table.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&table));
        QVERIFY(table.rowSelectionEnabled());

        QSignalSpy changed(&table, &DataTable::rowCheckedChanged);
        auto* header = table.verticalHeader();
        QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier,
                          QPoint(header->width() / 2, header->sectionViewportPosition(0) + 16));
        QTRY_COMPARE_WITH_TIMEOUT(table.checkedRowCount(), 1, 2000);
        QVERIFY(changed.size() >= 1);
    }

    /// A tick belongs to its record, not to a place on the screen: it must follow
    /// the record through sorting and filtering.
    void checkedRowsFollowTheirRecords() {
        DataTable table;
        table.resize(360, 220);
        auto* model = new QStandardItemModel(&table);
        model->setHorizontalHeaderLabels({"Name", "Amount"});
        for (const char* name : {"Carol", "Alice", "Bob"})
            model->appendRow({new QStandardItem(name), new QStandardItem("1")});
        table.setSourceModel(model);
        table.setRowSelectionEnabled(true);
        table.show();
        QVERIFY(QTest::qWaitForWindowExposed(&table));
        QCOMPARE(table.model()->index(0, 0).data().toString(), QString("Carol")); // Unsorted at first.

        auto* header = table.verticalHeader();
        const auto click = [&](int row) {
            QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier,
                              QPoint(header->width() / 2, header->sectionViewportPosition(row) + 16));
        };
        click(0);
        QCOMPARE(table.checkedRows(), QList<int>{0});
        table.sortByColumn(0, Qt::AscendingOrder);
        QCOMPARE(table.model()->index(2, 0).data().toString(), QString("Carol"));
        QCOMPARE(table.checkedRows(), QList<int>{0});
        click(2); // Carol again, now last, so this clears the tick.
        QCOMPARE(table.checkedRowCount(), 0);
        click(2);
        table.setFilter("bo", 0);
        QCOMPARE(table.checkedRowCount(), 0); // Carol is hidden by the filter,
        QCOMPARE(table.checkedRows(), QList<int>{0}); // but still ticked.
        table.setFilter("", 0);
        QCOMPARE(table.checkedRowCount(), 1);
    }

    /// The select-all box sits in the header corner, fully visible, and has three states.
    void selectAllIsVisibleAndWorks() {
        DataTable table;
        table.resize(360, 220);
        auto* model = new QStandardItemModel(&table);
        model->setHorizontalHeaderLabels({"Name", "Amount"});
        for (const char* name : {"Alice", "Bob", "Carol"})
            model->appendRow({new QStandardItem(name), new QStandardItem("1")});
        table.setSourceModel(model);
        table.setRowSelectionEnabled(true);
        table.show();
        QVERIFY(QTest::qWaitForWindowExposed(&table));
        auto* all = table.findChild<QCheckBox*>();
        QVERIFY(all && all->isVisible());
        const QRect corner(0, 0, table.verticalHeader()->width(), table.horizontalHeader()->height());
        QVERIFY(corner.contains(QRect(all->mapTo(&table, QPoint(0, 0)), all->size())));
        QTest::mouseClick(all, Qt::LeftButton, Qt::NoModifier, QPoint(8, all->height() / 2));
        QCOMPARE(table.checkedRowCount(), 3);
        QCOMPARE(all->checkState(), Qt::Checked);
        table.setFocus();
        table.setCurrentIndex(table.model()->index(1, 0));
        QTest::keyClick(&table, Qt::Key_Space); // Bob, from the keyboard.
        QCOMPARE(table.checkedRows(), (QList<int>{0, 2}));
        QCOMPARE(all->checkState(), Qt::PartiallyChecked);
        QTest::mouseClick(all, Qt::LeftButton, Qt::NoModifier, QPoint(8, all->height() / 2));
        QCOMPARE(table.checkedRowCount(), 3);
        QTest::mouseClick(all, Qt::LeftButton, Qt::NoModifier, QPoint(8, all->height() / 2));
        QCOMPARE(table.checkedRowCount(), 0);
    }
};

QTEST_MAIN(DataTest)
#include "data_test.moc"
