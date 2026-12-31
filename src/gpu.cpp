// SPDX-License-Identifier: MIT
#include "gpu_p.hpp"
#include "animation_repaint.hpp"
#include <QApplication>
#include <QEvent>
#include <QThread>
#include <QTimer>
#ifndef Q_OS_WASM
#include <private/qwidget_p.h>
#endif

namespace shadcn::gpu {
namespace {
using detail::gpu::Kind;
Options enabled;

class Foreground final : public QWidget {
public:
    Foreground(QWidget& owner, detail::gpu::Paint paint) : QWidget(&owner), draw_(std::move(paint)) {}
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        draw_(painter);
    }
private:
    detail::gpu::Paint draw_;
};

Layer* find(const QWidget& widget) {
    for (auto* child : widget.children())
        if (auto* layer = dynamic_cast<Layer*>(child)) return layer;
    return nullptr;
}
bool create(QWidget& owner, Kind kind, Draw draw, detail::gpu::Paint foreground,
            detail::gpu::Presented next) {
    if ((kind == Kind::Backdrop && !enabled.backdrops) ||
        (kind == Kind::Persona && !enabled.personas) ||
        (kind == Kind::Canvas && !enabled.canvases) ||
        (kind == Kind::Composer && !enabled.composers) ||
        !draw || find(owner) || owner.graphicsProxyWidget()) return false;
    if (!enabled.syncToDisplay) next = {};
    auto* layer = new Layer(owner, std::move(draw), std::move(foreground), std::move(next));
    // A wallpaper drifts at 30 Hz. Markers and the orb need no more than 80 Hz,
    // also on a 120 Hz display, where every present redraws the window.
    using namespace std::chrono_literals;
    layer->beat = kind == Kind::Backdrop ? 30ms : kind == Kind::Canvas || kind == Kind::Persona ? 12ms : 0ms;
    return true;
}
} // namespace

bool install(Options options) {
    if (!qApp || QThread::currentThread() != qApp->thread()) return false;
#ifdef Q_OS_WASM
    if (QGuiApplication::platformName() != "wasm") return false;
#else
    if (QGuiApplication::platformName() != "cocoa") return false;
#endif
    enabled = options;
    detail::gpu::factory = create;
    detail::gpu::availableLayer = [](QWidget& widget) {
        const auto* layer = find(widget);
        return layer && (layer->active || layer->pending) && layer->stats.error.isEmpty();
    };
#ifndef Q_OS_WASM
    detail::gpu::repaintControl = composeControl;
#endif
    detail::gpu::requestFrame = [](QWidget& owner, std::optional<float> seconds) {
        auto* layer = find(owner);
        if (!layer || !layer->active || !layer->surface || !layer->schedule) return false;
        if (layer->surface->isVisible()) {
            layer->clock = seconds;
            if (!seconds) layer->dirty = true;
            layer->schedule();
        }
        return true;
    };
    return true;
}

void uninstall() {
    detail::gpu::factory = nullptr;
    detail::gpu::repaintControl = nullptr;
}

bool attach(QWidget& owner, Draw draw) {
    return detail::gpu::factory && create(owner, Kind::Custom, std::move(draw), {}, {});
}

void requestFrame(QWidget& owner) {
    if (!detail::gpu::tick(owner)) owner.update();
}

Statistics statistics(const QWidget& owner) {
    const auto* layer = find(owner);
    return layer ? layer->stats : Statistics{};
}

Layer::Layer(QWidget& widget, Draw build, detail::gpu::Paint foreground, detail::gpu::Presented next) :
    QObject(&widget), owner(widget), draw(std::move(build)), presented(std::move(next)) {
    owner.installEventFilter(this);
    if (foreground) overlay = new Foreground(owner, std::move(foreground));
    surface = makeSurface(*this);
    surface->setObjectName("shadcn3cppSurface");
    for (auto* child : {overlay.data(), surface.data()}) {
        if (!child) continue;
        child->setAttribute(Qt::WA_TransparentForMouseEvents);
        child->setFocusPolicy(Qt::NoFocus);
        child->setGeometry(owner.rect());
        child->lower();
        if (pending) child->hide();
        else if (owner.isVisible()) child->show();
    }
    active = !pending;
}

bool Layer::eventFilter(QObject* watched, QEvent* event) {
    if (watched != &owner || !surface) return false;
    if (event->type() == QEvent::Resize) {
        surface->setGeometry(owner.rect());
        if (overlay) overlay->setGeometry(owner.rect());
    }
    if (!active || event->type() != QEvent::Paint) return false;
    dirty = true;
#ifndef Q_OS_WASM
    // Qt skips render-to-texture children when repainting their parent.
    // Mark this child dirty for the SAME backing-store pass so updated
    // geometry and the foreground agree without queuing a second frame.
    QWidgetPrivate::get(surface)->renderToTextureReallyDirty = true;
#endif
    return true;
}

void Layer::begin(const QSize& pixels) {
    const float ratio = float(pixels.width()) / float(std::max(1, owner.width()));
    const auto& size = frame.view().size;
    if (!dirty && clock && size.x == float(owner.width()) && size.y == float(owner.height())
        && size.z == ratio) {
        frame.setSeconds(*clock);
    } else {
        frame.reset(float(owner.width()), float(owner.height()), ratio);
        draw(frame);
    }
    clock.reset();
    dirty = false;
}

void Layer::rendered(Backend backend) {
    stats.backend = backend;
    ++stats.frames;
    stats.instances = qsizetype(frame.items().size());
    stats.seconds = frame.view().size.w;
}

void Layer::fail(const QString& message) {
    if (!stats.error.isEmpty()) return;
    stats.error = message;
    stats.backend = Backend::Painter;
    active = false;
    qWarning().noquote() << "3cpp UI using QPainter:" << message;
    // Do not change the child hierarchy while a native pass is being recorded.
    QTimer::singleShot(0, this, [this] {
        if (surface) surface->hide();
        if (overlay) overlay->hide();
        owner.update();
    });
}
} // namespace shadcn::gpu
