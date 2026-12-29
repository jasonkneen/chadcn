// SPDX-License-Identifier: MIT
#pragma once

#include <QIcon>
#include <QString>
#include <QWidget>

namespace werkapp {
// Repaint from a palette-aware icon on theme changes, never cache black pixmaps.
class BrandMark final : public QWidget {
public:
    explicit BrandMark(const QIcon& icon) : icon_(icon) { setFixedSize(24,24); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QIcon icon_;
};
// Monochrome masks inherit the painter's pen. A null icon leaves fallback UI to the caller.
QIcon providerIcon(const QString& id, const QString& name = {});
QIcon modelIcon(const QString& modelId, const QString& modelName,
                const QString& providerId = {}, const QString& providerName = {});
} // namespace werkapp
