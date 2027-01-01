// SPDX-License-Identifier: MIT
#include "demos.hpp"
#include "host.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScrollArea>
#include <QTimer>
#include <algorithm>
#include <iostream>
#include <shadcn/shadcn.hpp>
#ifdef SHADCN_GALLERY_GPU
#include <shadcn/gpu.hpp>
#endif

namespace {
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
void reportControls(QWidget& window, const QString& name) {
    auto s = shadcn::gpu::controlStatistics(window);
    int windows = 1;
    // Gallery exports may open a dialog or popover in a separate native window.
    for (auto* child : window.findChildren<QWidget*>()) {
        if (!child->isWindow()) continue;
        const auto sub = shadcn::gpu::controlStatistics(*child);
        if (!sub.frames && sub.error.isEmpty()) continue;
        ++windows;
        if (!sub.error.isEmpty()) s.error = sub.error;
        if (sub.backend != shadcn::gpu::Backend::Metal) s.backend = sub.backend;
        s.widgets += sub.widgets;
        s.shapes += sub.shapes;
        s.textRuns += sub.textRuns;
        s.glyphs += sub.glyphs;
        s.tiles += sub.tiles;
        s.paths += sub.paths;
        s.rasterTiles += sub.rasterTiles;
        s.computed += sub.computed;
        s.dispatches += sub.dispatches;
        s.fallbacks += sub.fallbacks;
        s.surfaces += sub.surfaces;
        s.draws += sub.draws;
        s.atlasBytes += sub.atlasBytes;
        s.activeBytes += sub.activeBytes;
        s.uploads += sub.uploads;
    }
    const QJsonObject row{{"component",name},{"windows",windows},{"metal",s.backend == shadcn::gpu::Backend::Metal},
        {"widgets",s.widgets},{"shapes",s.shapes},{"text",s.textRuns},{"tiles",s.tiles},
        {"paths",s.paths},{"glyphs",s.glyphs},{"raster",s.rasterTiles},
        {"computed",s.computed},{"dispatches",s.dispatches},{"fallbacks",s.fallbacks},{"surfaces",s.surfaces},
        {"draws",s.draws},{"atlasBytes",qint64(s.atlasBytes)},{"activeBytes",qint64(s.activeBytes)},
        {"uploads",s.uploads},{"frames",qint64(s.frames)},{"error",s.error}};
    std::cout << QJsonDocument(row).toJson(QJsonDocument::Compact).constData() << std::endl;
}
#endif

/// Lets nested layouts finish: each round of events passes a new size up only one level.
void settleLayout() {
    for (int round = 0; round < 20; ++round)
        QApplication::processEvents();
}

/// Gives a tall component the height its wrapped text needs, which Qt's minimum size leaves out.
/// Call it once the component is on screen, because its fonts settle then.
void fitHeight(QWidget& canvas) {
    settleLayout();
    canvas.resize(canvas.width(), std::max(canvas.height(), canvas.heightForWidth(canvas.width())));
    settleLayout();
}

} // namespace

int main(int argc, char** argv) {
#ifdef Q_OS_WASM
    // Otherwise Qt waits for a hidden button, and until it is pressed a screen reader finds nothing.
    qputenv("QT_WASM_ENABLE_ACCESSIBILITY", "1");
#endif
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("shadcn-cpp gallery"); // Preserve settings paths.
    QApplication::setApplicationDisplayName("chadcn");
    QCoreApplication::setApplicationVersion(shadcn::version);
    QCommandLineParser args;
    args.setApplicationDescription("Native shadcn component gallery.");
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"dark", "Use the dark theme."});
    args.addOption({"theme", "Use a named shadcn/ui color theme (e.g. blue, rose, violet).", "name"});
    args.addOption({"reduced-motion", "Disable motion."});
    args.addOption({"rtl", "Use right to left layout."});
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
    args.addOption({"page", "Open a gallery page or Werk preview.", "slug", "workflow"});
#else
    args.addOption({"page", "Open a gallery page or Werk preview.", "slug", "apps"});
#endif
    args.addOption({"component", "Show one component.", "name"});
    args.addOption({"screenshot", "Save the visible component as a PNG.", "path"});
    args.addOption({"capture-all", "Save every component as a PNG.", "directory"});
    args.addOption({"report-sizes",
                    "Write each component's content size as JSON and exit.", "path"});
    args.addOption({"stage-width", "Width used while measuring.", "pixels",
                    "640"});
#ifdef SHADCN_GALLERY_GPU
    args.addOption({"painter", "Use the CPU renderer for comparison."});
#ifdef Q_OS_MACOS
    args.addOption({"gpu-stats", "Print Metal counters for each screenshot."});
#endif
#endif
    args.process(app);
#ifdef SHADCN_GALLERY_GPU
    if (!args.isSet("painter") && !shadcn::gpu::install())
        qWarning("3cpp GPU rendering unavailable on this platform, using QPainter");
#endif
    const bool capture = args.isSet("screenshot") || args.isSet("capture-all");
    const bool dark = args.isSet("dark");
    const auto motion = capture || args.isSet("reduced-motion") ? shadcn::MotionPolicy::Reduced
                                                                : shadcn::MotionPolicy::Full;
    auto parsePreset = [](const QString& raw) {
        const auto needle = raw.trimmed().toLower();
        for (std::size_t i = 0; i < static_cast<std::size_t>(shadcn::ThemePreset::Count); ++i) {
            const auto p = static_cast<shadcn::ThemePreset>(i);
            const auto name = shadcn::Theme::presetName(p);
            if (needle == QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size())))
                return p;
        }
        return shadcn::ThemePreset::Neutral;
    };
    shadcn::ThemePreset initialPreset = args.isSet("theme") ? parsePreset(args.value("theme"))
                                                            : shadcn::ThemePreset::Neutral;
    shadcn::ColorMode initialMode = dark ? shadcn::ColorMode::Dark : shadcn::ColorMode::Light;
    shadcn::install(app, shadcn::Theme::preset(initialPreset, initialMode), motion);
    if (args.isSet("rtl"))
        app.setLayoutDirection(Qt::RightToLeft);
    const auto names = gallery::components();
    if (args.isSet("component") && !names.contains(args.value("component"))) {
        std::cerr << "Unknown component\n";
        return 1;
    }
    if (args.isSet("report-sizes")) {
        // The documentation stage is a fixed height today, which leaves a progress bar
        // sitting in a band of empty space. Measure each demo at the stage width so the site
        // can size the frame to what the component actually occupies.
        const int stage = args.value("stage-width").toInt();
        QJsonArray rows;
        for (const auto& name : names) {
            auto* canvas = gallery::demo(name);
            auto* area = new QScrollArea;
            area->setFrameShape(QFrame::NoFrame);
            area->setWidgetResizable(true);
            area->setWidget(canvas);
            area->resize(stage, 320);
            area->show();
            QApplication::processEvents();
            const auto hint = canvas->sizeHint();
            rows.append(QJsonObject{
                {"name", name},
                {"width", hint.width()},
                {"height", hint.height()},
            });
            delete area;
        }
        QFile out(args.value("report-sizes"));
        if (!out.open(QIODevice::WriteOnly)) {
            std::cerr << "Could not write the size report\n";
            return 1;
        }
        out.write(QJsonDocument(rows).toJson());
        return 0;
    }
    if (args.isSet("capture-all")) {
        const QDir output(args.value("capture-all"));
        if (!QDir().mkpath(output.absolutePath()))
            return 1;
        for (const auto& name : names) {
            auto* preview = gallery::demo(name);
            // 16:9 matches the catalogue tile aspect ratio, so no capture is cropped.
            preview->resize(640, 360);
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
            if (!args.isSet("painter")) (void)shadcn::gpu::attachControls(*preview);
#endif
            preview->show();
            fitHeight(*preview);
            preview->setFocusPolicy(Qt::ClickFocus);
            preview->setFocus(Qt::MouseFocusReason);
            QApplication::processEvents();
            const bool saved = gallery::capture(*preview).save(
                output.filePath(name + (dark ? "-dark.png" : "-light.png")), "PNG");
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
            if (args.isSet("gpu-stats")) reportControls(*preview,name);
#endif
            delete preview;
            if (!saved) {
                std::cerr << "Could not save preview\n";
                return 1;
            }
        }
        return 0;
    }
    QWidget* window = nullptr;
    if (args.isSet("component")) {
        window = gallery::demo(args.value("component"));
        window->resize(640, 360);
    } else {
        window = gallery::shell(args.value("page"), initialPreset, motion);
        window->resize(1160, 820);
    }
    window->setWindowTitle("chadcn");
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
    if (!args.isSet("painter") && shadcn::gpu::attachControls(*window) && !capture) {
        auto* stats = new QTimer(window);
        QObject::connect(stats, &QTimer::timeout, window, [window] {
            const auto s = shadcn::gpu::controlStatistics(*window);
            window->setWindowTitle(s.backend == shadcn::gpu::Backend::Metal
                ? QStringLiteral("3cpp Metal   ·   %1 widgets   ·   %2 shapes   ·   %3 glyphs   ·   %4 draws   ·   %5 CPU fallbacks")
                    .arg(s.widgets).arg(s.shapes+s.paths).arg(s.glyphs).arg(s.draws).arg(s.fallbacks+s.rasterTiles)
                : QStringLiteral("chadcn   /   QPainter"));
        });
        stats->start(500);
    }
#endif
#ifdef Q_OS_WASM
    window->showFullScreen();
#else
    window->show();
    if (args.isSet("component")) fitHeight(*window);
#endif
    if (args.isSet("screenshot")) {
        const auto path = args.value("screenshot");
        QTimer::singleShot(150, window, [&, path] {
            const QFileInfo target(path);
            const auto saved = QDir().mkpath(target.absolutePath()) && gallery::capture(*window).save(path, "PNG");
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
            if (args.isSet("gpu-stats"))
                reportControls(*window,args.isSet("component") ? args.value("component") : args.value("page"));
#endif
            app.exit(saved ? 0 : 1);
        });
    }
    const int result = app.exec();
    delete window;
    return result;
}
