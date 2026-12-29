// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonObject>
#include <QString>
#include <QList>
#include <functional>

namespace shadcn { class InlineArtifact; }

namespace werkapp {
// Offsets refer to the original Markdown, never to the rendered (or edited) code.
struct CppFence {
    qsizetype start, end;
    QString name, source;
};
QList<CppFence> cppFences(const QString& markdown, qsizetype firstOrdinal = 0);
QString cppArtifactRequest(const QString& task);

// One saved edit/result per fence in a turn. Opening a saved card never runs it.
shadcn::InlineArtifact* cppArtifact(const CppFence& fence, const QJsonObject& saved,
                                    std::function<void(QJsonObject)> changed);
} // namespace werkapp
