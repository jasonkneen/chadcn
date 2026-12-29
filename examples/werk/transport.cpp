// SPDX-License-Identifier: MIT
// Same private-pipe / Wasm service protocol as examples/gallery/services.cpp.
// Agent sessions keep their ticket open. FTL compile jobs deliver progress
// events followed by one final reply, with no subscription left to release.
#include "acp.hpp"
#include <QCoreApplication>
#include <QHash>
#include <QJsonDocument>
#include <QTimer>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
#else
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QVersionNumber>
#include <QProcess>
#endif

namespace werkapp {
namespace {
struct Pending {
    ServiceReply reply, event;
    QMetaObject::Connection lifetime;
    bool session;
};
QHash<int,Pending> pending;
int serial=0;

void deliver(int ticket, const QJsonObject& result, bool event) {
    auto it=pending.find(ticket);
    if (it==pending.end()) return;
    auto callback=event ? it->event : std::move(it->reply);
    if (event ? result["type"]=="closed" : !it->session || result.contains("error")) {
        QObject::disconnect(it->lifetime);
        pending.erase(it);
    }
    if (callback) callback(result);
}
#ifdef Q_OS_WASM
EMSCRIPTEN_BINDINGS(werk_acp) {
    emscripten::function("receiveService", +[](int ticket, const std::string& json, bool event) {
        deliver(ticket,QJsonDocument::fromJson(QByteArray::fromStdString(json)).object(),event);
    });
}
#else
class Transport final : public QProcess {
public:
    Transport() : QProcess(QCoreApplication::instance()) {
        // Applications launched via Finder have a smaller PATH than a shell.
        auto env=QProcessEnvironment::systemEnvironment();
        auto folders=env.value("PATH").split(QDir::listSeparator(),Qt::SkipEmptyParts);
        folders << QFileInfo(QStringLiteral(WERK_NODE)).absolutePath() << QDir::homePath()+"/.local/bin";
#ifdef Q_OS_MACOS
        folders << "/opt/homebrew/bin" << "/usr/local/bin" << QDir::homePath()+"/.opencode/bin"
                << QDir::homePath()+"/.local/share/vite-plus/bin";
        // Finder does not source nvm. Include the active Node installation's
        // bin directory when the configured `node` is itself a symlink.
        folders << QFileInfo(QStringLiteral(WERK_NODE)).canonicalPath();
        QFile alias(QDir::homePath()+"/.nvm/alias/default");
        if (alias.open(QIODevice::ReadOnly)) {
            auto version=QString::fromUtf8(alias.readLine(40)).trimmed();
            if (version.startsWith('v')) version.remove(0,1);
            const auto parsed=QVersionNumber::fromString(version);
            if (!parsed.isNull() && parsed.toString()==version)
                folders << QDir::homePath()+"/.nvm/versions/node/v"+version+"/bin";
        }
#endif
        folders.removeAll(QString{});
        folders.removeDuplicates();
        env.insert("PATH",folders.join(QDir::listSeparator()));
        setProcessEnvironment(env);
        setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(this,&QProcess::readyReadStandardOutput,this,[this] {
            while (canReadLine()) {
                const auto packet=QJsonDocument::fromJson(readLine()).object();
                deliver(packet["ticket"].toInt(),packet["data"].toObject(),packet["event"].toBool());
            }
        });
        connect(this,&QProcess::errorOccurred,this,[this] { fail(errorString()); });
        connect(this,&QProcess::finished,this,[this] { fail("The ACP host stopped. Check Node and your profile configuration."); });
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,this,[this] {
            if (state()==NotRunning) return;
            closeWriteChannel();
            if (!waitForFinished(1200)) { terminate(); if (!waitForFinished(600)) kill(); }
        });
    }
    void send(const QJsonObject& packet) {
        if (state()==NotRunning) start(QStringLiteral(WERK_NODE),{QStringLiteral(WERK_BRIDGE),"--werk","--stdio"});
        write(QJsonDocument(packet).toJson(QJsonDocument::Compact)+'\n');
    }
private:
    void fail(const QString& error) {
        const auto tickets=pending.keys();
        for (const auto ticket : tickets) {
            if (pending.value(ticket).reply) deliver(ticket,{{"error",error}},false);
            else deliver(ticket,{{"type","closed"},{"data",QJsonObject{{"reason",error}}}},true);
        }
    }
};
QPointer<Transport> transport;
#endif
void release(int ticket) {
    if (!pending.remove(ticket)) return;
#ifdef Q_OS_WASM
    emscripten::val::module_property("releaseRequest")(ticket);
#else
    if (transport && transport->state()==QProcess::Running) transport->send({{"release",ticket}});
#endif
}
} // namespace
void serviceRequest(QObject* owner, const QString& method, const QJsonObject& args,
                    ServiceReply reply, ServiceReply event) {
    const int ticket=++serial;
    auto lifetime=QObject::connect(owner,&QObject::destroyed,[ticket] { release(ticket); });
    pending.insert(ticket,{std::move(reply),std::move(event),lifetime,method=="open"});
#ifdef Q_OS_WASM
    const auto json=QJsonDocument(args).toJson(QJsonDocument::Compact);
    emscripten::val::module_property("serviceRequest")(ticket,method.toStdString(),json.toStdString());
#else
    if (!transport) transport=new Transport;
    transport->send({{"ticket",ticket},{"method",method},{"params",args}});
#endif
}
} // namespace werkapp
