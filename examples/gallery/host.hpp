// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonObject>
#include <QString>
#include <functional>
#include <shadcn/core.hpp>

class QObject;
class QWidget;

namespace gallery {

// Shared by the desktop gallery and the Qt WebAssembly application.
QWidget* shell(const QString& initial, shadcn::ThemePreset preset, shadcn::MotionPolicy motion);
void navigate(const QString& slug);
void chooseTheme(shadcn::ThemePreset preset);
shadcn::ThemePreset currentTheme();
void setReducedMotion(bool reduced);
QWidget* section(QWidget* parent, const QString& title, const QString& description,
                 QWidget* body, const QString& sourceId = {});
QWidget* sourceView(const QString& sourceId, QWidget* parent);

QWidget* agentPage(QWidget* parent);
QWidget* agentComposerPage(QWidget* parent);
bool isCollection(const QString& slug);
QWidget* collectionsPage(QWidget* parent);
void openCollection(QWidget* page, const QString& slug);
QWidget* studioPage(QWidget* parent);
QWidget* themesPage(QWidget* parent);
QWidget* transcriptPage(QWidget* parent);
QWidget* elementsPage(QWidget* parent);
QWidget* blocksPage(QWidget* parent);

// Transport boundary: replies and subsequent events never outlive owner.
using Reply = std::function<void(const QJsonObject&)>;
void request(QObject* owner, const QString& method, const QJsonObject& params, Reply reply, Reply event = {});
void previewDocument(QWidget* surface, const QString& content, const QString& title);

} // namespace gallery
