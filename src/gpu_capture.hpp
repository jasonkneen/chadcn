// SPDX-License-Identifier: MIT
#pragma once

#include <3cpp/path.hpp>
#include <QCache>
#include <QImage>
#include <QPaintDevice>
#include <QWidget>
#include <memory>
#include <vector>

namespace shadcn::gpu::controls {
using namespace cpp3::ui;

// Pixel data is immutable. The atlas slot is valid only for its generation.
struct Tile {
    QImage pixels;                // Only source images and explicit fallbacks.
    std::unique_ptr<Path> vector;
    QSize extent;
    QPoint bearing;
    quint64 generation = 0, lastUsed = 0;
    int page = -1;
    Rect uv;
};
using Image = std::shared_ptr<Tile>;
struct Item {
    Primitive primitive;
    Image image;
};
struct List {
    std::vector<Item> items;
    qsizetype text = 0;
    qsizetype paths = 0;
    qsizetype glyphs = 0;
    qsizetype raster = 0;
    qsizetype cached = 0;
    bool unsupported = false, isolated = false;
    void reset() {
        items.clear();
        text = paths = glyphs = raster = cached = 0;
        unsupported = isolated = false;
    }
};
struct Cache {
    QCache<QByteArray, Image> tiles{12288}; // KiB, shared with retained lists
};

// A redirected QPainter records the widget's usual paintEvent. Widget input,
// layout, text shaping and accessibility stay in Qt. No window-sized bitmap.
class Device final : public QPaintDevice {
public:
    Device(QWidget& owner, Cache& cache);
    ~Device() override;
    QPaintEngine* paintEngine() const override;
    void start();
    QSize recordedSize;
    List list;
private:
    int metric(PaintDeviceMetric m) const override;
    QWidget& widget;
    std::unique_ptr<QPaintEngine> engine;
};
} // namespace shadcn::gpu::controls
