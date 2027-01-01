// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui @ 98a1fe67b439324ddc857f47fbdce056600a4329.
#include <shadcn/widgets.hpp>
#include "accessibility.hpp"
#include "animation_repaint.hpp"
#include "button_surface.hpp"
#include "focus_ring.hpp"
#include "joined.hpp"
#include "surface_paint.hpp"
#include "kept_colour.hpp"

#include <QAccessible>
#include <QApplication>
#include <QColor>
#include <QVariant>
#include <QFocusEvent>
#include <QDynamicPropertyChangeEvent>
#include <QEasingCurve>
#include <QFocusFrame>
#include <QFontMetrics>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleFactory>
#include <QStyleOption>
#include <QToolButton>
#include <QToolTip>
#include <QAction>
#include <QThread>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

static void initialiseFonts() { Q_INIT_RESOURCE(fonts); }

namespace shadcn {
namespace {
const Theme& themeFor(const QWidget& widget) {
    if (const auto* current = Style::resolve(widget)) return current->theme();
    if (const auto* current = qobject_cast<const Style*>(QApplication::style())) return current->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}
bool reduced(const QWidget& widget) {
    if (const auto* current = Style::resolve(widget))
        return current->motion() == MotionPolicy::Reduced;
    if (const auto* current = qobject_cast<const Style*>(QApplication::style()))
        return current->motion() == MotionPolicy::Reduced;
    return false;
}
QColor color(const Theme& theme, Role role) {
    const auto c = theme.color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                           static_cast<float>(c.b), static_cast<float>(c.a));
}
QColor alpha(QColor c, double factor) {
    c.setAlphaF(static_cast<float>(std::clamp(static_cast<double>(c.alphaF()) * factor, 0.0, 1.0)));
    return c;
}
QColor blend(const QColor& a, const QColor& b, double t) {
    // Premultiplied-alpha interpolation prevents a dark fringe when fading transparency.
    const auto opacity = a.alphaF() * (1 - t) + b.alphaF() * t;
    if (opacity <= 0) return QColor(Qt::transparent);
    const auto channel = [=](double av, double bv) {
        return static_cast<float>((av * a.alphaF() * (1 - t) + bv * b.alphaF() * t) / opacity);
    };
    return QColor::fromRgbF(channel(a.redF(), b.redF()), channel(a.greenF(), b.greenF()),
                           channel(a.blueF(), b.blueF()), static_cast<float>(opacity));
}
double radiusFor(const QWidget& widget) {
    const auto fixed = widget.property("shadcnRadius");
    return fixed.isValid() ? fixed.toDouble() : themeFor(widget).radius();
}
bool focusVisible(const QWidget& widget) {
    return widget.hasFocus() && widget.property("shadcnFocusVisible").toBool();
}
void rounded(QPainter& painter, const QRectF& rect, double radius,
             const QColor& fill, const QColor& border = QColor(Qt::transparent)) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    if (border.alpha() == 0) painter.setPen(Qt::NoPen);
    else painter.setPen(QPen(border, 1));
    const auto bounded = std::min(radius, std::min(rect.width(), rect.height()) / 2);
    painter.drawRoundedRect(rect, bounded, bounded);
}
struct Appearance { QColor fill; QColor text; QColor border; };
Appearance appearance(const Theme& theme, Variant variant, double hover, bool badge = false) {
    const auto c = [&](Role role) { return color(theme, role); };
    const auto dark = theme.mode() == ColorMode::Dark;
    const QColor clear(Qt::transparent);
    switch (variant) {
    case Variant::Default:
        return {alpha(c(Role::Primary), 1 - .2 * hover), c(Role::PrimaryForeground), clear};
    case Variant::Destructive:
        return {alpha(c(Role::Destructive), (dark ? .2 : .1) + .1 * hover), c(Role::Destructive), clear};
    case Variant::Secondary:
        return {badge ? alpha(c(Role::Secondary), 1 - .2 * hover)
                      : blend(c(Role::Secondary), c(Role::Foreground), .05 * hover), c(Role::SecondaryForeground), clear};
    case Variant::Outline:
        if (badge) return {clear, c(Role::Foreground), c(Role::Border)};
        return {dark ? alpha(c(Role::Input), .3 + .2 * hover)
                     : blend(c(Role::Background), c(Role::Accent), hover),
                c(Role::Foreground), c(dark ? Role::Input : Role::Border)};
    case Variant::Ghost:
        return {alpha(c(Role::Accent), hover * (dark ? .5 : 1)), c(Role::Foreground), clear};
    case Variant::Link:
        return {clear, c(Role::Primary), clear};
    }
    return {c(Role::Primary), c(Role::PrimaryForeground), clear};
}
// FocusRing now lives in src/focus_ring.hpp so every translation unit that suppresses
// Qt's own focus painting can share one implementation.
using detail::FocusRing;

void animate(QVariantAnimation& animation, QWidget& widget, double current, double target) {
    animation.stop();
    animation.setStartValue(current);
    animation.setEndValue(target);
    animation.setDuration(reduced(widget) || !widget.isVisible() ? 0 : 150);
    animation.start();
}
void setTiming(QVariantAnimation& animation) {
    QEasingCurve curve;
    curve.setCustomType(&transition_easing);
    animation.setEasingCurve(curve);
}
QFont buttonFont(const QWidget& widget, ButtonSize size) {
    auto font = widget.font();
    font.setWeight(QFont::Medium);
    if (widget.property("shadcnUseWidgetFont").toBool()) return font;
    const auto metrics = button_metrics(size);
    if (metrics.fontSize != 14) {
        if (font.pixelSize() > 0) font.setPixelSize(std::max(1, qRound(font.pixelSize() * metrics.fontSize / 14)));
        else font.setPointSizeF(std::max(1.0, font.pointSizeF() * metrics.fontSize / 14));
    }
    return font;
}
void setInvalidProperty(QWidget& widget, bool invalid) {
    widget.setProperty("shadcnInvalid", invalid);
    widget.update();
    // The external focus ring is a sibling after QFocusFrame reparents it.
    if (auto* parent = widget.parentWidget()) parent->update();
}
} // namespace

Style::Style(Theme theme, MotionPolicy motion)
    : QProxyStyle(QStyleFactory::create("Fusion")), theme_(std::move(theme)), motion_(motion) {}
int Style::pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const {
    if (metric == PM_FocusFrameHMargin || metric == PM_FocusFrameVMargin) return 3;
    // QLineEdit lays out its action buttons separately from textMargins().
    // Keep search and clear inside the face, including in RTL.
    if (metric == PM_LineEditIconMargin && widget && qobject_cast<const Input*>(widget) &&
        theme_.surfaces().outlined && !widget->property("shadcnEmbedded").toBool()) {
        const auto& style = theme_.surfaces();
        const auto margins = detail::fieldSurface(style).margins;
        return std::max(QProxyStyle::pixelMetric(metric, option, widget),
                        qCeil(style.borderWidth) + std::max(margins.left(), margins.right()) + 3);
    }
    return QProxyStyle::pixelMetric(metric, option, widget);
}
QRect Style::subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const {
    auto area = QProxyStyle::subElementRect(element, option, widget);
    // Let QLineEdit use the same area for text, selection, cursor and IME.
    if (element == SE_LineEditContents && widget && qobject_cast<const Input*>(widget) &&
        !widget->property("shadcnEmbedded").toBool() && !detail::joinedEdges(*widget))
        area = area.marginsRemoved(detail::fieldSurface(theme_.surfaces()).margins);
    return area;
}
int Style::styleHint(StyleHint hint, const QStyleOption* option,
                     const QWidget* widget, QStyleHintReturn* data) const {
    if (hint == SH_FocusFrame_AboveWidget) return 1;
    if (hint == SH_FocusFrame_Mask) return 0;
    return QProxyStyle::styleHint(hint, option, widget, data);
}
void Style::drawPrimitive(PrimitiveElement element, const QStyleOption* option,
                          QPainter* painter, const QWidget* widget) const {
    if (element == PE_FrameFocusRect && detail::quietFocus()) return;
    // Input paints its own shaped surface. Fusion otherwise fills a square
    // panel using the application Base colour, even for a frameless edit.
    if (element == PE_PanelLineEdit && qobject_cast<const Input*>(widget)) return;
    if (element == PE_PanelTipLabel && option && painter) {
        painter->save();
        rounded(*painter, option->rect, 6, color(theme_, Role::Foreground));
        painter->restore();
        return;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}
void Style::polish(QPalette& palette) {
    QProxyStyle::polish(palette);
    // Qt rebuilds class palettes when native stylesheet wrappers are polished.
    // Keep tooltip colours in the style, not only in install's one-time palette.
    palette.setColor(QPalette::ToolTipBase, color(theme_, Role::Foreground));
    palette.setColor(QPalette::ToolTipText, color(theme_, Role::Background));
}
void Style::polish(QWidget* widget) {
    QProxyStyle::polish(widget);
#ifdef Q_OS_MACOS
    if (widget && detail::quietFocus()) widget->setAttribute(Qt::WA_MacShowFocusRect, false);
#endif
    if (widget && widget->windowType() == Qt::ToolTip) widget->installEventFilter(this);
}
void Style::unpolish(QWidget* widget) {
    if (widget) widget->removeEventFilter(this);
    QProxyStyle::unpolish(widget);
}
bool Style::eventFilter(QObject* object, QEvent* event) {
    // While the theme is being replaced, the old style can still be watching a tooltip. The
    // two would keep overwriting each other's colours without end, so only the current one acts.
    const auto* current = qobject_cast<const Style*>(QApplication::style());
    if (current && current != this) return QProxyStyle::eventFilter(object, event);
    if (event->type() == QEvent::Show || event->type() == QEvent::PaletteChange) {
        if (auto* widget = qobject_cast<QWidget*>(object); widget && widget->windowType() == Qt::ToolTip) {
            auto palette = widget->palette();
            const auto background = color(theme_, Role::Foreground);
            const auto foreground = color(theme_, Role::Background);
            if (palette.color(QPalette::ToolTipBase) != background ||
                palette.color(QPalette::ToolTipText) != foreground) {
                palette.setColor(QPalette::ToolTipBase, background);
                palette.setColor(QPalette::ToolTipText, foreground);
                widget->setPalette(palette);
            }
        }
    }
    return QProxyStyle::eventFilter(object, event);
}
const Style* Style::resolve(const QWidget& widget) {
    for (auto* w = &widget; w; w = w->parentWidget()) {
        if (w->testAttribute(Qt::WA_SetStyle)) {
            if (const auto* style = qobject_cast<const Style*>(w->style())) return style;
        }
    }
    return qobject_cast<const Style*>(QApplication::style());
}

static QPalette themedPalette(QPalette palette, const Theme& theme) {
    constexpr std::array groups{QPalette::Active, QPalette::Inactive, QPalette::Disabled};
    for (const auto group : groups) {
        palette.setColor(group, QPalette::Window, color(theme, Role::Background));
        palette.setColor(group, QPalette::WindowText, color(theme, Role::Foreground));
        palette.setColor(group, QPalette::Base, color(theme, Role::Background));
        palette.setColor(group, QPalette::AlternateBase, color(theme, Role::Muted));
        palette.setColor(group, QPalette::Text, color(theme, Role::Foreground));
        palette.setColor(group, QPalette::Button, color(theme, Role::Secondary));
        palette.setColor(group, QPalette::ButtonText, color(theme, Role::SecondaryForeground));
        palette.setColor(group, QPalette::Highlight, color(theme, Role::Primary));
        palette.setColor(group, QPalette::HighlightedText, color(theme, Role::PrimaryForeground));
        palette.setColor(group, QPalette::PlaceholderText, color(theme, Role::MutedForeground));
        palette.setColor(group, QPalette::ToolTipBase, color(theme, Role::Foreground));
        palette.setColor(group, QPalette::ToolTipText, color(theme, Role::Background));
    }
    return palette;
}

void install(QWidget& root, Theme theme, MotionPolicy motion, int fontPixels) {
    if (QThread::currentThread() != root.thread())
        throw std::logic_error("shadcn::install must run on the GUI thread");
    detail::registerAccessibility();
    auto* previous = root.findChild<Style*>("shadcnScopedStyle", Qt::FindDirectChildrenOnly);
    auto* style = new Style(theme, motion);
    style->setObjectName("shadcnScopedStyle");
    style->setParent(&root);
    root.setStyle(style);
    if (previous) { previous->setObjectName({}); previous->deleteLater(); }
    root.setPalette(themedPalette(root.palette(), theme));
    if (fontPixels > 0) {
        auto font = root.font();
        font.setPixelSize(fontPixels);
        root.setFont(font);
    }
    // QWidget::setStyle itself does not notify existing descendant controls.
    QList<QPointer<QWidget>> children;
    for (auto* child : root.findChildren<QWidget*>()) children.append(child);
    for (const auto& child : children) {
        if (!child || Style::resolve(*child) != style) continue;
        QEvent changed(QEvent::StyleChange);
        QCoreApplication::sendEvent(child, &changed);
    }
}

void install(QApplication& app, Theme theme, MotionPolicy motion, int fontPixels) {
    if (QThread::currentThread() != app.thread())
        throw std::logic_error("shadcn::install must run on the GUI thread");
    detail::registerAccessibility();
    const auto palette = themedPalette(app.palette(), theme);
    app.setStyle(new Style(std::move(theme), motion));
    app.setPalette(palette);
    QToolTip::setPalette(palette);
    if (fontPixels > 0) {
        static const int fontId = [] {
            initialiseFonts();
            return QFontDatabase::addApplicationFont(QStringLiteral(":/shadcn/Geist.ttf"));
        }();
        auto font = app.font();
        if (fontId >= 0) {
            const auto families = QFontDatabase::applicationFontFamilies(fontId);
            if (!families.isEmpty()) font.setFamily(families.first());
        }
        font.setPixelSize(fontPixels);
        app.setFont(font);
        font.setPixelSize(std::max(1, qRound(fontPixels * 12.0 / 14.0)));
        QToolTip::setFont(font);
    }
}

Button::Button(const QString& text, QWidget* parent)
    : QPushButton(parent), hover_(new QVariantAnimation(this)) {
    // The text comes after this is a Button, so that Qt does not take it for a plain one.
    detail::registerAccessibility();
    setText(text);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    setAutoDefault(false);
    setTiming(*hover_);
    connect(hover_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        hoverAmount_ = value.toDouble();
        update();
    });
    new FocusRing(*this);
}
void Button::setVariant(Variant variant) {
    if (variant_ == variant) return;
    variant_ = variant;
    setProperty("shadcnDestructive", variant == Variant::Destructive);
    update();
}
void Button::setButtonSize(ButtonSize size) {
    if (size_ == size) return;
    size_ = size;
    labelWidth_ = -1;
    updateGeometry();
    update();
}
void Button::setIconSize(const QSize& size) {
    if (size == iconOverride_) return;
    iconOverride_ = size;
    QPushButton::setIconSize(size);
    updateGeometry();
    update();
}
void Button::setTrailingIcon(bool trailing) {
    if (trailingIcon_ == trailing) return;
    trailingIcon_ = trailing;
    update();
}
void Button::setInvalid(bool invalid) {
    if (invalid_ == invalid) return;
    invalid_ = invalid;
    setInvalidProperty(*this, invalid);
}
void Button::clearRipples() {
    const auto cancelled = std::exchange(ripples_, {});
    for (const auto& ripple : cancelled) {
        ripple.animation->stop();
        ripple.animation->deleteLater();
    }
    update();
}
void Button::setRippleEnabled(bool enabled) {
    rippleEnabled_ = enabled;
    if (!enabled) clearRipples();
}
void Button::mousePressEvent(QMouseEvent* event) {
    // Adapted from starc007/ui-components, components/motion/button/base.tsx.
    // Copyright (c) 2026 Saurabh Chauhan. See LICENSES/ui-components-MIT.txt.
    if (rippleEnabled_ && isEnabled() && !reduced(*this) && event->button() == Qt::LeftButton) {
        auto* animation = new QVariantAnimation(this);
        animation->setObjectName("shadcnRipple");
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setDuration(1600);
        QEasingCurve easing(QEasingCurve::BezierSpline);
        easing.addCubicBezierSegment(QPointF(.16, 1), QPointF(.3, 1), QPointF(1, 1));
        animation->setEasingCurve(easing);
        ripples_.push_back({event->position(), std::max(width(), height()) * 2.0, animation});
        connect(animation, &QVariantAnimation::valueChanged, this, [this] { update(); });
        connect(animation, &QVariantAnimation::finished, this, [this, animation] {
            std::erase_if(ripples_, [animation](const auto& ripple) { return ripple.animation == animation; });
            animation->deleteLater();
            update();
        });
        animation->start();
    }
    QPushButton::mousePressEvent(event);
}
QSize Button::sizeHint() const {
    const auto space = detail::shadowSpace(detail::buttonShadow(*this, themeFor(*this).surfaces()));
    const auto m = button_metrics(size_);
    const QFontMetrics fm(buttonFont(*this, size_));
    const auto height = std::max(static_cast<int>(m.height), fm.height() + 4);
    if (m.iconOnly) return QSize(height, height) + space;
    const auto hasIcon = !icon().isNull();
    const auto padding = hasIcon ? m.iconPadding + m.padding : m.padding * 2;
    // An icon size returns above, so the cached measurement is this label.
    const auto textWidth = labelWidth();
    const int iconWidth = iconOverride_.isEmpty() ? static_cast<int>(m.iconSize) : iconOverride_.width();
    const auto content = textWidth + (hasIcon ? iconWidth + (text().isEmpty() ? 0 : static_cast<int>(m.gap)) : 0);
    return QSize(content + static_cast<int>(padding) + 2, height) + space;
}
QSize Button::minimumSizeHint() const { return sizeHint(); }
void Button::updateHover() {
    animate(*hover_, *this, hoverAmount_, isEnabled() && underMouse() ? 1 : 0);
}
int Button::labelWidth() const {
    // Shaping a string is the most expensive step in painting a button, and the label only
    // changes when its text, font or size does. Measure once and reuse the result.
    const auto font = buttonFont(*this, size_);
    if (labelWidth_ >= 0 && labelText_ == text() && labelFont_ == font && labelSize_ == size_)
        return labelWidth_;
    const auto visible = button_metrics(size_).iconOnly && !icon().isNull() ? QString{} : text();
    labelWidth_ = QFontMetrics(font).size(Qt::TextShowMnemonic, visible).width();
    labelText_ = text();
    labelFont_ = font;
    labelSize_ = size_;
    return labelWidth_;
}
void Button::changeEvent(QEvent* event) {
    // A font or palette change alters both the label measurement and the resolved radius.
    labelWidth_ = -1;
    QPushButton::changeEvent(event);
}
bool Button::event(QEvent* event) {
    const auto result = QPushButton::event(event);
    if (event->type() == QEvent::Hide ||
        (event->type() == QEvent::EnabledChange && !isEnabled()) ||
        (event->type() == QEvent::StyleChange && reduced(*this))) clearRipples();
    switch (event->type()) {
    case QEvent::Enter: case QEvent::Leave: case QEvent::EnabledChange:
    case QEvent::StyleChange: case QEvent::Hide: updateHover(); break;
    default: break;
    }
    return result;
}
void Button::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!event->isAutoRepeat()) click();
        event->accept();
        return;
    }
    QPushButton::keyPressEvent(event);
}
QRect Button::buttonFace() const {
    return detail::buttonSurface(*this, themeFor(*this).surfaces(), isDown() && !menu(),
                                 hasFocus() && property("shadcnKeyboardFocus").toBool()).face;
}
void Button::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    // The stock active state moves the surface down a pixel. Translating the painter would
    // push it past this widget's own edge, and Qt clips a widget to its own rect, so the
    // bottom pixel of the shape was cut off on every press. The surface and its contents are
    // moved down inside the widget instead, which reads the same and stays inside.
    const auto& theme = themeFor(*this);
    const auto& surfaces = theme.surfaces();
    const bool outlined = surfaces.outlined && variant_ != Variant::Ghost && variant_ != Variant::Link;
    const bool pressed = isDown() && !menu();
    const bool keyboard = hasFocus() && property("shadcnKeyboardFocus").toBool();
    const auto [face, shadow] = detail::buttonSurface(*this, surfaces, pressed, keyboard);
    const auto press = pressed && !shadow.specified ? 1 : 0;
    auto look = appearance(theme, variant_, hoverAmount_);
    if (outlined) {
        look.border = color(theme, Role::Border);
        if (variant_ == Variant::Outline) look.fill = blend(color(theme, Role::Background), color(theme, Role::Accent), hoverAmount_);
    }
    if (invalid_) look.border = color(theme, Role::Destructive);
    else if (focusVisible(*this)) look.border = variant_ == Variant::Destructive
        ? alpha(color(theme, Role::Destructive), .4) : color(theme, Role::Ring);
    if (!isEnabled()) painter.setOpacity(.5);
    const auto radius = size_ == ButtonSize::Xs || size_ == ButtonSize::Sm ||
                        size_ == ButtonSize::IconXs || size_ == ButtonSize::IconSm
        ? theme.smallRadius() : radiusFor(*this);
    if (shadow.specified) {
        const bool focusStroke = keyboard && surfaces.focusWidth > 0 && !invalid_;
        detail::paintSurface(painter, face, radius, look.fill,
                             focusStroke ? detail::surfaceColor(surfaces.focusColor) : look.border,
                             focusStroke ? surfaces.focusWidth : surfaces.borderWidth, shadow);
    } else {
        const auto inset = surfaces.borderWidth * .5;
        detail::paintJoined(painter, *this, QRectF(rect()).adjusted(inset, inset + press, -inset, -inset), radius,
                            look.fill, look.border, surfaces.borderWidth);
    }
    painter.translate(face.topLeft());
    const auto m = button_metrics(size_);
    const auto font = buttonFont(*this, size_);
    painter.setFont(font);
    painter.setPen(labelColour(look.text));
    const QFontMetrics fm(font);
    // An icon size gives a square button. Its label only disappears behind an icon, so a
    // numbered control such as a pagination page keeps its text.
    const auto visibleText = m.iconOnly && !icon().isNull() ? QString{} : text();
    const auto textWidth = labelWidth();
    const auto size = static_cast<int>(m.iconSize);
    const auto glyph = iconOverride_.isEmpty() ? QSize(size, size) : iconOverride_;
    const int iconWidth = icon().isNull() ? 0 : glyph.width();
    const int iconY = (face.height() - glyph.height()) / 2 + press;
    const auto gap = iconWidth && !visibleText.isEmpty() ? static_cast<int>(m.gap) : 0;
    const auto rtl = layoutDirection() == Qt::RightToLeft;
    int x;
    if (trailingIcon_ && iconWidth) {
        // justify-between: the label sits at the inline-start edge, the icon pins
        // to the inline-end edge, instead of the usual centred icon+label group.
        const auto inset = static_cast<int>(m.padding);
        const auto iconX = rtl ? inset : face.width() - inset - iconWidth;
        icon().paint(&painter, QRect(QPoint(iconX, iconY), glyph),
                     Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled,
                     isChecked() ? QIcon::On : QIcon::Off);
        x = rtl ? face.width() - inset - textWidth : inset;
    } else {
        const auto total = textWidth + iconWidth + gap;
        const auto start = (face.width() - total) / 2;
        if (iconWidth) {
            const auto iconX = rtl ? start + textWidth + gap : start;
            icon().paint(&painter, QRect(QPoint(iconX, iconY), glyph),
                         Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled,
                         isChecked() ? QIcon::On : QIcon::Off);
        }
        x = rtl ? start : start + iconWidth + gap;
    }
    const QRect textRect(x, press, textWidth, face.height() - press);
    painter.drawText(textRect, Qt::AlignCenter | Qt::TextShowMnemonic, visibleText);
    if (variant_ == Variant::Link && hoverAmount_ > .5 && !visibleText.isEmpty()) {
        const auto y = (height() - fm.height()) / 2 + fm.ascent() + 4 + press;
        painter.drawLine(x, y, x + textWidth, y);
    }
    if (!ripples_.empty()) {
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), radius, radius);
        painter.setClipPath(clip);
        painter.setPen(Qt::NoPen);
        for (const auto& ripple : ripples_) {
            const auto progress = ripple.animation->currentValue().toDouble();
            const auto extent = ripple.diameter * (.05 + .95 * progress) / 2;
            painter.setBrush(alpha(look.text, .3 * (1 - progress)));
            painter.drawEllipse(ripple.center, extent, extent);
        }
    }
}

Input::Input(QWidget* parent) : QLineEdit(parent) {
    setFrame(false);
    // No style sheet, deliberately. A style sheet gives the widget a style object of
    // its own, and a widget with a style object of its own resolves every colour
    // through that object rather than through the application style. So the moment
    // the application theme was installed or changed, this field would have gone on
    // painting the colours it was built with, on a page that had moved underneath it.
    // That is not hypothetical: it is what left a light field on a dark page.
    // The frame is off and the painting is done in paintEvent from theme roles, so
    // nothing is lost by having no sheet here.
    setTextMargins(10, 4, 10, 4);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    updatePalette();
    new FocusRing(*this, true);
    // A field with no accessible name is announced as an unnamed edit. A visible Label with
    // setBuddy is the intended label and Qt exposes it as the name. Where an application
    // supplies only a placeholder, use that as the name rather than leaving the control
    // silent, and say in the description that it is a placeholder so it is not mistaken for
    // a persistent label. QLineEdit has no placeholder notifier, so refresh when the field
    // is shown and when it takes focus.
    installEventFilter(this);
    refreshAccessibleName();
}
bool Input::eventFilter(QObject* object, QEvent* event) {
    if (object == this
        && (event->type() == QEvent::Show || event->type() == QEvent::FocusIn))
        refreshAccessibleName();
    if (object == this && event->type() == QEvent::ChildPolished) {
        // Qt leaves the button that clears the field unnamed, and makes one of an icon too.
        auto* part = qobject_cast<QToolButton*>(static_cast<QChildEvent*>(event)->child());
        if (part && part->accessibleName().isEmpty()) {
            const auto* action = part->defaultAction();
            if (action && action->objectName() == QLatin1String("_q_qlineeditclearaction")) part->setAccessibleName(tr("Clear"));
            else if (!action || action->text().isEmpty()) detail::setAccess(*part, detail::Access::Hidden);
        }
    }
    return QLineEdit::eventFilter(object, event);
}
void Input::refreshAccessibleName() {
    if (!accessibleName().isEmpty())
        return;
    // QLabel::buddy is a member, so find the label that names this field. Siblings share a
    // parent, which is where a form puts them.
    if (auto* parent = parentWidget()) {
        for (auto* sibling : parent->findChildren<QLabel*>(QString(), Qt::FindDirectChildrenOnly)) {
            if (sibling->buddy() != this || sibling->text().isEmpty()) continue;
            setAccessibleName(sibling->text());
            return;
        }
    }
    if (placeholderText().isEmpty())
        return;
    setAccessibleName(placeholderText());
    if (accessibleDescription().isEmpty())
        setAccessibleDescription(tr("Placeholder, not a visible label"));
}
void Input::updatePalette() {
    const auto& theme = themeFor(*this);
    auto p = palette();
    p.setColor(QPalette::Base, Qt::transparent);
    p.setColor(QPalette::Text, color(theme, Role::Foreground));
    p.setColor(QPalette::Disabled, QPalette::Text, alpha(color(theme, Role::Foreground), .5));
    p.setColor(QPalette::PlaceholderText, color(theme, Role::MutedForeground));
    p.setColor(QPalette::Highlight, color(theme, Role::Primary));
    p.setColor(QPalette::HighlightedText, color(theme, Role::PrimaryForeground));
    setPalette(p);
}
void Input::setInvalid(bool invalid) {
    if (invalid_ == invalid) return;
    invalid_ = invalid;
    setInvalidProperty(*this, invalid);
}
void Input::setError(const QString& message) {
    detail::announceError(*this, message);
    setInvalid(!message.isEmpty());
    setAccessibleDescription(message);
    QAccessibleEvent event(this, QAccessible::DescriptionChanged);
    QAccessible::updateAccessibility(&event);
}
QSize Input::sizeHint() const { return {240, std::max(32, fontMetrics().height() + 10)}; }
QSize Input::minimumSizeHint() const { return {24, sizeHint().height()}; }
void Input::changeEvent(QEvent* event) {
    QLineEdit::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) updatePalette();
    if (event->type() == QEvent::FontChange) updateGeometry();
}
void Input::paintEvent(QPaintEvent* event) {
    if (!property("shadcnEmbedded").toBool()) {
        QPainter painter(this);
        if (!isEnabled()) painter.setOpacity(.5);
        const auto& theme = themeFor(*this);
        const auto& style = theme.surfaces();
        const auto fill = style.outlined ? color(theme, Role::Background)
                         : theme.mode() == ColorMode::Dark ? alpha(color(theme, Role::Input), .3)
                                                            : QColor(Qt::transparent);
        const auto border = invalid_ ? color(theme, Role::Destructive)
                             : hasFocus() && !detail::quietFocus() ? alpha(color(theme, Role::Ring), .5)
                                                                   : color(theme, Role::Input);
        if (!detail::joinedEdges(*this)) {
            const auto field = detail::fieldSurface(style);
            detail::paintSurface(painter, detail::surfaceFace(rect(), field.shadow), radiusFor(*this),
                                 fill, border, style.borderWidth, field.shadow, field.inset);
        } else {
            painter.setRenderHint(QPainter::Antialiasing);
            const auto inset = style.borderWidth * .5;
            const auto radius = std::max(0., radiusFor(*this) - (style.outlined ? inset : 0.));
            detail::paintJoined(painter, *this, QRectF(rect()).adjusted(inset, inset, -inset, -inset), radius, fill, border, 2 * inset);
        }
    }
    QLineEdit::paintEvent(event);
}

Badge::Badge(const QString& text, QWidget* parent) : QLabel(text, parent) {
    setTextFormat(Qt::PlainText);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    auto f = font(); f.setPixelSize(12); f.setWeight(QFont::Medium); setFont(f);
}
void Badge::setVariant(Variant variant) { variant_ = variant; update(); }
QSize Badge::sizeHint() const { return {fontMetrics().horizontalAdvance(text()) + 18, std::max(20, fontMetrics().height() + 2)}; }
QSize Badge::minimumSizeHint() const { return sizeHint(); }
void Badge::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto look = appearance(themeFor(*this), variant_, 0, true);
    if (!isEnabled()) painter.setOpacity(.5);
    const auto& theme = themeFor(*this);
    const auto& surface = theme.surfaces();
    const auto radius = surface.smallRadius >= 0 || theme.radius() == 0 ? theme.smallRadius() : height() / 2.;
    detail::paintSurface(painter, rect(), radius, look.fill, surface.outlined ? color(theme, Role::Border) : look.border, surface.borderWidth);
    painter.setFont(font()); painter.setPen(look.text);
    painter.drawText(rect().adjusted(9, 3, -9, -3), Qt::AlignCenter, text());
}

Label::Label(const QString& text, QWidget* parent) : QLabel(text, parent) {
    setTextFormat(Qt::PlainText);
    auto f = font(); f.setWeight(QFont::Medium); setFont(f);
}
void Label::setBuddy(QWidget* buddy) {
    if (buddy_) buddy_->removeEventFilter(this);
    buddy_ = buddy;
    QLabel::setBuddy(buddy);
    if (buddy_) {
        buddy_->installEventFilter(this);
        setEnabled(buddy_->isEnabled());
    } else setEnabled(true);
}
bool Label::eventFilter(QObject* object, QEvent* event) {
    if (object == buddy_ && event->type() == QEvent::EnabledChange) setEnabled(buddy_->isEnabled());
    return QLabel::eventFilter(object, event);
}
void Label::mousePressEvent(QMouseEvent* event) {
    pressed_ = event->button() == Qt::LeftButton;
    if (pressed_) event->accept();
    else QLabel::mousePressEvent(event);
}
void Label::mouseReleaseEvent(QMouseEvent* event) {
    const auto activate = std::exchange(pressed_, false);
    if (activate && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()) &&
        buddy_ && buddy_->isEnabled()) {
        buddy_->setFocus(Qt::MouseFocusReason);
        if (auto* button = qobject_cast<QAbstractButton*>(buddy_.data())) button->click();
        event->accept();
        return;
    }
    QLabel::mouseReleaseEvent(event);
}

Checkbox::Checkbox(const QString& text, QWidget* parent) : QCheckBox(text, parent) {
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    setProperty("shadcnRadius", 4.0);
    new FocusRing(*this);
}
void Checkbox::setInvalid(bool invalid) {
    invalid_ = invalid;
    setInvalidProperty(*this, invalid);
}
QSize Checkbox::sizeHint() const {
    // The box and the label are both painted vertically centred, so the height is the
    // target area. Holding it at 24 reaches the minimum without moving either.
    return {16 + (text().isEmpty() ? 0 : 8 + fontMetrics().size(Qt::TextShowMnemonic, text()).width()),
            text().isEmpty() ? 24 : std::max(24, fontMetrics().height())};
}
QSize Checkbox::minimumSizeHint() const { return sizeHint(); }
bool Checkbox::hitButton(const QPoint& position) const { return rect().contains(position); }
void Checkbox::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    if (!isEnabled()) painter.setOpacity(.5);
    const auto& theme = themeFor(*this);
    const auto checked = checkState() != Qt::Unchecked;
    auto fill = checked ? color(theme, Role::Primary)
                        : theme.mode() == ColorMode::Dark ? alpha(color(theme, Role::Input), .3)
                                                         : QColor(Qt::transparent);
    auto border = color(theme, invalid_ ? Role::Destructive : focusVisible(*this) ? Role::Ring
                                    : checked ? Role::Primary : Role::Input);
    const auto rtl = layoutDirection() == Qt::RightToLeft;
    const auto x = rtl ? width() - 16 : 0;
    const auto y = (height() - 16) / 2.0;
    rounded(painter, QRectF(x + .5, y + .5, 15, 15), 4, fill, border);
    if (checked) {
        painter.setPen(QPen(color(theme, Role::PrimaryForeground), 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        QPainterPath mark;
        if (checkState() == Qt::PartiallyChecked) {
            mark.moveTo(x + 4, y + 8); mark.lineTo(x + 12, y + 8);
        } else {
            mark.moveTo(x + 4, y + 8); mark.lineTo(x + 7, y + 11); mark.lineTo(x + 12, y + 5);
        }
        painter.drawPath(mark);
    }
    if (!text().isEmpty()) {
        painter.setPen(color(theme, Role::Foreground));
        painter.drawText(rtl ? rect().adjusted(0, 0, -24, 0) : rect().adjusted(24, 0, 0, 0),
                         static_cast<int>(Qt::AlignVCenter | (rtl ? Qt::AlignRight : Qt::AlignLeft) |
                                          Qt::TextShowMnemonic), text());
    }
}

Switch::Switch(QWidget* parent) : QCheckBox(parent), transition_(new QVariantAnimation(this)) {
    detail::registerAccessibility();
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setTristate(false);
    setProperty("shadcnRadius", 1000.0);
    setTiming(*transition_);
    connect(transition_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        position_ = value.toDouble(); update();
    });
    connect(this, &QCheckBox::toggled, this, [this] { updatePosition(); });
    new FocusRing(*this);
}
void Switch::setSwitchSize(SwitchSize size) { size_ = size; updateGeometry(); update(); }
// The switch track is painted centred inside the widget, so the height is the target area
// and can reach the 24 pixel minimum without changing what is drawn.
QSize Switch::sizeHint() const { return size_ == SwitchSize::Sm ? QSize(24, 24) : QSize(32, 24); }
QSize Switch::minimumSizeHint() const { return sizeHint(); }
void Switch::updatePosition() { animate(*transition_, *this, position_, isChecked() ? 1 : 0); }
bool Switch::event(QEvent* event) {
    const auto result = QCheckBox::event(event);
    if (event->type() == QEvent::Hide || event->type() == QEvent::StyleChange) updatePosition();
    return result;
}
void Switch::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!event->isAutoRepeat()) click();
        event->accept(); return;
    }
    QCheckBox::keyPressEvent(event);
}
bool Switch::hitButton(const QPoint& position) const { return rect().contains(position); }
void Switch::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    if (!isEnabled()) painter.setOpacity(.5);
    const auto& theme = themeFor(*this);
    const auto dark = theme.mode() == ColorMode::Dark;
    const auto h = size_ == SwitchSize::Sm ? 14.0 : 18.4;
    const auto w = size_ == SwitchSize::Sm ? 24.0 : 32.0;
    const auto thumb = size_ == SwitchSize::Sm ? 12.0 : 16.0;
    const auto left = (width() - w) / 2.0;
    const auto top = (height() - h) / 2.0;
    const auto unchecked = alpha(color(theme, Role::Input), dark ? .8 : 1);
    const auto fill = blend(unchecked, color(theme, Role::Primary), position_);
    rounded(painter, QRectF(left + .5, top + .5, w - 1, h - 1), h / 2, fill,
            focusVisible(*this) ? color(theme, Role::Ring) : QColor(Qt::transparent));
    const auto fraction = layoutDirection() == Qt::RightToLeft ? 1 - position_ : position_;
    const auto thumbFill = dark ? blend(color(theme, Role::Foreground), color(theme, Role::PrimaryForeground), position_)
                                : color(theme, Role::Background);
    rounded(painter, QRectF(left + 1 + fraction * (w - thumb - 2), top + (h - thumb) / 2, thumb, thumb), thumb / 2, thumbFill);
}

Separator::Separator(Qt::Orientation orientation, QWidget* parent) : QFrame(parent), orientation_(orientation) {
    setOrientation(orientation);
    setFocusPolicy(Qt::NoFocus);
}
void Separator::setOrientation(Qt::Orientation orientation) {
    orientation_ = orientation;
    setSizePolicy(orientation == Qt::Horizontal ? QSizePolicy::Expanding : QSizePolicy::Fixed,
                  orientation == Qt::Horizontal ? QSizePolicy::Fixed : QSizePolicy::Expanding);
    updateGeometry(); update();
}
QSize Separator::sizeHint() const {
    const int width = qRound(themeFor(*this).surfaces().dividerWidth);
    return orientation_ == Qt::Horizontal ? QSize(100, width) : QSize(width, 100);
}
void Separator::paintEvent(QPaintEvent*) {
    if (themeFor(*this).surfaces().dividerWidth <= 0) return;
    QPainter painter(this);
    painter.fillRect(rect(), color(themeFor(*this), Role::Border));
}

Progress::Progress(QWidget* parent) : QProgressBar(parent), transition_(new QVariantAnimation(this)) {
    setTextVisible(false);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setTiming(*transition_);
    connect(transition_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        fraction_ = value.toDouble(); update();
    });
    connect(this, &QProgressBar::valueChanged, this, [this] { updateFraction(); });
    QProgressBar::setValue(0);
}
QSize Progress::sizeHint() const { return {160, 4}; }
QSize Progress::minimumSizeHint() const { return {0, 4}; }
void Progress::setRange(int minimum, int maximum) { QProgressBar::setRange(minimum, maximum); updateFraction(); }
void Progress::setMinimum(int minimum) { QProgressBar::setMinimum(minimum); updateFraction(); }
void Progress::setMaximum(int maximum) { QProgressBar::setMaximum(maximum); updateFraction(); }
void Progress::updateFraction() {
    target_ = progress_fraction(value(), minimum(), maximum()).value_or(0);
    animate(*transition_, *this, fraction_, target_);
}
bool Progress::event(QEvent* event) {
    const auto result = QProgressBar::event(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::Hide) updateFraction();
    return result;
}
void Progress::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto& theme = themeFor(*this);
    const auto bounds = QRectF(rect());
    rounded(painter, bounds, height() / 2.0, color(theme, Role::Muted));
    QPainterPath clip; clip.addRoundedRect(bounds, height() / 2.0, height() / 2.0);
    painter.setClipPath(clip);
    const auto actual = progress_fraction(value(), minimum(), maximum()).value_or(0);
    const auto current = actual == target_ ? fraction_ : actual;
    const auto amount = width() * std::clamp(current, 0.0, 1.0);
    const auto rtl = (layoutDirection() == Qt::RightToLeft) != invertedAppearance();
    painter.fillRect(QRectF(rtl ? width() - amount : 0, 0, amount, height()), color(theme, Role::Primary));
}

Skeleton::Skeleton(QWidget* parent) : QWidget(parent), pulse_(new QVariantAnimation(this)) {
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    pulse_->setStartValue(0.0); pulse_->setEndValue(2.0);
    pulse_->setDuration(2000); pulse_->setLoopCount(-1);
    connect(pulse_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        opacity_ = pulse_opacity(value.toDouble()); detail::gpu::repaint(*this);
    });
}
QSize Skeleton::sizeHint() const { return {160, 20}; }
void Skeleton::updateAnimation() {
    if (isVisible() && isEnabled() && !reduced(*this)) {
        if (pulse_->state() != QAbstractAnimation::Running) pulse_->start();
    } else {
        pulse_->stop(); opacity_ = 1; update();
    }
}
bool Skeleton::event(QEvent* event) {
    const auto result = QWidget::event(event);
    switch (event->type()) {
    case QEvent::Show: case QEvent::Hide: case QEvent::EnabledChange: case QEvent::StyleChange:
        updateAnimation(); break;
    default: break;
    }
    return result;
}
void Skeleton::paintEvent(QPaintEvent*) {
    QPainter painter(this); painter.setOpacity(opacity_);
    rounded(painter, QRectF(rect()), themeFor(*this).radius() * .8, color(themeFor(*this), Role::Muted));
}

Card::Card(QWidget* parent) : QFrame(parent) {
    // One box. The outer layout owns the vertical padding and the gaps, exactly as the
    // stock root does with py-6 and gap-6, and every slot only adds horizontal padding.
    outer_ = new QVBoxLayout(this);
    outer_->setContentsMargins(0, 16, 0, 16);
    outer_->setSpacing(16);

    header_ = new QGridLayout;
    header_->setContentsMargins(16, 0, 16, 0);
    header_->setSpacing(8);
    header_->setColumnStretch(0, 1);

    title_ = new QLabel(this); title_->setTextFormat(Qt::PlainText); title_->setWordWrap(true);
    auto titleFont = font(); titleFont.setWeight(QFont::Medium); titleFont.setPixelSize(16);
    title_->setFont(titleFont);
    description_ = new QLabel(this); description_->setTextFormat(Qt::PlainText);
    description_->setWordWrap(true);
    title_->setProperty("inspectPart", "title");
    description_->setProperty("inspectPart", "description");
    header_->addWidget(title_, 0, 0);
    header_->addWidget(description_, 1, 0);

    content_ = new QVBoxLayout;
    content_->setContentsMargins(16, 0, 16, 0);
    content_->setSpacing(12);

    footer_ = new QHBoxLayout;
    // No vertical padding of its own. A footer that padded itself would add to the outer
    // margin and leave a band of dead space below the row.
    footer_->setContentsMargins(16, 0, 16, 0);
    footer_->setSpacing(8);

    action_ = new QVBoxLayout;
    action_->setContentsMargins(0, 0, 0, 0);
    action_->setSpacing(8);

    updatePalette();
}
Card::~Card() {
    // Lazy sections acquire a Qt parent only when attached to the outer layout.
    const QPointer<QLayout> sections[] = {header_, content_, footer_, action_};
    for (const auto& section : sections)
        if (section && !section->parent()) delete section.data();
}
QLayout* Card::layoutFor(Slot slot) const {
    switch (slot) {
    case Header: return header_;
    case Content: return content_;
    case Footer: return footer_;
    case SlotCount: break;
    }
    return nullptr;
}
bool Card::attached(Slot slot) const { return attached_[static_cast<std::size_t>(slot)]; }
void Card::attach(Slot slot) {
    auto* layout = layoutFor(slot);
    if (!layout || attached(slot))
        return;
    // Insert after every earlier slot that is already present, so requesting the footer
    // before the content still yields header, content, footer.
    int index = 0;
    for (int earlier = 0; earlier < static_cast<int>(slot); ++earlier)
        if (attached(static_cast<Slot>(earlier))) ++index;
    outer_->insertLayout(index, layout);
    attached_[static_cast<std::size_t>(slot)] = true;
}
void Card::updatePalette() {
    const auto& theme = themeFor(*this);
    // Keep child backgrounds and rules inside the face even for cards with
    // zero content padding. The caller still controls the layout's padding.
    const auto& surface = theme.surfaces();
    const auto space = detail::shadowSpace(surface.normal);
    const int edge = surface.outlined ? qCeil(surface.borderWidth) : 0;
    setContentsMargins(edge, edge, edge + space.width(), edge + space.height());
    auto p = palette(); p.setColor(QPalette::WindowText, color(theme, Role::CardForeground));
    setPalette(p);
    detail::keepColour(*description_, *this, QPalette::WindowText,
                       [](const QWidget& w) { return color(themeFor(w), Role::MutedForeground); });
}
void Card::updateHeader() {
    title_->setVisible(!title_->text().isEmpty());
    description_->setVisible(!description_->text().isEmpty());
    if (!title_->text().isEmpty() || !description_->text().isEmpty() || actionAttached_)
        attach(Header);
    else if (attached(Header)) {
        outer_->removeItem(header_);
        attached_[static_cast<std::size_t>(Header)] = false;
    }
}
void Card::setTitle(const QString& title) { title_->setText(title); updateHeader(); }
void Card::setDescription(const QString& description) {
    description_->setText(description); updateHeader();
}
QVBoxLayout& Card::content() { attach(Content); return *content_; }
QHBoxLayout& Card::footer() { attach(Footer); return *footer_; }
QVBoxLayout& Card::action() {
    attach(Header);
    if (!actionAttached_) {
        // The stock action sits in the header's second column, spanning both rows, aligned
        // to the top and the end.
        header_->addLayout(action_, 0, 1, 2, 1, Qt::AlignTop | Qt::AlignRight);
        actionAttached_ = true;
    }
    return *action_;
}
void Card::setFooterBorder(bool enabled) {
    if (footerBorder_ == enabled)
        return;
    footerBorder_ = enabled;
    // The opt-in rule carries its own top padding, which the outer layout's gap does not.
    footer_->setContentsMargins(16, enabled ? 16 : 0, 16, 0);
    update();
}
void Card::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange) updatePalette();
}
void Card::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto& theme = themeFor(*this);
    // The card surface is the only fill. The stock card has no tinted footer, and a tint
    // under the footer row is what read as a band of a different tone.
    const auto& s = theme.surfaces();
    const auto face = detail::surfaceFace(rect(), s.normal);
    detail::paintSurface(painter, face, theme.largeRadius(), color(theme, Role::Card), color(theme, Role::Border), s.borderWidth, s.normal);
    // The stock footer is horizontal padding only, with the rule opt-in, so nothing is
    // drawn here unless the caller asked for the rule.
    if (footerBorder_ && attached(Footer) && s.dividerWidth > 0) {
        const auto top = footer_->geometry().top();
        QPainterPath clip;
        clip.addRoundedRect(face, theme.largeRadius(), theme.largeRadius());
        painter.setClipPath(clip);
        painter.fillRect(QRectF(0, top, face.width(), s.dividerWidth), color(theme, Role::Border));
    }
}
} // namespace shadcn
