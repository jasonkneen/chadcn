// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/werk.hpp>
#include <shadcn/feedback.hpp>
#include <QBoxLayout>
#include <QPointer>
#include <functional>

namespace werkapp {
using namespace shadcn;
using Action = std::function<void()>;

// Custom-painted rows and preview cards follow :focus-visible. A click can
// leave keyboard focus on the same button, so clear the ring on that press too.
class NavigationButton : public QAbstractButton {
protected:
    bool event(QEvent* event) override;
    bool focusVisible() const { return keyboard_ && hasFocus(); }
private:
    bool keyboard_ = false;
};
QColor ink(Role role);
QIcon icon(const QString& name);
void type(QWidget* widget, int pixels, QFont::Weight weight = QFont::Normal);
// Layout helpers take a container; the returned layout is installed on it.
QVBoxLayout* column(QWidget* host, int spacing = 8, int margin = 0);
QHBoxLayout* row(QWidget* host, int spacing = 6, int margin = 0);
QLabel* text(const QString& value, int pixels = 14, bool muted = false,
             QFont::Weight weight = QFont::Normal, bool wrap = false);
Button* button(const QString& label, Action clicked = {}, Variant variant = Variant::Outline,
               const QString& glyph = {});
PanelAction* action(const QString& label, const QString& glyph, Action clicked = {});
SettingsSelect* choice(const QStringList& items, const QString& current = {},
                       std::function<void(const QString&)> changed = {});
Switch* toggle(bool checked, std::function<void(bool)> changed = {});
// Clickable, eliding Werk list entry, suitable for the sidebar or a settings list.
QAbstractButton* item(const QString& label, const QString& glyph, Action clicked,
                      const QString& detail = {}, bool selected = false);
QFrame* divider();
ScrollArea* scroll(QWidget* content, bool stableGutter = false);
void reveal(QWidget* widget, bool visible);
inline constexpr int pageWidth = 1040;
// A scrollable, centered page. Add widgets to body, not to the scroll viewport.
struct Page {
    ScrollArea* root;
    QVBoxLayout* body;
    PageHeader* header;
};
Page page(const QString& title = {}, const QString& description = {}, int maxWidth = pageWidth);
void settingsHeader(PageHeader* header);
Page settingsLayout(const QString& title, const QString& description);
Dialog* dialog(QWidget* owner, const QString& title, const QString& description = {}, int width = 440);
void popMenu(QWidget* anchor, const QList<QPair<QString, Action>>& items);
} // namespace werkapp
