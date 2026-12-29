// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "browser.hpp"
#ifdef WERK_GPU
#include <shadcn/gpu.hpp>
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <QSettings>
#include <QTextStream>
#include <QTimer>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
namespace { QPointer<werkapp::Shell> webWindow; }
EMSCRIPTEN_BINDINGS(werk_shell) {
    emscripten::function("flushState", +[] { if (webWindow) webWindow->saveState(); });
    emscripten::function("syncSystemMode", +[] { if (webWindow) webWindow->syncSystemMode(); });
    emscripten::function("openScreen", +[](const std::string& id) {
        if (webWindow) webWindow->go(id.empty() ? webWindow->home() : QString::fromStdString(id));
    });
}
#endif

using namespace werkapp;

#ifndef Q_OS_WASM
namespace {
void reportRenderer(const Shell& window, const QString& page) {
    QJsonObject row{{"page",page},{"current",window.current()},{"backend","painter"}};
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    const auto s = shadcn::gpu::controlStatistics(window);
    if (s.backend == shadcn::gpu::Backend::Metal) row["backend"] = "metal";
    row["frames"] = qint64(s.frames);
    row["widgets"] = s.widgets;
    row["shapes"] = s.shapes;
    row["glyphs"] = s.glyphs;
    row["paths"] = s.paths;
    row["surfaces"] = s.surfaces;
    row["draws"] = s.draws;
    row["rasterTiles"] = s.rasterTiles;
    row["fallbacks"] = s.fallbacks;
    row["gpuMilliseconds"] = s.gpuMilliseconds;
    row["error"] = s.error;
#endif
    QTextStream(stdout) << QJsonDocument(row).toJson(QJsonDocument::Compact) << Qt::endl;
}

bool saveScreen(Shell& window, const QString& file) {
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    return shadcn::gpu::grabControls(window).save(file, "PNG");
#else
    return window.grab().save(file, "PNG");
#endif
}
}
#endif

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("Werk");
    app.setApplicationVersion(WERK_UI_VERSION);
#ifndef Q_OS_WASM
    // A preview may keep its own appearance without redirecting HOME or
    // XDG_CONFIG_HOME for the user's CLI sign-in and provider configuration.
    const auto settingsDir = qEnvironmentVariable("WERK_SETTINGS_DIR");
    if (!settingsDir.isEmpty()) QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir);
#endif
    QCommandLineParser args;
    args.setApplicationDescription("Werk · native workspace for ACP agents");
    args.addHelpOption();
    args.addOption({"page", "Open a screen (see --list).", "id"});
    args.addOption({"panel", "Open a workspace panel.", "id"});
    args.addOption({"dark", "Use n8n dark for this launch."});
    args.addOption({"theme", "Theme name (e.g. brutal-linen), light, dark or system.", "name"});
    args.addOption({"reduced-motion", "Reduce motion."});
    args.addOption({"painter", "Use Qt software painting for this launch."});
#ifndef Q_OS_WASM
    args.addOption({"gpu-stats", "Print renderer statistics as JSON at startup or for each captured screen."});
    args.addOption({"list", "List screens and exit."});
    args.addOption({"size", "Initial width x height in logical pixels.", "WxH", "1380x860"});
    args.addOption({"screenshot", "Save the current view as a PNG and exit.", "path"});
    args.addOption({"capture-all", "Render each screen as a PNG and exit.", "directory"});
#endif
    args.process(app);
    const auto available = app.primaryScreen()->availableSize();
    auto size = available;
#ifndef Q_OS_WASM
    if (args.isSet("list")) {
        QTextStream out(stdout);
        for (const auto& dest : destinations()) out << dest.id << '\t' << dest.title << '\n';
        return 0;
    }
    const auto dimensions = args.value("size").toLower().split('x');
    size = QSize(dimensions.value(0).toInt(), dimensions.value(1).toInt());
    if (size.width() < 300 || size.height() < 300 || size.width() > 8192 || size.height() > 8192)
        args.showHelp(2);
    if (!args.isSet("size")) size = size.boundedTo(available);
#endif
#ifdef WERK_GPU
    if (!args.isSet("painter") && !shadcn::gpu::install())
        qWarning("Werk: GPU renderer unavailable on this platform, using QPainter");
#endif
    auto appearance = Appearance::load();
    const auto override = args.value("theme").toLower();
    if (validMode(override)) appearance = {"n8n",override};
    else if (validTheme(override)) appearance = {override, appearance.mode};
    else if (!override.isEmpty() && !UserThemes::read(args.value("theme")).isNull())
        appearance = {args.value("theme"), appearance.mode};
    else if (!override.isEmpty()) args.showHelp(2);
    else if (args.isSet("dark")) appearance = {"n8n","dark"};
    const auto initial = args.value("page");
    // Like the Qt gallery, retain the top-level widget across the Wasm event loop.
    auto* window = new Shell(initial,appearance,args.isSet("reduced-motion"));
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    // Install the window surface before panels and titlebar code request native handles.
    if (!args.isSet("painter") && app.platformName() == "cocoa" && !shadcn::gpu::attachControls(*window))
        qWarning("Werk: could not attach the Metal control surface");
#endif
    window->resize(size);
    if (args.isSet("panel")) window->showPanel(args.value("panel"));
#ifdef Q_OS_WASM
    webWindow = window;
    window->showFullScreen();
#else
#ifdef Q_OS_MACOS
    if (app.platformName() == "cocoa") attachWindowChrome(*window);
#endif
    window->show();
    const bool stats = args.isSet("gpu-stats");
    if (args.isSet("screenshot") || args.isSet("capture-all")) {
        const bool all = args.isSet("capture-all");
        const QString path = args.value(all ? "capture-all" : "screenshot");
        if (!QDir().mkpath(all ? path : QFileInfo(path).absolutePath())) return 1;
        QStringList ids;
        if (all) {
            for (const auto& d : destinations()) if (d.area != Area::Other) ids << d.id;
        } else ids << window->current();
        auto* timer = new QTimer(window);
        // Saving or closing a Cocoa window can process nested events. Never
        // start a second capture while the previous frame is being exported.
        timer->setSingleShot(true);
        timer->setInterval(80);
        QObject::connect(timer, &QTimer::timeout, window, [=, &app, index = 0]() mutable {
            if (index) {
                const auto file = all ? QDir(path).filePath(ids[index-1] + ".png") : path;
                if (!saveScreen(*window, file)) return app.exit(1);
                if (stats) reportRenderer(*window, ids[index-1]);
            }
            if (index == ids.size()) return app.quit();
            if (all) window->go(ids[index]);
            ++index;
            timer->start();
        });
        timer->start();
    } else if (stats) {
        QTimer::singleShot(200, window, [window] { reportRenderer(*window, window->current()); });
    }
#endif
    const auto result = app.exec();
    delete window;
    return result;
}
