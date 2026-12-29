// SPDX-License-Identifier: MIT
#include "widget_plugins.hpp"
#include <shadcn/inline_artifact.hpp>
#ifndef Q_OS_WASM
#include <shadcn/artifact_plugin.hpp>
#include <QDir>
#include <QFileSystemWatcher>
#include <QPluginLoader>
#include <QRegularExpression>
#include <QTimer>
#endif

namespace werkapp {
#ifndef Q_OS_WASM
namespace {
QString pluginFolder() {
    const auto folder=qEnvironmentVariable("WERK_WIDGET_DIR",QDir::homePath()+"/.config/shadcn-cpp/widgets");
    return QDir::isAbsolutePath(folder) ? QDir::cleanPath(folder) : QString{};
}

// Each build publishes an immutable, versioned module. Keep the old image
// mapped while any previous widget, queued slot or deferred delete can use it.
// Only inspect metadata at discovery time, and instantiate on actual use.
QMap<QString,QString> installed(const QString& folder) {
    QMap<QString,QString> modules;
    if (folder.isEmpty() || QFileInfo(folder).isSymLink()) return modules;
    static const QRegularExpression filename("^([A-Z][A-Za-z0-9]{0,63})-[a-f0-9]{16}\\.(?:so|dylib|dll)$");
    const auto entries=QDir(folder).entryInfoList(QDir::Files|QDir::NoSymLinks|QDir::Readable,QDir::Time);
    for (const auto& file : entries) {
        const auto tag=filename.match(file.fileName()).captured(1);
        if (tag.isEmpty() || modules.contains(tag) || file.permissions().testFlag(QFile::WriteOther)) continue;
        QPluginLoader loader(file.absoluteFilePath());
        if (loader.metaData()["IID"].toString()==QLatin1String(SHADCN_ARTIFACT_PLUGIN_IID))
            modules.insert(tag,file.absoluteFilePath());
    }
    return modules;
}

void bind(shadcn::InlineArtifact& card,const QMap<QString,QString>& modules) {
    for (auto it=modules.cbegin();it!=modules.cend();++it) {
        card.setComponent(it.key(),[path=it.value(),name=it.key()](const QVariantMap& props,const QString& text) -> QWidget* {
            QPluginLoader module(path);
            module.setLoadHints(QLibrary::PreventUnloadHint);
            if (auto* factory=qobject_cast<shadcn::ArtifactPlugin*>(module.instance())) {
                if (auto* widget=factory->create(props,text)) return widget;
            }
            auto* error=new QLabel(QObject::tr("Could not load widget: %1").arg(name));
            error->setTextFormat(Qt::PlainText);
            return error;
        });
    }
}
} // namespace
#endif

void enableInstalledWidgets(shadcn::InlineArtifact& card) {
#ifndef Q_OS_WASM
    const auto folder=pluginFolder();
    if (folder.isEmpty() || QFileInfo(folder).isSymLink()) return;
    // Provision the watched directory before the first install. Merely opening
    // an artifact must not make a per-card dependency on its existence.
    if (!QDir().mkpath(folder)) return;
    const auto modules=installed(folder);
    bind(card,modules);
    // Watch an explicitly provisioned directory. Newly installed versions
    // refresh matching open previews without re-running any generated program.
    auto* watcher=new QFileSystemWatcher(&card);
    watcher->addPath(folder);
    auto refresh=[folder,known=modules,watcher,&card]() mutable {
        if (watcher->directories().isEmpty() && QDir(folder).exists()) watcher->addPath(folder);
        const auto next=installed(folder);
        if (next==known) return;
        bool affected=false;
        for (auto i=known.cbegin();i!=known.cend();++i) {
            if (!next.contains(i.key())) card.setComponent(i.key(),{});
        }
        for (const auto& tag : next.keys()+known.keys()) {
            if (next.value(tag)!=known.value(tag) && card.result().output.contains('<'+tag)) affected=true;
        }
        bind(card,next);
        known=next;
        if (affected && !card.isRunning()) {
            const auto state=card.controlState();
            card.setResult(card.result());
            card.restoreControlState(state);
        }
    };
    auto* debounce=new QTimer(&card);
    debounce->setSingleShot(true);
    QObject::connect(debounce,&QTimer::timeout,&card,refresh);
    QObject::connect(watcher,&QFileSystemWatcher::directoryChanged,debounce,[debounce] {debounce->start(75);});
    QObject::connect(&card,&shadcn::InlineArtifact::runRequested,debounce,[debounce] {debounce->start(0);});
#else
    Q_UNUSED(card);
#endif
}
} // namespace werkapp
