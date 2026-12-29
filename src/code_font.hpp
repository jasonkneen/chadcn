// SPDX-License-Identifier: MIT
#pragma once

// The family for code inside text. Internal: include this from src/ only.

#include <QFontDatabase>
#include <QCoreApplication>
#include <QVariant>
#include <QString>

namespace shadcn::detail {

inline int inlineCodeFontPixels(int fallback) {
    const auto* app = QCoreApplication::instance();
    const int pixels = app ? app->property("werkCodePixels").toInt() : 0;
    return pixels > 0 ? pixels : fallback;
}

// A concrete, installed monospace family. QFontDatabase::systemFont(QFontDatabase::FixedFont).family()
// is not reliable across QPA platforms: under the offscreen platform used for
// headless builds and screenshots it can echo back a literal generic name
// like "monospace" instead of a concrete installed family, which Qt's font
// matcher then can't resolve (the "missing font family" warning). Only ever
// reference names QFontDatabase::hasFamily() confirms are actually present.
inline QString inlineCodeFontFamily() {
    if (auto* app=QCoreApplication::instance()) {
        const auto selected=app->property("werkMonoFamily").toString();
        if (!selected.isEmpty()) return selected;
    }
    static const QString family = [] {
        for (const auto& candidate :
             {QStringLiteral("ui-monospace"), QStringLiteral("SF Mono"), QStringLiteral("Menlo"),
              QStringLiteral("Monaco"), QStringLiteral("Consolas"), QStringLiteral("Liberation Mono"),
              QFontDatabase::systemFont(QFontDatabase::FixedFont).family()}) {
            if (QFontDatabase::hasFamily(candidate)) return candidate;
        }
        return QStringLiteral("monospace");
    }();
    return family;
}

} // namespace shadcn::detail
