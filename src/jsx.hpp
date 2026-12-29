// SPDX-License-Identifier: MIT
#pragma once

// Reads JSX text into a tree of elements. Internal: include this from src/ only.
//
// The expressions in braces follow react-jsx-parser: values, operators, templates, conditions,
// array callbacks and the application's bindings. There are no statements, assignments or
// loops, and nothing outside the bindings can be reached, so the text can come from a model.

#include <QList>
#include <QString>
#include <QVariant>

namespace shadcn::jsx {

/// An element, a fragment (`tag` is empty) or a piece of text (`isText`).
struct Node {
    QString tag;
    QVariantMap props;
    QList<Node> children;
    QString text;
    bool isText = false;

    /// All text inside, in order.
    [[nodiscard]] QString plainText() const;
};

struct Result {
    Node root;      ///< A fragment around everything at the top level.
    QString error;  ///< Empty when all of it could be read.
};

[[nodiscard]] Result parse(const QString& source, const QVariantMap& bindings);

/// Drops a half written tag at the end and closes what is still open, for text that is still
/// arriving (completeJsxTag in jsx-preview.tsx).
[[nodiscard]] QString completeOpenTags(const QString& source);

/// JavaScript's idea of a value as text, a number and a condition.
[[nodiscard]] QString toText(const QVariant& value);
[[nodiscard]] double toNumber(const QVariant& value);
[[nodiscard]] bool isTruthy(const QVariant& value);

} // namespace shadcn::jsx

Q_DECLARE_METATYPE(shadcn::jsx::Node)
