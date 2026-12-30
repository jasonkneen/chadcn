// SPDX-License-Identifier: MIT
#include <shadcn/controls.hpp>
#include <QTest>
#include <QBoxLayout>
#include <QScrollBar>

class ControlsTest : public QObject {
    Q_OBJECT
private slots:
    void highDpiPortraitFillsAvatar() {
        shadcn::Avatar avatar("A");
        avatar.resize(24, 24);
        QPixmap image(96, 96);
        image.setDevicePixelRatio(2);
        image.fill(Qt::red);
        avatar.setImage(image);
        const auto rendered = avatar.grab().toImage();
        QCOMPARE(rendered.pixelColor(rendered.width() * 3 / 4, rendered.height() / 2), QColor(Qt::red));
    }

    void themedContentClearsTheFaceAndInset() {
        using namespace shadcn;
        QWidget root;
        auto theme = Theme::neutral();
        auto s = theme.surfaces();
        s.outlined = true;
        s.borderWidth = 3;
        s.normal = {8, 5, {0, 0, 0, 1}, true};
        s.inset = {4, 3, {0, 0, 0, 1}, true};
        theme.setSurfaces(s);
        install(root, theme);
        Card card(&root);
        card.layout()->setContentsMargins(0, 0, 0, 0);
        card.content().setContentsMargins(0, 0, 0, 0);
        auto* line = new InputGroup;
        line->addText("$");
        auto* price = new Input;
        line->addInput(*price);
        card.content().addWidget(line);
        Textarea area(&root);
        area.setPlainText(QString("Long line\n").repeated(120));
        root.show();
        QCoreApplication::processEvents();
        QCOMPARE(card.contentsMargins(), QMargins(3, 3, 11, 8));
        const auto padding = line->layout()->contentsMargins();
        QCOMPARE(padding, QMargins(11, 6, 7, 3));
        QVERIFY(price->property("shadcnEmbedded").toBool());
        QVERIFY(!area.verticalScrollBar()->styleSheet().isEmpty());
        s.input = {3, 2, {1, 0, 0, 1}, true};
        theme.setSurfaces(s);
        install(root, theme);
        QTRY_COMPARE(line->layout()->contentsMargins(), QMargins(7, 3, 10, 5));
        QVERIFY(area.viewport()->geometry().bottom() < area.height() - 9);
        install(root, Theme::neutral());
        QTRY_COMPARE(card.contentsMargins(), QMargins());
        QTRY_COMPARE(line->layout()->contentsMargins(), QMargins(4,0,4,0));
    }

    void toggleKeyboard() {
        shadcn::Toggle toggle("Preview");
        QTest::keyClick(&toggle, Qt::Key_Space);
        QVERIFY(toggle.isChecked());
        toggle.setDisabled(true);
        QTest::keyClick(&toggle, Qt::Key_Space);
        QVERIFY(toggle.isChecked());
    }
};
QTEST_MAIN(ControlsTest)
#include "controls_test.moc"
