// SPDX-License-Identifier: MIT
#pragma once

// Turns a tree of JSX elements into widgets. Internal: include this from src/ only.

#include "jsx.hpp"

#include <QHash>
#include <QUrl>

#include <functional>

class QWidget;

namespace shadcn::jsx {

using Component = std::function<QWidget*(const QVariantMap& props, const QString& text)>;

/// `components` come before the built in ones. The result belongs to `parent` and is not shown yet.
[[nodiscard]] QWidget* render(const Node& root, const QHash<QString, Component>& components,
                              std::function<void(const QUrl&)> openLink, QWidget& parent);

} // namespace shadcn::jsx
