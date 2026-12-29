// SPDX-License-Identifier: MIT
#pragma once
#include <QUrl>
#include <QWidget>
#include <functional>

namespace werkapp {
// Only the contents of a browser tab are platform-specific. The native view has
// no bridge into application objects, credentials, files or a command runner.
class WebSurface : public QWidget {
public:
    using QWidget::QWidget;
    virtual void navigate(const QUrl& url) = 0;
    virtual void step(bool forward) = 0;
    virtual void reloadOrStop() = 0;
    std::function<void(const QUrl&, bool back, bool forward, bool loading)> onState;
    std::function<void(const QString&)> onError;
};
QString welcomeHtml();
bool isWebAddress(const QUrl& url);
#ifdef Q_OS_MACOS
void attachWindowChrome(QWidget& window);
WebSurface* makeWebKitSurface(QWidget* parent);
#endif
} // namespace werkapp
