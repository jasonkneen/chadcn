// SPDX-License-Identifier: MIT
#include "preview.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QRhiWidget>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("3cpp Effects");
    QCommandLineParser args;
    args.addHelpOption();
    args.addOption({"screenshot", "Save a frame after verifying Metal presentation and exit.", "file"});
    args.process(app);
    shadcn::install(app, shadcn::Theme::neutral(shadcn::ColorMode::Dark));
    preview::Effects demo;
    demo.show();
    if (args.isSet("screenshot")) {
        QTimer::singleShot(750, &demo, [&] {
            auto* panel = demo.findChild<QStackedWidget*>()->currentWidget();
            const auto stats = shadcn::gpu::statistics(*panel);
            if (stats.backend != shadcn::gpu::Backend::Metal || !stats.frames) {
                qWarning() << "No Metal frame" << stats.error;
                app.exit(2);
                return;
            }
            qInfo() << "Metal frames" << stats.frames << "instances" << stats.instances;
            auto* surface = demo.findChild<QRhiWidget*>("shadcn3cppControls");
            const auto controls = shadcn::gpu::controlStatistics(demo);
            if (!surface || controls.backend != shadcn::gpu::Backend::Metal || !controls.shapes ||
                !controls.glyphs || !controls.surfaces || controls.fallbacks || controls.rasterTiles) {
                qWarning() << "Control rendering incomplete" << controls.error << controls.fallbacks
                           << controls.rasterTiles;
                app.exit(3);
                return;
            }
            qInfo() << "Metal controls" << controls.widgets << "shapes" << controls.shapes
                    << "glyphs" << controls.glyphs << "draws" << controls.draws;
            app.exit(surface->grabFramebuffer().save(args.value("screenshot")) ? 0 : 1);
        });
    }
    return app.exec();
}
