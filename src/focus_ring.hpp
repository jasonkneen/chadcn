// SPDX-License-Identifier: MIT
#pragma once

// Internal focus indicator shared by every component that suppresses the platform's own
// focus painting. Not a public interface: include this from src/ only.
//
// A control that calls setFlat(true) or paints `border: 0` removes Qt's focus frame. If
// nothing replaces it the control is keyboard reachable and announces nothing on focus,
// which is worse than a plain focus ring. Attach one of these instead.

#include <QAbstractButton>
#include <QEvent>
#include <QFocusFrame>
#include <QKeyEvent>
#include <QLayout>
#include <QSet>
#include <QApplication>
#include <QPainter>
#include <QPointer>
#include <QWidget>

#include <algorithm>
#include <cmath>

#include <shadcn/controls.hpp>

#include "button_surface.hpp"
#include "joined.hpp"

namespace shadcn::detail {

// The theme lookup and colour conversion are private to widgets.cpp. They are repeated
// here rather than promoted to a public header, because the ring is the only thing outside
// that translation unit that needs them.
inline const Theme& ringTheme(const QWidget& widget) {
    if (const auto* current = Style::resolve(widget)) return current->theme();
    if (const auto* current = qobject_cast<const Style*>(QApplication::style())) return current->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

inline QColor ringColor(const Theme& theme, Role role) {
    const auto c = theme.color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}
inline QColor ringAlpha(QColor c, double factor) {
    c.setAlphaF(static_cast<float>(std::clamp(static_cast<double>(c.alphaF()) * factor, 0.0, 1.0)));
    return c;
}

inline double focusRadiusFor(const QWidget& widget) {
    if (const auto joined = joinedEdges(widget); joined == (Qt::LeftEdge | Qt::RightEdge) || joined == (Qt::TopEdge | Qt::BottomEdge)) return 0;
    const auto fixed = widget.property("shadcnRadius");
    return fixed.isValid() ? fixed.toDouble() : ringTheme(widget).radius();
}

inline void collectTabStops(QWidget& widget, QList<QWidget*>& stops) {
    if (widget.focusPolicy() != Qt::NoFocus && !widget.focusProxy()) stops << &widget;
    QList<QWidget*> children;
    const auto walk = [&](const auto& self, QLayout* layout) -> void {
        for (int i = 0; layout && i < layout->count(); ++i) {
            if (auto* child = layout->itemAt(i)->widget()) children << child;
            else self(self, layout->itemAt(i)->layout());
        }
    };
    walk(walk, widget.layout());
    const QSet<QWidget*> placed(children.cbegin(), children.cend());
    for (auto* object : widget.children())
        if (auto* child = qobject_cast<QWidget*>(object); child && !child->isWindow() && !placed.contains(child)) children << child;
    for (auto* child : std::as_const(children)) collectTabStops(*child, stops);
}

/// Tab follows the order widgets were created in. Call this after adding some to a control
/// that already has others, so that Tab follows the layout instead.
inline void tabInLayoutOrder(QWidget& root) {
    QList<QWidget*> stops;
    collectTabStops(root, stops);
    // Qt keeps the order as a ring of widgets that take focus, and skips a move that is already
    // true around it. Counting the control itself for a moment gives the ring a fixed start.
    const auto policy = root.focusPolicy();
    root.setFocusPolicy(Qt::TabFocus);
    auto* previous = &root;
    for (auto* stop : std::as_const(stops)) {
        QWidget::setTabOrder(previous, stop);
        previous = stop;
    }
    root.setFocusPolicy(policy);
}

/// Whether the last press anywhere in the application was a key. Browsers use the same
/// history to decide if focus that a script moved should be outlined.
inline bool lastInputWasKeyboard = false;

// Opt-in for hosts that show keyboard focus as a fill on actions, not a
// frame around a page, scroll area or text editor. Validation is independent.
inline bool quietFocus() {
    return qApp && qApp->property("shadcnQuietFocus").toBool();
}

/// Watches the whole application, because a click on a control without a ring (a slider, a
/// canvas, plain text) is still mouse use.
class InputWatcher final : public QObject {
public:
    using QObject::QObject;
    static void start() {
        static QPointer<QObject> watcher;
        if (watcher || !qApp) return;
        watcher = new InputWatcher(qApp);
        qApp->installEventFilter(watcher);
    }
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::KeyPress) lastInputWasKeyboard = true;
        else if (event->type() == QEvent::MouseButtonPress) lastInputWasKeyboard = false;
        return false;
    }
};

/// Tab always shows the outline and a click never does. Focus moved by the program (a window
/// or dialog opening, a menu closing) shows it only for someone already using the keyboard.
inline bool isKeyboardFocus(Qt::FocusReason reason) {
    if (reason == Qt::MouseFocusReason) return false;
    return reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason
           || reason == Qt::ShortcutFocusReason || lastInputWasKeyboard;
}

/// A ring that follows its target and paints inside the target's bounds. It shows on
/// keyboard focus and not on pointer focus, so a mouse user does not see it. Pass
/// textInput when the ring should also be visible while the field has focus by pointer,
/// which is what a text field needs to show where typing will land.
class FocusRing final : public QFocusFrame {
public:
    explicit FocusRing(QWidget& target, bool textInput = false)
        : QFocusFrame(&target), target_(&target), always_(textInput) {
        InputWatcher::start();
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        setWidget(&target);
        target.installEventFilter(this);
        QObject::connect(&target, &QObject::destroyed, this, &QObject::deleteLater);
        hide();
    }

    [[nodiscard]] bool tracksKeyboardFocusOnly() const noexcept { return !always_; }

protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        // Moving an entire panel between windows leaves the focus frame in
        // the old window. Its target did not receive ParentChange. Rebind
        // before QFocusFrame tries to map coordinates to the old ancestor.
        if (target_ && widget() == target_ && parentWidget() && parentWidget() != target_
            && !parentWidget()->isAncestorOf(target_)
            && (event->type() == QEvent::Show || event->type() == QEvent::Move
                || event->type() == QEvent::Resize)) {
            setWidget(nullptr);
            setWidget(target_.data());
            target_->installEventFilter(this);
        }
        const auto result = QFocusFrame::eventFilter(object, event);
        if (!target_ || object != target_) return result;
        if (event->type() == QEvent::ParentChange || event->type() == QEvent::StyleChange) {
            // A widget may have been parentless when the component was constructed. Rebind
            // after parenting or style changes, and keep observing an unsupported top-level
            // target so a later move into a layout starts tracking again.
            setWidget(nullptr);
            setWidget(target_.data());
            target_->installEventFilter(this);
        }
        if (event->type() == QEvent::FocusIn)
            keyboard_ = isKeyboardFocus(static_cast<QFocusEvent*>(event)->reason());
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TouchBegin) {
            if (!quietFocus()) return result;
            keyboard_ = false;
        }
        if (event->type() == QEvent::DynamicPropertyChange) {
            const auto name = static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName();
            if (name != "shadcnInvalid" && name != "shadcnDestructive") return result;
        }
        switch (event->type()) {
        case QEvent::DynamicPropertyChange:
        case QEvent::MouseButtonPress: case QEvent::TouchBegin:
        case QEvent::FocusIn: case QEvent::FocusOut: case QEvent::Show: case QEvent::Hide:
        case QEvent::Move: case QEvent::Resize: case QEvent::EnabledChange:
        case QEvent::StyleChange: case QEvent::PaletteChange: case QEvent::ParentChange: {
            const bool quiet = quietFocus();
            const bool focused = target_->hasFocus() && target_->isVisible() && target_->isEnabled();
            const bool visible = focused && (quiet ? keyboard_ && qobject_cast<QAbstractButton*>(target_.data())
                : always_ || keyboard_ || target_->property("shadcnTextInput").toBool());
            // Controls also consult this flag when drawing their own border.
            target_->setProperty("shadcnFocusVisible", visible && !quiet);
            // The themed button paints its keyboard shadow itself. Keep click
            // and touch focus quiet, even if the platform retains focus.
            target_->setProperty("shadcnKeyboardFocus", visible && keyboard_);
            const auto invalid = target_->property("shadcnInvalid").toBool();
            setVisible((visible || invalid) && target_->isVisible()
                       && widget() == target_.data());
            target_->update();
            update();
            break;
        }
        default: break;
        }
        return result;
    }

    void paintEvent(QPaintEvent*) override {
        // The target can already be out of the hierarchy while it is being deleted.
        if (!target_ || widget() != target_.data() || !parentWidget() || !parentWidget()->isAncestorOf(target_)) return;
        QPainter painter(this);
        if (!target_->isEnabled()) painter.setOpacity(.5);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto origin = target_->mapTo(parentWidget(), QPoint(0, 0)) - pos();
        auto bounds = QRectF(QPointF(origin), QSizeF(target_->size()));
        if (qobject_cast<Input*>(target_.data()) && !joinedEdges(*target_) && !target_->property("shadcnEmbedded").toBool())
            bounds = surfaceFace(bounds, fieldSurface(ringTheme(*target_).surfaces()).shadow);
        // Contain focus within the control. An external halo clips against
        // neighbouring layouts and duplicates a text field's own boundary.
        bounds.adjust(1, 1, -1, -1);
        const auto radius = std::max(0.0, std::min(focusRadiusFor(*target_),
                                     std::min(target_->width(), target_->height()) / 2.0) - 1);
        const auto& theme = ringTheme(*target_);
        if (quietFocus() && !target_->property("shadcnInvalid").toBool()) {
            if (keyboard_ && target_->hasFocus() && qobject_cast<QAbstractButton*>(target_.data())) {
                // A custom keyboard stroke is already painted inside the face.
                // A second overlay would tint the shadow and the empty corners.
                if (auto* button = qobject_cast<Button*>(target_.data());
                    button && theme.surfaces().focusWidth > 0 && buttonShadow(*button, theme.surfaces()).specified) return;
                painter.setPen(Qt::NoPen);
                painter.setBrush(ringAlpha(ringColor(theme, Role::Foreground), .12));
                painter.drawRoundedRect(bounds, radius, radius);
            }
            return;
        }
        const auto destructive = target_->property("shadcnInvalid").toBool() ||
                                 target_->property("shadcnDestructive").toBool();
        const auto pen = destructive
                ? ringAlpha(ringColor(theme, Role::Destructive),
                            theme.mode() == ColorMode::Dark ? .4 : .2)
                : ringAlpha(ringColor(theme, Role::Ring), .5);
        painter.setPen(QPen(pen, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bounds, radius, radius);
    }

private:
    QPointer<QWidget> target_;
    bool always_ = false;
    bool keyboard_ = false;
};

} // namespace shadcn::detail
