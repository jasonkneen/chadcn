// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/core.hpp>
#include <QColor>
#include <QList>
#include <QObject>
#include <QString>

namespace werkapp {
class Shell;
struct Appearance;

// A Werk theme is a folder name and its original theme.css, not a second
// complete palette. Unspecified tokens follow the selected n8n colour mode.
struct UserTheme {
    QString id, name, css, scheme;
    bool operator==(const UserTheme&) const = default;
};

class UserThemes final : public QObject {
    Q_OBJECT
public:
    explicit UserThemes(QObject* parent = nullptr);
    const QList<UserTheme>& items() const { return items_; }
    const UserTheme* find(const QString& id) const;
    Appearance resolve(const QString& id, const QString& mode) const;
    void refresh();
    // Returns an error string on failure. Creation never replaces another theme;
    // an edit checks the original CSS before writing over external changes.
    QString save(const QString& id, const QString& css, const QString* original = nullptr);
    QString installStarters();
    static QString directory();
    static QString read(const QString& id);
    static QString displayName(QString id);
    static QString scheme(const QString& css);
    static QString validate(const QString& css);
    static QString unsupported(const QString& css);
    struct ColorPreview { int start, length; QColor color; };
    static QList<ColorPreview> colorPreviews(const QString& css, bool dark);
    static QString templateFor(const Appearance& appearance);
    static void apply(shadcn::Theme& palette, const QString& css);
signals:
    void changed();
private:
    QList<UserTheme> items_;
#ifndef Q_OS_WASM
    class Watch;
    Watch* watch_;
#endif
};

void editTheme(Shell& app, bool create);
} // namespace werkapp
