// SPDX-License-Identifier: MIT
#include <shadcn/agent_composer.hpp>
#include <shadcn/ai_elements_ext.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/effects.hpp>
#include <shadcn/gpu.hpp>
#ifdef SHADCN_TEST_EFFECTS_DEMO
#include "../examples/gpu/preview.hpp"
#endif
#include <QApplication>
#include <QDir>
#include <QSignalSpy>
#include <private/qrhiwidget_p.h>
#include <QTest>

using namespace shadcn;
namespace {
QImage capture(QWidget& widget, const QString& name) {
    widget.show();
    QTest::qWait(55);
    const auto image = widget.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    const auto dir = qEnvironmentVariable("SHADCN_GPU_CAPTURES");
    if (!dir.isEmpty()) {
        QDir().mkpath(dir);
        if (!image.save(QDir(dir).filePath(name + ".png"))) qWarning("Failed to save GPU capture");
    }
    return image;
}
void compare(const QImage& cpu, const QImage& metal, const char* name, double limit = 0.01) {
    QVERIFY(!metal.isNull());
    QCOMPARE(cpu.size(), metal.size());
    qint64 sum = 0, large = 0;
    for (int y = 0; y < cpu.height(); ++y) {
        const auto* a = cpu.constScanLine(y);
        const auto* b = metal.constScanLine(y);
        for (int x = 0; x < cpu.width() * 4; ++x) {
            const auto diff = std::abs(int(a[x]) - int(b[x]));
            sum += diff;
            large += diff > 32;
        }
    }
    const auto total = 4. * cpu.width() * cpu.height();
    const auto mae = double(sum) / (total * 255.);
    qInfo("%s %dx%d MAE %.6f, >32/255 %.4f%%", name, cpu.width(), cpu.height(), mae, 100. * double(large) / total);
    QVERIFY(mae < limit);
    QVERIFY(double(large) / total < limit * 2.);
}
void hardware(const QWidget& owner) {
    auto s = gpu::statistics(owner);
    QVERIFY2(s.error.isEmpty(), qPrintable(s.error));
    QCOMPARE(s.backend, gpu::Backend::Metal);
    QVERIFY(s.frames > 0);
    QVERIFY(s.instances > 0);
}
} // namespace

class GpuTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        shadcn::install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
        if (QGuiApplication::platformName() != "cocoa") QSKIP("Metal requires a window server");
    }
    void init() { gpu::uninstall(); }
    void cleanup() { gpu::uninstall(); }

    void backdrops() {
        AnimatedBackdrop reference;
        QVERIFY(gpu::install());
        AnimatedBackdrop accelerated;
        for (auto mode : {ColorMode::Light, ColorMode::Dark}) {
            const auto name = mode == ColorMode::Light ? QString("light") : QString("dark");
            for (auto* scene : {&reference, &accelerated}) {
                shadcn::install(*scene, Theme::preset(ThemePreset::Blue, mode), MotionPolicy::Reduced);
                scene->resize(537, 291);
            }
            for (auto pattern : {AnimatedBackdrop::Pattern::Ripple, AnimatedBackdrop::Pattern::Beams}) {
                const auto key = name + (pattern == AnimatedBackdrop::Pattern::Ripple ? "-ripple" : "-beams");
                reference.setPattern(pattern);
                accelerated.setPattern(pattern);
                const auto a = capture(reference, key + "-cpu");
                const auto b = capture(accelerated, key + "-metal");
                hardware(accelerated);
                compare(a, b, qPrintable(key), 0.004);
                QVERIFY(!accelerated.isAnimating());
                QCOMPARE(gpu::statistics(reference).frames, 0u);
            }
        }
    }

    void glassTuning() {
        QVERIFY(gpu::install());
        AnimatedBackdrop panel;
        panel.resize(720, 240);
        panel.setPattern(AnimatedBackdrop::Pattern::Glass);
        panel.setPaused(true);
        AnimatedBackdrop::GlassSettings values{.blur = 0, .refraction = 0, .tint = 0,
            .radius = 0, .rim = 0, .shadow = 0, .grid = true};
        panel.setGlassSettings(values);
        const auto plain = capture(panel, "glass-plain");
        hardware(panel);
        QCOMPARE(gpu::statistics(panel).instances, 5);
        const auto before = gpu::statistics(panel);
        values.refraction = 26;
        panel.setGlassSettings(values);
        QTRY_VERIFY(gpu::statistics(panel).frames > before.frames);
        const auto bent = capture(panel, "glass-refracted");
        values.blur = 8;
        panel.setGlassSettings(values);
        const auto blurred = capture(panel, "glass-blurred");
        const auto dpr = plain.devicePixelRatioF();
        const QRect lens(qRound(178*dpr), qRound(25*dpr), qRound(364*dpr), qRound(144*dpr));
        QVERIFY(plain.copy(lens) != bent.copy(lens));
        QVERIFY(bent.copy(lens) != blurred.copy(lens));
        QCOMPARE(plain.copy(0,0,100,100), blurred.copy(0,0,100,100));
        QCOMPARE(gpu::statistics(panel).seconds, before.seconds);
        values.refraction = values.blur = 0;
        panel.setGlassSettings(values);
        QCOMPARE(capture(panel, "glass-zero"), plain);
    }

    void glassMode() {
        QVERIFY(gpu::install());
        AnimatedBackdrop panel;
        panel.resize(720, 240);
        panel.setPattern(AnimatedBackdrop::Pattern::Glass);
        const auto light = capture(panel, "glass-panel");
        hardware(panel);
        QCOMPARE(gpu::statistics(panel).instances, 4);
        QVERIFY(!panel.isAnimating());
        shadcn::install(panel, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        const auto dark = capture(panel, "glass-panel-dark");
        QVERIFY(light != dark);
        panel.resize(390, 214);
        const auto small = capture(panel, "glass-panel-small");
        QVERIFY(small.width() < light.width());
        panel.setPattern(AnimatedBackdrop::Pattern::Beams);
        QTRY_COMPARE(gpu::statistics(panel).instances, 1);
        panel.setPattern(AnimatedBackdrop::Pattern::Glass);
        QTRY_COMPARE(gpu::statistics(panel).instances, 4);
    }

    void orb() {
        Persona reference;
        QVERIFY(gpu::install());
        Persona accelerated;
        reference.resize(181, 181);
        accelerated.resize(181, 181);
        for (auto state : {PersonaState::Idle, PersonaState::Listening, PersonaState::Thinking,
                           PersonaState::Speaking, PersonaState::Asleep}) {
            const auto name = "persona-" + QString::number(int(state));
            reference.setState(state);
            accelerated.setState(state);
            const auto a = capture(reference, name + "-cpu");
            const auto b = capture(accelerated, name + "-metal");
            hardware(accelerated);
            compare(a, b, qPrintable(name), 0.006);
        }
    }

    void liveControlsAndReparenting() {
        QVERIFY(gpu::install());
        QWidget one, two;
        one.resize(520, 300);
        two.resize(570, 360);
        AnimatedBackdrop scene(&one);
        shadcn::install(scene, Theme::neutral(), MotionPolicy::Full);
        scene.resize(one.size());
        Button button("Click", &scene);
        button.move(12, 12);
        QSignalSpy clicks(&button, &QPushButton::clicked);
        one.show();
        QTRY_VERIFY(gpu::statistics(scene).frames >= 3);
        QCOMPARE(scene.childAt(button.geometry().center()), &button);
        QTest::mouseClick(&button, Qt::LeftButton);
        QCOMPARE(clicks.count(), 1);
        scene.setPaused(true);
        QTest::qWait(100);
        const auto paused = gpu::statistics(scene).frames;
        QTest::qWait(130);
        QCOMPARE(gpu::statistics(scene).frames, paused);
        two.show();
        scene.setParent(&two);
        scene.resize(two.size());
        scene.show();
        scene.setPattern(AnimatedBackdrop::Pattern::Beams);
        QTRY_VERIFY(gpu::statistics(scene).frames > paused);
        hardware(scene);
        QCOMPARE(scene.findChild<QWidget*>("shadcn3cppSurface")->size(), two.size());
        scene.setPaused(false);
        scene.hide();
        QVERIFY(!scene.isAnimating());
    }

    void graph() {
        Canvas reference;
        QVERIFY(gpu::install());
        Canvas accelerated;
        CanvasGraph graph;
        graph.nodes = {{"a", "Input", {}, {}, {}, {20, 40}},
                       {"b", "Result", {}, {}, {}, {465, 185}}};
        graph.edges = {{"e", "a", "b", "Flow", CanvasEdgeStyle::Animated}};
        graph.edges.first().endColor = QColor(0, 174, 160);
        for (auto* c : {&reference, &accelerated}) {
            c->resize(767, 417);
            QVERIFY(c->setGraph(graph));
            c->setZoom(.96);
            c->setPan(QPointF(37, 13));
        }
        const auto a = capture(reference, "graph-cpu");
        const auto b = capture(accelerated, "graph-metal");
        hardware(accelerated);
        QVERIFY(gpu::statistics(accelerated).instances > 3);
        compare(a, b, "graph", 0.008);
        const auto node = accelerated.nodeLayout("a").rect.center();
        QTest::mouseClick(&accelerated, Qt::LeftButton, {}, accelerated.worldToScreen(node).toPoint());
        QCOMPARE(accelerated.selectedNode(), "a");
        QVERIFY(accelerated.setNodePosition("b", {415, 112}));
        QVERIFY(capture(accelerated, "moved") != b);
    }

    void composer() {
        AgentComposer reference;
        QVERIFY(gpu::install());
        AgentComposer accelerated;
        reference.resize(1100, 760);
        accelerated.resize(1100, 760);
        const auto a = capture(reference, "composer-cpu");
        const auto b = capture(accelerated, "composer-metal");
        hardware(accelerated);
        QVERIFY(gpu::statistics(accelerated).instances > 10);
        compare(a, b, "composer", 0.01);
        auto& editor = accelerated.editor();
        QTest::keyClicks(&editor, "Render a preview");
        QCOMPARE(editor.toPlainText(), QString("Render a preview"));
    }

    void textureOnlyAnimation() {
        struct Paints final : QObject {
            int count = 0;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type() == QEvent::Paint) ++count;
                return false;
            }
        } paints;
        QVERIFY(gpu::install());
        Canvas panel;
        panel.resize(750, 380);
        shadcn::install(panel, Theme::neutral(), MotionPolicy::Full);
        CanvasGraph data;
        data.nodes = {{"in", "Input", {}, {}, {}, {23, 40}}, {"out", "Output", {}, {}, {}, {475, 164}}};
        data.edges = {{"path", "in", "out", {}, CanvasEdgeStyle::Animated}};
        QVERIFY(panel.setGraph(data));
        panel.installEventFilter(&paints);
        panel.show();
        QTRY_VERIFY(gpu::statistics(panel).frames >= 6);
        const auto before = gpu::statistics(panel).frames;
        const auto beforePaints = paints.count;
        QTRY_VERIFY(gpu::statistics(panel).frames >= before + 5);
        QVERIFY(paints.count - beforePaints < 3);
        // A high-refresh display must not speed up the two-second journey.
        QElapsedTimer stopwatch;
        stopwatch.start();
        const auto initial = gpu::statistics(panel).seconds;
        QTest::qWait(260);
        const auto elapsed = double(stopwatch.elapsed()) * .001;
        const auto advanced = gpu::statistics(panel).seconds - initial;
        QVERIFY(std::abs(double(advanced) - elapsed) < .07);
        shadcn::install(panel, Theme::neutral(), MotionPolicy::Reduced);
        QTest::qWait(120);
        const auto frozen = gpu::statistics(panel).frames;
        QTest::qWait(160);
        QCOMPARE(gpu::statistics(panel).frames, frozen);
        shadcn::install(panel, Theme::neutral(), MotionPolicy::Full);
        QTRY_VERIFY(gpu::statistics(panel).frames > frozen + 2);
        panel.hide();
        QTest::qWait(50);
        const auto hidden = gpu::statistics(panel).frames;
        QTest::qWait(120);
        QCOMPARE(gpu::statistics(panel).frames, hidden);
    }

    void personaClockStops() {
        QVERIFY(gpu::install());
        Persona orb;
        shadcn::install(orb, Theme::neutral(), MotionPolicy::Full);
        orb.resize(180, 180);
        orb.setState(PersonaState::Speaking);
        orb.show();
        QTRY_VERIFY(gpu::statistics(orb).frames > 5);
        const auto current = gpu::statistics(orb).seconds;
        QTest::qWait(180);
        QVERIFY(gpu::statistics(orb).seconds > current + .08);
        shadcn::install(orb, Theme::neutral(), MotionPolicy::Reduced);
        QTest::qWait(120);
        const auto stopped = gpu::statistics(orb).frames;
        QTest::qWait(160);
        QCOMPARE(gpu::statistics(orb).frames, stopped);
    }

#ifdef CPP3_UI_WALLPAPER
    void wallpaperPlayback() {
        QVERIFY(gpu::install());
        AnimatedBackdrop scene;
        shadcn::install(scene,Theme::neutral(),MotionPolicy::Full);
        scene.setPattern(AnimatedBackdrop::Pattern::Aurora);
        scene.resize(480,270);
        scene.show();
        QTRY_VERIFY(gpu::statistics(scene).seconds>.05f);
        QCOMPARE(gpu::statistics(scene).instances,1);
        auto s=scene.wallpaperSettings();
        s.rate=0;
        scene.setWallpaperSettings(s);
        QVERIFY(!scene.isAnimating());
        const auto frame=capture(scene,"aurora");
        const float frozen=gpu::statistics(scene).seconds;
        QTest::qWait(130);
        QCOMPARE(gpu::statistics(scene).seconds,frozen);
        scene.setProgress(.25);
        QVERIFY(capture(scene,"aurora-seek")!=frame);
        QCOMPARE(gpu::statistics(scene).seconds,9.f);
        QVERIFY(!scene.isAnimating());
        scene.setPattern(AnimatedBackdrop::Pattern::LiquidGlass);
        QVERIFY(capture(scene,"liquid")!=frame);
        s.rate=.5;
        scene.setWallpaperSettings(s);
        QTRY_VERIFY(gpu::statistics(scene).seconds>9.05f);
        scene.hide();
        QVERIFY(!scene.isAnimating());
        scene.show();
        QVERIFY(scene.isAnimating());
        shadcn::install(scene,Theme::neutral(),MotionPolicy::Reduced);
        QVERIFY(!scene.isAnimating());
        hardware(scene);
    }
#endif

    void steadyPaintAvoidsSynchronousOffscreenFrame() {
        QVERIFY(gpu::install());
        int asynchronous = 0;
        QWidget widget;
        widget.resize(320, 190);
        QVERIFY(gpu::attach(widget, [&](cpp3::ui::Frame& frame) {
            // Check the actual submission path, independent of GPU load.
            // Qt waits for completion at the end of a QRhi offscreen frame.
            auto* surface = widget.findChild<QRhiWidget*>("shadcn3cppSurface");
            if (surface) {
                auto* d = static_cast<QRhiWidgetPrivate*>(QWidgetPrivate::get(surface));
                if (d->rhi && !d->rhi->isRecordingFrame()) ++asynchronous;
            }
            frame.shader({0,0,320,190}, 12, 1, {1,0,0,1}, {0,0,1,1}, {2,1});
        }));
        widget.show();
        QTRY_VERIFY(gpu::statistics(widget).frames > 0);
        for (int i = 0; i < 3; ++i) {
            const auto before = asynchronous;
            gpu::requestFrame(widget);
            QTRY_VERIFY(asynchronous > before);
            hardware(widget);
            const auto frames = gpu::statistics(widget).frames;
            widget.resize(widget.width() + 16, widget.height() + 8);
            QTRY_VERIFY(gpu::statistics(widget).frames > frames);
        }
    }

    void customUpdates() {
        QVERIFY(gpu::install());
        QWidget widget;
        widget.resize(346, 240);
        unsigned revision = 1, submitted = 0;
        QVERIFY(gpu::attach(widget, [&](cpp3::ui::Frame& frame) {
            frame.setSeconds(float(revision) / 4.f);
            frame.shader({0,0,346,240}, 24, 1, {1,0,0,1}, {0,0,1,1}, {2,1});
            submitted = revision;
        }));
        widget.show();
        QTRY_COMPARE(submitted, 1u);
        const auto a = capture(widget, "shader-1");
        revision = 2;
        widget.update();
        // A grab forces a draw, so check invalidation before taking one.
        QTRY_COMPARE(submitted, 2u);
        QVERIFY(capture(widget, "shader-2") != a);
        revision = 3;
        gpu::requestFrame(widget);
        QTRY_COMPARE(submitted, 3u);
        hardware(widget);
    }

#ifdef SHADCN_TEST_EFFECTS_DEMO
    void demoControls() {
        preview::Effects demo;
        shadcn::install(demo, Theme::neutral(ColorMode::Dark), MotionPolicy::Full);
        auto* stack = demo.findChild<QStackedWidget*>();
        auto* toggle = demo.findChild<Switch*>("hardware");
        auto* play = demo.findChild<Button*>("playback");
        auto* theme = demo.findChild<Button*>("theme");
        auto* ripple = demo.findChild<Button*>("ripple");
        QVERIFY(stack && toggle && play && theme && ripple);
        demo.show();
        auto* accelerated = qobject_cast<AnimatedBackdrop*>(stack->currentWidget());
        QVERIFY(accelerated);
        QCOMPARE(accelerated->pattern(), AnimatedBackdrop::Pattern::Glass);
        QTRY_VERIFY(gpu::statistics(*accelerated).frames >= 4);
        QTest::qWait(520);
        const auto dark = capture(demo, "demo-dark");
        QCOMPARE(gpu::controlStatistics(demo).backend,gpu::Backend::Metal);
        QCOMPARE(gpu::controlStatistics(demo).rasterTiles,0);
        QCOMPARE(gpu::controlStatistics(demo).fallbacks,0);
        QVERIFY(gpu::controlStatistics(demo).glyphs>0);
        QTest::mouseClick(play, Qt::LeftButton);
        QTRY_VERIFY(accelerated->isPaused());
        auto* blur = demo.findChild<Slider*>("glassBlur");
        auto* bend = demo.findChild<Slider*>("glassRefraction");
        auto* grid = demo.findChild<Switch*>("glassGrid");
        auto* clear = demo.findChild<Button*>("glassClear");
        auto* frost = demo.findChild<Button*>("glassFrosted");
        auto* reset = demo.findChild<Button*>("glassReset");
        QVERIFY(blur && bend && grid && clear && frost && reset);
        QVERIFY(blur->isVisible() && blur->isEnabled());
        QTest::mouseClick(grid, Qt::LeftButton);
        QTest::mouseClick(clear, Qt::LeftButton);
        QCOMPARE(accelerated->glassSettings().blur, 0.);
        QVERIFY(accelerated->glassSettings().grid);
        QTest::keyClick(bend, Qt::Key_Home);
        QCOMPARE(accelerated->glassSettings().refraction, 0.);
        QTest::keyClick(blur, Qt::Key_Right);
        QCOMPARE(accelerated->glassSettings().blur, .1);
        QTest::mouseClick(frost, Qt::LeftButton);
        QCOMPARE(accelerated->glassSettings().blur, 9.);
        capture(demo, "demo-grid-frosted");
        QTest::mouseClick(reset, Qt::LeftButton);
        QVERIFY(accelerated->glassSettings() == AnimatedBackdrop::GlassSettings{});
        QVERIFY(!grid->isChecked());
        QTest::mouseClick(theme, Qt::LeftButton);
        QVERIFY(capture(demo, "demo-light") != dark);
        QTest::mouseClick(toggle, Qt::LeftButton);
        auto* software = qobject_cast<AnimatedBackdrop*>(stack->currentWidget());
        QVERIFY(software && software != accelerated);
        QCOMPARE(gpu::controlStatistics(demo).backend,gpu::Backend::Painter);
        QCOMPARE(gpu::statistics(*software).backend, gpu::Backend::Painter);
        QVERIFY(!blur->isEnabled() && !bend->isEnabled());
        QTest::mouseClick(grid, Qt::LeftButton);
        QVERIFY(software->glassSettings().grid && accelerated->glassSettings().grid);
        QTest::mouseClick(ripple, Qt::LeftButton);
        QCOMPARE(software->pattern(), AnimatedBackdrop::Pattern::Ripple);
        QVERIFY(!blur->isVisible());
        capture(demo, "demo-painter");
        QTest::mouseClick(toggle, Qt::LeftButton);
        QCOMPARE(stack->currentWidget(), accelerated);
        QTRY_COMPARE(gpu::controlStatistics(demo).backend,gpu::Backend::Metal);
        QVERIFY(accelerated->isPaused());
        QCOMPARE(accelerated->pattern(), AnimatedBackdrop::Pattern::Ripple);
        QTest::mouseClick(play, Qt::LeftButton);
        QTRY_VERIFY(accelerated->isAnimating());
        hardware(*accelerated);
    }
#endif

    void glassAndFallback() {
        QVERIFY(gpu::install({.backdrops = false}));
        AnimatedBackdrop software;
        software.resize(375, 244);
        const auto a = capture(software, "fallback");
        QCOMPARE(gpu::statistics(software).backend, gpu::Backend::Painter);
        QWidget custom;
        custom.resize(320, 220);
        QVERIFY(gpu::attach(custom, [](cpp3::ui::Frame& f) {
            f.rectangle({0,0,160,220}, 0, {1,0,0,1});
            f.rectangle({160,0,160,220}, 0, {0,0,1,1});
            f.glass({100,40,120,140}, 12, {}, {1,1,1,1}, 3, 3);
        }));
        QVERIFY(!gpu::attach(custom, [](cpp3::ui::Frame&) {}));
        auto image = capture(custom, "glass");
        hardware(custom);
        auto seam = image.pixelColor(image.width()/2, image.height()/2);
        QVERIFY(seam.red() > 40 && seam.blue() > 100);
        QVERIFY(!a.isNull());
    }
};
QTEST_MAIN(GpuTest)
#include "gpu_test.moc"
