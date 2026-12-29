// SPDX-License-Identifier: MIT
#pragma once

#include <QColor>
#include <QIcon>
#include <QString>
#include <QStringList>

namespace shadcn {

/// Lucide line artwork used by the Werk gallery. Names match the web icon set
/// (e.g. "file", "plus", "chevron-right"). Without an explicit ink the icon
/// follows the text pen, or the current button palette in pixmap-based views.
[[nodiscard]] QIcon werkIcon(const QString& name, const QColor& ink = {});

/// Built-in Werk bot appearances. Store the stable IDs, not display strings.
[[nodiscard]] QStringList werkBotFaces();
[[nodiscard]] QStringList werkBotShapes();
/// Unknown or missing IDs render the same Graphite orb as a legacy Werk bot.
[[nodiscard]] QIcon werkBotIcon(const QString& face, const QString& shape = {});

} // namespace shadcn
