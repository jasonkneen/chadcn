// SPDX-License-Identifier: MIT
#include "gpu_p.hpp"
#include <3cpp/webgpu.hpp>
#include <shadcn/widgets.hpp>
#include <QApplication>
#include <QTimer>
#include <QWindow>
#include <qpa/qplatformwindow_p.h>
#include <emscripten.h>
#include <emscripten/val.h>

// Qt WebAssembly paints widgets into a single RGBA canvas per window. Place a
// non-interactive WebGPU canvas behind it and clear only our portion of Qt's
// backing store. Native text, editors and menus still paint above the layer.
EM_JS(int, requestGpu, (), {
    if (!navigator.gpu) return -1;
    let state = Module['shadcn3cpp'];
    if (!state) {
        state = Module['shadcn3cpp'] = { device: null, failed: false };
        const fail = (error) => {
            if (state.failed) return;
            console.warn('3cpp WebGPU unavailable', error);
            state.failed = true;
            if (state.device) Module['_shadcn3cppDeviceLost']();
        };
        navigator.gpu.requestAdapter().then(adapter => {
            if (!adapter) throw new Error('No WebGPU adapter');
            return adapter.requestDevice();
        }).then(device => {
            device.lost.then(fail);
            device.addEventListener('uncapturederror', event => fail(event.error));
            state.device = device;
        }).catch(fail);
    }
    return state.failed ? -1 : state.device ? 1 : 0;
})
EM_JS(WGPUDevice, importDevice, (), {
    return WebGPU.importJsDevice(Module['shadcn3cpp'].device);
})
EM_JS(int, useBgra, (), {
    return navigator.gpu.getPreferredCanvasFormat() === 'bgra8unorm';
})
using emscripten::EM_VAL;
EM_JS(WGPUSurface, importCanvas, (EM_VAL handle), {
    try {
        const canvas = Emval.toValue(handle);
        const context = canvas.getContext('webgpu');
        context.configure({device: Module['shadcn3cpp'].device, format: navigator.gpu.getPreferredCanvasFormat(),
            alphaMode: 'premultiplied', usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_SRC});
        return WebGPU.importJsSurface(context);
    } catch (error) {
        console.warn(error);
        return 0;
    }
})

namespace shadcn::gpu {
namespace {
using emscripten::val;
class WebSurface final : public QWidget {
public:
    explicit WebSurface(Layer& host) : QWidget(&host.owner), layer(host) {
        hide();
        layer.pending = true;
        QTimer::singleShot(0, this, &WebSurface::start);
    }

    ~WebSurface() override {
        if (!element.isUndefined()) element.call<void>("remove");
    }

    void start() {
        const int status = requestGpu();
        if (status == 0) {
            QTimer::singleShot(32, this, &WebSurface::start);
            return;
        }
        if (status < 0) return layer.fail(QStringLiteral("WebGPU adapter unavailable"));
        device = wgpu::Device::Acquire(importDevice());
        element = val::global("document").call<val>("createElement", std::string("canvas"));
        element.call<void>("setAttribute", std::string("aria-hidden"), std::string("true"));
        element.set("className", std::string("shadcn-webgpu"));
        element["style"].set("cssText", std::string("pointer-events:none;position:absolute;"));
        canvas = wgpu::Surface::Acquire(importCanvas(element.as_handle()));
        if (!device || !canvas) return layer.fail(QStringLiteral("WebGPU surface unavailable"));
        const auto format = useBgra() ? wgpu::TextureFormat::BGRA8Unorm : wgpu::TextureFormat::RGBA8Unorm;
        renderer = std::make_unique<cpp3::ui::WebGPURenderer>(device, format);
        // Once Qt has cleared its backing store, animation only needs to
        // present the WebGPU canvas. Native controls remain untouched.
        layer.schedule = [this] {
            if (lastSize != size() * devicePixelRatioF() || lastSize.isEmpty()) update();
            else if (!element["hidden"].as<bool>()) present(lastSize);
        };
        layer.pending = false;
        layer.active = true;
        show();
        if (layer.overlay) layer.overlay->show();
        layer.owner.update();
    }

    void lost() { layer.fail(QStringLiteral("WebGPU device lost")); }

    void hideEvent(QHideEvent* event) override {
        if (!element.isUndefined()) element.set("hidden", true);
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        if (!renderer || !layer.active) return;
        if (requestGpu() != 1) return layer.fail(QStringLiteral("WebGPU device lost"));
        auto* win = window()->windowHandle();
        auto* native = win ? win->nativeInterface<QNativeInterface::Private::QWasmWindow>() : nullptr;
        if (!native) return layer.fail(QStringLiteral("Qt browser window unavailable"));
        auto qt = native->canvas();
        if (!element["parentNode"].strictlyEquals(qt["parentNode"])) {
            qt["parentNode"].call<val>("insertBefore", element, qt);
            lastBounds = {};
        }
        // The Qt backing store clips in-window content. Clip the DOM layer
        // too, including when a scrolling container moves it past its edge.
        const auto clip = visibleRegion().boundingRect().intersected(rect());
        element.set("hidden", clip.isEmpty());
        if (clip.isEmpty()) return;
        const auto color = backingColor();
        if (lastColor != color) {
            element["style"].set("backgroundColor", color.name().toStdString());
            lastColor = color;
        }
        const QRect bounds(mapTo(window(), QPoint()), size());
        if (bounds != lastBounds || clip != lastClip) {
            auto style = element["style"];
            const auto px = [](int n) { return std::to_string(n) + "px"; };
            style.set("left", px(bounds.left()));
            style.set("top", px(bounds.top()));
            style.set("width", px(width()));
            style.set("height", px(height()));
            auto inset = "inset(" + px(clip.top()) + " " + px(rect().right() - clip.right())
                + " " + px(rect().bottom() - clip.bottom()) + " " + px(clip.left()) + ")";
            style.set("clipPath", inset);
            lastClip = clip;
            lastBounds = bounds;
        }
        const QSize pixels = size() * devicePixelRatioF();
        if (pixels.isEmpty()) return;
        if (pixels != lastSize) {
            element.set("width", pixels.width());
            element.set("height", pixels.height());
            lastSize = pixels;
        }
        present(pixels);
        if (!layer.active) return;
        QPainter clear(this);
        clear.setCompositionMode(QPainter::CompositionMode_Source);
        clear.fillRect(rect(), Qt::transparent);
    }
private:
    void present(QSize pixels) {
        if (requestGpu() != 1) return lost();
        wgpu::SurfaceTexture current;
        canvas.GetCurrentTexture(&current);
        if (!current.texture) return layer.fail(QStringLiteral("WebGPU frame unavailable"));
        layer.begin(pixels);
        auto encoder = device.CreateCommandEncoder();
        renderer->record(encoder, current.texture.CreateView(), layer.frame,
                         uint32_t(pixels.width()), uint32_t(pixels.height()));
        auto done = encoder.Finish();
        device.GetQueue().Submit(1, &done);
        layer.rendered(Backend::WebGPU);
    }
    QColor backingColor() const {
        for (auto* widget = layer.owner.parentWidget(); widget; widget = widget->parentWidget()) {
            if (qobject_cast<Card*>(widget)) {
                if (const auto* style = Style::resolve(*widget)) {
                    const auto c = style->theme().color(Role::Card);
                    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b));
                }
            }
            if (widget->autoFillBackground()) return widget->palette().color(widget->backgroundRole());
        }
        return layer.owner.palette().color(QPalette::Window);
    }

    Layer& layer;
    QColor lastColor;
    val element = val::undefined();
    QSize lastSize;
    QRect lastBounds, lastClip;
    wgpu::Device device;
    wgpu::Surface canvas;
    std::unique_ptr<cpp3::ui::WebGPURenderer> renderer;
};
} // namespace
// A paused widget may never receive another paint event. Wake every live
// surface on device loss, without keeping JS pointers to destroyed widgets.
extern "C" EMSCRIPTEN_KEEPALIVE void shadcn3cppDeviceLost() {
    if (!qApp) return;
    QTimer::singleShot(0, qApp, [] {
        for (auto* widget : QApplication::allWidgets())
            if (auto* surface = dynamic_cast<WebSurface*>(widget)) surface->lost();
    });
}
QWidget* makeSurface(Layer& layer) { return new WebSurface(layer); }
} // namespace shadcn::gpu
