// SPDX-License-Identifier: MIT
// Behavioural test for Toast: it must really auto-dismiss on its own timer,
// and hovering it must really pause that timer rather than just reporting
// paused() while still counting down underneath.
#include <QApplication>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QScrollBar>
#include <QLabel>
#include <QTest>

#include <shadcn/feedback.hpp>
#include <shadcn/navigation.hpp>

using namespace shadcn;

class FeedbackTest : public QObject {
    Q_OBJECT
  private slots:
    void init() { install(*qApp, Theme::neutral(), MotionPolicy::Full); }
    void cleanup() { install(*qApp, Theme::neutral(), MotionPolicy::Reduced); }

    void notificationsStayInsideNarrowWindows() {
        QWidget host;
        host.resize(320, 450);
        Sonner sonner;
        sonner.attachTo(host, ToastPosition::BottomRight);
        host.show();
        sonner.showToast("Saved", "Your changes were saved.");
        QTRY_COMPARE(sonner.width(), 288);
        QVERIFY(host.rect().contains(sonner.geometry()));
        host.resize(920, 640);
        QTRY_COMPARE(sonner.width(), 360);
        QVERIFY(host.rect().contains(sonner.geometry()));
    }

    /// A toast added to a Sonner host with a short duration must emit
    /// dismissed() and be removed from the stack on its own, without any
    /// user interaction, exercising the real production path (Sonner parents
    /// each Toast as a child and resumes it after showing, unlike a bare
    /// top-level Toast which can briefly self-pause on its own first show).
    void sonnerToastAutoDismissesAfterDuration() {
        QWidget host;
        host.resize(400, 300);
        Sonner sonner(&host);
        host.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&host));

        const auto id = sonner.showToast("Saved", "Your changes were saved.", ToastType::Success, 80);
        QCOMPARE(sonner.toastCount(), 1);

        QSignalSpy removed(&sonner, &Sonner::toastRemoved);
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 2000);
        QCOMPARE(removed.at(0).at(0).toInt(), id);
        QCOMPARE(sonner.toastCount(), 0);
    }

    /// Hovering (pause()) must stop the countdown; once resumed, it must
    /// still fire, proving the pause genuinely suspended the timer rather
    /// than being cosmetic.
    void toastPauseSuspendsAndResumeContinuesCountdown() {
        QWidget host;
        host.resize(400, 300);
        host.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&host));

        Toast toast(2, "Uploading", "", &host);
        toast.setDuration(150);
        toast.resize(300, 60);
        toast.show();

        QSignalSpy dismissed(&toast, &Toast::dismissed);
        toast.pause();
        QVERIFY(toast.isPaused());
        QTest::qWait(300);
        QCOMPARE(dismissed.size(), 0);

        toast.resume();
        QVERIFY(!toast.isPaused());
        QTRY_COMPARE_WITH_TIMEOUT(dismissed.size(), 1, 2000);
    }

    /// A bubble fits short text, wraps long text at 80% of the width, and sits on its own side.
    void bubbleFitsItsText() {
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* brief = new Bubble("Hello", &host);
        brief->setAlign(BubbleAlign::End);
        auto* wordy = new Bubble(QString("many words here ").repeated(30), &host);
        layout->addWidget(brief);
        layout->addWidget(wordy);
        layout->addStretch();
        host.resize(600, 500);
        host.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&host));
        QVERIFY(brief->bubbleRect().width() < 120);
        QCOMPARE(brief->bubbleRect().right() + 1, brief->width());
        QCOMPARE(wordy->bubbleRect().left(), 0);
        QCOMPARE(wordy->bubbleRect().width(), 480);
        const auto* text = wordy->findChild<QLabel*>();
        QVERIFY(text->height() >= text->heightForWidth(text->width()));
        host.resize(300, 700);
        QTRY_COMPARE(wordy->bubbleRect().width(), 240);
        QTRY_VERIFY(text->height() >= text->heightForWidth(text->width()));
    }

    /// Parts of a message that are not used take no room.
    void messageLeavesNoGapForUnusedParts() {
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* message = new Message(&host);
        auto* content = new QLabel("Content", message);
        message->addContent(*content);
        layout->addWidget(message);
        layout->addStretch();
        host.resize(400, 200);
        host.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&host));
        QCOMPARE(content->mapTo(message, QPoint(0, 0)), QPoint(0, 0));
        QCOMPARE(message->height(), content->height());
    }

    /// The scroll button floats over the messages, appears only when it has somewhere to go,
    /// and a growing conversation is followed only while its end is in view.
    void scrollerButtonFloatsAndFollowsTheEnd() {
        MessageScroller scroller;
        scroller.resize(300, 200);
        auto* tall = new QWidget;
        tall->setFixedHeight(100);
        scroller.addWidget(*tall);
        scroller.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&scroller));
        MessageScrollerButton* start = nullptr;
        MessageScrollerButton* end = nullptr;
        for (auto* button : scroller.findChildren<MessageScrollerButton*>())
            (button->direction() == MessageScrollerButton::Direction::End ? end : start) = button;
        QTRY_VERIFY(!start->isVisible() && !end->isVisible());
        QCOMPARE(scroller.viewport().geometry(), scroller.rect());

        tall->setFixedHeight(900);
        QTRY_VERIFY(scroller.viewport().verticalScrollBar()->maximum() > 0 && scroller.isAtEnd());
        QTRY_VERIFY(start->isVisible() && !end->isVisible());

        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_VERIFY(scroller.isAtStart() && end->isVisible() && !start->isVisible());
        QVERIFY(scroller.rect().contains(end->geometry()));
        tall->setFixedHeight(1200);
        QTRY_VERIFY(scroller.viewport().verticalScrollBar()->maximum() >= 1000);
        QVERIFY(scroller.isAtStart());
        QTest::mouseClick(end, Qt::LeftButton);
        QTRY_VERIFY(scroller.isAtEnd() && !end->isVisible());
    }

    /// A long conversation ends with its last message, without empty space below it.
    void scrollerEndsAtTheLastMessage() {
        MessageScroller scroller;
        scroller.resize(700, 200);
        QWidget* last = nullptr;
        for (int i = 0; i < 8; ++i) {
            auto* message = new Message(&scroller);
            message->setText(QString("a sentence that wraps over several lines ").repeated(8));
            scroller.addWidget(*message);
            last = message;
        }
        scroller.show();
        static_cast<void>(QTest::qWaitForWindowExposed(&scroller));
        QTRY_VERIFY(scroller.isAtEnd() && scroller.viewport().verticalScrollBar()->maximum() > 0);
        QTRY_COMPARE(last->geometry().bottom(), scroller.viewport().widget()->rect().bottom());
    }
};

QTEST_MAIN(FeedbackTest)
#include "feedback_test.moc"
