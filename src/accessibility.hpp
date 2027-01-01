// SPDX-License-Identifier: MIT
#pragma once

// Roles, states and announcements shared by every component. Not a public interface: include
// this from src/ only.

#include <QString>

class QAbstractItemView;
class QLabel;
class QWidget;

namespace shadcn::detail {

/// What a control is to assistive technology. Only roles that both the macOS and the browser
/// bridge of Qt present are here. Tree items, links and the like are an unnamed, unclickable
/// element in a browser, and alerts and toolbars are left out of the tree on macOS.
enum class Access {
    Standard,   ///< Whatever Qt makes of the widget.
    Hidden,     ///< Decoration.
    Text,       ///< A widget without children that paints the text in its accessible name.
    Group,      ///< A named container, or a control that takes the keyboard and paints its own parts.
    Button,     ///< A widget that is not a button and does on Return what a click does.
    Radio,      ///< One of several, of which only one is ever checked.
    Fold,       ///< A disclosure that is checked while its content is hidden.
    Disclosure, ///< A checkable button that is checked while the content it controls is open.
    Current,    ///< A checkable button that is checked for the page you are on.
    TabList,
    Tab,
    Heading,
};

/// Qt keeps the first interface it makes for a widget, and setting a button's text is enough for
/// it to make one. Call this before a plain QPushButton gets its text. Any shadcn::Button can
/// change at any time.
void setAccess(QWidget& widget, Access access);
void setHeading(QLabel& label, int level);

/// Makes Qt ask for the interfaces here. setAccess() does it too.
void registerAccessibility();

/// Has a screen reader say something that focus does not lead to. Says nothing while hidden.
void announce(QWidget& widget, const QString& text, bool urgent = false);
/// The same, whether or not there is anything to see yet.
void speak(QObject& from, const QString& text, bool urgent = false);

/// Says the error a field is about to get, with the name of the field, unless it has it already.
void announceError(QWidget& field, const QString& message);

/// Has the current item of a list read out while the focus is somewhere else, such as in the field
/// that filters it. Call it once the list has its model.
void announceCurrent(QAbstractItemView& list);

/// Whether the button is for the page you are on or could go to.
[[nodiscard]] bool isCurrent(const QWidget& widget);
/// Whether the widget has the focus itself, and not for a control in it or for the one it stands for.
[[nodiscard]] bool hasOwnFocus(const QWidget& widget);
/// How much larger than its size the widget is drawn, which in a canvas depends on the zoom.
[[nodiscard]] double drawnScale(const QWidget& widget);
/// Whether assistive technology can go from the widget to the node of a canvas that it is all of.
[[nodiscard]] bool canBeNodeBody(const QWidget& widget);

/// Whether the widget is appearing in a window that was already open, rather than with it.
/// What was there from the start is read in its turn and is not announced.
[[nodiscard]] bool appearsLate(const QWidget& widget);

} // namespace shadcn::detail
