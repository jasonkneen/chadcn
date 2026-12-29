// SPDX-License-Identifier: MIT
#include <shadcn/widgets.hpp>
#include <QApplication>
#include <QTest>

class WidgetsTest : public QObject {
    Q_OBJECT
private slots:
    void scopedThemes() {
        using namespace shadcn;
        auto* original = qApp->style();
        const auto palette = qApp->palette();
        QWidget dark, light;
        QWidget nested(&dark);
        Button existing("Dark", &nested);
        install(dark, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced, 18);
        install(light, Theme::neutral(), MotionPolicy::Full, 12);
        Button later("Light", &light);
        QCOMPARE(Style::resolve(existing)->theme().mode(), ColorMode::Dark);
        QCOMPARE(Style::resolve(existing)->motion(), MotionPolicy::Reduced);
        QCOMPARE(Style::resolve(later)->theme().mode(), ColorMode::Light);
        QCOMPARE(existing.font().pixelSize(), 18);
        QCOMPARE(later.font().pixelSize(), 12);
        QVERIFY(existing.palette().window() != later.palette().window());
        install(dark, Theme::neutral());
        QCOMPARE(Style::resolve(existing)->theme().mode(), ColorMode::Light);
        QCOMPARE(qApp->style(), original);
        QCOMPARE(qApp->palette(), palette);
    }
    void buttonActivation() {
        shadcn::Button button("Continue");
        button.setCheckable(true);
        QTest::keyClick(&button, Qt::Key_Space);
        QVERIFY(button.isChecked());
    }
};
QTEST_MAIN(WidgetsTest)
#include "widgets_test.moc"
