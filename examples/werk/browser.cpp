// SPDX-License-Identifier: MIT
#include "browser.hpp"
#include "shell.hpp"
#include <QApplication>
#include <QDesktopServices>
#include <QTextBrowser>
#include <QTimer>
#ifdef Q_OS_WASM
#include <emscripten/emscripten.h>
#endif

namespace werkapp {
QString welcomeHtml() {
    return QStringLiteral(R"HTML(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>New tab</title>
<style>:root{color-scheme:light dark;font:14px system-ui,sans-serif}
body{margin:0;display:grid;place-content:center;min-height:100vh;text-align:center;background:Canvas;color:CanvasText}
p{margin:1rem;opacity:.75}</style>
<body><p>Enter a web address above to open a page.</p></body></html>)HTML");
}
bool isWebAddress(const QUrl& url) {
    return url.isValid() && (url.scheme() == "https" || url.scheme() == "http") &&
        !url.host().isEmpty() && url.userInfo().isEmpty();
}
namespace {
// Qt WebAssembly owns a canvas, not a DOM layout. Only the browser guest is
// a real HTML element. Position it relative to the actual Qt window and hide
// it whenever the tab, a popup, or a modal would cover it.
class PortableSurface final : public WebSurface {
public:
    explicit PortableSurface(QWidget* parent) : WebSurface(parent) {
#ifdef Q_OS_WASM
        EM_ASM({
            const frame = document.createElement('iframe');
            frame.id = 'werk-browser'; frame.title = 'Browser';
            frame.sandbox = 'allow-forms allow-scripts';
            frame.referrerPolicy = 'no-referrer';
            frame.style.cssText = 'border:0;position:fixed;z-index:1;display:none;background:white';
            document.body.appendChild(frame);
        });
        auto* timer = new QTimer(this);
        connect(timer,&QTimer::timeout,this,&PortableSurface::place);
        timer->start(60);
#else
        auto* preview = new QTextBrowser;
        preview->setOpenLinks(false);
        preview->setFrameShape(QFrame::NoFrame);
        preview->setHtml(welcomeHtml());
        column(this,0,20)->addWidget(preview);
#endif
    }
    ~PortableSurface() override {
#ifdef Q_OS_WASM
        EM_ASM({ document.getElementById('werk-browser')?.remove(); });
#endif
    }
    void navigate(const QUrl& url) override {
#ifdef Q_OS_WASM
        if (index+1 < history.size()) history.resize(index+1);
        history.append(url);
        ++index; render();
#else
        if (!url.isEmpty() && isWebAddress(url)) QDesktopServices::openUrl(url);
        if (onState) onState({},false,false,false);
#endif
    }
    void step(bool forward) override {
        const int next = index + (forward ? 1 : -1);
        if (next >= 0 && next < history.size()) { index=next; render(); }
    }
    void reloadOrStop() override { render(); }
protected:
    void hideEvent(QHideEvent* event) override { WebSurface::hideEvent(event); place(); }
private:
    void render() {
#ifdef Q_OS_WASM
        const QUrl url = history.value(index);
        const QByteArray html = welcomeHtml().toUtf8();
        const QByteArray address = url.toEncoded();
        EM_ASM({
            const frame = document.getElementById('werk-browser');
            if (!frame) return;
            const url = UTF8ToString($0);
            if (url) { frame.removeAttribute('srcdoc'); frame.src = url; }
            else frame.srcdoc = UTF8ToString($1);
        },address.constData(),html.constData());
        if (onState) onState(url,index>0,index+1<history.size(),false);
        place();
#endif
    }
    void place() {
#ifdef Q_OS_WASM
        const bool visible = isVisible() && !QApplication::activeModalWidget() && !QApplication::activePopupWidget();
        const QPoint point = visible ? mapToGlobal(QPoint()) : QPoint();
        EM_ASM({
            const frame = document.getElementById('werk-browser');
            if (!frame) return;
            frame.style.display = $0 ? 'block' : 'none';
            frame.style.left = $1+'px'; frame.style.top = $2+'px';
            frame.style.width = $3+'px'; frame.style.height = $4+'px';
        },visible,point.x(),point.y(),width(),height());
#endif
    }
    QList<QUrl> history;
    int index = -1;
};
}

QWidget* browserPage(Shell& app) {
    auto* root = new QWidget;
    auto* layout = column(root,0);
    auto* bar = new QWidget;
    auto* tools = row(bar,4,8);
    auto* back = action("Back","chevron-left");
    auto* forward = action("Forward","chevron-right");
    auto* reload = action("Reload","retry");
    auto* address = new Input;
    address->setAccessibleName("Address");
    address->setObjectName("browserAddress");
    address->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    address->setPlaceholderText("Enter a web address");
    auto* external = action("Open in your browser","external");
    tools->addWidget(back); tools->addWidget(forward); tools->addWidget(reload);
    tools->addWidget(address,1); tools->addWidget(external);
    layout->addWidget(bar); layout->addWidget(divider());
    WebSurface* web = nullptr;
#ifdef Q_OS_MACOS
    if (QApplication::platformName() == "cocoa") web = makeWebKitSurface(root);
#endif
    if (!web) web = new PortableSurface(root);
    layout->addWidget(web,1);
    web->onState = [=](const QUrl& url, bool prev, bool next, bool busy) {
        back->setEnabled(prev); forward->setEnabled(next);
        reload->setLabel(busy ? "Stop" : "Reload");
        reload->setIcon(icon(busy ? "x" : "retry"));
        const bool http = isWebAddress(url);
        const auto display = http ? url.toDisplayString() : QString{};
        if (!address->hasFocus()) address->setText(display);
        external->setEnabled(http);
        external->setProperty("url",url);
    };
    web->onError = [&app](const QString& error) { app.notify("Unable to load this page",error); };
    QObject::connect(back,&PanelAction::clicked,web,[web] { web->step(false); });
    QObject::connect(forward,&PanelAction::clicked,web,[web] { web->step(true); });
    QObject::connect(reload,&PanelAction::clicked,web,&WebSurface::reloadOrStop);
    QObject::connect(address,&Input::returnPressed,web,[=,&app] {
        const auto value = address->text().trimmed();
        const bool home = value == "about:blank" || value.isEmpty();
        const auto url = home ? QUrl() : QUrl::fromUserInput(value);
        if (!home && !isWebAddress(url)) { app.notify("Enter an HTTP or HTTPS address"); return; }
        address->clearFocus();
        web->navigate(url);
    });
    QObject::connect(external,&PanelAction::clicked,web,[external] {
        const auto url = external->property("url").toUrl();
        if (isWebAddress(url)) QDesktopServices::openUrl(url);
    });
    web->onState({},false,false,false);
    web->navigate({});
    return root;
}
} // namespace werkapp
