// SPDX-License-Identifier: MIT
#include <shadcn/effects.hpp>
#include <QApplication>
#include <QSignalSpy>
#include <QTest>
#include <limits>

using namespace shadcn;

class EffectsTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { install(*qApp); }

    void glassSettings() {
        AnimatedBackdrop scene;
        scene.setPattern(AnimatedBackdrop::Pattern::Glass);
        scene.setPaused(true);
        scene.resize(520, 230);
        scene.show();
        const auto initial = scene.grab().toImage();
        auto values = scene.glassSettings();
        QCOMPARE(values.blur, 3.3);
        QCOMPARE(values.refraction, 11.);
        values.blur = -1;
        values.refraction = 60;
        values.tint = 1.5;
        values.radius = -10;
        values.rim = std::numeric_limits<double>::quiet_NaN();
        values.shadow = -.22;
        values.grid = true;
        scene.setGlassSettings(values);
        const auto actual = scene.glassSettings();
        QCOMPARE(actual.blur, 0.);
        QCOMPARE(actual.refraction, 40.);
        QCOMPARE(actual.tint, 1.);
        QCOMPARE(actual.radius, 0.);
        QCOMPARE(actual.rim, AnimatedBackdrop::GlassSettings{}.rim);
        QCOMPARE(actual.shadow, 0.);
        QVERIFY(actual.grid);
        QVERIFY(!scene.isAnimating());
        QVERIFY(scene.grab().toImage() != initial);
        scene.setGlassSettings({});
        QCOMPARE(scene.grab().toImage(), initial);
    }

    void wallpaperSettingsAndStaticFallback() {
        AnimatedBackdrop scene;
        scene.setPattern(AnimatedBackdrop::Pattern::Contour);
        scene.resize(410,242);
        scene.show();
        QVERIFY(!scene.isAnimating());
        const auto initial=scene.grab().toImage();
        auto s=scene.wallpaperSettings();
        s.background=QColor("#121316");
        s.rate=100;
        s.intensity=-1;
        s.quietCenter=.62;
        s.grain=std::numeric_limits<double>::quiet_NaN();
        s.radius=500;
        s.scale=0;
        scene.setWallpaperSettings(s);
        const auto actual=scene.wallpaperSettings();
        QCOMPARE(actual.rate,3.);
        QCOMPARE(actual.intensity,0.);
        QCOMPARE(actual.quietCenter,.62);
        QCOMPARE(actual.grain,3.);
        QCOMPARE(actual.radius,64.);
        QCOMPARE(actual.scale,.35);
        scene.setProgress(.75);
        QCOMPARE(scene.progress(),.75);
        scene.setProgress(std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(scene.progress(),.75);
        QVERIFY(scene.grab().toImage()!=initial);
        QVERIFY(!scene.isAnimating());
        scene.setPattern(AnimatedBackdrop::Pattern::Glass);
        QVERIFY(scene.isAnimating());
    }

    void playbackFollowsParentVisibilityAndPause() {
        AnimatedBackdrop scene;
        MorphingText words(&scene);
        words.setWords({"North", "South"});
        words.setInterval(40);
        QSignalSpy changes(&words, &MorphingText::textChanged);
        QVERIFY(!scene.isAnimating());
        QVERIFY(!words.isAnimating());
        scene.show();
        QVERIFY(scene.isAnimating());
        QTRY_VERIFY(!changes.isEmpty());
        QCOMPARE(changes.first().first().toString(), "South");
        scene.hide();
        QVERIFY(!scene.isAnimating());
        QVERIFY(!words.isAnimating());
        scene.show();
        QVERIFY(scene.isAnimating());
        QVERIFY(words.isAnimating());
        scene.setPaused(true);
        words.setPaused(true);
        QVERIFY(!scene.isAnimating());
        QVERIFY(!words.isAnimating());
        words.setPaused(false);
        words.setWords({"Only"});
        QVERIFY(!words.isAnimating());
    }

    void reducedMotionStillPaintsAndAcceptsManualChanges() {
        Style reduced(Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        AnimatedBackdrop scene;
        scene.setStyle(&reduced);
        scene.resize(320, 190);
        scene.show();
        QVERIFY(!scene.isAnimating());
        const auto ripple = scene.grab().toImage();
        scene.setPattern(AnimatedBackdrop::Pattern::Beams);
        const auto beams = scene.grab().toImage();
        QVERIFY(beams != ripple);
        scene.setPattern(AnimatedBackdrop::Pattern::Glass);
        const auto glass = scene.grab().toImage();
        QVERIFY(glass != ripple && glass != beams);
        QVERIFY(!scene.isAnimating());
        MorphingText words;
        words.setStyle(&reduced);
        words.setWords({"A", "<b>Long & literal</b>"});
        const auto hint = words.sizeHint();
        words.show();
        words.next();
        QCOMPARE(words.accessibleName(), "<b>Long & literal</b>");
        QCOMPARE(words.sizeHint(), hint);
        QVERIFY(!words.isAnimating());
        words.next();
        QCOMPARE(words.currentIndex(), 0);
        words.setCurrentIndex(99);
        QCOMPARE(words.text(), "A");
        words.setWords({});
        words.next();
        QCOMPARE(words.currentIndex(), -1);
        QVERIFY(words.accessibleName().isEmpty());
    }

    void pagesRestoreFilterAndSelectionWithoutTriggeringBranches() {
        using Action = CommandMenu::Action;
        const Action nested{{"More", {}, "Places"}, {{{"<b>Park</b>", 17, "Outdoors", {"green"}}}}};
        const Action folder{{"Browse", {}, "Places", {"find"}}, {nested}};
        CommandMenu menu;
        menu.setActions({{{"Save", 1, "File"}}, {{"Find next", 2, "Places"}}, folder});
        QSignalSpy chosen(&menu, &CommandMenu::actionTriggered);
        menu.show();
        QTest::keyClicks(&menu.search(), "FIND");
        QVERIFY(menu.list().item(0)->isHidden());
        QVERIFY(!menu.list().item(2)->isHidden());
        QTest::keyClick(&menu.search(), Qt::Key_Down);
        QCOMPARE(menu.list().currentItem()->text(), "Browse");
        QTest::keyClick(&menu.search(), Qt::Key_Return);
        QVERIFY(menu.canGoBack());
        QVERIFY(menu.search().text().isEmpty());
        QTest::keyClick(&menu.search(), Qt::Key_Return);
        QVERIFY(chosen.isEmpty());
        menu.search().setText("no match");
        QVERIFY(menu.list().isHidden());
        QTest::keyClick(&menu.search(), Qt::Key_Return);
        QVERIFY(chosen.isEmpty());
        QTest::keyClick(&menu.search(), Qt::Key_Escape);
        QVERIFY(menu.search().text().isEmpty());
        QTest::keyClicks(&menu.search(), "grEEn");
        QCOMPARE(menu.list().currentItem()->text(), "<b>Park</b>");
        QTest::keyClick(&menu.search(), Qt::Key_Return);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.first().first().toInt(), 17);
        QTest::keyClick(&menu.search(), Qt::Key_Backspace);
        QCOMPARE(menu.search().text(), "grEE");
        menu.search().clear();
        QTest::keyClick(&menu.search(), Qt::Key_Backspace);
        QCOMPARE(menu.list().currentItem()->text(), "More");
        QTest::keyClick(&menu.list(), Qt::Key_Escape);
        QVERIFY(!menu.canGoBack());
        QCOMPARE(menu.search().text(), "FIND");
        QCOMPARE(menu.list().currentItem()->text(), "Browse");
    }

    void shortcutsFollowTheCurrentPageAndFilter() {
        CommandMenu menu;
        const CommandMenu::Action child{{"Inner", 2, "Child", {}, {}, "F6"}};
        menu.setActions({{{"Open", {}, "Root"}, {child}}, {{"Outer", 1, "Root", {}, {}, "F6"}}});
        QSignalSpy chosen(&menu, &CommandMenu::actionTriggered);
        menu.show();
        menu.activateWindow();
        menu.search().setFocus();
        QTRY_VERIFY(menu.search().hasFocus());
        QTest::keyClick(&menu.search(), Qt::Key_F6);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.takeFirst().first().toInt(), 1);
        menu.search().setText("Open");
        QTest::keyClick(&menu.search(), Qt::Key_F6);
        QVERIFY(chosen.isEmpty());
        QTest::keyClick(&menu.search(), Qt::Key_Return);
        QTest::keyClick(&menu.search(), Qt::Key_F6);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.takeFirst().first().toInt(), 2);
        menu.setActions({});
        QVERIFY(!menu.canGoBack());
        QTest::keyClick(&menu.search(), Qt::Key_F6);
        QVERIFY(chosen.isEmpty());
    }
};

QTEST_MAIN(EffectsTest)
#include "effects_test.moc"
