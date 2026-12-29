// SPDX-License-Identifier: MIT
#include "ui.hpp"
#include <QApplication>
#include <QFocusEvent>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <algorithm>

namespace werkapp {
namespace {
// The existing Werk glyph set covers most actions. These additional shell symbols
// use the same 24-unit coordinate system and inherit the painter's foreground.
class Symbol final : public QIconEngine {
public:
    explicit Symbol(QString glyph) : name(std::move(glyph)) {}
    QIconEngine* clone() const override { return new Symbol(name); }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter p(&result);
        p.setPen(ink(Role::Foreground));
        paint(&p, result.rect(), mode, state);
        return result;
    }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override {
        QPainter& p = *painter;
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const qreal scale = std::min(rect.width(), rect.height()) / 24.;
        p.translate(rect.x() + (rect.width() - 24*scale)/2, rect.y() + (rect.height() - 24*scale)/2);
        p.scale(scale, scale);
        if (mode == QIcon::Disabled) p.setOpacity(.45);
        auto color = p.pen().style() == Qt::NoPen ? ink(Role::Foreground) : p.pen().color();
        p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        auto box = [&](int x, int y, int w, int h, int r = 2) { p.drawRoundedRect(x, y, w, h, r, r); };
        auto line = [&](int x1, int y1, int x2, int y2) { p.drawLine(x1,y1,x2,y2); };
        auto ring = [&](int x, int y, int r) { p.drawEllipse(QPoint(x, y), r, r); };
        if (name == "logo") {
            // Three joined stars of the n8n Werk mark.
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#ff91ac"));
            for (const qreal x : {4.8, 12., 19.2}) {
                p.save();
                p.translate(x, 12);
                QPainterPath star;
                star.moveTo(0, -4.8);
                star.cubicTo(.9, -4.8, .1, -.6, 3, -.6);
                star.lineTo(4.3, -.6);
                star.cubicTo(5.0, -.6, 5.0, .6, 4.3, .6);
                star.lineTo(3, .6);
                star.cubicTo(.1, .6, .9, 4.8, 0, 4.8);
                star.cubicTo(-.9, 4.8, -.1, .6, -3, .6);
                star.lineTo(-4.3, .6);
                star.cubicTo(-5.0, .6, -5.0, -.6, -4.3, -.6);
                star.lineTo(-3, -.6);
                star.cubicTo(-.1, -.6, -.9, -4.8, 0, -4.8);
                p.drawPath(star);
                p.restore();
            }
        } else if (name == "bot") {
            box(4,7,16,13,3); line(12,7,12,3); line(9,3,12,3);
            line(2,12,2,15); line(22,12,22,15); line(9,12,9,14); line(15,12,15,14);
        } else if (name == "settings") {
            ring(12,12,3); ring(12,12,8); p.translate(12,12);
            for (int i=0; i<8; ++i) { line(0,8,0,10); p.rotate(45); }
        } else if (name == "messages") {
            box(2,3,15,11); line(5,14,5,17); line(5,17,9,14);
            p.drawPolyline(QPolygon{{20,8},{22,9},{22,19},{19,19},{19,22},{15,19},{10,19},{9,18}});
        } else if (name == "clock") {
            ring(12,12,9); line(12,7,12,12); line(12,12,16,14);
        } else if (name == "branch") {
            ring(6,18,3); ring(18,6,3); line(6,3,6,15);
            QPainterPath path; path.moveTo(18,9); path.cubicTo(18,16,9,13,8,16); p.drawPath(path);
        } else if (name == "grid") {
            for (int x : {3,14}) for (int y : {3,14}) box(x,y,7,7,1);
        } else if (name == "board") {
            box(3,3,18,18); line(9,3,9,21); line(15,3,15,21);
        } else if (name == "mic") {
            box(9,2,6,12,3); p.drawArc(5,5,14,13,180*16,180*16); line(12,18,12,22);
        } else if (name == "notebook") {
            box(5,3,15,18); line(10,8,16,8); line(10,12,14,12);
            for (int y : {6,10,14,18}) line(3,y,6,y);
        } else if (name == "coffee") {
            box(3,8,14,12,4); line(3,8,17,8); p.drawArc(14,8,8,7,-90*16,180*16);
            for (int x : {6,10,14}) line(x,3,x,5);
        } else if (name == "package") {
            p.drawPolygon(QPolygon{{3,7},{12,2},{21,7},{21,17},{12,22},{3,17}});
            line(3,7,12,12); line(12,12,21,7); line(12,12,12,22); line(8,5,16,9);
        } else if (name == "cloud") {
            QPainterPath path; path.moveTo(7,19); path.cubicTo(-3,18,1,4,10,5);
            path.cubicTo(14,5,17,7,17,10); path.cubicTo(24,9,24,19,17,19); path.closeSubpath(); p.drawPath(path);
        } else if (name == "monitor") {
            box(2,4,20,13); line(12,17,12,21); line(8,21,16,21);
        } else if (name == "calendar") {
            box(3,5,18,16); line(3,10,21,10); line(8,3,8,7); line(16,3,16,7);
        } else if (name == "plug") {
            line(9,3,9,8); line(15,3,15,8); line(5,8,19,8);
            p.drawArc(6,5,12,12,180*16,180*16); line(12,17,12,21);
        } else if (name == "external") {
            p.drawPolyline(QPolygon{{12,4},{4,4},{4,20},{20,20},{20,13}});
            line(11,13,21,3); line(14,3,21,3); line(21,3,21,10);
        }
        p.restore();
    }
private:
    QString name;
};

class ListItem final : public NavigationButton {
public:
    explicit ListItem(QString detail) : suffix(std::move(detail)) {
        setFixedHeight(32);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        type(this, 13);
    }
    QSize sizeHint() const override { return {160, 32}; }
    QSize minimumSizeHint() const override { return {24, 32}; }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(.5);
        const auto& theme = qobject_cast<Style*>(QApplication::style())->theme();
        const auto& style = theme.surfaces();
        const bool selected = isChecked();
        const auto fill = ink(selected ? Role::SidebarAccent : Role::Accent);
        const auto foreground = ink(selected ? Role::SidebarAccentForeground : Role::Foreground);
        auto muted = ink(Role::MutedForeground);
        if (selected) { muted = foreground; muted.setAlphaF(.72f); }
        if (selected || underMouse() || focusVisible() || isDown()) {
            const double stroke = selected && style.outlined ? std::min(1.5, style.borderWidth) : 0.;
            const double radius = style.smallRadius >= 0 ? style.smallRadius : std::min(7., theme.radius());
            const auto& shadow = style.xs;
            const bool raised = selected && shadow.specified && !isDown();
            const QPointF offset(raised ? std::min(2., shadow.x) : 0., raised ? std::min(2., shadow.y) : 0.);
            const auto face = QRectF(rect()).adjusted(1, 1, -1-offset.x(), -1-offset.y());
            p.setPen(Qt::NoPen);
            if (!offset.isNull()) {
                const auto c = shadow.color;
                p.setBrush(QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a)));
                p.drawRoundedRect(face.translated(offset), radius, radius);
            }
            if (stroke > 0) p.setPen(QPen(ink(Role::SidebarBorder), stroke, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            p.setBrush(focusVisible() ? (fill.lightness() < 128 ? fill.lighter(145) : fill.darker(110)) : fill);
            const double d = stroke / 2;
            p.drawRoundedRect(face.adjusted(d,d,-d,-d), radius, radius);
            p.translate(-offset.x()/2, -offset.y()/2);
        }
        int x = 10, end = width() - 10;
        p.setPen(muted);
        if (!icon().isNull() || property("reserveIcon").toBool()) {
            icon().paint(&p, x, (height()-14)/2, 14, 14);
            x += 22;
        }
        if (!suffix.isEmpty() && end-x > 64) {
            auto small = font(); small.setPixelSize(12); small.setWeight(QFont::Normal); p.setFont(small);
            const int w = std::min(p.fontMetrics().horizontalAdvance(suffix)+1, (end-x)/2);
            p.drawText(QRect(end-w,0,w,height()), Qt::AlignVCenter | Qt::AlignRight,
                       p.fontMetrics().elidedText(suffix, Qt::ElideRight, w));
            end -= w + 6;
        }
        auto main = font();
        if (isChecked()) main.setWeight(QFont::Medium);
        p.setPen(foreground); p.setFont(main);
        p.drawText(QRect(x,0,end-x,height()), Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(text(), Qt::ElideRight, end-x));
    }
private:
    QString suffix;
};

// The viewport must have the same width before and after the first layout,
// and on both sides of the scroll threshold. Don't draw an inert scroll thumb.
class PageScrollBar final : public QScrollBar {
protected:
    void paintEvent(QPaintEvent* event) override {
        if (maximum() > minimum()) QScrollBar::paintEvent(event);
    }
};

// Keep the same margins as Werk's page gutter except on phones/split panes.
class PageBody final : public QWidget {
public:
    QVBoxLayout* body = column(this, 20, 24);
    int heightForWidth(int width) const override {
        // The scroll area measures before resizeEvent applies the new gutter.
        const int delta = 2 * (gutter(width) - body->contentsMargins().left());
        const int height = QWidget::heightForWidth(width - delta);
        return height < 0 ? height : height + delta;
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        const int inset = gutter(width());
        body->setContentsMargins(inset, inset, inset, inset);
        // A resize has already laid out the children using the previous gutter.
        // Apply the new one before the backing store can paint that geometry.
        body->activate();
        QWidget::resizeEvent(event);
    }
private:
    static int gutter(int width) { return width < 520 ? 12 : 24; }
};
} // namespace

bool NavigationButton::event(QEvent* event) {
    if (event->type() == QEvent::FocusIn) {
        const auto reason = static_cast<QFocusEvent*>(event)->reason();
        keyboard_ = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason ||
                    reason == Qt::ShortcutFocusReason;
    } else if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TouchBegin) {
        keyboard_ = false;
        update();
    }
    return QAbstractButton::event(event);
}

QColor ink(Role role) {
    const auto* style = qobject_cast<const Style*>(QApplication::style());
    const auto c = (style ? style->theme() : Theme::neutral()).color(role);
    return QColor::fromRgbF(float(c.r),float(c.g),float(c.b),float(c.a));
}
QIcon icon(const QString& name) {
    if (name.isEmpty()) return {};
    static const QStringList extra{"logo","bot","settings","messages","clock","branch","grid",
        "board","mic","notebook","coffee","package","cloud","monitor","calendar","plug","external"};
    if (extra.contains(name)) return QIcon(new Symbol(name));
    return werkIcon(name);
}
void type(QWidget* w, int pixels, QFont::Weight weight) {
    auto f = w->font(); f.setPixelSize(pixels); f.setWeight(weight); w->setFont(f);
}
QVBoxLayout* column(QWidget* host, int spacing, int margin) {
    auto* layout = new QVBoxLayout(host);
    layout->setSpacing(spacing); layout->setContentsMargins(margin,margin,margin,margin);
    return layout;
}
QHBoxLayout* row(QWidget* host, int spacing, int margin) {
    auto* layout = new QHBoxLayout(host);
    layout->setSpacing(spacing); layout->setContentsMargins(margin,margin,margin,margin);
    return layout;
}
QLabel* text(const QString& value, int pixels, bool muted, QFont::Weight weight, bool wrap) {
    auto* label = new QLabel;
    label->setTextFormat(Qt::PlainText); label->setText(value);
    label->setWordWrap(wrap);
    if (muted) label->setForegroundRole(QPalette::PlaceholderText);
    type(label, pixels, weight);
    return label;
}
Button* button(const QString& label, Action clicked, Variant variant, const QString& glyph) {
    auto* b = new Button(label);
    b->setVariant(variant); b->setButtonSize(ButtonSize::Sm);
    b->setCursor(Qt::PointingHandCursor);
    if (!glyph.isEmpty()) b->setIcon(icon(glyph));
    if (clicked) QObject::connect(b, &Button::clicked, b, std::move(clicked));
    return b;
}
PanelAction* action(const QString& label, const QString& glyph, Action clicked) {
    auto* b = new PanelAction(label, icon(glyph));
    if (clicked) QObject::connect(b, &PanelAction::clicked, b, std::move(clicked));
    return b;
}
SettingsSelect* choice(const QStringList& items, const QString& current, std::function<void(const QString&)> changed) {
    auto* c = new SettingsSelect;
    QList<SettingsSelect::Option> options;
    for (const auto& s : items) options.append({s,s});
    c->setOptions(options); c->setValue(current.isEmpty() ? items.value(0) : current);
    c->setButtonSize(ButtonSize::Sm);
    if (changed) QObject::connect(c, &SettingsSelect::valueChanged, c, std::move(changed));
    return c;
}
Switch* toggle(bool checked, std::function<void(bool)> changed) {
    auto* s = new Switch;
    s->setChecked(checked);
    if (changed) QObject::connect(s, &Switch::toggled, s, std::move(changed));
    return s;
}
QAbstractButton* item(const QString& label, const QString& glyph, Action clicked, const QString& detail, bool selected) {
    auto* b = new ListItem(detail);
    b->setText(label); b->setAccessibleName(label); b->setAccessibleDescription(detail);
    b->setToolTip(label.toHtmlEscaped()); b->setIcon(icon(glyph));
    b->setCheckable(selected); b->setChecked(selected);
    if (clicked) QObject::connect(b, &QAbstractButton::clicked, b, std::move(clicked));
    return b;
}
QFrame* divider() { return new Separator(Qt::Horizontal); }
ScrollArea* scroll(QWidget* content, bool stableGutter) {
    auto* area = new ScrollArea;
    if (stableGutter) {
        area->setVerticalScrollBar(new PageScrollBar);
        area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    }
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(content);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    content->setAutoFillBackground(false);
    area->viewport()->setAutoFillBackground(false);
    area->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    return area;
}
Page page(const QString& title, const QString& description, int maxWidth) {
    auto* content = new PageBody;
    content->setMaximumWidth(maxWidth);
    auto* header = new PageHeader;
    header->setTitle(title); header->setDescription(description);
    header->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    content->body->addWidget(header,0,Qt::AlignTop);
    if (title.isEmpty() && description.isEmpty()) header->hide();
    // Let the viewport measure height-for-width directly on the capped page,
    // including wrapped descriptions and controls that stack on narrow rows.
    auto* root = scroll(content,true);
    root->setObjectName("pageViewport");
    root->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    return {root, content->body, header};
}
void settingsHeader(PageHeader* header) {
    type(header->findChild<QLabel*>("werkPageTitle"), 14, QFont::Medium);
    type(header->findChild<QLabel*>("werkPageDescription"), 13);
    type(&header->backButton(), 14); // Sm renders this at 13 px.
}
Page settingsLayout(const QString& title, const QString& description) {
    auto p = page(title,description);
    settingsHeader(p.header);
    p.body->setSpacing(0);
    p.body->addSpacing(20);
    return p;
}

void reveal(QWidget* widget, bool visible) {
    // A second click reverses from the current extent, not the previous endpoint.
    auto* previous = widget->findChild<QPropertyAnimation*>("werkReveal", Qt::FindDirectChildrenOnly);
    const int maximum = previous ? previous->property("fullHeight").toInt() : widget->maximumHeight();
    if (previous) {
        if (previous->property("opening").toBool() == visible) return;
        previous->stop();
        delete previous;
    } else if (visible == !widget->isHidden()) return;
    const auto* style = qobject_cast<Style*>(QApplication::style());
    auto* parent = widget->parentWidget();
    if (!parent || !parent->isVisible() || !style || style->motion() == MotionPolicy::Reduced) {
        widget->setMaximumHeight(maximum);
        widget->setVisible(visible);
        return;
    }
    const int from = widget->isHidden() ? 0 : widget->height();
    widget->setMaximumHeight(maximum);
    const int width = parent->layout() ? parent->layout()->contentsRect().width() : parent->width();
    const auto hint = widget->hasHeightForWidth() ? widget->heightForWidth(width) : widget->sizeHint().height();
    widget->setMaximumHeight(from);
    widget->show();
    auto* animation = new QPropertyAnimation(widget,"maximumHeight",widget);
    animation->setObjectName("werkReveal");
    animation->setProperty("fullHeight",maximum);
    animation->setProperty("opening",visible);
    animation->setStartValue(from);
    animation->setEndValue(visible ? std::clamp(hint,0,maximum) : 0);
    animation->setDuration(170);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(animation,&QPropertyAnimation::finished,widget,[=] {
        animation->setObjectName({});
        widget->setVisible(visible);
        widget->setMaximumHeight(maximum);
    });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

Dialog* dialog(QWidget* owner, const QString& title, const QString& description, int width) {
    auto* d = new Dialog(owner);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setContentWidth(width); d->setTitle(title); d->setDescription(description);
    return d;
}
void popMenu(QWidget* anchor, const QList<QPair<QString, Action>>& items) {
    auto* menu = new DropdownMenu(anchor);
    for (const auto& [name, action] : items) {
        if (name.isEmpty()) menu->addSeparatorLine();
        else menu->addItem(name, action);
    }
    QObject::connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->popup(anchor->mapToGlobal(QPoint(0,anchor->height())));
}
} // namespace werkapp
