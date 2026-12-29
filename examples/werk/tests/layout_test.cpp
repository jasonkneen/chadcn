// SPDX-License-Identifier: MIT
#include "../shell.hpp"
#include <QApplication>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTimer>

using namespace werkapp;
#define CHECK(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << shell.current() << shell.width() << #expr; return 1; } } while(false)

// Record the first real paint, not the provisional geometry during construction.
class FirstFrame final : public QObject {
public:
    explicit FirstFrame(QWidget& window) : window_(window) { qApp->installEventFilter(this); }
    void reset() { first_.clear(); }
    bool stable(QWidget* page) const {
        if (!page) return false;
        bool painted=false;
        for (auto it=first_.cbegin(); it!=first_.cend(); ++it) {
            auto* w=it.key();
            if (w!=page && !page->isAncestorOf(w)) continue;
            painted=true;
            if (w->isVisible() && bounds(w)!=it.value()) {
                qWarning() << "First frame moved" << w << it.value() << bounds(w);
                return false;
            }
        }
        // A scroll area's viewport can paint without its outer frame.
        return painted;
    }
protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type()==QEvent::Paint) {
            auto* w=qobject_cast<QWidget*>(object);
            if (w && w->window()==&window_ && !first_.contains(w)) {
                first_.insert(w,bounds(w));
                connect(w,&QObject::destroyed,this,[this,w] { first_.remove(w); });
            }
        }
        return false;
    }
private:
    QRect bounds(QWidget* w) const { return {w->mapTo(&window_,QPoint{}),w->size()}; }
    QWidget& window_;
    QHash<QWidget*,QRect> first_;
};

static void settle() {
    for (int i=0; i<10; ++i) {
        QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QApplication::processEvents();
    }
}

int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    qputenv("WERK_MODEL_SETTINGS",sandbox.filePath("models.json").toUtf8());
    qunsetenv("WERK_ACP_CWD");
    qputenv("WERK_MCP_CONFIG",sandbox.filePath("mcp.json").toUtf8());
    Shell shell("settings");
    shell.show();
    settle();
    FirstFrame frame(shell);
    // A first visit (and a rebuilt workspace overview) must not paint the
    // narrow gutter or stacked filter layout before switching to desktop.
    shell.resize(1362, 1110);
    settle();
    for (const QString& id : {"bots", "overview", "recent", "overview", "bots", "settings"}) {
        frame.reset();
        shell.go(id);
        settle();
        auto* screen = shell.findChild<QWidget*>("screen-" + id);
        CHECK(screen && screen->isVisible() && frame.stable(screen));
    }
    QPointer<QAbstractButton> editor=shell.findChild<QAbstractButton*>("nav-settings");
    CHECK(editor);
    const auto pos = [&shell](QWidget* w) { return w->mapTo(&shell,QPoint{}); };
    for (int width : {1380,1140,820,390}) {
        shell.resize(width,860);
        settle();
        QPoint heading, description;
        const auto editorPos=pos(editor);
        int count=0;
        for (const auto& d : destinations()) {
            if (d.area!=Area::Settings) continue;
            const bool switching=shell.current()!=d.id;
            frame.reset();
            shell.go(d.id);
            settle();
            CHECK(editor && (shell.mobile() || (editor->isVisible() && pos(editor)==editorPos)));
            auto* screen=shell.findChild<QWidget*>("screen-"+d.id);
            CHECK(screen && screen->isVisible());
            if (switching) CHECK(frame.stable(screen));
            auto* head=screen->findChild<PageHeader*>();
            CHECK(head && head->isVisible());
            QLabel *title=nullptr, *detail=nullptr;
            for (auto* label : head->findChildren<QLabel*>()) {
                if (label->text()==head->accessibleName()) title=label;
                if (label->text()==head->accessibleDescription()) detail=label;
            }
            CHECK(title && detail);
            if (count++ == 0) { heading=pos(title); description=pos(detail); }
            if (pos(title)!=heading || pos(detail)!=description)
                qWarning() << "title" << pos(title) << heading << "subtitle" << pos(detail) << description;
            CHECK(pos(title)==heading && pos(detail)==description);
        }
        CHECK(count==13);
        qInfo() << width << "px:" << count << "settings titles and descriptions aligned at" << heading << description;
    }
    shell.resize(1380,860);
    shell.go("chat");
    settle();
    auto* bar=shell.findChild<WindowBar*>();
    auto* sidebar=shell.findChild<QWidget*>("werkSidebar");
    CHECK(bar && sidebar && sidebar->isVisible());
    // Visiting settings should hide the inspector without resizing the page
    // over several frames. Returning to chat restores the pane immediately.
    shell.setReducedMotion(true);
    bar->setPanelOpen(true);
    settle();
    shell.setReducedMotion(false);
    frame.reset();
    shell.go("settings");
    CHECK(!shell.findChild<QVariantAnimation*>("paneMotion"));
    settle();
    CHECK(frame.stable(shell.findChild<QWidget*>("screen-settings")));
    shell.go("chat");
    CHECK(!shell.findChild<QVariantAnimation*>("paneMotion"));
    settle();
    auto* clip=sidebar->parentWidget();
    const int width=clip->width();
    bar->setSidebarOpen(false);
    auto* motion=clip->findChild<QVariantAnimation*>("paneMotion");
    CHECK(motion);
    motion->setCurrentTime(90);
    CHECK(clip->width()>0 && clip->width()<width && sidebar->width()==width);
    const int partial=clip->width();
    bar->setSidebarOpen(true);
    motion=clip->findChild<QVariantAnimation*>("paneMotion");
    CHECK(motion && motion->startValue().toInt()==partial);
    motion->setCurrentTime(motion->duration());
    settle();
    CHECK(clip->width()==width);
    shell.setReducedMotion(true);
    bar->setSidebarOpen(false);
    CHECK(!sidebar->isVisible() && !clip->findChild<QVariantAnimation*>("paneMotion"));
    bar->setSidebarOpen(true);
    CHECK(sidebar->isVisible());
    qInfo() << "PASS: stable navigation, reversible pane motion and reduced motion";
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
    return app.exec();
}
