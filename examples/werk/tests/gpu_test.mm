// SPDX-License-Identifier: MIT
// Exercise the actual Werk shell, including controls created after attachment.
#include "../browser.hpp"
#include "../shell.hpp"
#include <shadcn/ai.hpp>
#include <shadcn/data.hpp>
#include <shadcn/gpu.hpp>
#include <QApplication>
#include <QDialog>
#include <QFileDialog>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTimer>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

using namespace werkapp;

#define CHECK(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << #expr; return 1; } } while (false)

// Exercise the real executable before testing controls in this process.
static bool launch(const QTemporaryDir& profile, bool metal) {
    const QString png = profile.filePath(metal ? "metal.png" : "painter.png");
    QStringList args{"--page", "updates", "--size", "920x610", "--gpu-stats", "--screenshot", png};
    if (!metal) args << "--painter";
    QProcess child;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("WERK_SETTINGS_DIR", profile.path());
    env.insert("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
    child.setProcessEnvironment(env);
    child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    child.start(QStringLiteral(WERK_BINARY), args);
    if (!child.waitForFinished(20000) || child.exitStatus() != QProcess::NormalExit || child.exitCode()) return false;
    const auto stats = QJsonDocument::fromJson(child.readAllStandardOutput()).object();
    if (stats["current"] != "updates" || QImage(png).isNull()) return false;
    if (!metal) return stats["backend"] == "painter";
    return stats["backend"] == "metal" && stats["frames"].toInt() > 0 && stats["widgets"].toInt() > 0 &&
           stats["glyphs"].toInt() > 0 && stats["draws"].toInt() > 0 && stats["fallbacks"].toInt(-1) == 0 &&
           stats["rasterTiles"].toInt(-1) == 0 && stats["error"].toString().isEmpty();
}

static bool rendered(QWidget& window) {
    const auto last = gpu::controlStatistics(window).frames;
    window.update();
    if (!QTest::qWaitFor([&] { return gpu::controlStatistics(window).frames > last; }, 3000))
        return false;
    const auto image = gpu::grabControls(window);
    const auto s = gpu::controlStatistics(window);
    qInfo() << window.windowTitle() << s.widgets << "widgets," << s.glyphs << "glyphs,"
            << s.draws << "draws," << s.fallbacks << "fallbacks," << s.rasterTiles << "raster tiles" << s.error;
    return s.backend == gpu::Backend::Metal && s.error.isEmpty() && s.draws > 0 &&
           s.widgets > 1 && s.glyphs > 0 && s.fallbacks == 0 && s.rasterTiles == 0 &&
           !image.isNull() && image.size() == window.size() * window.devicePixelRatioF();
}

// Verify the Metal frame in both scroll pages and dialogs. The inside of
// each leading edge must be clear, and the hard shadow must be outside
// the lower and trailing edges with transparent corners.
static bool hasRaisedField(QWidget& window, const QString& name, const Appearance& appearance) {
    auto* field = window.findChild<QWidget*>(name);
    if (!field || !field->isVisible() || (!qobject_cast<Input*>(field) && !qobject_cast<Textarea*>(field)))
        return false;
    const auto frame = gpu::grabControls(window);
    const auto pixel = [&](int x, int y) {
        return frame.pixelColor(field->mapTo(&window, QPoint(x,y)) * window.devicePixelRatioF());
    };
    const auto style = themeFor(appearance).surfaces();
    const auto c = style.input.color;
    const auto shadow = QColor::fromRgbF(c.r,c.g,c.b).rgb();
    const auto fill = ink(Role::Background).rgb();
    const int inner = qCeil(style.borderWidth) + 1;
    return style.input.x > 0 && style.input.y > 0 &&
           pixel(28,inner).rgb() == fill && pixel(inner,16).rgb() == fill &&
           pixel(28,field->height()-1).rgb() == shadow && pixel(field->width()-1,16).rgb() == shadow &&
           pixel(0,0) == pixel(-1,0);
}

// WebKit can load, accept clicks and even produce snapshots behind a
// full-window Qt surface. Check the actual AppKit host and stacking too.
static WKWebView* browserInWindow(Shell& shell) {
    auto* compositor = shell.findChild<QWidget*>("shadcn3cppControls", Qt::FindDirectChildrenOnly);
    if (!compositor || compositor->internalWinId()) return nil;
    auto* root = (__bridge NSView*)reinterpret_cast<void*>(shell.winId());
    for (auto* child : shell.findChildren<QWidget*>()) {
        auto* surface = dynamic_cast<WebSurface*>(child);
        if (!surface || !surface->isVisible() || !surface->internalWinId()) continue;
        auto* host = (__bridge NSView*)reinterpret_cast<void*>(surface->internalWinId());
        if (host.superview != root || host.hiddenOrHasHiddenAncestor || NSIsEmptyRect(host.visibleRect)) continue;
        const auto pos = surface->mapTo(&shell, QPoint());
        const NSRect expected = NSMakeRect(pos.x(), pos.y(), surface->width(), surface->height());
        if (!NSEqualRects(host.frame, expected)) continue;
        for (NSView* view in host.subviews) {
            if (![view isKindOfClass:WKWebView.class] || !NSEqualRects(view.frame, host.bounds)) continue;
            auto* web = (WKWebView*)view;
            if (!web.hidden && !web.loading && web.title.length) return web;
        }
    }
    return nil;
}

// A loopback response exposes navigator.userAgent in its title. Check the
// first network request as well as the value seen by the page, without a
// public service, persistent cookies or access to a user's browser data.
static bool verifyBrowserAgent(WKWebView* web, Shell& shell) {
    QByteArray agent;
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) return false;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto* socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &agent] {
            if (!socket->peek(65536).contains("\r\n\r\n")) return;
            const auto request = socket->readAll();
            if (request.startsWith("GET /probe ")) {
                for (const auto& line : request.split('\n'))
                    if (line.toLower().startsWith("user-agent:")) agent = line.mid(11).trimmed();
            }
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
                          "<script>document.title=navigator.userAgent</script>");
            socket->disconnectFromHost();
        });
    });
    auto* address = shell.findChild<Input*>("browserAddress");
    if (!address) return false;
    address->setText("http://127.0.0.1:" + QString::number(server.serverPort()) + "/probe");
    QTest::keyClick(address, Qt::Key_Return);
    if (!QTest::qWaitFor([&] {
        return !agent.isEmpty() && !web.loading && QString::fromNSString(web.title).toUtf8() == agent;
    }, 10000)) return false;
    qInfo() << "Browser request and navigator.userAgent:" << agent;
    return agent.startsWith("Mozilla/") && agent.contains("Macintosh") &&
           agent.contains("AppleWebKit/") && agent.contains(" Safari/") && agent.endsWith(" Werk/" WERK_UI_VERSION);
}

static NSOpenPanel* openPanel(QWidget& owner) {
    auto* view = (__bridge NSView*)reinterpret_cast<void*>(owner.winId());
    auto* sheet = view.window.attachedSheet;
    return [sheet isKindOfClass:NSOpenPanel.class] && sheet.visible ? (NSOpenPanel*)sheet : nil;
}

static QAbstractButton* browseButton(QWidget& window) {
    for (auto* button : window.findChildren<QAbstractButton*>())
        if (button->isVisible() && button->text().startsWith("Browse")) return button;
    return nullptr;
}

int main(int argc, char** argv) {
    QTemporaryDir profile;
    CHECK(profile.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile.path());
    for (const auto* key : {"WERK_STATE_FILE", "WERK_MODEL_SETTINGS", "WERK_ACP_CONFIG", "WERK_MCP_CONFIG"})
        qputenv(key, profile.filePath(QString::fromLatin1(key) + ".json").toUtf8());
    qputenv("N8N_WERK_HOME", profile.path().toUtf8());
    qputenv("WERK_WIDGET_DIR", profile.filePath("widgets").toUtf8());
    qunsetenv("WERK_ACP_CWD");
    qunsetenv("WERK_ACP_PROFILES");
    QApplication app(argc, argv);
    app.setApplicationVersion(WERK_UI_VERSION);
    CHECK(launch(profile, true));
    CHECK(launch(profile, false));
    CHECK(gpu::install());
    Shell shell("new-thread", {}, true);
    CHECK(gpu::attachControls(shell));
    attachWindowChrome(shell);
    shell.resize(1220, 780);
    shell.show();
    CHECK(QTest::qWaitForWindowExposed(&shell));
    CHECK(rendered(shell));

    auto* prompt = shell.findChild<PromptInput*>("werkPrompt");
    CHECK(prompt && prompt->isVisible());
    const auto before = gpu::grabControls(shell);
    QTest::keyClicks(&prompt->editor(), "Local draft");
    CHECK(prompt->text() == "Local draft");
    CHECK(rendered(shell) && gpu::grabControls(shell) != before);

    shell.showCommands();
    auto* command = shell.findChild<Command*>("commands");
    CHECK(command && command->window() != &shell);
    auto* modal = qobject_cast<QDialog*>(command->window());
    CHECK(modal && QTest::qWaitForWindowExposed(modal));
    QTest::keyClicks(&command->search(), "Updates");
    CHECK(rendered(*modal));
    QTest::keyClick(&command->search(), Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return shell.current() == "updates"; }, 3000));
    CHECK(rendered(shell));

    shell.go("flags");
    auto* board = shell.findChild<Switch*>("flag-board");
    CHECK(board && board->isVisible() && !board->isChecked());
    QTest::mouseClick(board, Qt::LeftButton);
    CHECK(shell.flagEnabled("board"));
    shell.go("board");
    CHECK(shell.current() == "board" && rendered(shell));
    shell.setMode("light");
    shell.resize(390, 740);
    CHECK(rendered(shell));
    shell.resize(1120, 760);
    shell.go("browser");
    CHECK(rendered(shell));
    CHECK(QTest::qWaitFor([&] { return browserInWindow(shell) != nil; }, 10000));
    auto* browser = browserInWindow(shell);
    shell.resize(1240, 812);
    CHECK(QTest::qWaitFor([&] { return browserInWindow(shell) == browser; }, 3000));
    shell.go("new-thread");
    CHECK(QTest::qWaitFor([&] { return browser.hiddenOrHasHiddenAncestor || !browser.window; }, 3000));
    shell.go("browser");
    CHECK(QTest::qWaitFor([&] { return browserInWindow(shell) == browser; }, 3000));
    CHECK(rendered(shell));
    CHECK(verifyBrowserAgent(browser, shell));
    auto* panes = shell.findChild<PaneManager*>();
    CHECK(panes && panes->page("thread") && panes->page("browser"));
    const auto chatPane = panes->paneOf("thread");
    auto* chat = panes->page("thread");
    auto* page = panes->page("browser");
    const auto bounds = [&](QWidget* widget) { return QRect(widget->mapTo(&shell, QPoint{}),widget->size()); };
    for (const auto edge : {Qt::LeftEdge,Qt::RightEdge}) {
        const auto added = panes->splitTab("browser", chatPane, edge);
        CHECK(!added.isEmpty() && rendered(shell));
        auto* split = panes->findChild<ResizablePanelGroup*>(Qt::FindDirectChildrenOnly);
        CHECK(split && split->orientation() == Qt::Horizontal);
        CHECK(chat->isVisible() && page->isVisible() && !bounds(chat).intersects(bounds(page)));
        CHECK((bounds(page).left() < bounds(chat).left()) == (edge == Qt::LeftEdge));
        const auto left = bounds(edge == Qt::LeftEdge ? page : chat);
        const auto right = bounds(edge == Qt::LeftEdge ? chat : page);
        CHECK(right.left() - left.right() == 2);
        const auto frame = gpu::grabControls(shell);
        if (qEnvironmentVariableIsSet("WERK_SPLIT_TRACE"))
            frame.save(qEnvironmentVariable("WERK_SPLIT_TRACE") + (edge == Qt::LeftEdge ? "/left.png" : "/right.png"));
        for (int y : {left.top()-8, left.center().y(), left.bottom()-1}) {
            const int x=left.right()+1;
            const auto px=[&](int delta){return frame.pixelColor(QPoint(x+delta,y) * shell.devicePixelRatioF()).name();};
            qInfo()<<"rule:"<<left<<right<<bounds(split->handle(1))<<y<<px(-1)<<px(0)<<px(1)<<ink(Role::Border).name();
        }
        for (int y : {left.top()-8, left.center().y(), left.bottom()-1})
            CHECK(frame.pixelColor(QPoint(left.right()+1,y) * shell.devicePixelRatioF()).rgb() == ink(Role::Border).rgb());
        for (const auto& sizes : {QList<int>{950,100}, QList<int>{100,950}}) {
            split->setPanelSizes(sizes);
            CHECK(rendered(shell));
            CHECK(QTest::qWaitFor([&] { return browserInWindow(shell) == browser; }, 3000));
            CHECK(page->width() >= 320 && chat->width() >= 320);
        }
        shell.resize(390,810);
        CHECK(rendered(shell));
        CHECK(QTest::qWaitFor([&] { return browserInWindow(shell) == browser; }, 3000));
        CHECK(split->orientation() == Qt::Vertical && !bounds(chat).intersects(bounds(page)));
        shell.resize(1240,812);
        CHECK(rendered(shell));
        CHECK(split->orientation() == Qt::Horizontal);
        CHECK(panes->moveTab("browser", chatPane));
        CHECK(rendered(shell) && panes->paneIds().size() == 1);
        CHECK(QTest::qWaitFor([&] { return browserInWindow(shell) == browser; }, 3000));
    }
    qInfo() << "PASS: WebKit browser identity, native view placement, split resize, stacking and rejoin";
    shell.go("new-thread");
    shell.showPanel("files");
    CHECK(rendered(shell));

    shell.go("settings");
    shell.setTheme("brutal-sage");
    CHECK(rendered(shell));
    const auto sage = gpu::grabControls(shell);
    shell.setTheme("brutal-iris");
    CHECK(rendered(shell) && gpu::grabControls(shell) != sage);

    // Exercise single and multiline surfaces together inside a scroll page.
    shell.go("bot-new");
    CHECK(rendered(shell));
    CHECK(hasRaisedField(shell, "botName", shell.appearance()));
    CHECK(hasRaisedField(shell, "botInstructions", shell.appearance()));

    // The real NSOpenPanel must stay attached to the Metal window.
    shell.go("new-workspace");
    CHECK(rendered(shell));
    auto* folder = shell.findChild<Input*>("workspaceFolder");
    auto* browse = browseButton(shell);
    CHECK(folder && browse);
    CHECK(hasRaisedField(shell, "workspaceFolder", shell.appearance()));
    shell.setMode("dark");
    CHECK(rendered(shell) && hasRaisedField(shell, "workspaceFolder", shell.appearance()));
    const auto chosen = profile.filePath("chosen");
    CHECK(QDir().mkpath(chosen));
    folder->setText(profile.path());
    for (const bool accept : {false, true}) {
        if (accept) folder->setText(chosen);
        browse->click();
        CHECK(QTest::qWaitFor([&] { return openPanel(shell) != nil; }, 5000));
        auto* panel = openPanel(shell);
        CHECK(panel.canChooseDirectories && !panel.canChooseFiles);
        auto* picker = qobject_cast<QFileDialog*>(app.activeModalWidget());
        CHECK(picker);
        QSignalSpy selected(picker, &QFileDialog::fileSelected);
        if (accept) {
            CHECK(QTest::qWaitFor([&] {
                return QFileInfo(QString::fromNSString(panel.URLs.firstObject.path)) == QFileInfo(chosen);
            }, 4000));
            // Change the field while the sheet is open so the callback must
            // restore the chosen path. Complete the sheet without global input.
            folder->setText(profile.path());
            [panel.sheetParent endSheet:panel returnCode:NSModalResponseOK];
        } else {
            [panel cancel:nil];
        }
        CHECK(QTest::qWaitFor([&] { return !app.activeModalWidget() && !openPanel(shell); }, 5000));
        CHECK(selected.size() == (accept ? 1 : 0));
        CHECK(QFileInfo(folder->text()) == QFileInfo(accept ? chosen : profile.path()));
        CHECK(rendered(shell));
    }

    shell.go("models");
    addProvider(shell, [](const QString&) {});
    auto* provider = qobject_cast<QDialog*>(app.activeModalWidget());
    CHECK(provider && rendered(*provider));
    CHECK(hasRaisedField(*provider, "providerName", shell.appearance()));
    auto* executable = browseButton(*provider);
    CHECK(executable);
    executable->click();
    CHECK(QTest::qWaitFor([&] { return openPanel(*provider) != nil; }, 5000));
    auto* panel = openPanel(*provider);
    CHECK(panel.canChooseFiles && !panel.canChooseDirectories);
    [panel cancel:nil];
    CHECK(QTest::qWaitFor([&] { return app.activeModalWidget() == provider && !openPanel(*provider); }, 5000));
    CHECK(rendered(*provider));
    provider->reject();
    CHECK(QTest::qWaitFor([&] { return !app.activeModalWidget(); }, 3000));
    CHECK(rendered(shell));
    qInfo() << "PASS: native workspace cancel, reopen, select and nested provider file picker";

    gpu::setControlsEnabled(shell, false);
    CHECK(gpu::controlStatistics(shell).backend == gpu::Backend::Painter);
    CHECK(!gpu::grabControls(shell).isNull());
    gpu::setControlsEnabled(shell, true);
    CHECK(rendered(shell));
    qInfo() << "PASS: Werk Metal input, commands, settings, board, theme, resize, browser, panel and fallback";
    // Let the bridge run its normal aboutToQuit shutdown.
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
    return app.exec();
}
