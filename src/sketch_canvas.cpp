// SPDX-License-Identifier: MIT
#include <shadcn/sketch_canvas.hpp>
#include <shadcn/widgets.hpp>
#include <shadcn/werk_icons.hpp>
#include "focus_ring.hpp"

#include <QBoxLayout>
#include <QButtonGroup>
#include <QJsonArray>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTouchEvent>
#include <algorithm>

namespace shadcn {
namespace {
constexpr int maxStrokes = 256;
constexpr int maxPoints = 4096;
constexpr int units = 1000;
struct Stroke {
    int pen, width;
    QList<QPoint> points;
};
QColor penColor(const QWidget& owner, int pen) {
    const auto& theme = detail::ringTheme(owner);
    if (pen == 0) return detail::ringColor(theme, Role::Foreground);
    return detail::ringColor(theme, pen == 1 ? Role::Chart1 : Role::Destructive);
}
} // namespace

class SketchCanvas::Surface final : public QWidget {
public:
    explicit Surface(SketchCanvas& owner) : QWidget(&owner), owner_(owner) {
        setObjectName("sketchSurface");
        setAccessibleName(tr("Freehand drawing surface"));
        setCursor(Qt::CrossCursor);
        setAttribute(Qt::WA_AcceptTouchEvents);
        setMinimumHeight(100);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    QList<Stroke> strokes, future;
    int pen = 0, thickness = 3, points = 0;
    bool drawing = false;
    void renderInk(QPainter& painter) const {
        painter.setRenderHint(QPainter::Antialiasing);
        auto scale = [this](QPoint p) {
            return QPointF(p.x()*double(width()-1)/units, p.y()*double(height()-1)/units);
        };
        for (const auto& stroke : strokes) {
            painter.setPen(QPen(penColor(*this,stroke.pen),stroke.width,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if (stroke.points.size()==1) {
                painter.drawPoint(scale(stroke.points.first()));
                continue;
            }
            QPainterPath path(scale(stroke.points.first()));
            for (qsizetype i=1; i<stroke.points.size(); ++i) {
                const auto a=scale(stroke.points[i-1]), b=scale(stroke.points[i]);
                path.quadTo(a,(a+b)/2);
            }
            path.lineTo(scale(stroke.points.last()));
            painter.drawPath(path);
        }
    }
protected:
    void paintEvent(QPaintEvent*) override {
        const auto& theme=detail::ringTheme(*this);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath frame;
        frame.addRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),theme.radius(),theme.radius());
        p.fillPath(frame,detail::ringColor(theme,Role::Background));
        p.setClipPath(frame);
        p.setPen(detail::ringColor(theme,Role::Border));
        for (int y=12;y<height();y+=16) for (int x=12;x<width();x+=16) p.drawPoint(x,y);
        renderInk(p);
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.setPen(detail::ringColor(theme,Role::Border));
        p.drawPath(frame);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button()!=Qt::LeftButton) return e->ignore();
        begin(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override { append(e->position()); }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton) { append(e->position()); end(); }
    }
    bool event(QEvent* e) override {
        if (e->type()==QEvent::TouchBegin || e->type()==QEvent::TouchUpdate || e->type()==QEvent::TouchEnd) {
            const auto* touch=static_cast<QTouchEvent*>(e);
            if (touch->pointCount()) {
                const auto pos=touch->points().constFirst().position();
                if (e->type()==QEvent::TouchBegin) begin(pos); else append(pos);
            }
            if (e->type()==QEvent::TouchEnd) end();
            e->accept(); return true;
        }
        if (e->type()==QEvent::TouchCancel || e->type()==QEvent::UngrabMouse || e->type()==QEvent::Hide) end();
        return QWidget::event(e);
    }
private:
    SketchCanvas& owner_;
    void begin(QPointF pos) {
        if (points>=maxPoints || strokes.size()>=maxStrokes) return;
        future.clear();
        strokes.append(Stroke{pen,thickness,{}});
        drawing=true;
        append(pos);
    }
    void append(QPointF pos) {
        if (!drawing || points>=maxPoints) return;
        const QPoint point(qRound(units*std::clamp(pos.x()/std::max(1,width()-1),0.,1.)),
                           qRound(units*std::clamp(pos.y()/std::max(1,height()-1),0.,1.)));
        auto& line=strokes.last().points;
        if (!line.isEmpty() && line.last()==point) return;
        line.append(point); ++points;
        update();
    }
    void end() {
        if (!drawing) return;
        drawing=false;
        owner_.refresh();
    }
};

SketchCanvas::SketchCanvas(QWidget* parent) : QWidget(parent),surface_(new Surface(*this)) {
    setAccessibleName(tr("Sketch"));
    setMinimumWidth(0);
    auto* box=new QVBoxLayout(this);
    box->setContentsMargins(0,0,0,0); box->setSpacing(6);
    auto* row=new QHBoxLayout;
    row->setContentsMargins(0,0,0,0); row->setSpacing(3);
    box->addLayout(row);
    box->addWidget(surface_,1);
    auto action=[this,row](const QString& id,const QString& label,const QString& glyph) {
        auto* b=new Button({},this);
        b->setObjectName(id); b->setAccessibleName(label); b->setToolTip(label);
        b->setIcon(werkIcon(glyph)); b->setVariant(Variant::Ghost); b->setButtonSize(ButtonSize::IconXs);
        row->addWidget(b);
        return b;
    };
    auto* pens=new QButtonGroup(this);
    const QStringList names{tr("Ink"),tr("Accent"),tr("Red")};
    for (int i=0;i<names.size();++i) {
        auto* b=action("sketchPen"+QString::number(i),names.at(i),"pencil");
        b->setCheckable(true); pens->addButton(b,i);
        b->setIcon(werkIcon("pencil",penColor(*this,i)));
        b->setChecked(i==0);
    }
    connect(pens,&QButtonGroup::idClicked,this,[this](int id){ surface_->pen=id; });
    auto* width=new Button(tr("3 px"),this);
    width->setButtonSize(ButtonSize::Xs); width->setVariant(Variant::Outline);
    width->setAccessibleName(tr("Change pen width"));
    connect(width,&Button::clicked,this,[this,width] {
        int& n=surface_->thickness; n=n==3 ? 6 : n==6 ? 1 : 3;
        width->setText(tr("%1 px").arg(n));
    });
    row->addWidget(width);
    row->addStretch();
    auto* back=action("undoSketch",tr("Undo stroke"),"chevron-left");
    auto* forward=action("redoSketch",tr("Redo stroke"),"chevron-right");
    auto* erase=action("clearSketch",tr("Clear drawing"),"trash");
    auto* capture=action("captureSketch",tr("Add sketch to chat"),"plus");
    capture->setButtonSize(ButtonSize::Xs);
    capture->setText(tr("Add to chat"));
    capture->setVariant(Variant::Outline);
    connect(back,&Button::clicked,this,&SketchCanvas::undo);
    connect(forward,&Button::clicked,this,&SketchCanvas::redo);
    connect(erase,&Button::clicked,this,&SketchCanvas::clear);
    connect(capture,&Button::clicked,this,&SketchCanvas::captureRequested);
    const auto sync=[this,back,forward,erase,capture] {
        back->setEnabled(!isEmpty()); forward->setEnabled(!surface_->future.isEmpty());
        erase->setEnabled(!isEmpty()); capture->setEnabled(!isEmpty());
    };
    connect(this,&SketchCanvas::drawingChanged,this,sync);
    sync();
}
int SketchCanvas::strokeCount() const { return int(surface_->strokes.size()); }
void SketchCanvas::refresh() {
    surface_->update();
    emit drawingChanged();
}
void SketchCanvas::undo() {
    if (surface_->drawing || isEmpty()) return;
    surface_->points-=int(surface_->strokes.last().points.size());
    surface_->future.append(surface_->strokes.takeLast()); refresh();
}
void SketchCanvas::redo() {
    if (surface_->drawing || surface_->future.isEmpty()) return;
    surface_->points+=int(surface_->future.last().points.size());
    surface_->strokes.append(surface_->future.takeLast()); refresh();
}
void SketchCanvas::clear() {
    if (surface_->drawing || isEmpty()) return;
    surface_->strokes.clear(); surface_->future.clear(); surface_->points=0; refresh();
}
QJsonObject SketchCanvas::toJson() const {
    QJsonArray lines;
    for (const auto& stroke : std::as_const(surface_->strokes)) {
        QJsonArray line;
        for (const auto& p : stroke.points) {line.append(p.x()); line.append(p.y());}
        lines.append(QJsonObject{{"pen",stroke.pen},{"width",stroke.width},{"xy",line}});
    }
    return {{"units",units},{"strokes",lines}};
}
bool SketchCanvas::setDrawing(const QJsonObject& drawing) {
    if (drawing["units"].toInt()!=units || !drawing["strokes"].isArray()) return false;
    const auto lines=drawing["strokes"].toArray();
    if (lines.size()>maxStrokes) return false;
    QList<Stroke> strokes;
    int points=0;
    for (const QJsonValue value : lines) {
        const auto coords=value["xy"].toArray();
        const auto ink=value["pen"].toInt(-1), width=value["width"].toInt();
        if (ink<0 || ink>2 || width<1 || width>12 || coords.isEmpty() || coords.size()%2 || coords.size()/2>maxPoints-points) return false;
        Stroke stroke{ink,width,{}};
        for (int i=0;i<coords.size();i+=2) {
            const auto x=coords.at(i).toInt(-1), y=coords.at(i+1).toInt(-1);
            if (x<0 || x>units || y<0 || y>units) return false;
            stroke.points.append(QPoint(x,y)); ++points;
        }
        strokes.append(stroke);
    }
    surface_->drawing=false; surface_->points=points;
    surface_->strokes=std::move(strokes); surface_->future.clear(); refresh();
    return true;
}
QImage SketchCanvas::image() const {
    QImage result(surface_->size(),QImage::Format_ARGB32_Premultiplied);
    result.fill(detail::ringColor(detail::ringTheme(*this),Role::Background));
    QPainter painter(&result); surface_->renderInk(painter);
    return result;
}
} // namespace shadcn
