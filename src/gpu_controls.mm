// SPDX-License-Identifier: MIT
#include "gpu_capture.hpp"
#include "gpu_p.hpp"
#include <3cpp/metal.hpp>
#import <AppKit/AppKit.h>
#include <QApplication>
#include <QBackingStore>
#include <QDialog>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QPaintEvent>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <QRhiWidget>
#include <QScopedValueRollback>
#include <QStyle>
#include <QStyleOption>
#include <QWindow>
#include <private/qdialog_p.h>
#include <private/qgraphicseffect_p.h>
#include <private/qrhiwidget_p.h>
#include <private/qwidget_p.h>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#include <map>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace shadcn::gpu {
namespace {
using namespace controls;

struct Page {
    id<MTLTexture> texture = nil;
    std::vector<PathTile> pending;
    int width = 0, height = 0;
    // Each entry gives the occupied height from x until the next break.
    // Choose the lowest placement spanning the requested width. A tall,
    // narrow stroke can share its row with hundreds of small glyphs.
    std::map<int,int> skyline{{0,0}};
    std::optional<QPoint> allocate(int w, int h) {
        if (w > width || h > height) return {};
        int bestY = height-h+1, bestX = -1;
        for (auto it = skyline.begin(); it != skyline.end() && it->first+w <= width; ++it) {
            int top = it->second;
            for (auto j = std::next(it); top < bestY && j != skyline.end() && j->first < it->first+w; ++j)
                top = std::max(top,j->second);
            if (top < bestY) {
                bestY = top;
                bestX = it->first;
                if (!top) break;
            }
        }
        if (bestX < 0) return {};
        const int end = bestX+w;
        if (end < width) {
            const int previous = std::prev(skyline.upper_bound(end))->second;
            skyline.try_emplace(end,previous);
        }
        auto at = skyline.find(bestX);
        skyline.erase(std::next(at),skyline.lower_bound(end));
        at->second = bestY+h;
        if (auto next = std::next(at); next != skyline.end() && next->second == at->second)
            skyline.erase(next);
        if (at != skyline.begin() && std::prev(at)->second == at->second) skyline.erase(at);
        return QPoint(bestX,bestY);
    }
};
struct Atlas {
    std::vector<Page> pages;
    quint64 generation = 1;
    quint64 bytes = 0;
    quint64 workingBytes = 0, occupiedBytes = 0, frame = 0;
    int side = 2048;
    void beginFrame(qsizetype lastDraws) {
        if (side == 2048 && pages.size() > 1 && lastDraws > 6) {
            // Compact fragmented, draw-heavy windows into one larger page.
            // Small windows never pay for the larger texture.
            side = workingBytes <= 24*1024*1024 ? 3072 : 4096;
            reset();
        } else if (bytes > 64*1024*1024 && workingBytes*2 < occupiedBytes) {
            reset();
        }
        ++frame;
        workingBytes = 0;
    }
    void reset() {
        ++generation;
        pages.clear();
        bytes = occupiedBytes = 0;
    }
    id<MTLTexture> bind(Tile& tile, id<MTLDevice> device, ControlStatistics& stats) {
        auto& pixels = tile.pixels;
        const auto extent = tile.vector ? tile.extent : pixels.size();
        const int w = extent.width(), h = extent.height();
        if (w <= 0 || h <= 0) throw std::runtime_error("Empty UI texture");
        if (tile.lastUsed != frame) {
            tile.lastUsed = frame;
            workingBytes += quint64(w)*quint64(h)*4;
        }
        if (tile.generation == generation) return pages.at(size_t(tile.page)).texture;
        // Never mutate texels referenced by an in-flight command buffer.
        // A fresh generation only uploads tiles still visible in this window.
        for (size_t i = 0; ; ++i) {
            if (i == pages.size()) {
                auto& page = pages.emplace_back();
                page.width = std::max(side,w);
                page.height = std::max(side,h);
                auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                    width:NSUInteger(page.width) height:NSUInteger(page.height) mipmapped:NO];
                d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
                page.texture = [device newTextureWithDescriptor:d];
                if (!page.texture) throw std::runtime_error("Unable to allocate Metal UI atlas");
                bytes += quint64(page.width)*quint64(page.height)*4;
            }
            auto& page = pages[i];
            const auto origin = page.allocate(w,h);
            if (!origin) continue;
            const int x = origin->x(), y = origin->y();
            if (tile.vector) {
                page.pending.push_back({unsigned(x),unsigned(y),unsigned(w),unsigned(h),tile.vector.get()});
                ++stats.computed;
            } else {
                [page.texture replaceRegion:MTLRegionMake2D(NSUInteger(x), NSUInteger(y),
                                                            NSUInteger(w), NSUInteger(h))
                              mipmapLevel:0 withBytes:pixels.constBits() bytesPerRow:NSUInteger(pixels.bytesPerLine())];
                ++stats.uploads;
            }
            occupiedBytes += quint64(w)*quint64(h)*4;
            tile.page = int(i);
            tile.generation = generation;
            tile.uv = {float(x)/float(page.width),float(y)/float(page.height),
                       float(w)/float(page.width),float(h)/float(page.height)};
            return page.texture;
        }
    }
};

struct Batch {
    Frame frame;
    id<MTLTexture> texture = nil;
};

struct Fade {
    id<MTLTexture> output = nil;
    std::vector<Batch> commands;
};

class ControlSurface final : public QRhiWidget {
public:
    explicit ControlSurface(QWidget& owner) : root(owner) {
        setObjectName("shadcn3cppControls");
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_AlwaysStackOnTop);
        setApi(Api::Metal);
        setAutoRenderTarget(false);
        // Menubars can cause Qt to allocate the native window before show().
        // Parenting a configured QRhiWidget lets Qt upgrade that backing store.
        setParent(&owner);
        controlClear(true);
        setGeometry(root.rect());
        connect(this, &QRhiWidget::renderFailed, this, [this] {
            fail(QStringLiteral("Qt could not initialize the Metal control surface"));
        });
        qApp->installEventFilter(this);
        beat.setSingleShot(true);
        beat.setTimerType(Qt::PreciseTimer);
        connect(&beat, &QTimer::timeout, this, &ControlSurface::compose);
        // Motion holds its last frame while the window is covered. AppKit
        // reports when it can be seen again.
        QPointer<ControlSurface> guard(this);
        exposure = [NSNotificationCenter.defaultCenter
            addObserverForName:NSWindowDidChangeOcclusionStateNotification object:nil queue:nil
            usingBlock:^(NSNotification* note) {
                if (guard && guard->pending() && note.object == guard->nativeWindow()) guard->beat.start(0);
            }];
        if (root.isVisible()) show();
    }
    ~ControlSurface() override {
        [NSNotificationCenter.defaultCenter removeObserver:exposure];
        if (qApp) qApp->removeEventFilter(this);
        releaseResources();
    }

    void enable(bool value) {
        if (enabled == value || !stats.error.isEmpty()) return;
        enabled = value;
        controlClear(value && !suspended);
        rebuild = true;
        if (!value) {
            hide();
            stats = {};
            packets.clear();
            batches.clear();
            fades.clear();
            sources.clear();
            renderers.clear();
            atlas.reset();
        } else {
            setGeometry(root.rect());
            if (!suspended) {
                show();
                raise();
                schedule();
            }
        }
        root.update();
    }

    void releaseResources() override {
        rebuild = true;
        sources.clear();
        batches.clear();
        fades.clear();
        atlas.reset();
        renderers.clear();
        paths.reset();
        device = nil;
        context = nullptr;
        queue = nil;
        duration.reset();
    }
    ControlStatistics statistics() const {
        auto result = stats;
        if (duration) result.gpuMilliseconds = duration->load(std::memory_order_relaxed);
        return result;
    }
    // Animation requests join one present per beat. Drawing each layer in
    // its own Qt pass would present the window again for the compositor, and
    // the second present waits for a drawable on the UI thread.
    bool queueLayer(Layer& layer) {
        if (!composes(*layer.surface)) return false;
        enqueue(staleLayers,&layer);
        request(layer.beat);
        return true;
    }
    bool queueControl(QWidget& control) {
        if (!composes(control) || control.testAttribute(Qt::WA_StyledBackground)) return false;
        // A layered control paints its foreground in a separate child.
        auto* layer = activeLayer(control);
        auto* target = layer ? layer->overlay.data() : &control;
        if (!target || !packets.contains(target)) return false;
        if (layer) {
            // Recording the foreground costs more than moving a marker, so the
            // pair uses the slower beat.
            layer->dirty = true;
            enqueue(staleLayers,layer);
        }
        enqueue(staleControls,target);
        request(controlBeat);
        return true;
    }
    void paintEvent(QPaintEvent* event) override {
        if (!enabled || !stats.error.isEmpty() || !updatesEnabled() || size().isEmpty()) return;
        refreshStale();
        lastBeat.start();
        auto* d = static_cast<QRhiWidgetPrivate*>(QWidgetPrivate::get(this));
        // Qt still handles initialization, resizes, device changes and grabs.
        // During normal presentation, use the same queue as Qt's compositor.
        // Queue ordering makes this texture ready for the following flush
        // without endOffscreenFrame() waiting on the GUI thread.
        if (!queue || d->textureInvalid || !d->colorTexture || context != d->rhi ||
            context != d->QWidgetPrivate::rhi() || d->colorTexture->pixelSize() != size()*devicePixelRatioF()) {
            QRhiWidget::paintEvent(event);
            return;
        }
        auto commands = [queue commandBuffer];
        if (!commands) return fail(QStringLiteral("Could not allocate a Metal command buffer"));
        commands.label = @"3cpp controls";
        draw(commands, d->colorTexture);
        [commands commit];
    }
    void initialize(QRhiCommandBuffer*) override {
        if (!stats.error.isEmpty()) return;
        rebuild = true;
        if (context != rhi()) releaseResources();
        context = rhi();
        if (!context || context->backend() != QRhi::Metal || !colorTexture())
            return fail(QStringLiteral("The control window is not using Metal"));
        try {
            if (!device) {
                const auto* handles = static_cast<const QRhiMetalNativeHandles*>(context->nativeHandles());
                if (!handles || !handles->dev || !handles->cmdQueue)
                    throw std::runtime_error("Metal device unavailable");
                device = (id<MTLDevice>)handles->dev;
                queue = (id<MTLCommandQueue>)handles->cmdQueue;
                duration = std::make_shared<std::atomic<double>>(0.);
                paths = std::make_unique<MetalPaths>(device);
            }
        } catch (const std::exception& error) {
            fail(QString::fromUtf8(error.what()));
        }
    }
    void render(QRhiCommandBuffer* cb) override {
        if (!enabled || !device || !stats.error.isEmpty()) return;
        const auto* h = static_cast<const QRhiMetalCommandBufferNativeHandles*>(cb->nativeHandles());
        if (!h || !h->commandBuffer || h->encoder)
            return fail(QStringLiteral("No Metal command buffer for controls"));
        draw((id<MTLCommandBuffer>)h->commandBuffer, colorTexture());
    }
private:
    void encode(id<MTLCommandBuffer> commands, id<MTLTexture> result,
                const std::vector<Batch>& draws, MTLClearColor clear = {}) {
        auto desc = [MTLRenderPassDescriptor renderPassDescriptor];
        auto color = desc.colorAttachments[0];
        color.texture = result;
        color.loadAction = MTLLoadActionClear;
        color.storeAction = MTLStoreActionStore;
        color.clearColor = clear;
        auto encoder = [commands renderCommandEncoderWithDescriptor:desc];
        if (!encoder) throw std::runtime_error("Cannot encode UI controls");
        struct End {
            id<MTLRenderCommandEncoder> encoder;
            ~End() { [encoder endEncoding]; }
        } end{encoder};
        for (const auto& batch : draws) {
            // A renderer retains its last immutable instance buffer. Keep one
            // per draw so alternating textures can reuse geometry across frames.
            const auto index = size_t(stats.draws);
            if (index == renderers.size()) renderers.push_back(std::make_unique<MetalRenderer>(device));
            renderers[index]->encode(encoder,batch.frame,batch.texture,commands);
            ++stats.draws;
        }
    }
    void draw(id<MTLCommandBuffer> commands, QRhiTexture* output) {
        dirty = false;
        QScopedValueRollback recording(capturing, true);
        try {
            if (canReplay()) {
                // Effects and video can update a texture without changing the
                // layout or any paint list. Replay the existing instance data.
                stats.draws = stats.computed = stats.dispatches = stats.uploads = 0;
            } else {
                rebuild = false;
                atlas.beginFrame(stats.draws);
                const auto submitted = stats.frames;
                stats = {};
                stats.frames = submitted;
                batches.clear();
                sources.clear();
                ratio = float(output->pixelSize().width()) / float(std::max(1,width()));
                targetArea = root.rect();
                fades.clear();
                visit(root, QPoint(), root.rect());
                stats.atlasBytes = atlas.bytes;
                stats.activeBytes = atlas.workingBytes;
            }
            for (auto& page : atlas.pages) {
                if (page.pending.empty()) continue;
                paths->rasterize(commands,page.texture,page.pending);
                page.pending.clear();
                ++stats.dispatches;
            }
            for (const auto& fade : fades) encode(commands, fade.output, fade.commands);
            const auto clear = root.testAttribute(Qt::WA_TranslucentBackground)
                ? QColor(Qt::transparent) : root.palette().color(root.backgroundRole());
            const auto alpha = clear.alphaF();
            auto* ptr = reinterpret_cast<void*>(output->nativeTexture().object);
            if (!ptr) throw std::runtime_error("No Metal control texture");
            encode(commands, (__bridge id<MTLTexture>)ptr, batches,
                   MTLClearColorMake(clear.redF()*alpha,clear.greenF()*alpha,clear.blueF()*alpha,alpha));
            renderers.resize(size_t(stats.draws));
            const auto sample = duration;
            QPointer<ControlSurface> owner(this);
            [commands addCompletedHandler:^(id<MTLCommandBuffer> completed) {
                if (completed.status == MTLCommandBufferStatusError) {
                    const auto reason = QString::fromNSString(completed.error.localizedDescription);
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (owner && owner->duration == sample) owner->fail(reason);
                    });
                } else {
                    sample->store((completed.GPUEndTime-completed.GPUStartTime)*1000.,std::memory_order_relaxed);
                }
            }];
            stats.backend = Backend::Metal;
            ++stats.frames;
        } catch (const std::exception& error) {
            fail(QString::fromUtf8(error.what()));
        }
    }
    using Clock = std::chrono::milliseconds;
    // Slightly under two 60 Hz frames, so a 33 ms animation timer is on time.
    static constexpr Clock controlBeat{30}, inactiveBeat{50};
    QTimer beat;
    QElapsedTimer lastBeat;
    int yields = 0;
    id exposure = nil;
    std::vector<QPointer<Layer>> staleLayers;
    std::vector<QPointer<QWidget>> staleControls;

    static void enqueue(auto& queue, auto* item) {
        if (std::ranges::none_of(queue,[item](const auto& entry) { return entry == item; })) queue.emplace_back(item);
    }
    NSWindow* nativeWindow() const {
        // internalWinId() never creates a window, unlike winId().
        const auto id = root.internalWinId();
        return id ? [(__bridge NSView*)reinterpret_cast<void*>(id) window] : nil;
    }
    bool covered() const {
        auto* window = nativeWindow();
        return window && !(window.occlusionState & NSWindowOcclusionStateVisible);
    }
    bool pending() const { return !staleLayers.empty() || !staleControls.empty(); }
    bool composes(const QWidget& w) const {
        return enabled && !suspended && stats.error.isEmpty() && stats.frames && queue && isVisible() &&
               w.isVisible() && w.window() == &root;
    }
    void request(Clock period) {
        const auto type = root.windowType();
        if (!root.isActiveWindow() && type != Qt::Popup && type != Qt::ToolTip) period = std::max(period,inactiveBeat);
        const Clock elapsed(lastBeat.isValid() ? lastBeat.elapsed() : period.count());
        const auto wait = std::max(Clock{0},period-elapsed);
        if (!beat.isActive() || beat.remainingTimeAsDuration() > wait) beat.start(wait);
    }
    static bool awaitsPaint(const QWidget& w) {
        if (QWidgetPrivate::get(&w)->inDirtyList && !qobject_cast<const QRhiWidget*>(&w)) return true;
        return std::ranges::any_of(w.children(),[](const QObject* child) {
            if (!child->isWidgetType()) return false;
            const auto& next = *static_cast<const QWidget*>(child);
            return next.isVisible() && !next.isWindow() && awaitsPaint(next);
        });
    }
    void compose() {
        if (!pending() || !isVisible() || covered()) return;
        // Qt repaints every widget under a dirty texture when ordinary updates
        // share its pass. This surface covers them all, so ride along with
        // that pass instead. It already paints this surface last.
        if (awaitsPaint(root) && yields < 2) {
            ++yields;
            QWidgetPrivate::get(this)->renderToTextureReallyDirty = true;
            beat.start(8);
            return;
        }
        // Run the pass now. A deferred one could pick up ordinary updates.
        repaint();
    }
public:
    // Also needed before a grab, which does not send this surface a paint event.
    void refreshStale() {
        yields = 0;
        for (const auto& layer : std::exchange(staleLayers,{})) {
            if (!layer || !layer->active || !layer->surface || !layer->surface->isVisible()) continue;
            if (!layer->refresh || !layer->refresh()) layer->surface->update();
        }
        QScopedValueRollback recording(capturing,true);
        for (const auto& control : std::exchange(staleControls,{})) {
            if (!control || !control->isVisible() || control->window() != &root) continue;
            auto& entry = packet(*control);
            entry.prose.reset();
            entry.device->start();
            control->render(entry.device.get(),{},QRegion(),QWidget::IgnoreMask);
            rebuild = true;
        }
    }
private:
    ControlStatistics stats;
    QWidget& root;
    Cache cache;
    // During a scroll Qt can ask for a full paint of every visible rich
    // label, even when only its origin changed. The compositor already clips
    // and translates the widget-local glyphs. Reuse those commands only for
    // opted-in, non-interactive prose with identical painting inputs.
    struct Prose {
        QString html;
        QFont font;
        qint64 palette;
        qreal scale;
        QSize size;
        bool operator==(const Prose&) const = default;
    };
    struct Packet {
        std::unique_ptr<Device> device;
        std::optional<Prose> prose;
        bool reusable(QWidget* w) {
            const auto* label=qobject_cast<QLabel*>(w);
            if (!label || label->textFormat()!=Qt::RichText ||
                !w->property("shadcnRetainedProse").toBool() ||
                label->textInteractionFlags()!=Qt::TextSelectableByMouse || label->hasSelectedText() ||
                label->hasFocus() || !w->isEnabled() || w->underMouse()) {
                prose.reset();
                return false;
            }
            Prose key{label->text(),label->font(),label->palette().cacheKey(),label->devicePixelRatioF(),label->size()};
            if (prose==key && device->recordedSize==w->size() && !device->list.unsupported && !device->list.items.empty())
                return true;
            prose=std::move(key);
            return false;
        }
    };
    std::unordered_map<QWidget*,Packet> packets;
    Atlas atlas;
    QRhi* context = nullptr;
    id<MTLDevice> device = nil;
    id<MTLCommandQueue> queue = nil;
    std::shared_ptr<std::atomic<double>> duration;
    std::vector<std::unique_ptr<MetalRenderer>> renderers;
    std::unique_ptr<MetalPaths> paths;
    std::vector<Batch> batches;
    std::vector<Fade> fades;
    struct Source {
        QPointer<QRhiWidget> widget;
        quint64 handle;
        bool mirrored;
    };
    std::vector<Source> sources;
    bool rebuild = true, suspended = false;
    // Keep the existing CPU backing store out of the normal color clear.
    // Only change the default for top-level windows we can clear completely.
    bool suppressClear = false;
    void controlClear(bool on) {
        if (on && !suppressClear && root.isWindow() && !root.autoFillBackground() &&
            !root.testAttribute(Qt::WA_NoSystemBackground) && !root.testAttribute(Qt::WA_StyledBackground)
            && !root.testAttribute(Qt::WA_TranslucentBackground) && root.palette().color(root.backgroundRole()).alpha()==255) {
            suppressClear = true;
            root.setAttribute(Qt::WA_NoSystemBackground);
        } else if (!on && suppressClear) {
            suppressClear = false;
            root.setAttribute(Qt::WA_NoSystemBackground,false);
        }
    }
    quint64 textureHandle(QRhiWidget* surface) const {
        if (!surface) return 0;
        // Borrow the resolved attachment. Calling QRhiWidgetPrivate::texture()
        // would release resources owned by Qt's pending-deletion list.
        const auto* d = static_cast<const QRhiWidgetPrivate*>(QWidgetPrivate::get(surface));
        auto* texture = d->resolveTexture ? d->resolveTexture : d->colorTexture;
        return texture && !d->textureInvalid && d->rhi == context ? texture->nativeTexture().object : 0;
    }
    bool canReplay() const {
        if (rebuild || batches.empty() || !fades.empty() || targetArea != root.rect()) return false;
        for (const auto& src : sources) {
            if (textureHandle(src.widget) != src.handle || src.widget->isMirrorVerticallyEnabled() != src.mirrored)
                return false;
        }
        return true;
    }
    QRect targetArea;
    bool enabled = true, dirty = false, queued = false, capturing = false;
    float ratio = 1;

    void fail(const QString& error) {
        if (!stats.error.isEmpty()) return;
        stats.backend = Backend::Painter;
        stats.error = error;
        qWarning().noquote() << "3cpp control renderer:" << error;
        QTimer::singleShot(0,this,[this] { controlClear(false); hide(); root.update(); });
    }
    void schedule() {
        dirty = true;
        QWidgetPrivate::get(this)->renderToTextureReallyDirty = true;
        if (queued) return;
        queued = true;
        QTimer::singleShot(0,this,[this] {
            queued = false;
            if (dirty && isVisible()) update();
        });
    }
    static Layer* activeLayer(QWidget& w) {
        for (auto* child : w.children()) {
            if (auto* layer = dynamic_cast<Layer*>(child); layer && layer->active) return layer;
        }
        return nullptr;
    }
    Packet& packet(QWidget& w) {
        auto& entry = packets[&w];
        if (!entry.device) entry.device = std::make_unique<Device>(w,cache);
        return entry;
    }
    static bool opacityPaint(QWidget* w) {
        // A partially faded Qt group normally redirects its descendants to
        // a pixmap. Follow the active source context to distinguish that path
        // from an application explicitly exporting or grabbing a widget.
        for (auto* current = w; current; current = current->parentWidget()) {
            auto* effect = qobject_cast<QGraphicsOpacityEffect*>(current->graphicsEffect());
            if (effect && effect->isEnabled()) {
                auto* pd = static_cast<QGraphicsEffectPrivate*>(QObjectPrivate::get(effect));
                if (pd->source) {
                    auto* source = static_cast<QWidgetEffectSourcePrivate*>(QObjectPrivate::get(pd->source));
                    if (source->context && source->context->repaintManager) return true;
                }
            }
            if (current->isWindow()) break;
        }
        return false;
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (capturing || !stats.error.isEmpty() || !watched->isWidgetType()) return false;
        const auto type = event->type();
        auto* w = static_cast<QWidget*>(watched);
        if (w == this && type == QEvent::WindowChangeInternal) {
            // QRhiWidget detaches the old cleanup callback before the move.
            // A docked layer stays hidden, so it may never get a paint event
            // to replace the old device pointer before destruction.
            static_cast<QRhiWidgetPrivate*>(QWidgetPrivate::get(this))->ensureRhi();
        }
        // Changing Qt::Window with the same parent skips ParentChange.
        if (((w == &root && (type == QEvent::ParentChange || type == QEvent::Show)) ||
             (w == this && type == QEvent::WindowChangeInternal)) && suspended == root.isWindow()) {
            // A video surface or floating panel can return from its own
            // window. Its new host now draws it in the normal child order.
            suspended = !root.isWindow();
            controlClear(enabled && !suspended);
            rebuild = true;
            packets.clear();
            if (suspended || !enabled) hide();
            else {
                setGeometry(root.rect());
                show();
                raise();
            }
            return false;
        }
        if (suspended || !enabled || w == this) return false;
        switch (type) {
        case QEvent::Destroy:
        case QEvent::ParentAboutToChange:
            if (packets.erase(w) || w->window() == &root) rebuild = true;
            return false;
        case QEvent::Polish:
        case QEvent::Paint: case QEvent::Show: case QEvent::Resize:
        case QEvent::Hide: case QEvent::Move: case QEvent::ZOrderChange:
            break;
        default: return false;
        }
        if (w->window() != &root) {
            // Popups and dialogs can own independent native windows.
            if ((type == QEvent::Polish || type == QEvent::Show) && w->isWindow() && w->parentWidget() &&
                w->parentWidget()->window() == &root) (void)attachControls(*w);
            return false;
        }
        if (type == QEvent::Polish) return false;
        if (w == &root && type == QEvent::Resize) setGeometry(root.rect());
        if (type == QEvent::Show || type == QEvent::ZOrderChange) {
            if (w->parentWidget() == &root) raise();
        }
        const bool textureOnly = type == QEvent::Paint && qobject_cast<QRhiWidget*>(w);
        if (!textureOnly) rebuild = true;
        schedule();
        if (type != QEvent::Paint || textureOnly || activeLayer(*w)) return false;
        // A real backing-store paint has an active redirect. Leave QWidget
        // grabs, printing, drag images and user-supplied painters alone.
        auto* d = QWidgetPrivate::get(w);
        auto* store = w->backingStore();
        if (!store || (d->redirected(nullptr) != store->paintDevice() && !opacityPaint(w)) ||
            !w->testAttribute(Qt::WA_WState_InPaintEvent)) return false;
        auto& entry = packet(*w);
        if (entry.reusable(w)) return true;
        auto& record = *entry.device;
        record.start();
        if (w->testAttribute(Qt::WA_StyledBackground) && !w->testAttribute(Qt::WA_OpaquePaintEvent) &&
            (!w->testAttribute(Qt::WA_NoSystemBackground) || (w == &root && suppressClear))) {
            QStyleOption option;
            option.initFrom(w);
            QPainter painter(&record);
            w->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, w);
        }
        d->setRedirected(&record, {});
        // Qt restores the redirect on return from this paint event. Replace
        // partial invalidations with one complete local list, never a snapshot.
        if (static_cast<QPaintEvent*>(event)->region() != QRegion(w->rect())) {
            QScopedValueRollback guard(capturing, true);
            QPaintEvent full(w->rect());
            QApplication::sendEvent(w,&full);
            return true;
        }
        return false;
    }

    void push(Primitive p, id<MTLTexture> source = nil) {
        if (batches.empty() || (source && batches.back().texture && batches.back().texture != source)) {
            auto& batch = batches.emplace_back();
            batch.frame.reset(float(targetArea.width()),float(targetArea.height()),ratio);
        }
        if (source) batches.back().texture = source;
        if (!targetArea.topLeft().isNull()) {
            const auto x = float(targetArea.x()), y = float(targetArea.y());
            p.bounds.x -= x;
            p.bounds.y -= y;
            p.extra.x -= x;
            p.extra.y -= y;
            if (p.style.x == float(Brush::Line)) {
                p.bounds.z -= x;
                p.bounds.w -= y;
            }
        }
        batches.back().frame.append(p);
    }
    void submit(const List& list, const QPoint& pos, const QRect& clip) {
        stats.textRuns += list.text;
        stats.paths += list.paths;
        stats.glyphs += list.glyphs;
        stats.rasterTiles += list.raster;
        for (const auto& item : list.items) {
            auto p = item.primitive;
            auto c = QRectF(p.extra.x,p.extra.y,p.extra.z,p.extra.w).translated(pos) & clip;
            if (c.isEmpty()) continue;
            p.extra = detail::gpu::box(c);
            p.bounds.x += float(pos.x());
            p.bounds.y += float(pos.y());
            if (p.style.x == float(Brush::Line)) {
                p.bounds.z += float(pos.x());
                p.bounds.w += float(pos.y());
            }
            if (p.style.x != float(Brush::Line) &&
                !c.intersects(QRectF(p.bounds.x,p.bounds.y,p.bounds.z,p.bounds.w))) continue;
            if (item.image) {
                auto texture = atlas.bind(*item.image,device,stats);
                const auto& uv = item.image->uv;
                const auto src = p.data;
                p.data = src.z > 0 && src.w > 0
                    ? Vec4{uv.x+src.x*uv.z,uv.y+src.y*uv.w,src.z*uv.z,src.w*uv.w} : uv;
                push(p,texture);
                ++stats.tiles;
            } else {
                push(p);
                ++stats.shapes;
            }
        }
    }
    void fadeGroup(QWidget& w, QPoint origin, QRect clip, float alpha) {
        // Render the complete group once, then apply opacity to its flattened
        // GPU color. Scaling the alpha of each primitive leaks the background
        // through foreground text and overlapping controls.
        auto outer = std::move(batches);
        batches.clear();
        const auto previous = targetArea;
        targetArea = clip;
        visit(w,origin,clip,true,true);
        targetArea = previous;
        if (batches.empty()) {
            batches = std::move(outer);
            return;
        }
        const auto extent = clip.size()*ratio;
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
            width:NSUInteger(extent.width()) height:NSUInteger(extent.height()) mipmapped:NO];
        desc.storageMode = MTLStorageModePrivate;
        desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
        auto output = [device newTextureWithDescriptor:desc];
        if (!output) throw std::runtime_error("Unable to allocate opacity group");
        fades.push_back({output,std::move(batches)});
        batches = std::move(outer);
        Primitive p;
        p.bounds = p.extra = detail::gpu::box(clip);
        p.style = {float(Brush::Image),0,0,alpha};
        p.data = {0,0,1,1};
        push(p,output);
    }
    void visit(QWidget& w, QPoint origin, QRect parentClip, bool masked = false, bool grouped = false) {
        if (&w == this || !w.isVisible() || w.size().isEmpty()) return;
        const QRect box(origin,w.size());
        const auto clip = parentClip & box;
        if (clip.isEmpty()) return;
        if (!masked && !w.mask().isEmpty()) {
            const QRegion visible = w.mask().translated(origin).intersected(clip);
            for (const auto& part : visible) visit(w,origin,part,true);
            return;
        }
        if (auto* effect = qobject_cast<QGraphicsOpacityEffect*>(w.graphicsEffect());
            !grouped && effect && effect->isEnabled() && effect->opacity() < 1.) {
            if (effect->opacity() > 0.) fadeGroup(w,origin,clip,float(effect->opacity()));
            return;
        }
        if (auto* surface = qobject_cast<QRhiWidget*>(&w)) {
            const auto handle = textureHandle(surface);
            if (!handle) rebuild = true;
            else {
                sources.push_back({surface,handle,surface->isMirrorVerticallyEnabled()});
                auto* source = reinterpret_cast<void*>(handle);
                Primitive p;
                p.bounds = detail::gpu::box(box);
                p.extra = detail::gpu::box(clip);
                p.style = {float(Brush::Image),0,0,1};
                p.data = {0,0,1,1};
                if (surface->isMirrorVerticallyEnabled()) {
                    p.style.z = 1.f;
                    p.accent.x = 1.f/p.bounds.z;
                    p.border = {0,-1.f/p.bounds.w,1,0};
                }
                push(p,(__bridge id<MTLTexture>)source);
                ++stats.surfaces;
            }
            return;
        }
        if (!activeLayer(w)) {
            if (w.autoFillBackground() && (!w.testAttribute(Qt::WA_NoSystemBackground) || (&w == &root && suppressClear))) {
                Primitive p;
                p.bounds = detail::gpu::box(box);
                p.extra = detail::gpu::box(clip);
                p.fill = p.end = detail::gpu::rgba(w.palette().color(w.backgroundRole()));
                push(p);
                ++stats.shapes;
            }
            auto& entry = packet(w);
            auto& record = *entry.device;
            if (record.recordedSize != w.size()) {
                entry.prose.reset();
                // Resize can precede Qt's first paint at the new size. A
                // cached one-pixel rule is in the wrong place as soon as
                // the splitter expands its transparent drag target.
                record.start();
                // Keep widget-local coordinates even if the top-left pixel
                // is masked out (e.g. the expanded hit area of a splitter).
                // visit() already clips the packet to each mask rectangle.
                w.render(&record,{},QRegion(),QWidget::IgnoreMask);
            }
            auto& list = record.list;
            if (list.unsupported) ++stats.fallbacks;
            if (list.unsupported && !list.isolated) {
                list.items.clear();
                list.isolated = true;
                auto tile = std::make_shared<Tile>();
                tile->pixels = QImage(w.size()*ratio,QImage::Format_RGBA8888_Premultiplied);
                tile->pixels.setDevicePixelRatio(ratio);
                tile->pixels.fill(Qt::transparent);
                w.render(&tile->pixels,{},QRegion(),QWidget::IgnoreMask);
                Primitive p;
                p.bounds = p.extra = detail::gpu::box(w.rect());
                p.style = {float(Brush::Image),0,0,1};
                list.items.push_back({p,tile});
            }
            if (!list.items.empty()) {
                ++stats.widgets;
                submit(list,origin,clip);
            }
        }
        for (auto* object : w.children()) {
            if (!object->isWidgetType()) continue;
            auto* child = static_cast<QWidget*>(object);
            if (!child->isWindow()) visit(*child,origin+child->pos(),clip);
        }
    }
};
ControlSurface* surface(const QWidget& window) {
    for (auto* child : window.children())
        if (auto* found = dynamic_cast<ControlSurface*>(child)) return found;
    return nullptr;
}
} // namespace

bool composeLayer(Layer& layer) {
    auto* host = layer.surface ? surface(*layer.surface->window()) : nullptr;
    return host && host->queueLayer(layer);
}
bool composeControl(QWidget& control) {
    auto* host = surface(*control.window());
    return host && host->queueControl(control);
}

bool attachControls(QWidget& window) {
    if (!detail::gpu::factory || !window.isWindow() || window.graphicsProxyWidget() || surface(window))
        return false;
    // A native dialog's QWidget is only a proxy. Adding a QRhiWidget there
    // recreates its window and dismisses the AppKit sheet during open().
    // Check before polish as well as while the native helper is active.
    if (auto* dialog = qobject_cast<QDialog*>(&window)) {
        auto* d = static_cast<QDialogPrivate*>(QWidgetPrivate::get(dialog));
        if (d->nativeDialogInUse || d->canBeNativeDialog()) return false;
    }
    new ControlSurface(window);
    const auto children = window.findChildren<QWidget*>();
    for (auto* child : children) {
        if (child->isWindow() && child->parentWidget() && child->parentWidget()->window() == &window)
            (void)attachControls(*child);
    }
    return true;
}
void setControlsEnabled(QWidget& window, bool enabled) {
    if (auto* current = surface(window)) current->enable(enabled);
    for (auto* child : window.findChildren<QWidget*>()) {
        if (child->isWindow()) {
            if (auto* popup = surface(*child)) popup->enable(enabled);
        }
    }
}
ControlStatistics controlStatistics(const QWidget& window) {
    const auto* found = surface(*window.window());
    return found ? found->statistics() : ControlStatistics{};
}
QImage grabControls(QWidget& window) {
    if (auto* layer = surface(window); layer && layer->statistics().backend == Backend::Metal) {
        layer->refreshStale();
        auto image = layer->grabFramebuffer();
        image.reinterpretAsFormat(QImage::Format_RGBA8888_Premultiplied);
        return image;
    }
    return window.grab().toImage();
}
} // namespace shadcn::gpu
