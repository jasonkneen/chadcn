// SPDX-License-Identifier: MIT
// Started before the separate plugin build. No app restart or guest rerun.
#include "../widget_plugins.hpp"
#include <shadcn/inline_artifact.hpp>
#include <QApplication>
#include <QDialog>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QLabel>

int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QTemporaryDir sandbox;
    if (!sandbox.isValid() || argc!=3) return 2;
    qputenv("WERK_WIDGET_DIR",sandbox.filePath("widgets").toUtf8());
    qputenv("WERK_BUILD_ROOT",sandbox.filePath("out").toUtf8());
    qputenv("SHADCN_LIB",QByteArray(argv[2]));
    shadcn::InlineArtifact card;
    werkapp::enableInstalledWidgets(card);
    card.setResult({"<LiveCounter>Ready</LiveCounter>"});
    card.show();
    const auto loaded=[&] {
        for (auto* label : card.findChildren<QLabel*>("independentCounter"))
            if (label->isVisible() && label->text()=="Ready") return true;
        return false;
    };
    if (loaded()) return 3;
    QProcess compiler;
    compiler.setProcessChannelMode(QProcess::ForwardedChannels);
    QObject::connect(&compiler,&QProcess::finished,&app,[&](int code) {
        if (code) app.exit(code);
        else QTimer::singleShot(1500,&app,[&] {
            if (!loaded()) return app.exit(4);
            qInfo()<<"PASS: pre-existing artifact instantiated independent widget without rebuilding or restarting the app";
            app.quit();
        });
    });
    const auto root=QString::fromLocal8Bit(argv[1]);
    compiler.start("bash",{root+"/tools/build-werk-widget.sh","LiveCounter",root+"/examples/werk/tests/live_counter.hpp"});
    return app.exec();
}
