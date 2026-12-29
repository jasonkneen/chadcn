// SPDX-License-Identifier: MIT
// Measures real QWidget redraws without grabs, readback, or offscreen platforms.
// Run in Release with Metal validation off. Output is CSV on stdout.
#include <shadcn/agent_composer.hpp>
#include <shadcn/ai_elements_ext.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/effects.hpp>
#include <shadcn/gpu.hpp>
#include <QApplication>
#include <QCommandLineParser>
#include <QGridLayout>
#include <QLabel>
#include <QTest>
#include <QTimer>
#include <QWindow>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <vector>
#include <span>

namespace {
using namespace shadcn;

struct Scene {
    const char* name;
    QSize size;
    int rows = 0;
};
constexpr Scene scenes[] = {
    {"ripple", {720, 240}}, {"beams", {720, 240}}, {"ripple", {1280, 720}},
    {"beams", {1280, 720}}, {"persona", {160, 160}}, {"persona", {420, 420}},
    {"glass", {720, 240}}, {"canvas", {980, 600}}, {"composer", {1100, 760}}
};

constexpr Scene controls[] = {
    {"form", {960, 660}, 12}, {"text", {960, 660}, 22}, {"slider", {960, 660}, 12}
};

std::unique_ptr<QWidget> makeScene(const Scene& scene) {
    const auto name = QLatin1StringView(scene.name);
    if (scene.rows) {
        auto window = std::make_unique<QWidget>();
        auto* grid = new QGridLayout(window.get());
        grid->setSpacing(6);
        for (int i = 0; i < scene.rows; ++i) {
            const auto label = QStringLiteral("Track %1").arg(i + 1);
            if (name == "text") {
                for (int j = 0; j < 6; ++j)
                    grid->addWidget(new QLabel(label + QStringLiteral(" · Level %1 dB").arg(j - 6)), i, j);
                continue;
            }
            auto* field = new Input;
            field->setText(label);
            auto* slider = new Slider(0, 100);
            if (i == 0) slider->setObjectName("benchmarkSlider");
            slider->setValues({double((i+1)*7)});
            auto* toggle = new Switch;
            toggle->setChecked((i%2) == 0);
            grid->addWidget(field, i, 0);
            grid->addWidget(new Checkbox("Monitor"), i, 1);
            grid->addWidget(slider, i, 2);
            grid->addWidget(toggle, i, 3);
            grid->addWidget(new Button("Options"), i, 4);
        }
        return window;
    }
    if (name == "composer") return std::make_unique<AgentComposer>();
    if (name == "canvas") {
        auto graph = std::make_unique<Canvas>();
        CanvasGraph data;
        for (int i = 0; i != 9; ++i) {
            const auto id = QString::number(i);
            data.nodes.append({id, "Stage " + id, "Review", {}, {},
                               {double(345 * (i / 3)), double(162 * (i % 3))}});
            if (i < 3) continue;
            for (int offset : {0, 1}) {
                const auto source = QString::number((i / 3 - 1) * 3 + (i + offset) % 3);
                data.edges.append({source + "-" + id, source, id, {}, CanvasEdgeStyle::Animated});
                data.edges.last().endColor = QColor(0, 174, 160);
            }
        }
        if (!graph->setGraph(data)) qFatal("Invalid benchmark graph");
        return graph;
    }
    if (name == "persona") {
        auto orb = std::make_unique<Persona>();
        orb->setState(PersonaState::Speaking);
        return orb;
    }
    auto effect = std::make_unique<AnimatedBackdrop>();
    if (name == "beams") effect->setPattern(AnimatedBackdrop::Pattern::Beams);
    if (name == "glass") effect->setPattern(AnimatedBackdrop::Pattern::Glass);
    return effect;
}

struct PaintCounter final : QObject {
    int count = 0;
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Paint) ++count;
        return false;
    }
};

using Samples = std::vector<double>;
double percentile(Samples values, double p) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    return values[std::size_t(std::ceil(double(values.size()) * p)) - 1];
}

struct Obscured {};

void measure(const Scene& scene, bool gpuEnabled, int trial, int frames, bool live) {
    gpu::uninstall();
    if (gpuEnabled && !gpu::install()) qFatal("A Metal-capable macOS desktop is required");
    auto widget = makeScene(scene);
    widget->setAttribute(Qt::WA_ShowWithoutActivating);
    widget->setWindowFlag(Qt::WindowDoesNotAcceptFocus);
    widget->setWindowFlag(Qt::WindowTransparentForInput);
    widget->resize(scene.size);
    PaintCounter paints;
    auto* slider = QLatin1StringView(scene.name) == "slider"
        ? widget->findChild<Slider*>("benchmarkSlider") : nullptr;
    QWidget* repaintTarget = slider ? static_cast<QWidget*>(slider) : widget.get();
    repaintTarget->installEventFilter(&paints);
    if (gpuEnabled && scene.rows && !gpu::attachControls(*widget)) qFatal("Cannot attach controls");
    widget->show();
    if (!QTest::qWaitForWindowExposed(widget.get(), 2500)) throw Obscured{};
    QTest::qWait(75);
    QTimer zoom;
    if (auto* composer = qobject_cast<AgentComposer*>(widget.get()); composer && live) {
        // A composer at rest has no continuous timer. Drive a repeatable view
        // change at the same requested cadence on both presentation paths.
        QObject::connect(&zoom, &QTimer::timeout, composer, [composer, i = 0]() mutable {
            composer->setZoom(.9 + .10 * std::sin(double(i++) * .09));
        });
        zoom.setTimerType(Qt::PreciseTimer);
        zoom.start(16);
    }
    QTimer timeout;
    timeout.setInterval(5000);
    timeout.setSingleShot(true);
    const auto sample = [&] {
        if (!scene.rows) return gpu::statistics(*widget);
        const auto current = gpu::controlStatistics(*widget);
        if (current.rasterTiles || current.fallbacks) qFatal("CPU fallback during control benchmark");
        gpu::Statistics result;
        result.backend = current.backend;
        result.frames = current.frames;
        result.instances = current.shapes + current.tiles;
        result.gpuMilliseconds = current.gpuMilliseconds;
        result.error = current.error;
        return result;
    };
    int step = 0;
    const auto redraw = [&] {
        if (!widget->windowHandle()->isExposed()) throw Obscured{};
        const auto before = gpuEnabled ? sample().frames : quint64(paints.count);
        timeout.start();
        if (!live) {
            if (slider) slider->setValues({double((++step*3)%101)});
            repaintTarget->repaint();
            QCoreApplication::processEvents();
        }
        while ((gpuEnabled ? sample().frames : quint64(paints.count)) == before) {
            if (!widget->windowHandle()->isExposed()) throw Obscured{};
            if (!timeout.isActive()) {
                std::fprintf(stderr, "No draw in 5 seconds for %s/%s, trial %d, %llu frames, visible=%d exposed=%d\n",
                    scene.name, gpuEnabled ? "metal" : "painter", trial, static_cast<unsigned long long>(before),
                    widget->isVisible(), widget->windowHandle()->isExposed());
                std::exit(1);
            }
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
        }
        timeout.stop();
        if (!widget->windowHandle()->isExposed()) throw Obscured{};
    };
    for (int i = 0; i < 12; ++i) redraw();
    const auto start = sample();
    if (gpuEnabled && (start.backend != gpu::Backend::Metal || !start.frames))
        qFatal("Metal did not render: %s", qPrintable(start.error));
    const int initialPaints = paints.count;
    Samples cpu, wall, gpuTime, process;
    cpu.reserve(std::size_t(frames));
    wall.reserve(std::size_t(frames));
    gpuTime.reserve(std::size_t(frames));
    process.reserve(std::size_t(frames));
    const auto wallStart = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    const auto processStart = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    for (int i = 0; i < frames; ++i) {
        const auto t = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
        const auto p = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
        const auto c = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
        redraw();
        const auto elapsed = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - c;
        wall.push_back(double(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - t) / 1.e6);
        cpu.push_back(double(elapsed) / 1.e6);
        process.push_back(double(clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - p) / 1.e6);
        const auto state = sample();
        if (gpuEnabled && state.gpuMilliseconds > 0.) gpuTime.push_back(state.gpuMilliseconds);
    }
    const auto elapsedMs = double(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - wallStart) / 1.e6;
    const auto processMs = double(clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - processStart) / 1.e6;
    const auto end = sample();
    const int completed = gpuEnabled ? int(end.frames - start.frames) : paints.count - initialPaints;
    if (completed < frames || !end.error.isEmpty())
        qFatal("%s: only %d/%d frames rendered. %s", scene.name, completed, frames, qPrintable(end.error));
    std::printf("%s,%s,%d,%d,%d,%.2f,%d,%d,%lld,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%s,%.5f,%.5f,%.5f,%.5f\n",
        scene.name, gpuEnabled ? "metal" : "painter", trial, widget->width(), widget->height(),
        widget->devicePixelRatioF(), frames, completed, static_cast<long long>(end.instances),
        percentile(cpu, .5), percentile(cpu, .95), percentile(wall, .5), percentile(wall, .95),
        percentile(gpuTime, .5), percentile(gpuTime, .95), live ? "live" : "redraw",
        percentile(process, .5), percentile(process, .95), completed * 1000. / elapsedMs, processMs / completed);
    std::fflush(stdout);
    widget.reset();
    QCoreApplication::processEvents();
}
// WindowServer suspends painting of fully occluded windows. Never report
// their stalled samples or switch to offscreen rendering to fill the gap.
void run(const Scene& scene, bool gpuEnabled, int trial, int frames, bool live) {
    for (int attempt = 0; attempt < 6; ++attempt) {
        try {
            measure(scene, gpuEnabled, trial, frames, live);
            return;
        } catch (const Obscured&) {
            std::fprintf(stderr, "Discarding obscured %s/%s trial %d, attempt %d\n", scene.name,
                         gpuEnabled ? "metal" : "painter", trial, attempt + 1);
            QTest::qWait(100);
        }
    }
    std::fprintf(stderr, "Cannot measure without an exposed macOS window.\n");
    std::exit(1);
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCommandLineParser args;
    args.addHelpOption();
    args.addOption({"frames", "Completed redraws per trial", "count", "120"});
    args.addOption({"live", "Measure actual animation timers and composer zoom instead of forced redraws"});
    args.addOption({"trials", "Number of paired trials", "count", "3"});
    args.addOption({"controls", "Measure full form, dense labels and single-slider repaints"});
    args.addOption({"scene", "Only run named scene", "name"});
    args.process(app);
    const auto count = args.value("frames").toInt();
    const auto trials = args.value("trials").toInt();
    if (count < 1 || trials < 1) args.showHelp(2);
    const bool live = args.isSet("live");
    const bool regular = args.isSet("controls");
    if (regular && live) args.showHelp(2);
    const auto selected = regular ? std::span<const Scene>(controls) : std::span<const Scene>(scenes);
    shadcn::install(app, Theme::preset(ThemePreset::Blue), live ? MotionPolicy::Full : MotionPolicy::Reduced);
    std::puts("scene,backend,trial,width,height,dpr,requested,completed,instances,cpu50,cpu95,wall50,wall95,gpu50,gpu95,mode,process50,process95,drawsPerSecond,processMean");
    for (int i = 0; i < trials; ++i) {
        for (auto scene : selected) {
            if (args.isSet("scene") && args.value("scene") != scene.name) continue;
            run(scene, i % 2 != 0, i + 1, count, live);
            run(scene, i % 2 == 0, i + 1, count, live);
        }
    }
}
