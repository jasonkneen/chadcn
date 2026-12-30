// SPDX-License-Identifier: MIT
#include "gpu_capture.hpp"
#include <QDataStream>
#include <QIODevice>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <private/qfontengine_p.h>
#include <private/qtextengine_p.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace shadcn::gpu::controls {
namespace {
Rect box(QRectF r) {
    return {float(r.x()),float(r.y()),float(r.width()),float(r.height())};
}
Color ink(QColor c, double opacity) {
    return {c.redF(), c.greenF(), c.blueF(), float(c.alphaF() * opacity)};
}
bool solid(const QBrush& brush) {
    return brush.style() == Qt::NoBrush || brush.style() == Qt::SolidPattern;
}

class Recorder final : public QPaintEngine {
public:
    Recorder(List& list, Cache& cache) : QPaintEngine(PaintEngineFeatures(AllFeatures) & ~PaintEngineFeatures(RasterOpModes)), out(list), cache_(cache) {}
    Type type() const override { return User; }
    bool begin(QPaintDevice* target) override {
        setPaintDevice(target);
        scale = target->devicePixelRatioF();
        extent = QRectF(0, 0, target->width() / scale, target->height() / scale);
        clip = extent;
        complex = false;
        return true;
    }
    bool end() override { return true; }
    void updateState(const QPaintEngineState& s) override {
        transform = s.transform() * QTransform::fromScale(1./scale, 1./scale);
        if (s.state() & (DirtyClipEnabled | DirtyClipPath | DirtyClipRegion | DirtyTransform)) {
            clip = extent;
            complex = false;
            if (s.isClipEnabled() && s.painter()->hasClipping()) {
                const auto path = transform.map(s.painter()->clipPath());
                clip &= path.boundingRect();
                complex = !clip.isEmpty() && !rectangular(path);
            }
        }
    }

    void drawRects(const QRectF* rects, int count) override {
        for (int i=0; i<count; ++i)
            if (!shape(rects[i])) {
                QPainterPath path;
                path.addRect(rects[i]);
                vectorPath(path);
            }
    }
    void drawRects(const QRect* rects, int count) override {
        for (int i=0; i<count; ++i) { const QRectF r(rects[i]); drawRects(&r, 1); }
    }
    void drawEllipse(const QRectF& r) override {
        if (!shape(r, 0, true)) {
            QPainterPath path;
            path.addEllipse(r);
            vectorPath(path);
        }
    }
    void drawEllipse(const QRect& r) override { drawEllipse(QRectF(r)); }
    void drawLines(const QLineF* lines, int count) override {
        const auto pen = state->pen();
        if (pen.style() == Qt::NoPen) return;
        for (int i=0; i<count; ++i) {
            const auto& line = lines[i];
            if (!simple() || pen.style()!=Qt::SolidLine || !solid(pen.brush())) {
                QPainterPath path(line.p1());
                path.lineTo(line.p2());
                vectorPath(path,false);
                continue;
            }
            const auto a = transform.map(line.p1()), b = transform.map(line.p2());
            const double width = penWidth(pen);
            if (pen.capStyle()!=Qt::RoundCap && (a.x()==b.x() || a.y()==b.y())) {
                const auto half = width * .5;
                auto r = QRectF(a,b).normalized();
                const auto dx = a.x()==b.x() || pen.capStyle()==Qt::SquareCap ? half : 0.;
                const auto dy = a.y()==b.y() || pen.capStyle()==Qt::SquareCap ? half : 0.;
                if (!addBox(r.adjusted(-dx,-dy,dx,dy),0,false,pen.brush(),{},0))
                    raster(QRectF(line.p1(),line.p2()).normalized(),[&](QPainter& p){p.drawLine(line);});
            } else {
                Primitive shape;
                shape.bounds = {float(a.x()),float(a.y()),float(b.x()),float(b.y())};
                shape.fill = shape.end = ink(pen.color(),state->opacity());
                shape.style = {float(Brush::Line),0,float(width),0};
                emitItem(shape);
            }
        }
    }
    void drawLines(const QLine* lines, int count) override {
        for (int i=0; i<count; ++i) { const QLineF l(lines[i]); drawLines(&l,1); }
    }
    void drawPath(const QPainterPath& path) override {
        if (path.isEmpty()) return;
        const auto r = path.boundingRect();
        const auto n = path.elementCount();
        if (rectangular(path) && shape(r)) return;
        if (n == 2) {
            const QLineF line(path.elementAt(0), path.elementAt(1));
            drawLines(&line, 1);
            return;
        }
        if (n == 13 || n == 17) {
            // Qt describes a rounded box as four cubic corners. Verify the
            // complete path so unrelated custom icons never become boxes.
            const double radius = path.elementAt(0).y - r.top();
            QPainterPath expected;
            if (radius > 0 && radius <= std::min(r.width(), r.height()) / 2 + .001) {
                expected.addRoundedRect(r, radius, radius);
                if (path == expected && shape(r, radius)) return;
            }
            expected.clear();
            expected.addEllipse(r);
            if (path == expected && shape(r,0,true)) return;
        }
        vectorPath(path);
    }
    void drawPolygon(const QPointF* points, int n, PolygonDrawMode mode) override {
        if (n <= 0) return;
        if (n == 2 && mode == PolylineMode) {
            const QLineF line(points[0], points[1]);
            drawLines(&line,1);
            return;
        }
        QPainterPath path;
        path.moveTo(points[0]);
        for (int i=1; i<n; ++i) path.lineTo(points[i]);
        if (mode != PolylineMode) {
            path.closeSubpath();
            if (mode != OddEvenMode) path.setFillRule(Qt::WindingFill);
            drawPath(path);
        } else vectorPath(path,false);
    }
    void drawPolygon(const QPoint* points, int n, PolygonDrawMode mode) override {
        QPolygonF poly;
        poly.reserve(n);
        for (int i=0; i<n; ++i) poly << QPointF(points[i]);
        drawPolygon(poly.constData(), n, mode);
    }
    void drawTextItem(const QPointF& pos, const QTextItem& item) override {
        if (clip.isEmpty() || state->pen().style() == Qt::NoPen) return;
        ++out.text;
        const auto& run = static_cast<const QTextItemInt&>(item);
        auto* font = run.fontEngine;
        if (!font || run.glyphs.numGlyphs == 0) return;
        // A color font supplies bitmap glyphs, just like application images.
        // The default implementation sends those back through drawImage.
        if (font->isColorFont()) {
            QPaintEngine::drawTextItem(pos,item);
            return;
        }
        const auto brush = state->pen().brush();
        if (!simple() || brush.style() != Qt::SolidPattern) {
            QPainterPath path;
            path.setFillRule(Qt::WindingFill);
            font->addOutlineToPath(pos.x(),pos.y(),run.glyphs,&path,run.flags);
            if (!path.isEmpty()) fillVector(path,brush);
            return;
        }
        QVarLengthArray<glyph_t> glyphs;
        QVarLengthArray<QFixedPoint> positions;
        font->getGlyphPositions(run.glyphs,QTransform::fromTranslate(pos.x(),pos.y()),run.flags,
                                glyphs,positions);
        const auto pixels = transform * QTransform::fromScale(scale,scale);
        QByteArray prefix("glyph");
        QDataStream description(&prefix,QIODevice::Append);
        const auto face = font->faceId();
        description << face.filename << face.uuid << face.index << face.instanceIndex << item.font().key()
                    << font->fontDef.pixelSize << pixels.m11() << pixels.m22() << int(run.flags);
        // Reuse the font description and overwrite only the fixed-width
        // suffix on a cache hit instead of allocating a stream per character.
        const auto suffix = prefix.size();
        auto key = std::move(prefix);
        key.resize(suffix + qsizetype(sizeof(glyph_t)) + 1);
        for (qsizetype i=0; i<glyphs.size(); ++i) {
            const auto position = pixels.map(QPointF(positions[i].x.toReal(),positions[i].y.toReal()));
            // Use quarter-pixel origins horizontally. Placement, tint and
            // opacity are per instance, independent of the cached outline.
            const int x = qRound(position.x()*4.);
            const int phase = (x%4+4)%4;
            const QPoint origin((x-phase)/4,qRound(position.y()));
            std::memcpy(key.data()+suffix, &glyphs[i], sizeof(glyph_t));
            key.back() = char(phase);
            Image tile;
            if (auto* cached = cache_.tiles.object(key)) {
                tile = *cached;
                ++out.cached;
            } else {
                QPainterPath path;
                path.setFillRule(Qt::WindingFill);
                QFixedPoint zero;
                font->addGlyphsToPath(&glyphs[i],&zero,1,&path,run.flags);
                const auto local = QTransform(pixels.m11(),0,0,pixels.m22(),phase*.25,0).map(path);
                const auto bounds = local.boundingRect().toAlignedRect();
                if (!bounds.isEmpty()) {
                    tile = std::make_shared<Tile>();
                    tile->extent = bounds.size();
                    tile->bearing = bounds.topLeft();
                    tile->vector = std::make_unique<Path>();
                    edges(tile->vector->edges,local,bounds.topLeft());
                    if (tile->vector->edges.empty()) tile.reset();
                }
                remember(key,tile);
            }
            if (!tile) continue;
            const auto bounds = QRectF(QPointF(origin+tile->bearing)/scale,QSizeF(tile->extent)/scale);
            if (!clip.intersects(bounds)) continue;
            ++out.glyphs;
            paintTile(bounds,tile,brush.color());
        }
    }
    void drawPixmap(const QRectF& r, const QPixmap& image, const QRectF& src) override {
        drawPicture(r,image,src,[&](QPainter& p) { p.drawPixmap(r,image,src); });
    }
    void drawImage(const QRectF& r, const QImage& image, const QRectF& src,
                   Qt::ImageConversionFlags flags) override {
        drawPicture(r,image,src,[&](QPainter& p){p.drawImage(r,image,src,flags);});
    }
    void drawTiledPixmap(const QRectF& r, const QPixmap& pm, const QPointF& origin) override {
        raster(r, [&](QPainter& p) { p.drawTiledPixmap(r,pm,origin); });
    }

private:
    List& out;
    Cache& cache_;
    double scale = 1;
    QTransform transform;
    QRectF extent, clip;
    bool complex = false;

    static bool rectangular(const QPainterPath& path) {
        if (path.elementCount()!=5) return false;
        QPainterPath r;
        r.addRect(path.boundingRect());
        return r == path;
    }
    bool simple() const {
        return !complex && transform.type()<=QTransform::TxScale && transform.m11()>0 &&
               transform.m22()>0 && qFuzzyCompare(transform.m11(), transform.m22());
    }
    double penWidth(const QPen& pen) const {
        if (pen.widthF()==0) return 1./scale;
        return pen.widthF() * (pen.isCosmetic() ? 1./scale : transform.m11());
    }
    void emitItem(Primitive shape, Image tile = {}) {
        if (clip.isEmpty() || state->opacity() <= 0.) return;
        // Source on the first operation of a transparent layer (e.g. Dialog)
        // is identical to over on the cleared render target.
        if (state->compositionMode()!=QPainter::CompositionMode_SourceOver &&
            !(state->compositionMode()==QPainter::CompositionMode_Source && out.items.empty())) {
            out.unsupported = true;
            return;
        }
        shape.extra = box(clip);
        out.items.push_back({shape,std::move(tile)});
    }
    bool addBox(QRectF rect, double radius, bool ellipse, QBrush fill, QColor stroke, double width) {
        if (clip.isEmpty() || rect.isEmpty() || !clip.intersects(rect)) return true;
        Primitive p;
        p.bounds = box(rect);
        p.style = {float(ellipse ? Brush::Ellipse : Brush::Rectangle),float(radius),float(width),0};
        if (width > 0) p.border = ink(stroke,state->opacity());
        if (fill.style() == Qt::SolidPattern) p.fill = p.end = ink(fill.color(),state->opacity());
        else if (fill.style() == Qt::LinearGradientPattern) {
            const auto& g = *static_cast<const QLinearGradient*>(fill.gradient());
            const auto stops = g.stops();
            if (stops.size()!=2 || g.start().x()!=g.finalStop().x() || std::abs(stops.first().first)>.001
                || std::abs(stops.last().first-1)>.001 || !fill.transform().isIdentity()
                || std::abs(transform.map(g.start()).y()-rect.top())>1
                || std::abs(transform.map(g.finalStop()).y()-rect.bottom())>1) return false;
            p.fill = ink(stops.first().second,state->opacity());
            p.end = ink(stops.last().second,state->opacity());
        } else if (fill.style()!=Qt::NoBrush) return false;
        if (p.fill.w > 0 || p.end.w > 0 || p.border.w > 0) emitItem(p);
        return true;
    }
    bool shape(const QRectF& box, double radius = 0, bool ellipse = false) {
        if (!simple()) return false;
        const auto pen = state->pen();
        if ((pen.style()!=Qt::NoPen && pen.style()!=Qt::SolidLine) || !solid(pen.brush())) return false;
        const double width = pen.style()==Qt::NoPen ? 0 : penWidth(pen);
        const double pad = width * .5;
        const auto bounds = transform.mapRect(box.normalized()).adjusted(-pad,-pad,pad,pad);
        return addBox(bounds,radius>0 ? radius*transform.m11()+pad : 0.,ellipse,
                      state->brush(),pen.color(),width);
    }
    // Qt supplies geometry, including shaped glyph outlines and stroked
    // paths. Coverage and gradients are computed on the GPU, never read back.
    static void edges(std::vector<Vec4>& target, const QPainterPath& path, QPoint origin) {
        const auto polygons = path.toSubpathPolygons(QTransform::fromScale(4.,4.));
        for (const auto& polygon : polygons) {
            if (polygon.size() < 3) continue;
            auto last = polygon.back()/4. - origin;
            for (const auto& point : polygon) {
                const auto next = point/4. - origin;
                if (last.y()!=next.y())
                    target.push_back({float(last.x()),float(last.y()),float(next.x()),float(next.y())});
                last = next;
            }
        }
    }
    void remember(const QByteArray& key, const Image& tile) {
        if (key.isEmpty()) return;
        qsizetype cost = key.size() + 128;
        if (tile && tile->vector) {
            const auto& path = *tile->vector;
            cost += qsizetype((path.edges.size()+path.clip.size())*sizeof(Vec4)
                            + path.stops.size()*sizeof(Path::Stop));
        }
        if (tile) cost += tile->pixels.sizeInBytes();
        cache_.tiles.insert(key,new Image(tile),int(cost/1024)+1);
    }
    void paintTile(QRectF boxInWidget, const Image& image, QColor tint = {}) {
        Primitive p;
        p.bounds = box(boxInWidget);
        p.style = {float(Brush::Image),tint.isValid() ? 1.f : 0.f,0,float(state->opacity())};
        if (tint.isValid()) p.fill = ink(tint,1.);
        emitItem(p,image);
    }
    bool gradient(Path& path, const QBrush& fill, const QRect& rect, const QRectF& bounds) const {
        const auto* g = fill.gradient();
        if (!g || g->stops().isEmpty()) return false;
        QTransform coordinates;
        if (g->coordinateMode() == QGradient::ObjectBoundingMode ||
            g->coordinateMode() == QGradient::ObjectMode) {
            coordinates.translate(bounds.x(),bounds.y());
            coordinates.scale(bounds.width(),bounds.height());
        }
        if (g->coordinateMode() == QGradient::StretchToDeviceMode) coordinates.scale(extent.width(),extent.height());
        const auto t = coordinates * fill.transform() * transform * QTransform::fromScale(scale,scale)
                       * QTransform::fromTranslate(-rect.x(),-rect.y());
        bool ok = false;
        const auto inverse = t.inverted(&ok);
        if (!ok) return false;
        QPointF center;
        double length = 1, angle = 0;
        if (g->type()==QGradient::LinearGradient) {
            const auto& linear = *static_cast<const QLinearGradient*>(g);
            const auto dir = linear.finalStop()-linear.start();
            const auto denom = std::max(.00001,QPointF::dotProduct(dir,dir));
            const auto t0 = inverse.map(QPointF()) - linear.start();
            path.paint = Path::Paint::Linear;
            path.x = {float((dir.x()*inverse.m11()+dir.y()*inverse.m12())/denom),
                      float((dir.x()*inverse.m21()+dir.y()*inverse.m22())/denom),
                      float(QPointF::dotProduct(t0,dir)/denom),0};
        } else if (g->type()==QGradient::RadialGradient) {
            const auto& radial = *static_cast<const QRadialGradient*>(g);
            if (radial.focalPoint()!=radial.center() || radial.focalRadius()!=0) return false;
            path.paint = Path::Paint::Radial;
            center = radial.center();
            length = std::max(.00001,radial.radius());
        } else if (g->type()==QGradient::ConicalGradient) {
            const auto& cone = *static_cast<const QConicalGradient*>(g);
            path.paint = Path::Paint::Conical;
            center = cone.center();
            angle = cone.angle()/360.;
        } else return false;
        if (path.paint!=Path::Paint::Linear) {
            path.x = {float(inverse.m11()/length),float(inverse.m21()/length),
                      float((inverse.dx()-center.x())/length),float(angle)};
            path.y = {float(inverse.m12()/length),float(inverse.m22()/length),
                      float((inverse.dy()-center.y())/length),0};
        }
        if (g->spread()==QGradient::RepeatSpread) path.spread = Path::Spread::Repeat;
        if (g->spread()==QGradient::ReflectSpread) path.spread = Path::Spread::Reflect;
        for (const auto& [position,c] : g->stops()) path.stops.push_back({ink(c,1.),float(position)});
        return true;
    }
    void fillVector(const QPainterPath& shape, const QBrush& brush) {
        if (shape.isEmpty() || clip.isEmpty() || brush.style()==Qt::NoBrush) return;
        const auto px = QTransform::fromScale(scale,scale);
        const auto pixels = (transform * px).map(shape);
        const auto rect = (pixels.boundingRect() & px.mapRect(clip)).toAlignedRect();
        if (rect.isEmpty()) return;
        const auto paint = brush.style()==Qt::SolidPattern ? brush.color() : QColor();
        const auto clipped = complex ? (transform*px).map(state->painter()->clipPath()) : QPainterPath();
        QByteArray key("vector");
        QDataStream data(&key,QIODevice::Append);
        data << rect.size() << pixels.translated(-rect.topLeft());
        if (complex) data << clipped.translated(-rect.topLeft());
        if (!paint.isValid()) data << brush << rect << transform << scale;
        Image tile;
        if (auto* cached = cache_.tiles.object(key)) {
            tile = *cached;
            ++out.cached;
        } else {
            tile = std::make_shared<Tile>();
            tile->extent = rect.size();
            tile->vector = std::make_unique<Path>();
            auto& vector = *tile->vector;
            if (!paint.isValid() && !gradient(vector,brush,rect,shape.boundingRect())) {
                raster(shape.boundingRect(),[&](QPainter& p){p.fillPath(shape,brush);});
                return;
            }
            vector.evenOdd = pixels.fillRule()==Qt::OddEvenFill;
            edges(vector.edges,pixels,rect.topLeft());
            if (vector.edges.empty()) return;
            if (complex) {
                vector.clipEvenOdd = clipped.fillRule()==Qt::OddEvenFill;
                edges(vector.clip,clipped,rect.topLeft());
                if (vector.clip.empty()) return;
            }
            remember(key,tile);
        }
        ++out.paths;
        paintTile(QRectF(QPointF(rect.topLeft())/scale,QSizeF(rect.size())/scale),tile,paint);
    }
    void vectorPath(const QPainterPath& path, bool fill = true) {
        if (fill) fillVector(path,state->brush());
        const auto pen = state->pen();
        if (pen.style()==Qt::NoPen) return;
        QPainterPathStroker stroker(pen);
        if (pen.isCosmetic() || pen.widthF()==0) {
            stroker.setWidth((pen.widthF()==0 ? 1. : pen.widthF())/scale);
            const auto saved = transform;
            const auto stroke = stroker.createStroke(transform.map(path));
            if (complex) {
                bool ok = false;
                const auto inverse = saved.inverted(&ok);
                if (ok) fillVector(inverse.map(stroke),pen.brush());
            } else {
                transform.reset();
                fillVector(stroke,pen.brush());
                transform = saved;
            }
        } else {
            fillVector(stroker.createStroke(path),pen.brush());
        }
    }
    template<class Source, class Paint>
    void drawPicture(const QRectF& r, const Source& source, const QRectF& src, Paint paint) {
        if (source.isNull() || r.isEmpty() || src.isEmpty() || clip.isEmpty()) return;
        const auto bounds = transform.mapRect(r);
        if (!clip.intersects(bounds)) return;
        if (complex || !transform.isAffine() || !transform.isInvertible() || source.depth()==1) {
            raster(r,paint);
            return;
        }
        // Preserve the original texels. Scaling, cropping, rotation, clipping
        // and compositing all happen in the image brush on the GPU.
        QByteArray key("image");
        QDataStream stream(&key,QIODevice::Append);
        stream << source.cacheKey() << source.size();
        Image tile;
        if (const auto* cached = cache_.tiles.object(key)) {
            tile = *cached;
            ++out.cached;
        } else {
            tile = std::make_shared<Tile>();
            if constexpr (std::is_same_v<Source,QPixmap>) tile->pixels = source.toImage();
            else tile->pixels = source;
            tile->pixels = tile->pixels.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
            if (tile->pixels.isNull()) { out.unsupported = true; return; }
            remember(key,tile);
        }
        Primitive p;
        p.bounds = box(bounds);
        p.style = {float(Brush::Image),0,0,float(state->opacity())};
        p.data = {float(src.x()/source.width()),float(src.y()/source.height()),
                  float(src.width()/source.width()),float(src.height()/source.height())};
        if (transform.type()>QTransform::TxScale || transform.m11()<0 || transform.m22()<0) {
            const auto inv = transform.inverted();
            const auto offset = inv.map(bounds.topLeft())-r.topLeft();
            p.style.z = 1.f;
            p.accent = {float(inv.m11()/r.width()),float(inv.m21()/r.width()),float(offset.x()/r.width()),0};
            p.border = {float(inv.m12()/r.height()),float(inv.m22()/r.height()),float(offset.y()/r.height()),0};
        }
        emitItem(p,tile);
    }
    // Count and isolate any Qt operation outside the Metal drawing vocabulary.
    template<class Paint>
    void raster(QRectF r, Paint paint, QByteArray key = {}, bool path = true) {
        if (clip.isEmpty()) return;
        ++out.raster;
        if (path) {
            const auto extra = 2 + state->pen().widthF() * 1.5;
            r.adjust(-extra,-extra,extra,extra);
        }
        const auto px = QTransform::fromScale(scale,scale);
        const auto rect = px.mapRect(transform.mapRect(r) & clip).toAlignedRect();
        if (rect.isEmpty()) return;
        if (rect.width()>16384 || rect.height()>16384 || qint64(rect.width())*rect.height()>16777216) {
            out.unsupported = true;
            return;
        }
        const auto t = transform * px * QTransform::fromTranslate(-rect.x(),-rect.y());
        if (!key.isEmpty()) {
            QDataStream stream(&key,QIODevice::Append);
            stream << rect.size() << t.map(r.topLeft()) << t.m11() << t.m22();
        }
        Image image;
        if (!key.isEmpty()) {
            if (const auto* entry = cache_.tiles.object(key)) {
                image = *entry;
                ++out.cached;
            }
        }
        if (!image) {
            image = std::make_shared<Tile>();
            auto& pixels = image->pixels;
            pixels = QImage(rect.size(),QImage::Format_RGBA8888_Premultiplied);
            if (pixels.isNull()) { out.unsupported = true; return; }
            pixels.fill(Qt::transparent);
            QPainter p(&pixels);
            p.setRenderHints(state->renderHints());
            p.setTransform(t);
            if (complex) p.setClipPath(state->painter()->clipPath());
            p.setBrushOrigin(state->brushOrigin());
            p.setPen(state->pen());
            p.setBrush(state->brush());
            p.setFont(state->font());
            paint(p);
            p.end();
            if (!key.isEmpty()) cache_.tiles.insert(key,new Image(image),int(pixels.sizeInBytes()/1024)+1);
        }
        Primitive primitive;
        primitive.style = {float(Brush::Image),0,0,float(state->opacity())};
        primitive.bounds = box(QRectF(QPointF(rect.topLeft())/scale, QSizeF(rect.size())/scale));
        emitItem(primitive,std::move(image));
    }
};
} // namespace

Device::Device(QWidget& owner, Cache& cache)
    : widget(owner), engine(std::make_unique<Recorder>(list,cache)) {}
Device::~Device() = default;
QPaintEngine* Device::paintEngine() const { return engine.get(); }
void Device::start() {
    recordedSize = widget.size();
    list.reset();
}
int Device::metric(PaintDeviceMetric m) const {
    const auto ratio = widget.devicePixelRatioF();
    switch (m) {
    case PdmWidth: return qRound(widget.width()*ratio);
    case PdmHeight: return qRound(widget.height()*ratio);
    case PdmWidthMM: return widget.widthMM();
    case PdmHeightMM: return widget.heightMM();
    case PdmDpiX: return widget.logicalDpiX();
    case PdmDpiY: return widget.logicalDpiY();
    case PdmPhysicalDpiX: return widget.physicalDpiX();
    case PdmPhysicalDpiY: return widget.physicalDpiY();
    case PdmDevicePixelRatio: return qRound(ratio);
    case PdmDevicePixelRatioScaled: return qRound(ratio*devicePixelRatioFScale());
    case PdmDevicePixelRatioF_EncodedA:
    case PdmDevicePixelRatioF_EncodedB: return encodeMetricF(m,ratio);
    case PdmNumColors: return 0;
    case PdmDepth: return 32;
    }
    return 0;
}
} // namespace shadcn::gpu::controls
