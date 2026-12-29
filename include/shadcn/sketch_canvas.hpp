// SPDX-License-Identifier: MIT
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QWidget>

namespace shadcn {
/// A freehand surface. Coordinates in toJson() are normalized to [0,1] so a
/// saved sketch remains editable at a different width. No file or network I/O.
class SketchCanvas final : public QWidget {
    Q_OBJECT
public:
    explicit SketchCanvas(QWidget* parent = nullptr);
    int strokeCount() const;
    bool isEmpty() const { return strokeCount() == 0; }
    QJsonObject toJson() const;
    bool setDrawing(const QJsonObject& drawing);
    QImage image() const;
public slots:
    void undo();
    void redo();
    void clear();
signals:
    void drawingChanged();
    void captureRequested();
private:
    class Surface;
    Surface* surface_;
    void refresh();
};
} // namespace shadcn
