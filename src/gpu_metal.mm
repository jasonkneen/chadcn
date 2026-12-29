// SPDX-License-Identifier: MIT
#include "gpu_p.hpp"
#include <3cpp/metal.hpp>
#include <QRhiWidget>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#include <stdexcept>

namespace shadcn::gpu {
namespace {
struct Target {
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    void reset() {
        target.reset();
        pass.reset();
    }
    void create(QRhi& device, QRhiTexture* color) {
        target.reset(device.newTextureRenderTarget(QRhiTextureRenderTargetDescription(color)));
        pass.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(pass.get());
        if (!target->create()) throw std::runtime_error("Unable to create UI render target");
    }
};

class MetalSurface final : public QRhiWidget {
public:
    explicit MetalSurface(Layer& host) : QRhiWidget(&host.owner), layer(host) {
        layer.schedule = [this] { update(); };
        if (layer.presented) {
            connect(this, &QRhiWidget::frameSubmitted, this, [this] {
                if (isVisible() && layer.active && !window()->isMinimized()) layer.presented();
            }, Qt::QueuedConnection);
        }
        setApi(Api::Metal);
        setAutoRenderTarget(false);
        connect(this, &QRhiWidget::renderFailed, &layer, [&host] {
            host.fail(QStringLiteral("Qt could not create a Metal surface"));
        });
    }
    ~MetalSurface() override { releaseResources(); }

    void releaseResources() override {
        output.reset();
        intermediate.reset();
        background.reset();
        renderer.reset();
        command = nil;
        context = nullptr;
    }

    void initialize(QRhiCommandBuffer*) override {
        if (!layer.stats.error.isEmpty()) return;
        if (context != rhi()) releaseResources();
        context = rhi();
        if (!context || context->backend() != QRhi::Metal || !colorTexture())
            return layer.fail(QStringLiteral("Qt window is not using Metal"));
        try {
            if (!renderer) {
                auto* handles = static_cast<const QRhiMetalNativeHandles*>(context->nativeHandles());
                if (!handles) throw std::runtime_error("Qt Metal handles unavailable");
                renderer = std::make_unique<cpp3::ui::MetalRenderer>((id<MTLDevice>)handles->dev);
            }
            intermediate.reset();
            background.reset();
            output.create(*context, colorTexture());
        } catch (const std::exception& error) {
            layer.fail(QString::fromUtf8(error.what()));
        }
    }

    void render(QRhiCommandBuffer* cb) override {
        if (!renderer || !layer.stats.error.isEmpty()) return;
        try {
            layer.begin(colorTexture()->pixelSize());
            id<MTLTexture> source = nil;
            if (layer.frame.backgroundCount()) {
                if (!background) {
                    background.reset(context->newTexture(QRhiTexture::RGBA8, colorTexture()->pixelSize(),
                                                        1, QRhiTexture::RenderTarget));
                    if (!background->create()) throw std::runtime_error("Unable to create glass background");
                    intermediate.create(*context, background.get());
                }
                encode(*cb, intermediate, true, nil);
                source = (__bridge id<MTLTexture>)reinterpret_cast<void*>(background->nativeTexture().object);
            }
            encode(*cb, output, false, source);
            layer.rendered(Backend::Metal);
        } catch (const std::exception& error) {
            layer.fail(QString::fromUtf8(error.what()));
        }
    }

    void paintEvent(QPaintEvent* event) override {
        QRhiWidget::paintEvent(event);
        if (command.status == MTLCommandBufferStatusCompleted) {
            layer.stats.gpuMilliseconds = (command.GPUEndTime - command.GPUStartTime) * 1000.0;
        } else if (command.status == MTLCommandBufferStatusError) {
            layer.fail(QString::fromNSString(command.error.localizedDescription));
        }
        command = nil;
    }

private:
    void encode(QRhiCommandBuffer& cb, Target& into, bool first, id<MTLTexture> source) {
        // Qt places the native texture below the window backing store. An
        // opaque panel must supply its own background behind the rounded mask.
        const auto clear = !first && layer.owner.autoFillBackground()
            ? layer.owner.palette().color(layer.owner.backgroundRole()) : QColor(Qt::transparent);
        cb.beginPass(into.target.get(), clear, {1.f, 0}, nullptr, QRhiCommandBuffer::ExternalContent);
        cb.beginExternal();
        // Re-query after beginExternal. Qt owns the encoder and its lifetime.
        struct End {
            QRhiCommandBuffer& commands;
            ~End() { commands.endExternal(); commands.endPass(); }
        } end{cb};
        auto* handles = static_cast<const QRhiMetalCommandBufferNativeHandles*>(cb.nativeHandles());
        if (!handles || !handles->encoder) throw std::runtime_error("Qt did not provide a Metal encoder");
        command = (id<MTLCommandBuffer>)handles->commandBuffer;
        auto encoder = (id<MTLRenderCommandEncoder>)handles->encoder;
        if (first) renderer->background(encoder, layer.frame, command);
        else renderer->encode(encoder, layer.frame, source, command);
    }

    Layer& layer;
    QRhi* context = nullptr;
    std::unique_ptr<cpp3::ui::MetalRenderer> renderer;
    id<MTLCommandBuffer> command = nil;
    std::unique_ptr<QRhiTexture> background;
    Target output, intermediate;
};
} // namespace
QWidget* makeSurface(Layer& layer) { return new MetalSurface(layer); }
} // namespace shadcn::gpu
