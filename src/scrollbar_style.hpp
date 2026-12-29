// SPDX-License-Identifier: MIT
#pragma once

// Internal: the theme's scrollbar chrome. Not a public interface; include this from
// src/ only.
//
// A scroll area and a prose surface both scroll, and a scrollbar that is 10px in
// one and 16px in the other is the kind of drift that only shows up once two
// screens sit side by side. The rule lives here so there is one rule.

#include "focus_ring.hpp"

#include <QString>

namespace shadcn::detail {

/// The stylesheet for a themed scrollbar: a transparent track so the surface
/// behind it shows, a rounded handle, and no arrow buttons, which a themed scroll
/// area has no room for and which a pointer user does not need.
inline QString scrollBarStyleSheet() {
    return QStringLiteral(
        // Qt's stylesheet wrapper otherwise fills the entire native edit
        // rectangle over the input's rounded face and inset shadow.
        "shadcn--Input { background: transparent; }"
        "QScrollBar:vertical { width:%3px; background:transparent; margin:%4px %5px; border:0; }"
        "QScrollBar:horizontal { height:%3px; background:transparent; margin:%5px %4px; border:0; }"
        "QScrollBar::handle { background:%1; border-radius:3px; }"
        "QScrollBar::handle:vertical { min-height:26px; }"
        "QScrollBar::handle:horizontal { min-width:26px; }"
        "QScrollBar::handle:hover { background:%2; }"
        "QScrollBar::handle:pressed { background:%2; }"
        "QScrollBar::add-line, QScrollBar::sub-line { width:0; height:0; }"
        "QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }");
}

/// Keep the handle separate from the frame: custom borders can be fully
/// black or white. Leave the track transparent and increase contrast on hover.
inline QString themedScrollBarSheet(const QWidget& widget, int inset = 0) {
    const auto& theme = ringTheme(widget);
    const auto ink = ringColor(theme, Role::Foreground);
    return scrollBarStyleSheet().arg(ringAlpha(ink, .28).name(QColor::HexArgb),
                                     ringAlpha(ink, .55).name(QColor::HexArgb))
        .arg(12 + 2 * inset).arg(5 + 2 * inset).arg(3 + inset);
}

/// Reapply only changed colours. Each widget's sheet is its own cache and also
/// guards the synchronous StyleChange sent by setStyleSheet.
inline void refreshScrollBars(QWidget& widget, int inset = 0) {
    const auto sheet = themedScrollBarSheet(widget, inset);
    if (widget.styleSheet() != sheet) widget.setStyleSheet(sheet);
}

}  // namespace shadcn::detail
