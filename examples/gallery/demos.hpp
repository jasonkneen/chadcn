#pragma once
#include <QStringList>
#include <QPixmap>
class QWidget;
namespace gallery {
QStringList components();
QWidget* demo(const QString& component, QWidget* parent = nullptr);
QWidget* workflow(QWidget* parent);
/// A complete screen from blocks.cpp. Names start with "block-".
QWidget* block(const QString& name, QWidget* parent);
QPixmap capture(QWidget& canvas);
} // namespace gallery
