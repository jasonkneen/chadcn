// SPDX-License-Identifier: MIT
// Interaction tests for Dialog and Popover: the two primitives every other
// overlay (AlertDialog, Sheet, Drawer, Tooltip, HoverCard) builds on. A stuck
// opacity effect or a popup that never shows is invisible in a reduced-motion
// screenshot, so these run the real fade under MotionPolicy::Full and assert
// on end state with QTRY_*, not fixed waits.
#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

#include <shadcn/overlays.hpp>

using namespace shadcn;

class OverlaysTest : public QObject {
    Q_OBJECT
  private slots:
    void init() { install(*qApp, Theme::neutral(), MotionPolicy::Full); }
    void cleanup() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    /// While the theme is replaced, the outgoing style still watches open tooltips. Each
    /// used to undo the other's colours until the stack ran out.
    void twoStylesDoNotFightOverATooltip() {
        Style outgoing(Theme::neutral(ColorMode::Dark));
        QLabel tip(QStringLiteral("tip"), nullptr, Qt::ToolTip);
        outgoing.polish(&tip);
        QApplication::style()->polish(&tip);
        auto palette = tip.palette();
        palette.setColor(QPalette::ToolTipBase, Qt::red);
        tip.setPalette(palette);
        QCOMPARE(tip.palette().color(QPalette::ToolTipBase),
                 QApplication::palette().color(QPalette::ToolTipBase));
    }

    void dialogRemeasuresWrappedContent() {
        install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
        QWidget owner;
        owner.resize(640, 780);
        owner.show();
        Dialog dialog(&owner);
        dialog.setContentWidth(440);
        dialog.setTitle("Select permissions");
        auto* label = new QLabel("Ask first");
        label->setWordWrap(true);
        dialog.content().addWidget(label);
        dialog.footer().addWidget(new QPushButton("Done"));
        dialog.open();
        QTRY_VERIFY(label->isVisible());
        const auto initialHeight = dialog.panel().height();
        label->setText(QStringLiteral("Check permissions before each operation. ").repeated(5));
        QTRY_VERIFY(dialog.panel().height() > initialHeight);
        const auto wideHeight = dialog.panel().height();
        owner.resize(320, 780);
        QTRY_COMPARE(dialog.panel().width(), 288);
        QTRY_VERIFY(dialog.panel().height() > wideHeight);
        QTRY_VERIFY(label->height() >= label->heightForWidth(label->width()));
        owner.resize(640, 780);
        QTRY_COMPARE(dialog.panel().height(), wideHeight);
        label->setText("Ask first");
        QTRY_COMPARE(dialog.panel().height(), initialHeight);
        dialog.reject();
    }

    /// open() must show the dialog, and Escape must actually close it once the
    /// closing fade finishes -- not just flag it as closing forever.
    void dialogOpensAndEscapeCloses() {
        Dialog dialog;
        dialog.setTitle("Delete file?");
        dialog.resize(360, 200);
        dialog.open();
        QTRY_VERIFY(dialog.isVisible());

        QSignalSpy finished(&dialog, &QDialog::finished);
        QTest::keyClick(&dialog, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!dialog.isVisible(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2000);
        QCOMPARE(finished.at(0).at(0).toInt(), static_cast<int>(QDialog::Rejected));
    }

    /// A rapid reopen while the close fade is still running must not leave the
    /// dialog faded out but technically "visible", nor hide it right back out.
    void reopeningDuringCloseCancelsTheFade() {
        Dialog dialog;
        dialog.resize(300, 160);
        dialog.open();
        QTRY_VERIFY(dialog.isVisible());
        dialog.reject();
        dialog.open();
        QTRY_VERIFY_WITH_TIMEOUT(dialog.isVisible(), 2000);
        // Give any leftover close animation a chance to fire; it must not hide us.
        QTest::qWait(250);
        QVERIFY(dialog.isVisible());
    }

    /// AlertDialog is not dismissed by an outside click, and its Cancel button
    /// gets the initial focus so Enter cannot accidentally confirm destruction.
    void alertDialogFocusesCancelAndIgnoresOutsideClick() {
        AlertDialog dialog;
        dialog.resize(320, 180);
        dialog.open();
        QTRY_VERIFY(dialog.isVisible());
        QTRY_VERIFY(dialog.cancelButton().hasFocus());

        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
        QCoreApplication::processEvents();
        QVERIFY2(dialog.isVisible(), "an outside click dismissed the alert dialog");
    }

    /// showFor must place and show the popup, and Escape must hide it again.
    void popoverShowsForAnchorAndEscapeHides() {
        QWidget owner;
        owner.resize(200, 100);
        auto* anchor = new QPushButton("Open", &owner);
        owner.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&owner));

        Popover popover;
        popover.content().addWidget(new QPushButton("Item"));
        popover.showFor(*anchor);
        QTRY_VERIFY(popover.isVisible());

        QTest::keyClick(&popover, Qt::Key_Escape);
        QTRY_VERIFY(!popover.isVisible());
    }
};

QTEST_MAIN(OverlaysTest)
#include "overlays_test.moc"
