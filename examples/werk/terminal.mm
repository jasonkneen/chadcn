// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "terminal/pty.hpp"
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>
#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QKeyEvent>

namespace werkapp { class TerminalTab; }

// Each session gets a new, unshared web view, content controller and world.
// The only document is our static about:blank. Even that page's JS world has
// neither permission to run scripts nor access to the PTY message handler.
@interface WerkTerminalBridge : NSObject <WKNavigationDelegate, WKScriptMessageHandler> {
@public
    QPointer<werkapp::TerminalTab> tab;
    BOOL opened;
}
@end

@interface WerkTerminalView : WKWebView
- (BOOL)ownsKeyboard;
@end

namespace werkapp {
namespace {
QString resource(const QString& name) {
    QFile file(":/werk/terminal/" + name);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
}

NSString* document(const QColor& background) {
    const auto css = resource("xterm.css");
    if (css.isEmpty()) return nil;
    return [NSString stringWithFormat:@"<!doctype html><html><head><meta charset=utf-8>"
        "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; script-src 'none'; "
        "style-src 'unsafe-inline'; connect-src 'none'; frame-src 'none'; form-action 'none'; base-uri 'none'\">"
        "<style>%@\nhtml,body{margin:0;height:100%%;overflow:hidden;background:%@}"
        "#screen{position:absolute;inset:10px 0 10px 12px;overflow:hidden}"
        "</style></head><body><main id='screen' aria-label='Terminal'></main></body></html>",
        css.toNSString(), background.name().toNSString()];
}

NSString* renderer() {
    QString code;
    for (const auto* file : {"xterm.js", "addon-fit.js", "addon-search.js", "terminal.js"}) {
        const auto part = resource(file);
        if (part.isEmpty()) return nil;
        code += part + "\n;\n";
    }
    return code.toNSString();
}
} // namespace

class TerminalTab final : public QWidget {
public:
    explicit TerminalTab(Shell& app) : app_(app), folder_(app.workspaceFolder()) {
        auto* layout = column(this, 0);
        auto* header = new PanelHeader;
        header->setTitle("Terminal");
        status_ = text("Starting…", 12, true);
        status_->setObjectName("terminalStatus");
        status_->setMinimumWidth(0);
        status_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        header->titleSlot().addWidget(status_);
        header->actions().addWidget(action("Copy selection (⌘C)", "copy", [this] { copy(); }));
        auto* search = action("Find in terminal (⌘F)", "search", [this] { openFind(); });
        search->setObjectName("findInTerminal");
        header->actions().addWidget(search);
        header->actions().addWidget(action("Clear terminal (⌘K)", "trash", [this] { clear(); }));
        auto* restart = button("Restart", [this] { start(); });
        restart->setObjectName("restartTerminal");
        restart->setToolTip("End this session and start a new login shell");
        header->actions().addWidget(restart);
        layout->addWidget(header);

        findBar_ = new QWidget;
        auto* tools = row(findBar_, 4, 8);
        query_ = new Input;
        query_->setObjectName("terminalFind");
        query_->setPlaceholderText("Find in terminal");
        query_->setMaxLength(1024);
        query_->setClearButtonEnabled(true);
        query_->installEventFilter(this);
        matches_ = text({}, 12, true);
        matches_->setObjectName("terminalMatches");
        tools->addWidget(query_, 1);
        tools->addWidget(matches_);
        tools->addWidget(action("Previous match (⇧↩)", "chevron-up", [this] { find(-1); }));
        tools->addWidget(action("Next match (↩)", "chevron-down", [this] { find(1); }));
        tools->addWidget(action("Close find (Esc)", "x", [this] { closeFind(); }));
        connect(query_, &Input::textChanged, this, [this] { find(0); });
        layout->addWidget(findBar_);
        findBar_->hide();

        problem_ = text({}, 13, true, QFont::Normal, true);
        problem_->setAlignment(Qt::AlignCenter);
        layout->addWidget(problem_, 1);
        problem_->hide();
        host_ = new QWidget;
        host_->setObjectName("terminalSurface");
        host_->setAccessibleName("Workspace terminal");
        host_->setAutoFillBackground(true);
        syncBackground();
        host_->setAttribute(Qt::WA_DontCreateNativeAncestors);
        host_->setAttribute(Qt::WA_NativeWindow);
        host_->setFocusPolicy(Qt::StrongFocus);
        host_->installEventFilter(this);
        layout->addWidget(host_, 1);

        pty_.output = [this](const QByteArray& bytes) {
            // Never splice output, paths, clipboard contents or queries into JS.
            run(@"return WerkTerminal.write(chunk)", @{@"chunk": QString::fromLatin1(bytes.toBase64()).toNSString()},
                ^(id) { pty_.consumed(); });
        };
        pty_.exited = [this] {
            live_ = false;
            status_->setText("Shell exited");
            run(@"WerkTerminal.ended()");
        };
        connect(&app_, &Shell::appearanceChanged, this, [this] {
            syncBackground();
            if (ready_) run(@"WerkTerminal.appearance(settings)", settings());
        });
        connect(&app_, &Shell::workspaceChanged, this, [this] {
            if (folder_ != app_.workspaceFolder()) shutdown();
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { shutdown(); });
        connect(&loading_, &QTimer::timeout, this, [this] { failed(); });
        loading_.setSingleShot(true);
    }
    ~TerminalTab() override { shutdown(); }

    void loaded() {
        auto* code = renderer();
        if (!code || ready_) return failed();
        ready_ = true;
        run(code, settings(), ^(id) {
            web_.alphaValue = 1;
            if (host_->hasFocus()) focusTerminal();
        });
    }
    void failed(const QString& message = "Could not load the local terminal. Try restarting it.") {
        shutdown();
        status_->setText("Unavailable");
        findBar_->hide();
        host_->hide();
        problem_->setText(message);
        problem_->show();
    }
    void receive(WKScriptMessage* message) {
        if (!ready_ || message.webView != web_ || !message.frameInfo.isMainFrame ||
            ![message.world.name isEqualToString:world_.name] || ![web_.URL.absoluteString isEqualToString:@"about:blank"] ||
            ![message.body isKindOfClass:NSDictionary.class]) return;
        NSDictionary* body = message.body;
        NSString* type = body[@"type"];
        if (![type isKindOfClass:NSString.class]) return;
        if ([type isEqualToString:@"size"]) {
            if (![body[@"columns"] isKindOfClass:NSNumber.class] || ![body[@"rows"] isKindOfClass:NSNumber.class]) return;
            const int cols = [body[@"columns"] intValue], rows = [body[@"rows"] intValue];
            if (cols < 2 || rows < 1 || cols > 2048 || rows > 1024) return;
            if (live_) pty_.resize(cols, rows);
            else if (loading_.isActive()) {
                loading_.stop();
                if (folder_ != app_.workspaceFolder() || !pty_.start(folder_, cols, rows))
                    return failed("Could not start a shell in this workspace. Check the folder and restart.");
                live_ = true;
                status_->setText(QFileInfo(folder_).fileName());
            }
        } else if ([type isEqualToString:@"matches"]) {
            if (![body[@"index"] isKindOfClass:NSNumber.class] || ![body[@"count"] isKindOfClass:NSNumber.class]) return;
            matches_->setText(query_->text().isEmpty() ? QString{} :
                QString("%1 of %2").arg([body[@"index"] intValue]).arg([body[@"count"] intValue]));
        } else if (isVisible() && web_.ownsKeyboard) {
            if ([type isEqualToString:@"find"]) return openFind();
            const bool binary = [type isEqualToString:@"binary"];
            if (!live_ || (!binary && ![type isEqualToString:@"input"])) return;
            NSString* data = body[@"data"];
            if (![data isKindOfClass:NSString.class] || data.length > 1024 * 1024 + 32) return;
            const auto value = QString::fromNSString(data);
            if (!pty_.input(binary ? value.toLatin1() : value.toUtf8()))
                app_.notify("Terminal is busy", "Input was not sent. Try a smaller paste.");
        }
    }
    bool shortcut(NSString* key) {
        if (!ready_ || !isVisible()) return false;
        if ([key isEqualToString:@"c"]) copy();
        else if ([key isEqualToString:@"a"]) run(@"WerkTerminal.selectAll()");
        else if ([key isEqualToString:@"v"]) {
            if (live_) {
                const auto data = QApplication::clipboard()->text();
                if (data.size() <= 1024 * 1024) run(@"WerkTerminal.paste(data)", @{@"data": data.toNSString()});
                else app_.notify("Paste up to 1 MiB at a time");
            }
        } else if ([key isEqualToString:@"f"]) openFind();
        else if ([key isEqualToString:@"k"]) clear();
        else return false;
        return true;
    }

protected:
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        // Wait for the pane to mount. A split transfer can change the NSView
        // parent without closing the tab or restarting the shell.
        QTimer::singleShot(0, this, [this] {
            if (!isVisible()) return;
            if (!started_) return start();
            if (!web_) return;
            mount();
            if (ready_) run(@"WerkTerminal.resize()");
            focusTerminal();
        });
    }
    void hideEvent(QHideEvent* event) override {
        releaseKeyboardFocus();
        QWidget::hideEvent(event);
    }
    bool eventFilter(QObject* target, QEvent* event) override {
        // Don't let the shell's global Escape shortcut swallow Vim's Escape.
        if (target == host_ && web_.ownsKeyboard && event->type() == QEvent::ShortcutOverride) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape || key->matches(QKeySequence::Find)) {
                event->accept();
                return true;
            }
        }
        if (target == host_ && event->type() == QEvent::FocusIn) {
            QTimer::singleShot(0, this, [this] { if (host_->hasFocus()) focusTerminal(); });
        }
        if (target == query_ && (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
            const auto* key = static_cast<QKeyEvent*>(event);
            const bool escape = key->key() == Qt::Key_Escape;
            if (escape || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->matches(QKeySequence::Find)) {
                event->accept();
                if (event->type() == QEvent::KeyPress) {
                    if (escape) closeFind();
                    else if (key->matches(QKeySequence::Find)) query_->selectAll();
                    else find(key->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1);
                }
                return true;
            }
        }
        return QWidget::eventFilter(target, event);
    }

private:
    void syncBackground() {
        const QColor bg = ink(Role::Background);
        auto palette = host_->palette();
        palette.setColor(QPalette::Window, bg);
        host_->setPalette(palette);
        if (@available(macOS 12.0, *)) {
            web_.underPageBackgroundColor = [NSColor colorWithSRGBRed:bg.redF() green:bg.greenF()
                                                                  blue:bg.blueF() alpha:1];
        }
    }
    NSDictionary* settings() const {
        return @{@"settings": @{@"foreground": ink(Role::Foreground).name().toNSString(),
                                 @"background": ink(Role::Background).name().toNSString(),
                                 @"fontFamily": qApp->property("werkMonoFamily").toString().toNSString(),
                                 @"fontSize": @(qApp->property("werkCodePixels").toInt()),
                                 @"dark": @(app_.dark()), @"blink": @(!app_.reducedMotion())}};
    }
    void start() {
        shutdown();
        started_ = true;
        if (folder_ != app_.workspaceFolder() || !app_.workspaceReady())
            return failed("Workspace unavailable. Check the folder in Workspace settings.");
        auto* html = document(ink(Role::Background));
        if (!html) return failed();
        problem_->hide();
        host_->show();
        query_->clear();
        findBar_->hide();
        status_->setText("Starting…");
        bridge_ = [[WerkTerminalBridge alloc] init];
        bridge_->tab = this;
        world_ = [WKContentWorld worldWithName:NSUUID.UUID.UUIDString];
        auto* config = [[WKWebViewConfiguration alloc] init];
        config.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
        config.defaultWebpagePreferences.allowsContentJavaScript = NO;
        config.preferences.javaScriptCanOpenWindowsAutomatically = NO;
        config.userContentController = [[WKUserContentController alloc] init];
        [config.userContentController addScriptMessageHandler:bridge_ contentWorld:world_ name:@"werkTerminal"];
        web_ = [[WerkTerminalView alloc] initWithFrame:NSZeroRect configuration:config];
        // The initial about:blank can paint before the document or xterm has a theme.
        web_.alphaValue = 0;
        syncBackground();
        web_.navigationDelegate = bridge_;
        web_.allowsLinkPreview = NO;
        web_.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        mount();
        loading_.start(15000);
        [web_ loadHTMLString:html baseURL:nil];
        focusTerminal();
    }
    void mount() {
        NSView* host = (__bridge NSView*)reinterpret_cast<void*>(host_->winId());
        if (web_.superview == host) return;
        [web_ removeFromSuperview];
        web_.frame = host.bounds;
        [host addSubview:web_];
    }
    void shutdown() {
        loading_.stop();
        pty_.stop();
        ready_ = live_ = false;
        ++generation_;
        if (!web_) return;
        bridge_->tab.clear();
        releaseKeyboardFocus();
        web_.navigationDelegate = nil;
        [web_.configuration.userContentController removeScriptMessageHandlerForName:@"werkTerminal" contentWorld:world_];
        [web_ stopLoading];
        [web_ removeFromSuperview];
        web_ = nil;
        world_ = nil;
        bridge_ = nil;
    }
    void run(NSString* script, NSDictionary* args = nil, void (^done)(id) = nil) {
        if (!ready_) return;
        const auto generation = generation_;
        const auto guard = QPointer(this);
        [web_ callAsyncJavaScript:script arguments:args inFrame:nil inContentWorld:world_ completionHandler:^(id result, NSError* error) {
            if (!guard || guard->generation_ != generation) return;
            if (error) return guard->failed();
            if (done) done(result);
        }];
    }
    void focusTerminal() {
        if (!isVisible() || !web_) return;
        host_->setFocus(Qt::OtherFocusReason);
        [web_.window makeFirstResponder:web_];
        run(@"WerkTerminal.focus()");
    }
    void releaseKeyboardFocus() {
        if (web_.ownsKeyboard) [web_.window makeFirstResponder:web_.window.contentView];
    }
    void copy() {
        run(@"return WerkTerminal.selection()", nil, ^(id result) {
            if ([result isKindOfClass:NSString.class] && [result length])
                QApplication::clipboard()->setText(QString::fromNSString(result));
        });
    }
    void clear() {
        query_->clear();
        run(@"WerkTerminal.clear()");
        focusTerminal();
    }
    void openFind() {
        if (!ready_) return;
        releaseKeyboardFocus();
        findBar_->show();
        query_->setFocus();
        query_->selectAll();
        find(0);
    }
    void find(int direction) {
        run(@"WerkTerminal.find(query, direction)", @{@"query": query_->text().toNSString(), @"direction": @(direction)});
    }
    void closeFind() {
        findBar_->hide();
        run(@"WerkTerminal.find('', 0)");
        focusTerminal();
    }

    Shell& app_;
    const QString folder_;
    QWidget *host_, *findBar_;
    QLabel *status_, *matches_, *problem_;
    Input* query_;
    LoginPty pty_;
    QTimer loading_;
    bool started_ = false, ready_ = false, live_ = false;
    quint64 generation_ = 0;
    WerkTerminalView* __strong web_ = nil;
    WKContentWorld* __strong world_ = nil;
    WerkTerminalBridge* __strong bridge_ = nil;
};

QWidget* terminalPage(Shell& app) {
    if (app.workspaceFolder().isEmpty()) {
        auto p = page("Terminal", "Choose a workspace folder to start a local shell.", 680);
        p.body->addWidget(button("Choose workspace folder", [&app] { app.go("new-workspace"); }));
        p.body->addStretch();
        return p.root;
    }
    return new TerminalTab(app);
}
} // namespace werkapp

@implementation WerkTerminalView
- (BOOL)ownsKeyboard {
    NSResponder* responder = self.window.firstResponder;
    return responder == self || ([responder isKindOfClass:NSView.class] && [(NSView*)responder isDescendantOf:self]);
}
- (BOOL)performKeyEquivalent:(NSEvent*)event {
    const auto mods = NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption | NSEventModifierFlagShift;
    if ((event.modifierFlags & mods) == NSEventModifierFlagCommand && self.ownsKeyboard) {
        auto* bridge = (WerkTerminalBridge*)self.navigationDelegate;
        if (bridge && bridge->tab && bridge->tab->shortcut(event.charactersIgnoringModifiers.lowercaseString)) return YES;
    }
    return [super performKeyEquivalent:event];
}
@end

@implementation WerkTerminalBridge
- (void)webView:(WKWebView*)web decidePolicyForNavigationAction:(WKNavigationAction*)action
 decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    const BOOL initial = !opened && action.targetFrame.isMainFrame && action.navigationType == WKNavigationTypeOther &&
        [action.request.URL.absoluteString isEqualToString:@"about:blank"];
    if (initial) opened = YES;
    decide(initial ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)webView:(WKWebView*)web didFinishNavigation:(WKNavigation*)navigation {
    if (!tab) return;
    if (opened && [web.URL.absoluteString isEqualToString:@"about:blank"]) tab->loaded();
    else tab->failed();
}
- (void)webView:(WKWebView*)web didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    if (tab && error.code != NSURLErrorCancelled) tab->failed();
}
- (void)webView:(WKWebView*)web didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    [self webView:web didFailNavigation:navigation withError:error];
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)web {
    if (tab) tab->failed();
}
- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message {
    if (tab) tab->receive(message);
}
@end
