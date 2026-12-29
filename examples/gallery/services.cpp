// SPDX-License-Identifier: MIT
#include "host.hpp"

#include <QApplication>
#include <QHash>
#include <QJsonDocument>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <utility>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
#else
#include <QPlainTextEdit>
#include <QProcess>
#include <QVBoxLayout>
#endif

namespace gallery {
namespace {
struct Pending {
    Reply reply;
    Reply event;
    QMetaObject::Connection lifetime;
    bool stream;
};
QHash<int, Pending> pending;
int nextTicket = 0;

// Never hold a reference to a map entry while invoking a callback: it can
// delete its owner or issue a new request, invalidating the iterator.
void deliver(int ticket, const QJsonObject& data, bool event) {
    auto it = pending.find(ticket);
    if (it == pending.end()) return;
    Reply callback = event ? it->event : std::move(it->reply);
    if (event ? data.value("type").toString() == "closed" : !it->stream || data.contains("error")) {
        QObject::disconnect(it->lifetime);
        pending.erase(it);
    }
    if (callback) callback(data);
}

#ifdef Q_OS_WASM
void receive(int ticket, const std::string& json, bool event) {
    deliver(ticket, QJsonDocument::fromJson(QByteArray::fromStdString(json)).object(), event);
}

// Only program output is a browser frame. Track its Qt viewport, clipping to
// every scroll ancestor. Hide it under menus and dialogs, even if the program
// itself is interactive. The surface owns this event filter.
class DocumentSurface final : public QObject {
public:
    explicit DocumentSurface(QWidget* surface) : QObject(surface), surface_(surface), id_(++serial_) {
        surface->setProperty("galleryDocument", QVariant::fromValue<QObject*>(this));
        qApp->installEventFilter(this);
    }
    ~DocumentSurface() override {
        emscripten::val::module_property("removeDocument")(id_);
    }
    void load(const QString& html, const QString& title) {
        emscripten::val::module_property("loadDocument")(id_, html.toStdString(), title.toStdString());
        update();
    }
protected:
    bool eventFilter(QObject* target, QEvent* event) override {
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::Move:
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::ParentChange:
            if (auto* widget = qobject_cast<QWidget*>(target);
                widget && !scheduled_ && (widget == surface_ || widget->isAncestorOf(surface_) || widget->isWindow())) {
                scheduled_ = true;
                QTimer::singleShot(0, this, [this] { scheduled_ = false; update(); });
            }
            break;
        default: break;
        }
        return false;
    }
private:
    void update() const {
        const auto origin = surface_->mapToGlobal(QPoint{});
        QRect visible = surface_->visibleRegion().boundingRect();
        if (!surface_->isVisible() || QApplication::activeModalWidget() || QApplication::activePopupWidget()) visible = {};
        for (auto* window : QApplication::topLevelWidgets()) {
            if (window->isVisible() && window != surface_->window() && window->geometry().intersects(visible.translated(origin))) {
                visible = {};
                break;
            }
        }
        emscripten::val::module_property("positionDocument")(id_, origin.x(), origin.y(), surface_->width(), surface_->height(),
            visible.x(), visible.y(), visible.width(), visible.height());
    }
    inline static int serial_ = 0;
    QWidget* surface_;
    int id_;
    bool scheduled_ = false;
};
#else
// Keep the same WASI sandbox on desktop. Never compile and execute a user's
// program as a host binary. The worker and agent bridge already require Node.
class DesktopTransport final : public QProcess {
public:
    DesktopTransport() : QProcess(qApp) {
        setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(this, &QProcess::readyReadStandardOutput, this, [this] {
            while (canReadLine()) {
                const auto msg = QJsonDocument::fromJson(readLine()).object();
                deliver(msg["ticket"].toInt(), msg["data"].toObject(), msg["event"].toBool());
            }
        });
        connect(this, &QProcess::errorOccurred, this, [this] { fail(errorString()); });
        connect(this, &QProcess::finished, this, [this] { fail(tr("The gallery services stopped.")); });
        connect(qApp, &QApplication::aboutToQuit, this, [this] {
            closeWriteChannel();
            if (state() != NotRunning && !waitForFinished(800)) kill();
        });
    }
    void send(const QJsonObject& message) {
        if (state() == NotRunning) start("node", {QStringLiteral(SHADCN_DESKTOP_SERVICES), QStringLiteral("--stdio")});
        write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    }
private:
    void fail(const QString& error) {
        const auto tickets = pending.keys();
        for (int ticket : tickets) {
            if (pending.value(ticket).reply) deliver(ticket, {{"error", error}}, false);
            else deliver(ticket, {{"type", "closed"}, {"data", QJsonObject{{"reason", error}}}}, true);
        }
    }
};
QPointer<DesktopTransport> transport;
#endif

void release(int ticket) {
    if (!pending.remove(ticket)) return;
#ifdef Q_OS_WASM
    emscripten::val::module_property("releaseRequest")(ticket);
#else
    if (transport && transport->state() == QProcess::Running) transport->send({{"release", ticket}});
#endif
}
} // namespace

void request(QObject* owner, const QString& method, const QJsonObject& params, Reply reply, Reply event) {
    const int ticket = ++nextTicket;
    auto lifetime = QObject::connect(owner, &QObject::destroyed, [ticket] { release(ticket); });
    pending.insert(ticket, {std::move(reply), std::move(event), lifetime, method == "open"});
#ifdef Q_OS_WASM
    const auto json = QJsonDocument(params).toJson(QJsonDocument::Compact);
    emscripten::val::module_property("serviceRequest")(ticket, method.toStdString(), json.toStdString());
#else
    if (!transport) transport = new DesktopTransport;
    transport->send({{"ticket", ticket}, {"method", method}, {"params", params}});
#endif
}

void previewDocument(QWidget* surface, const QString& content, const QString& title) {
#ifdef Q_OS_WASM
    auto* frame = static_cast<DocumentSurface*>(surface->property("galleryDocument").value<QObject*>());
    if (content.isEmpty()) {
        surface->setProperty("galleryDocument", {});
        delete frame;
    } else {
        if (!frame) frame = new DocumentSurface(surface);
        frame->load(content, title);
    }
#else
    // The desktop Widgets build does not require Qt WebEngine. Untrusted output
    // stays inert; users can inspect it here or run the example in the web app.
    auto* code = surface->findChild<QPlainTextEdit*>("documentSource", Qt::FindDirectChildrenOnly);
    if (!code && content.isEmpty()) return;
    if (!code) {
        auto* box = new QVBoxLayout(surface);
        box->setContentsMargins(0, 0, 0, 0);
        code = new QPlainTextEdit(surface);
        code->setObjectName("documentSource");
        code->setReadOnly(true);
        box->addWidget(code);
    }
    code->setAccessibleName(title);
    code->setPlainText(content);
#endif
}

#ifdef Q_OS_WASM
EMSCRIPTEN_BINDINGS(gallery_host) {
    emscripten::function("receive", &receive);
    emscripten::function("navigate", +[](const std::string& slug) { navigate(QString::fromStdString(slug)); });
    emscripten::function("setReducedMotion", &setReducedMotion);
}
#endif
} // namespace gallery
