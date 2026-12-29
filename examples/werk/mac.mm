// SPDX-License-Identifier: MIT
#include "browser.hpp"
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>
#include <QPointer>
#include <QTimer>
#include <QApplication>
#include <QVersionNumber>

static QUrl webUrl(NSURL* url) {
    return url ? QUrl::fromNSURL(url) : QUrl();
}

// The delegate never owns the Qt tab. Qt owns its NSView; WebKit owns only its
// subview. No proxy callbacks can outlive the C++ surface.
@interface WerkNavigation : NSObject <WKNavigationDelegate> {
@public
    QPointer<werkapp::WebSurface> surface;
}
@end

@implementation WerkNavigation
- (void)webView:(WKWebView*)view decidePolicyForNavigationAction:(WKNavigationAction*)action
 decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    const auto url = webUrl(action.request.URL);
    const bool allowed = werkapp::isWebAddress(url) || url.toString() == "about:blank";
    decide(allowed ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)update:(WKWebView*)view {
    if (surface && surface->onState)
        surface->onState(webUrl(view.URL),view.canGoBack,view.canGoForward,view.loading);
}
- (void)webView:(WKWebView*)view didStartProvisionalNavigation:(WKNavigation*)navigation { [self update:view]; }
- (void)webView:(WKWebView*)view didCommitNavigation:(WKNavigation*)navigation { [self update:view]; }
- (void)webView:(WKWebView*)view didFinishNavigation:(WKNavigation*)navigation { [self update:view]; }
- (void)webView:(WKWebView*)view didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    [self update:view];
    if (error.code != NSURLErrorCancelled && surface && surface->onError)
        surface->onError(QString::fromNSString(error.localizedDescription));
}
- (void)webView:(WKWebView*)view didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    [self webView:view didFailNavigation:navigation withError:error];
}
@end

namespace werkapp {
void attachWindowChrome(QWidget& window) {
    NSView* root = (__bridge NSView*)reinterpret_cast<void*>(window.winId());
    NSWindow* native = root.window;
    native.titleVisibility = NSWindowTitleHidden;
    native.titlebarAppearsTransparent = YES;
    native.styleMask |= NSWindowStyleMaskFullSizeContentView;
    native.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
}

namespace {
// Keep WebKit's native platform and engine tokens. A bare WKWebView UA ends
// after "like Gecko", which sends some sites to their legacy desktop pages.
// Use the system Safari release and its compatibility token, then identify
// Werk explicitly. Do not change the UA of the local terminal web view.
NSString* browserProduct() {
    auto* safari = [NSBundle bundleWithPath:@"/Applications/Safari.app"];
    NSString* version = [safari objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    const auto release = QVersionNumber::fromString(QString::fromNSString(version));
    QString product;
    if (!release.isNull()) product = "Version/" + release.toString() + " ";
    product += "Safari/605.1.15 Werk";
    const auto app = QVersionNumber::fromString(QCoreApplication::applicationVersion());
    if (!app.isNull()) product += "/" + app.toString();
    return product.toNSString();
}

class MacWebSurface final : public WebSurface {
public:
    explicit MacWebSurface(QWidget* parent) : WebSurface(parent) {
        setAttribute(Qt::WA_DontCreateNativeAncestors);
        setAttribute(Qt::WA_NativeWindow);
        setFocusPolicy(Qt::StrongFocus);
    }
    ~MacWebSurface() override {
        delegate->surface = nullptr;
        web.navigationDelegate = nil;
        [web stopLoading];
        [web removeFromSuperview];
    }
    void navigate(const QUrl& url) override {
        if (!web) { pending = url; return; }
        if (url.isEmpty()) [web loadHTMLString:welcomeHtml().toNSString() baseURL:nil];
        else if (isWebAddress(url)) [web loadRequest:[NSURLRequest requestWithURL:url.toNSURL()]];
    }
    void reloadOrStop() override {
        if (web.loading) [web stopLoading]; else [web reload];
    }
    void step(bool forward) override {
        if (forward) [web goForward]; else [web goBack];
    }
protected:
    void showEvent(QShowEvent* event) override {
        WebSurface::showEvent(event);
        // Wait for mounting in the pane stack before requesting a native parent.
        NSView* host = (__bridge NSView*)reinterpret_cast<void*>(winId());
        const bool initial = !web;
        if (initial) {
            WKWebViewConfiguration* config = [[WKWebViewConfiguration alloc] init];
            config.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
            config.applicationNameForUserAgent = browserProduct();
            config.defaultWebpagePreferences.preferredContentMode = WKContentModeDesktop;
            web = [[WKWebView alloc] initWithFrame:host.bounds configuration:config];
            web.navigationDelegate = delegate;
            delegate->surface = this;
            web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            web.allowsBackForwardNavigationGestures = YES;
        }
        if (web.superview != host) {
            [web removeFromSuperview];
            web.frame = host.bounds;
            [host addSubview:web];
        }
        if (initial) navigate(pending);
    }
private:
    WKWebView* __strong web = nil;
    WerkNavigation* __strong delegate = [[WerkNavigation alloc] init];
    QUrl pending;
};
}
WebSurface* makeWebKitSurface(QWidget* parent) { return new MacWebSurface(parent); }
} // namespace werkapp
