// SPDX-License-Identifier: MIT
#pragma once

// Qt describes each control to a browser with an element behind the canvas, but leaves out the
// names of text fields, most states, headings, and what is in a list, a table or a tree. This
// completes those elements. Only part of a browser build.

class QAccessibleInterface;
class QAbstractItemView;
class QString;
class QWidget;

namespace shadcn::detail {

/// Watches the elements that Qt makes, in every window. Call it once there is an application.
void startWebAccessibility();
/// A list, a table or a tree without its items. Qt would make an element for each of them, and a
/// page with a long table would not get past that.
[[nodiscard]] QAccessibleInterface* createWebView(QAbstractItemView& view);
/// The state of the widget changed in a way that Qt does not pass on.
void updateWebAccessibility(QWidget& widget);
/// Says the text in a browser that Qt cannot make speak. Does nothing in the others.
void announceOnWeb(const QString& text, bool urgent);

} // namespace shadcn::detail
