// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui radix-nova wrappers and style-nova.css.
#include <shadcn/navigation.hpp>
#include "accessibility.hpp"
#include "focus_ring.hpp"
#include "scrollbar_style.hpp"

#include "glyphs.hpp"

#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScrollBar>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <array>
#include <cmath>

namespace shadcn {
namespace {

const Theme& themeFor(const QWidget& widget);

struct ThemeSnapshot {
    ColorMode mode;
    double radius;
    std::array<Rgba, static_cast<std::size_t>(Role::Count)> colours;
    constexpr bool operator==(const ThemeSnapshot&) const = default;
};

ThemeSnapshot themeSnapshot(const QWidget& widget) {
    const auto& theme = themeFor(widget);
    ThemeSnapshot result{theme.mode(), theme.radius(), {}};
    for (std::size_t i = 0; i < result.colours.size(); ++i)
        result.colours[i] = theme.color(static_cast<Role>(i));
    return result;
}

class ThemeObserver final : public QObject {
public:
    ThemeObserver(QWidget& widget, std::function<void()> refresh)
        : QObject(&widget), widget_(&widget), refresh_(std::move(refresh)),
          snapshot_(themeSnapshot(widget)) {
        widget.installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == widget_ &&
            (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) &&
            !pending_ && themeSnapshot(*widget_) != snapshot_) {
            pending_ = true;
            const QPointer<ThemeObserver> self(this);
            QTimer::singleShot(0, widget_, [self] {
                if (!self) return;
                self->pending_ = false;
                self->snapshot_ = themeSnapshot(*self->widget_);
                self->refresh_();
            });
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QWidget> widget_;
    std::function<void()> refresh_;
    ThemeSnapshot snapshot_;
    bool pending_ = false;
};

void observeTheme(QWidget& widget, std::function<void()> refresh) {
    new ThemeObserver(widget, std::move(refresh));
}

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style->theme();
    if (const auto* style = qobject_cast<const Style*>(QApplication::style())) return style->theme();
    static const Theme fallback = Theme::neutral();
    return fallback;
}

QColor colour(const QWidget& widget, Role role) {
    const auto value = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(value.r), static_cast<float>(value.g),
                            static_cast<float>(value.b), static_cast<float>(value.a));
}

bool reducedMotion(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget))
        return style->motion() == MotionPolicy::Reduced;
    if (const auto* style = qobject_cast<const Style*>(QApplication::style()))
        return style->motion() == MotionPolicy::Reduced;
    return false;
}

int motionDuration(const QWidget& widget, int full = 180) {
    return reducedMotion(widget) || !widget.isVisible() ? 0 : full;
}

QString rgb(const QColor& color) {
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

QIcon accordionIcon(const QWidget& owner, bool expanded) {
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(colour(owner, Role::MutedForeground), 1.5, Qt::SolidLine,
                        Qt::RoundCap, Qt::RoundJoin));
    if (expanded) {
        painter.drawLine(QPointF(3.5, 10.0), QPointF(8.0, 5.5));
        painter.drawLine(QPointF(8.0, 5.5), QPointF(12.5, 10.0));
    } else {
        painter.drawLine(QPointF(3.5, 6.0), QPointF(8.0, 10.5));
        painter.drawLine(QPointF(8.0, 10.5), QPointF(12.5, 6.0));
    }
    return QIcon(pixmap);
}

QString accordionTriggerSheet(const QWidget& owner) {
    return QStringLiteral(
               "QPushButton { color:%1; background:transparent; border:1px solid transparent; "
               "border-radius:8px; padding:10px 0; text-align:left; font-weight:500; }"
               "QPushButton:hover { text-decoration:underline; }"
               "QPushButton:disabled { color:%2; }")
        .arg(rgb(colour(owner, Role::Foreground)), rgb(colour(owner, Role::MutedForeground)));
}

QString popupBackground(const QWidget& owner) {
    auto fill = colour(owner, Role::Popover);
    if (qApp->property("shadcnOpaqueOverlays").toBool()) fill.setAlpha(255);
    return rgb(fill);
}

QString navigationPopupSheet(const QWidget& owner) {
    return QStringLiteral("QFrame#shadcnNavigationPopup { background:%1; border:1px solid %2; border-radius:8px; }")
        .arg(popupBackground(owner), rgb(colour(owner, Role::Border)));
}

QString menubarSheet(const QWidget& owner) {
    return QStringLiteral(
               "QMenuBar { background:%1; color:%2; border:1px solid %3; border-radius:8px; "
               "padding:3px; spacing:2px; }"
               "QMenuBar::item { padding:3px 8px; border-radius:5px; }"
               "QMenuBar::item:selected, QMenuBar::item:pressed { background:%4; color:%5; }")
        .arg(rgb(colour(owner, Role::Background)), rgb(colour(owner, Role::Foreground)),
             rgb(colour(owner, Role::Border)), rgb(colour(owner, Role::Muted)),
             rgb(colour(owner, Role::Foreground)));
}

void rounded(QPainter& painter, const QRectF& rect, double radius,
             const QColor& fill, const QColor& border = QColor(Qt::transparent)) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(border.alpha() == 0 ? Qt::NoPen : QPen(border, 1));
    const auto bounded = std::min(radius, std::min(rect.width(), rect.height()) / 2.0);
    painter.drawRoundedRect(rect, bounded, bounded);
}

QString menuStyle(const QWidget& widget, const QString& extra = {}) {
    const auto popover = popupBackground(widget);
    const auto foreground = rgb(colour(widget, Role::PopoverForeground));
    const auto accent = rgb(colour(widget, Role::Accent));
    const auto accentForeground = rgb(colour(widget, Role::AccentForeground));
    const auto border = rgb(colour(widget, Role::Border));
    const auto muted = rgb(colour(widget, Role::MutedForeground));
    return QStringLiteral(
               "QMenu { background:%1; color:%2; border:1px solid %3; border-radius:10px; padding:5px; }"
               "QMenu::item { padding:6px 14px 6px 10px; border-radius:5px; }"
               "QMenu::item:selected { background:%4; color:%5; }"
               "QMenu::item:disabled { color:%6; }"
               "QMenu::separator { height:1px; background:%3; margin:4px 0; }%7")
        .arg(popover, foreground, border, accent, accentForeground, muted, extra);
}

void styleTrigger(QPushButton& button, const QWidget& owner, bool active = false,
                   bool menu = false) {
    if (button.property("shadcnBare").toBool()) {  // the owner lays out its own row on it
        button.setStyleSheet(QStringLiteral("QPushButton { border:none; background:transparent; }"));
        return;
    }
    const auto foreground = rgb(colour(owner, Role::Foreground));
    const auto muted = rgb(colour(owner, Role::MutedForeground));
    const auto accent = rgb(colour(owner, Role::Accent));
    const auto accentForeground = rgb(colour(owner, Role::AccentForeground));
    // A menu trigger reserves room on the inline-end side for the chevron painted
    // over it in NavMenuTrigger::paintEvent, so the label never sits under it.
    const auto padding = menu ? QStringLiteral("6px 28px 6px 10px") : QStringLiteral("6px 10px");
    button.setStyleSheet(
        QStringLiteral("QPushButton { border:1px solid transparent; border-radius:8px; padding:%5; "
                       "color:%1; background:transparent; text-align:left; }"
                       "QPushButton:hover { background:%2; color:%3; }"
                       "QPushButton:checked { background:%2; color:%3; }"
                       "QPushButton:disabled { color:%4; }")
            .arg(foreground, accent, accentForeground, muted, padding));
    if (active) button.setChecked(true);
}

/// A navigation menu trigger that paints a chevron distinguishing it from a
/// plain link, the way NativeSelect paints its own dropdown indicator -- a
/// real glyph, not a character appended to the button's text or accessible name.
class NavMenuTrigger : public QPushButton {
  public:
    using QPushButton::QPushButton;

  protected:
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto rtl = layoutDirection() == Qt::RightToLeft;
        painter.setPen(QPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                            QPalette::ButtonText),
                            1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const int cx = rtl ? 16 : width() - 16;
        const int cy = height() / 2;
        QPainterPath path;
        path.moveTo(cx - 4, cy - 2);
        path.lineTo(cx, cy + 2);
        path.lineTo(cx + 4, cy - 2);
        painter.drawPath(path);
    }
};

int nextEnabled(const QList<QPointer<QPushButton>>& buttons, int start, int step) {
    if (buttons.isEmpty()) return -1;
    const auto count = static_cast<int>(buttons.size());
    auto index = start;
    for (int i = 0; i < count; ++i) {
        index = (index + step + count) % count;
        if (buttons.at(index) && buttons.at(index)->isEnabled()) return index;
    }
    return -1;
}

} // namespace

DirectionProvider::DirectionProvider(Direction direction, QWidget* parent)
    : QWidget(parent), direction_(direction), content_(new QVBoxLayout(this)) {
    content_->setContentsMargins(0, 0, 0, 0);
    content_->setSpacing(0);
    setLayoutDirection(direction == Direction::RightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
}

void DirectionProvider::setDirection(Direction direction) {
    if (direction_ == direction) return;
    direction_ = direction;
    setLayoutDirection(direction == Direction::RightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    emit directionChanged(direction_);
}

QVBoxLayout& DirectionProvider::content() { return *content_; }

AccordionItem::AccordionItem(const QString& title, QWidget* parent)
    : QWidget(parent), trigger_(new QPushButton(this)), contentHost_(new QWidget(this)),
      content_(new QVBoxLayout(contentHost_)), animation_(new QVariantAnimation(this)) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    detail::setAccess(*trigger_, detail::Access::Disclosure);
    setTitle(title);
    trigger_->setCheckable(true);
    trigger_->setFocusPolicy(Qt::StrongFocus);
    trigger_->setProperty("shadcnRadius", 8);
    new detail::FocusRing(*trigger_);
    trigger_->setIcon(accordionIcon(*this, false));
    trigger_->setIconSize(QSize(16, 16));
    trigger_->setLayoutDirection(Qt::RightToLeft);
    trigger_->setStyleSheet(accordionTriggerSheet(*this));
    content_->setContentsMargins(0, 0, 0, 10);
    content_->setSpacing(8);
    contentHost_->setVisible(false);
    contentHost_->setMaximumHeight(0);
    outer->addWidget(trigger_);
    outer->addWidget(contentHost_);
    connect(trigger_, &QPushButton::clicked, this, [this] { setExpanded(!expanded_); });
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        contentHost_->setMaximumHeight(value.toInt());
    });
    connect(animation_, &QVariantAnimation::finished, this, [this] {
        if (expanded_) contentHost_->setMaximumHeight(QWIDGETSIZE_MAX);
        else contentHost_->setVisible(false);
    });
    trigger_->installEventFilter(this);
    observeTheme(*this, [this] {
        trigger_->setIcon(accordionIcon(*this, expanded_));
        trigger_->setStyleSheet(accordionTriggerSheet(*this));
    });
}

QString AccordionItem::title() const {
    return trigger_->property("shadcnAccordionTitle").toString();
}

void AccordionItem::setTitle(const QString& title) {
    trigger_->setProperty("shadcnAccordionTitle", title);
    trigger_->setText(title);
}

void AccordionItem::setExpanded(bool expanded) {
    if (expanded_ == expanded) return;
    expanded_ = expanded;
    trigger_->setChecked(expanded_);
    trigger_->setIcon(accordionIcon(*this, expanded_));
    updateContent(true);
    emit expandedChanged(expanded_);
}

void AccordionItem::toggle() { setExpanded(!expanded_); }

QVBoxLayout& AccordionItem::content() { return *content_; }

void AccordionItem::paintEvent(QPaintEvent*) {
    const auto* accordion = qobject_cast<const Accordion*>(parentWidget());
    if (!accordion) return;
    const auto items = accordion->items();
    if (items.isEmpty() || items.last() == this) return;
    QPainter painter(this);
    painter.setPen(colour(*this, Role::Border));
    painter.drawLine(rect().bottomLeft(), rect().bottomRight());
}

void AccordionItem::setContentWidget(QWidget& widget) {
    widget.setParent(contentHost_);
    content_->addWidget(&widget);
    if (expanded_) updateContent(false);
}

void AccordionItem::updateContent(bool animate) {
    const auto target = expanded_ ? std::max(1, contentHost_->sizeHint().height()) : 0;
    contentHost_->setVisible(expanded_ || contentHost_->maximumHeight() > 0);
    animation_->stop();
    const auto current = contentHost_->maximumHeight() == QWIDGETSIZE_MAX
                              ? contentHost_->sizeHint().height()
                              : contentHost_->maximumHeight();
    if (!animate || motionDuration(*this) == 0) {
        contentHost_->setMaximumHeight(expanded_ ? QWIDGETSIZE_MAX : 0);
        contentHost_->setVisible(expanded_);
        return;
    }
    animation_->setDuration(motionDuration(*this));
    animation_->setStartValue(current);
    animation_->setEndValue(target);
    animation_->start();
}

bool AccordionItem::eventFilter(QObject* watched, QEvent* event) {
    if (watched == trigger_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        auto* accordion = qobject_cast<Accordion*>(parentWidget());
        if (accordion) {
            const auto all = accordion->items();
            const auto index = static_cast<int>(all.indexOf(this));
            if (index >= 0) {
                int target = -1;
                if (key->key() == Qt::Key_Home) {
                    for (int candidate = 0; candidate < static_cast<int>(all.size()); ++candidate) {
                        if (all.at(candidate) && all.at(candidate)->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                } else if (key->key() == Qt::Key_End) {
                    for (int candidate = static_cast<int>(all.size()) - 1; candidate >= 0; --candidate) {
                        if (all.at(candidate) && all.at(candidate)->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                }
                else if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Right ||
                         key->key() == Qt::Key_Up || key->key() == Qt::Key_Left) {
                    const auto step = key->key() == Qt::Key_Down || key->key() == Qt::Key_Right ? 1 : -1;
                    const auto count = static_cast<int>(all.size());
                    for (int steps = 0, candidate = index; steps < count; ++steps) {
                        candidate = (candidate + step + count) % count;
                        if (all.at(candidate) && all.at(candidate)->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                }
                if (target >= 0 && all.at(target) && all.at(target)->isEnabled()) {
                    all.at(target)->trigger().setFocus(Qt::TabFocusReason);
                    event->accept();
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

Accordion::Accordion(QWidget* parent) : QWidget(parent), layout_(new QVBoxLayout(this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
}

AccordionItem& Accordion::addItem(const QString& title) {
    auto* item = new AccordionItem(title, this);
    addItem(*item);
    return *item;
}

void Accordion::addItem(AccordionItem& item) {
    if (items_.contains(&item)) return;
    item.setParent(this);
    layout_->addWidget(&item);
    items_.append(&item);
    connect(&item, &AccordionItem::expandedChanged, this,
            [this, pointer = QPointer<AccordionItem>(&item)](bool expanded) {
                if (pointer) onItemChanged(*pointer, expanded);
            });
}

void Accordion::removeItem(AccordionItem& item) {
    const auto index = items_.indexOf(&item);
    if (index < 0) return;
    items_.removeAt(index);
    layout_->removeWidget(&item);
    item.setParent(nullptr);
}

QList<AccordionItem*> Accordion::items() const {
    QList<AccordionItem*> result;
    for (const auto& item : items_) if (item) result.append(item.data());
    return result;
}

void Accordion::setAllowsMultiple(bool multiple) {
    if (multiple_ == multiple) return;
    multiple_ = multiple;
    if (!multiple_) {
        bool kept = false;
        for (const auto& item : items_) {
            if (!item || !item->isExpanded()) continue;
            if (kept) item->setExpanded(false);
            else kept = true;
        }
    }
}

QStringList Accordion::expandedTitles() const {
    QStringList result;
    for (const auto& item : items_) if (item && item->isExpanded()) result.append(item->title());
    return result;
}

void Accordion::setExpandedTitles(const QStringList& titles) {
    bool kept = false;
    for (const auto& item : items_) {
        if (!item) continue;
        const auto open = titles.contains(item->title()) && (multiple_ || !kept);
        item->setExpanded(open);
        kept = kept || open;
    }
}

void Accordion::onItemChanged(AccordionItem& changed, bool expanded) {
    if (expanded && !multiple_) {
        for (const auto& item : items_) if (item && item != &changed) item->setExpanded(false);
    }
    emit expandedChanged(expandedTitles());
}

Collapsible::Collapsible(const QString& title, QWidget* parent)
    : QWidget(parent), trigger_(new QPushButton(this)), contentHost_(new QWidget(this)),
      content_(new QVBoxLayout(contentHost_)), animation_(new QVariantAnimation(this)) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    detail::setAccess(*trigger_, detail::Access::Disclosure);
    trigger_->setText(title);
    trigger_->setCheckable(true);
    trigger_->setFocusPolicy(Qt::StrongFocus);
    styleTrigger(*trigger_, *this);
    trigger_->setProperty("shadcnRadius", 8);
    new detail::FocusRing(*trigger_);
    content_->setContentsMargins(0, 8, 0, 8);
    contentHost_->setVisible(false);
    contentHost_->setMaximumHeight(0);
    outer->addWidget(trigger_);
    outer->addWidget(contentHost_);
    connect(trigger_, &QPushButton::clicked, this, [this] { setOpen(!open_); });
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        contentHost_->setMaximumHeight(value.toInt());
    });
    connect(animation_, &QVariantAnimation::finished, this, [this] {
        contentHost_->setMaximumHeight(open_ ? QWIDGETSIZE_MAX : 0);
        contentHost_->setVisible(open_);
    });
    observeTheme(*this, [this] { styleTrigger(*trigger_, *this); });
}

QVBoxLayout& Collapsible::content() { return *content_; }

void Collapsible::setContentWidget(QWidget& widget) {
    widget.setParent(contentHost_);
    content_->addWidget(&widget);
    if (open_) updateContent(false);
}

void Collapsible::setOpen(bool open) {
    if (open_ == open) return;
    open_ = open;
    trigger_->setChecked(open_);
    updateContent(true);
    emit openChanged(open_);
}

void Collapsible::toggle() { setOpen(!open_); }

void Collapsible::updateContent(bool animate) {
    const auto target = open_ ? std::max(1, contentHost_->sizeHint().height()) : 0;
    contentHost_->setVisible(open_ || contentHost_->maximumHeight() > 0);
    animation_->stop();
    if (!animate || !isVisible() || motionDuration(*this) == 0) {
        contentHost_->setMaximumHeight(open_ ? QWIDGETSIZE_MAX : 0);
        contentHost_->setVisible(open_);
        return;
    }
    animation_->setDuration(motionDuration(*this));
    animation_->setStartValue(contentHost_->maximumHeight() == QWIDGETSIZE_MAX
                                   ? contentHost_->sizeHint().height()
                                   : contentHost_->maximumHeight());
    animation_->setEndValue(target);
    animation_->start();
}

Tabs::Tabs(Qt::Orientation orientation, QWidget* parent)
    : QWidget(parent), orientation_(orientation), listHost_(new QWidget(this)),
      list_(new QHBoxLayout(listHost_)), stack_(new QStackedWidget(this)) {
    auto* outer = new QBoxLayout(orientation == Qt::Horizontal ? QBoxLayout::TopToBottom
                                                               : QBoxLayout::LeftToRight,
                                 this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(8);
    listHost_->setSizePolicy(orientation == Qt::Horizontal ? QSizePolicy::Preferred : QSizePolicy::Fixed,
                             orientation == Qt::Horizontal ? QSizePolicy::Fixed : QSizePolicy::Preferred);
    stack_->setFrameStyle(QFrame::NoFrame);
    detail::setAccess(*listHost_, detail::Access::TabList);
    outer->addWidget(listHost_);
    outer->addWidget(stack_, 1);
    restyle();
    observeTheme(*this, [this] { restyle(); });
}

void Tabs::setOrientation(Qt::Orientation orientation) {
    if (orientation_ == orientation) return;
    orientation_ = orientation;
    if (auto* outer = qobject_cast<QBoxLayout*>(layout())) {
        outer->setDirection(orientation_ == Qt::Horizontal ? QBoxLayout::TopToBottom
                                                           : QBoxLayout::LeftToRight);
    }
    listHost_->setSizePolicy(orientation_ == Qt::Horizontal ? QSizePolicy::Preferred
                                                            : QSizePolicy::Fixed,
                             orientation_ == Qt::Horizontal ? QSizePolicy::Fixed
                                                            : QSizePolicy::Preferred);
    restyle();
    updateGeometry();
}

void Tabs::setListVariant(TabsListVariant variant) {
    if (variant_ == variant) return;
    variant_ = variant;
    restyle();
}

QPushButton& Tabs::addTab(const QString& value, const QString& label) {
    auto* button = new QPushButton(listHost_);
    detail::setAccess(*button, detail::Access::Tab);
    button->setText(label);
    button->setCheckable(true);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setProperty("shadcnTabValue", value);
    button->setProperty("shadcnRadius", 6);
    new detail::FocusRing(*button);
    entries_.append({value, button, nullptr});
    list_->addWidget(button);
    const QPointer<QPushButton> observed(button);
    connect(button, &QPushButton::clicked, this, [this, observed] {
        for (int candidate = 0; candidate < static_cast<int>(entries_.size()); ++candidate) {
            if (entries_.at(candidate).button == observed) {
                select(candidate, false);
                return;
            }
        }
    });
    button->installEventFilter(this);
    restyle();
    if (current_ < 0) select(0, false);
    updateTabStop();
    return *button;
}

void Tabs::addContent(const QString& value, QWidget& content) {
    const auto index = indexFor(value);
    if (index < 0) return;
    auto& entry = entries_[index];
    if (entry.content && entry.content != &content) {
        stack_->removeWidget(entry.content);
        if (entry.ownedContent) {
            entry.content->deleteLater();
        } else {
            entry.content->setParent(nullptr);
            entry.content->hide();
        }
    }
    content.setParent(stack_);
    stack_->addWidget(&content);
    entry.content = &content;
    entry.ownedContent = false;
    if (index == current_) stack_->setCurrentWidget(&content);
}

QWidget& Tabs::addContent(const QString& value) {
    auto* content = new QWidget(stack_);
    const auto index = indexFor(value);
    addContent(value, *content);
    if (index >= 0 && index < static_cast<int>(entries_.size())) entries_[index].ownedContent = true;
    return *content;
}

void Tabs::removeTab(const QString& value) {
    const auto index = indexFor(value);
    if (index < 0) return;
    auto entry = entries_.takeAt(index);
    if (entry.button) {
        list_->removeWidget(entry.button);
        entry.button->deleteLater();
    }
    if (entry.content) {
        stack_->removeWidget(entry.content);
        if (entry.ownedContent) {
            entry.content->deleteLater();
        } else {
            entry.content->setParent(nullptr);
            entry.content->hide();
        }
    }
    if (entries_.isEmpty()) current_ = -1;
    else {
        if (index < current_) --current_;
        const auto last = static_cast<int>(entries_.size()) - 1;
        current_ = std::clamp(current_, 0, last);
        select(std::min(current_, last), false);
    }
}

QString Tabs::currentValue() const {
    return current_ >= 0 && current_ < static_cast<int>(entries_.size())
               ? entries_.at(current_).value : QString{};
}

void Tabs::setCurrentValue(const QString& value) {
    const auto index = indexFor(value);
    if (index >= 0) select(index, true);
}

QStringList Tabs::values() const {
    QStringList result;
    for (const auto& entry : entries_) result.append(entry.value);
    return result;
}

QHBoxLayout& Tabs::list() { return *list_; }

void Tabs::setListVisible(bool visible) {
    if (listVisible_ == visible) return;
    listVisible_ = visible;
    // The host is hidden rather than the buttons, so the bar leaves the focus order
    // and the accessibility tree along with the space it occupied.
    if (auto* host = list_->parentWidget()) host->setVisible(visible);
    updateGeometry();
}

void Tabs::select(int index, bool focus) {
    if (index < 0 || index >= static_cast<int>(entries_.size())) return;
    const auto previousValue = currentValue();
    current_ = index;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        if (entries_.at(i).button) entries_.at(i).button->setChecked(i == current_);
    }
    if (entries_.at(current_).content) stack_->setCurrentWidget(entries_.at(current_).content);
    updateTabStop();
    if (focus && entries_.at(current_).button) entries_.at(current_).button->setFocus(Qt::TabFocusReason);
    if (previousValue != currentValue()) emit currentChanged(currentValue());
}

// Tab goes to the current tab and on into its content. The arrow keys go to the others.
void Tabs::updateTabStop() {
    const auto usable = [this](int i) { return entries_.at(i).button && entries_.at(i).button->isEnabled(); };
    int stop = std::max(current_, 0);
    if (stop < static_cast<int>(entries_.size()) && !usable(stop))
        for (stop = 0; stop < static_cast<int>(entries_.size()) && !usable(stop);) ++stop;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
        if (auto* button = entries_.at(i).button.data()) button->setFocusPolicy(i == stop ? Qt::StrongFocus : Qt::ClickFocus);
}

int Tabs::indexFor(const QString& value) const {
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
        if (entries_.at(i).value == value) return i;
    return -1;
}

void Tabs::restyle() {
    const auto dark = themeFor(*this).mode() == ColorMode::Dark;
    const auto line = variant_ == TabsListVariant::Line;
    const auto horizontal = orientation_ == Qt::Horizontal;
    const auto faded = [](QColor c, double opacity) {
        c.setAlphaF(static_cast<float>(static_cast<double>(c.alphaF()) * opacity));
        return c;
    };
    const auto foreground = colour(*this, Role::Foreground);
    const auto label = dark ? colour(*this, Role::MutedForeground) : faded(foreground, .6);
    auto fill = dark ? faded(colour(*this, Role::Input), .3) : colour(*this, Role::Background);
    auto border = dark ? colour(*this, Role::Input) : QColor(Qt::transparent);
    if (line) fill = border = Qt::transparent;
    list_->setDirection(horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    list_->setSpacing(line ? 4 : 0);
    // The line variant's tabs reach the edge of the list, where the underline sits.
    list_->setContentsMargins(3, 3, line && !horizontal ? 0 : 3, line && horizontal ? 0 : 3);
    listHost_->setStyleSheet(QStringLiteral("QWidget { background:%1; border-radius:8px; }")
                                 .arg(line ? QStringLiteral("transparent") : rgb(colour(*this, Role::Muted))));
    // A bar from edge to edge between two rules, with the current tab underlined.
    const auto bar = property("shadcnTabBar").toBool();
    if (bar) {
        list_->setSpacing(0);
        list_->setContentsMargins(0, 1, 0, 1);
        list_->setAlignment(Qt::AlignLeft);
        layout()->setSpacing(0);
        const auto rule = rgb(colour(*this, Role::Border));
        listHost_->setStyleSheet(QStringLiteral(".QWidget { border-top:1px solid %1; border-bottom:1px solid %1; }").arg(rule));
    }
    const auto edge = horizontal ? QStringLiteral("bottom") : QStringLiteral("right");
    const auto underline = line ? QStringLiteral("QPushButton { border-radius:0; border-%1:2px solid transparent; }"
                                                 "QPushButton:checked { border-%1:2px solid %2; }")
                                      .arg(edge, rgb(bar ? colour(*this, Role::Primary) : foreground)) +
                                      (bar ? QStringLiteral("QPushButton { border-top:none; border-left:none; border-right:none; padding:8px 16px; }") : QString())
                                : QString();
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        auto* button = entries_.at(i).button.data();
        if (!button) continue;
        button->setStyleSheet(QStringLiteral(
                                  "QPushButton { color:%1; background:transparent; border:1px solid transparent; "
                                  "border-radius:6px; padding:4px 8px; font-weight:500; text-align:%2; }"
                                  "QPushButton:hover { color:%3; }"
                                  "QPushButton:checked { color:%3; background:%4; border-color:%5; }"
                                  "QPushButton:disabled { color:%6; }")
                                  .arg(rgb(label), horizontal ? QStringLiteral("center") : QStringLiteral("left"),
                                       rgb(foreground), rgb(fill), rgb(border), rgb(faded(label, .5)))
                              + underline);
    }
}

bool Tabs::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::EnabledChange) updateTabStop();
    if (event->type() == QEvent::KeyPress) {
        auto* button = qobject_cast<QPushButton*>(watched);
        if (button) {
            auto* key = static_cast<QKeyEvent*>(event);
            const auto index = indexFor(button->property("shadcnTabValue").toString());
            if (index >= 0) {
                int target = -1;
                const auto rtl = layoutDirection() == Qt::RightToLeft;
                if (key->key() == Qt::Key_Home) {
                    for (int candidate = 0; candidate < static_cast<int>(entries_.size()); ++candidate) {
                        if (entries_.at(candidate).button && entries_.at(candidate).button->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                } else if (key->key() == Qt::Key_End) {
                    for (int candidate = static_cast<int>(entries_.size()) - 1; candidate >= 0; --candidate) {
                        if (entries_.at(candidate).button && entries_.at(candidate).button->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                }
                else if (orientation_ == Qt::Horizontal &&
                         (key->key() == Qt::Key_Right || key->key() == Qt::Key_Left)) {
                    const auto forward = (key->key() == Qt::Key_Right) != rtl;
                    target = nextEnabled([&] {
                        QList<QPointer<QPushButton>> result;
                        for (const auto& entry : entries_) result.append(entry.button);
                        return result;
                    }(), index, forward ? 1 : -1);
                } else if (orientation_ == Qt::Vertical &&
                           (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up)) {
                    target = nextEnabled([&] {
                        QList<QPointer<QPushButton>> result;
                        for (const auto& entry : entries_) result.append(entry.button);
                        return result;
                    }(), index, key->key() == Qt::Key_Down ? 1 : -1);
                }
                if (target >= 0) {
                    select(target, true);
                    event->accept();
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

ScrollArea::ScrollArea(QWidget* parent) : QScrollArea(parent) {
    setFrameStyle(QFrame::NoFrame);
    setWidgetResizable(true);
    setFocusPolicy(Qt::StrongFocus);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Scroll area"));
    new detail::FocusRing(*this);
    detail::refreshScrollBars(*this);
    observeTheme(*this, [this] { detail::refreshScrollBars(*this); });
}

void ScrollArea::setHorizontalScrollBarVisible(bool visible) {
    horizontalScrollBar()->setVisible(visible);
}

void ScrollArea::setVerticalScrollBarVisible(bool visible) {
    verticalScrollBar()->setVisible(visible);
}

ResizablePanelGroup::ResizablePanelGroup(Qt::Orientation orientation, QWidget* parent)
    : QSplitter(orientation, parent), orientation_(orientation) {
    setChildrenCollapsible(false);
    setOpaqueResize(true);
    // The handle is a pointer target and a keyboard target, so it needs a real target
    // area. 6px is far below the 24x24 minimum; the visible divider stays 4px and is
    // painted centred inside a wider handle, so the design reads the same.
    setHandleWidth(24);
    // No style sheet here, for the same reason the input field has none: a style
    // sheet gives this widget a style object of its own, so it would keep painting
    // the border colour it resolved at construction on a theme that has since moved.
    // The handle is a ResizableHandle that paints its own divider from theme roles,
    // so the sheet was covering painting that already followed the theme.
}

void ResizablePanelGroup::setOrientation(Qt::Orientation orientation) {
    if (orientation_ == orientation) return;
    orientation_ = orientation;
    QSplitter::setOrientation(orientation_);
}

void ResizablePanelGroup::addPanel(QWidget& panel) {
    panel.setParent(this);
    addWidget(&panel);
}

void ResizablePanelGroup::setPanelSizes(const QList<int>& sizes) {
    QList<int> native;
    native.reserve(sizes.size());
    for (const auto size : sizes) native.append(std::max(1, size));
    QSplitter::setSizes(native);
}

QList<int> ResizablePanelGroup::panelSizes() const { return QSplitter::sizes(); }

void ResizablePanelGroup::setHandleVisible(bool visible) {
    handleVisible_ = visible;
    setHandleWidth(visible ? 24 : 0);
}

void ResizablePanelGroup::setHandleGripVisible(bool visible) {
    handleGripVisible_ = visible;
    for (int index = 1; index < count(); ++index) {
        if (auto* splitterHandle = qobject_cast<ResizableHandle*>(handle(index))) {
            splitterHandle->gripVisible_ = visible;
            splitterHandle->update();
        }
    }
}

QSplitterHandle* ResizablePanelGroup::createHandle() {
    auto* splitterHandle = new ResizableHandle(orientation_, this);
    splitterHandle->gripVisible_ = handleGripVisible_;
    return splitterHandle;
}

ResizableHandle::ResizableHandle(Qt::Orientation orientation, QSplitter* parent)
    : QSplitterHandle(orientation, parent) {
    setFocusPolicy(Qt::StrongFocus);
    setCursor(orientation == Qt::Horizontal ? Qt::SplitHCursor : Qt::SplitVCursor);
    setAccessibleName(tr("Resize panels"));
    setAccessibleDescription(orientation == Qt::Horizontal ? tr("Drag or use the arrow keys to resize the panels side by side")
                                                          : tr("Drag or use the arrow keys to resize the panels top to bottom"));
    // This handle paints its own one-pixel divider and optional grip, so Qt's focus frame
    // is not drawn. Without a replacement the keyboard-reachable handle has no focus cue.
    new detail::FocusRing(*this);
}

void ResizableHandle::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour(*this, Role::Border));
    if (orientation() == Qt::Horizontal) {
        painter.fillRect(width() / 2, 0, 1, height(), colour(*this, Role::Border));
        if (gripVisible_)
            painter.drawRoundedRect(QRectF(width() / 2.0 - 2, height() / 2.0 - 12, 4, 24), 2, 2);
    } else {
        painter.fillRect(0, height() / 2, width(), 1, colour(*this, Role::Border));
        if (gripVisible_)
            painter.drawRoundedRect(QRectF(width() / 2.0 - 12, height() / 2.0 - 2, 24, 4), 2, 2);
    }
}

void ResizableHandle::keyPressEvent(QKeyEvent* event) {
    auto* owner = splitter();
    if (!owner || !isEnabled()) {
        QSplitterHandle::keyPressEvent(event);
        return;
    }

    const auto key = event->key();
    const bool horizontalArrow = key == Qt::Key_Left || key == Qt::Key_Right;
    const bool verticalArrow = key == Qt::Key_Up || key == Qt::Key_Down;
    if (!horizontalArrow && !verticalArrow && key != Qt::Key_Home && key != Qt::Key_End) {
        QSplitterHandle::keyPressEvent(event);
        return;
    }
    if ((orientation() == Qt::Horizontal && verticalArrow) ||
        (orientation() == Qt::Vertical && horizontalArrow)) {
        event->accept();
        return;
    }

    // Qt mirrors the handle's trailing edge in RTL, so preserve its width offset.
    int target = orientation() == Qt::Horizontal
                     ? x() + (owner->layoutDirection() == Qt::RightToLeft ? width() : 0)
                     : y();
    const int extent = orientation() == Qt::Horizontal ? owner->width() : owner->height();
    if (key == Qt::Key_Home) {
        target = orientation() == Qt::Horizontal && owner->layoutDirection() == Qt::RightToLeft
                     ? extent
                     : 0;
    } else if (key == Qt::Key_End) {
        target = orientation() == Qt::Horizontal && owner->layoutDirection() == Qt::RightToLeft
                     ? 0
                     : extent;
    } else if ((orientation() == Qt::Horizontal && horizontalArrow) ||
               (orientation() == Qt::Vertical && verticalArrow)) {
        const int step = std::max(1, extent / 20);
        const int direction = key == Qt::Key_Right || key == Qt::Key_Down ? 1 : -1;
        target += direction * step;
    }

    const int legalTarget = closestLegalPosition(target);
    moveSplitter(legalTarget);
    event->accept();
}

Sidebar::Sidebar(QWidget* parent)
    : QFrame(parent), headerHost_(new QWidget(this)), contentHost_(new QWidget(this)),
      footerHost_(new QWidget(this)), header_(new QVBoxLayout(headerHost_)),
      content_(new QVBoxLayout(contentHost_)), footer_(new QVBoxLayout(footerHost_)),
      animation_(new QVariantAnimation(this)) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->setSpacing(8);
    header_->setContentsMargins(0, 0, 0, 0);
    content_->setContentsMargins(0, 0, 0, 0);
    footer_->setContentsMargins(0, 0, 0, 0);
    // A rail's items stack from the top and the spare height is left below them.
    // Without this the layout shares the height between the items themselves, and
    // two of them in a tall window end up metres apart with nothing between them,
    // which is not a list. A stretch is not the answer here: one added first lands
    // above the items, and one added per item piles up between them.
    content_->setAlignment(Qt::AlignTop);
    footer_->setAlignment(Qt::AlignTop);
    outer->addWidget(headerHost_);
    outer->addWidget(contentHost_, 1);
    outer->addWidget(footerHost_);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setMinimumWidth(0);
    setMaximumWidth(expandedWidth_);
    setProperty("shadcnRadius", 10.0);
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const auto width = qMax(0, value.toInt());
        setMinimumWidth(width);
        setMaximumWidth(width);
        update();
    });
    updateWidth(false);
    observeTheme(*this, [this] { restyleItems(); });
}

void Sidebar::setSide(SidebarSide side) {
    if (side_ == side) return;
    side_ = side;
    update();
}

void Sidebar::setCollapsible(SidebarCollapsible mode) {
    if (collapsible_ == mode) return;
    collapsible_ = mode;
    if (mode == SidebarCollapsible::None) open_ = true;
    updateWidth(true);
}

void Sidebar::setVariant(SidebarVariant variant) {
    if (variant_ == variant) return;
    variant_ = variant;
    update();
}

void Sidebar::setOpen(bool open) {
    if (collapsible_ == SidebarCollapsible::None) open = true;
    if (open_ == open) return;
    open_ = open;
    updateWidth(true);
    emit openChanged(open_);
}

void Sidebar::toggle() { setOpen(!open_); }

void Sidebar::setExpandedWidth(int width) {
    expandedWidth_ = std::max(1, width);
    if (open_ && collapsible_ != SidebarCollapsible::Icon) updateWidth(false);
}

void Sidebar::setIconWidth(int width) {
    iconWidth_ = std::max(1, width);
    if (collapsible_ == SidebarCollapsible::Icon) updateWidth(false);
}

QVBoxLayout& Sidebar::header() { return *header_; }
QVBoxLayout& Sidebar::content() { return *content_; }
QVBoxLayout& Sidebar::footer() { return *footer_; }

namespace {
/// The style sheet for a menu button in a rail.
///
/// A resting item is transparent with no boundary, and only draws one when it is
/// hovered, focused or active. A permanent border turns a rail of navigation into
/// a stack of buttons, which is a different component wearing the same name.
QString sidebarMenuButtonSheet(const QWidget* rail, SidebarMenuVariant variant) {
    const auto background = variant == SidebarMenuVariant::Outline
                                ? rgb(colour(*rail, Role::Background))
                                : QStringLiteral("transparent");
    return QStringLiteral(
               "QPushButton { color:%1; background:%2; border:1px solid transparent; "
               "border-radius:6px; padding:4px 8px; text-align:left; }"
               "QPushButton:hover, QPushButton:checked { color:%3; background:%4; "
               "border-color:%4; }")
        .arg(rgb(colour(*rail, Role::SidebarForeground)), background,
             rgb(colour(*rail, Role::SidebarAccentForeground)),
             rgb(colour(*rail, Role::SidebarAccent)));
}

/// Builds one menu button, in the navigation or in the footer.
QPushButton& sidebarMenuButton(const QWidget* rail, QVBoxLayout* into, const QString& text, bool active,
                               SidebarMenuVariant variant, SidebarMenuSize size) {
    auto* button = new QPushButton(const_cast<QWidget*>(rail));
    detail::setAccess(*button, detail::Access::Current);
    button->setText(text);
    button->setCheckable(true);
    button->setChecked(active);
    button->setFocusPolicy(Qt::StrongFocus);
    // The label is kept as a property because an item with an icon clears its text,
    // and the accessible name still has to say what the item is.
    button->setProperty("shadcnSidebarText", text);
    button->setProperty("shadcnRadius", 6);
    new detail::FocusRing(*button);
    // The variant is kept so the rail can rebuild an item's sheet when the theme
    // moves, rather than repainting an item that is still wearing the old colours.
    button->setProperty("shadcnSidebarVariant", static_cast<int>(variant));
    const auto height = size == SidebarMenuSize::Sm ? 28 : size == SidebarMenuSize::Lg ? 48 : 32;
    // Fixed in both height and policy, and not merely a minimum height. A button with
    // only a minimum grows to fill whatever the rail has, and a layout that shares
    // spare space between expanding items then puts the fixed-height widget in the
    // middle of a much taller slot. Two items in a tall window end up metres apart
    // with nothing between them, and a rail of navigation stops looking like a list.
    button->setFixedHeight(height);
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    button->setStyleSheet(sidebarMenuButtonSheet(rail, variant));
    into->addWidget(button);
    return *button;
}
}  // namespace

QPushButton& Sidebar::addMenuButton(const QString& text, bool active,
                                    SidebarMenuVariant variant, SidebarMenuSize size) {
    return sidebarMenuButton(this, content_, text, active, variant, size);
}

QPushButton& Sidebar::addFooterMenuButton(const QString& text, bool active,
                                          SidebarMenuVariant variant, SidebarMenuSize size) {
    return sidebarMenuButton(this, footer_, text, active, variant, size);
}

void Sidebar::updateWidth(bool animate) {
    const auto target = collapsible_ == SidebarCollapsible::None
                            ? expandedWidth_
                            : collapsible_ == SidebarCollapsible::Icon
                                  ? (open_ ? expandedWidth_ : iconWidth_)
                                  : (open_ ? expandedWidth_ : 0);
    animation_->stop();
    // A rail that is collapsing to nothing is hidden, not merely narrow. A visible
    // widget of zero width still holds focus stops and still appears to assistive
    // technology, so a reader tabbing through the window would land on controls that
    // are not on screen and cannot be seen.
    //
    // The hide is immediate rather than deferred to the end of the slide. The rail
    // may still animate shut, but it leaves the focus order and the accessibility
    // tree at once: a reader who closes the rail should not be able to tab into it
    // while it is on its way out.
    if (target == 0) hide();
    else if (!isVisible()) show();
    if (!animate || motionDuration(*this, 200) == 0) {
        setMinimumWidth(target);
        setMaximumWidth(target);
        widthAmount_ = target == 0 ? 0 : 1;
        return;
    }
    const auto current = width();
    animation_->setDuration(motionDuration(*this, 200));
    animation_->setStartValue(current);
    animation_->setEndValue(target);
    animation_->start();
}

void Sidebar::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto fill = variant_ == SidebarVariant::Inset ? colour(*this, Role::Background)
                                                        : colour(*this, Role::Sidebar);
    const auto border = colour(*this, Role::SidebarBorder);
    rounded(painter, QRectF(rect()).adjusted(.5, .5, -.5, -.5), 10, fill, border);
}

void Sidebar::restyleItems() {
    for (auto* button : findChildren<QPushButton*>())
        if (button->property("shadcnSidebarVariant").isValid())
            button->setStyleSheet(sidebarMenuButtonSheet(
                this, static_cast<SidebarMenuVariant>(
                          button->property("shadcnSidebarVariant").toInt())));
    update();
}

SidebarProvider::SidebarProvider(QWidget* parent)
    : QWidget(parent), layout_(new QHBoxLayout(this)), content_(nullptr) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
    auto* contentHost = new QWidget(this);
    content_ = new QVBoxLayout(contentHost);
    content_->setContentsMargins(16, 16, 16, 16);
    content_->setSpacing(16);
    layout_->addWidget(contentHost, 1);
    installEventFilter(this);
    auto* shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_B), this);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut, &QShortcut::activated, this, [this] {
        if (shortcutEnabled_) toggleSidebar();
    });
}

void SidebarProvider::addSidebar(Sidebar& sidebar) {
    if (sidebars_.contains(&sidebar)) return;
    sidebar.setParent(this);
    const auto insertAtStart = sidebar.side() == SidebarSide::Left;
    layout_->insertWidget(insertAtStart ? 0 : layout_->count() - 1, &sidebar);
    sidebars_.append(&sidebar);
}

QList<Sidebar*> SidebarProvider::sidebars() const {
    QList<Sidebar*> result;
    for (const auto& sidebar : sidebars_) if (sidebar) result.append(sidebar.data());
    return result;
}

void SidebarProvider::setShortcutEnabled(bool enabled) { shortcutEnabled_ = enabled; }

void SidebarProvider::toggleSidebar() {
    for (const auto& sidebar : sidebars_) if (sidebar) sidebar->toggle();
}

QVBoxLayout& SidebarProvider::content() { return *content_; }

bool SidebarProvider::eventFilter(QObject* watched, QEvent* event) {
    if (watched == this && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (shortcutEnabled_ && key->key() == Qt::Key_B &&
            (key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
            toggleSidebar();
            event->accept();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

SidebarTrigger::SidebarTrigger(QWidget* parent) : Button({}, parent) {
    setVariant(Variant::Ghost);
    setButtonSize(ButtonSize::IconSm);
    setIcon(detail::glyph(detail::Glyph::PanelLeft));
    setAccessibleName(tr("Toggle sidebar"));
    connect(this, &Button::clicked, this, [this] {
        auto* ancestor = parentWidget();
        while (ancestor) {
            if (auto* provider = qobject_cast<SidebarProvider*>(ancestor)) {
                provider->toggleSidebar();
                return;
            }
            ancestor = ancestor->parentWidget();
        }
    });
}

void SidebarTrigger::mouseReleaseEvent(QMouseEvent* event) {
    Button::mouseReleaseEvent(event);
}

SidebarInset::SidebarInset(QWidget* parent) : QFrame(parent), content_(new QVBoxLayout(this)) {
    content_->setContentsMargins(16, 16, 16, 16);
    content_->setSpacing(16);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

NavigationMenu::NavigationMenu(QWidget* parent)
    : QFrame(parent), list_(new QHBoxLayout(this)),
      popup_(new QFrame(this, Qt::Popup | Qt::FramelessWindowHint)),
      popupLayout_(new QVBoxLayout(popup_)) {
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Main"));
    list_->setContentsMargins(0, 0, 0, 0);
    list_->setSpacing(2);
    popupLayout_->setContentsMargins(8, 8, 8, 8);
    popupLayout_->setSpacing(4);
    popup_->setVisible(false);
    popup_->setFocusPolicy(Qt::StrongFocus);
    popup_->installEventFilter(this);
    popup_->setFrameStyle(QFrame::NoFrame);
    popup_->setObjectName("shadcnNavigationPopup");
    popup_->setStyleSheet(navigationPopupSheet(*this));
    setMinimumHeight(36);
    observeTheme(*this, [this] {
        popup_->setStyleSheet(navigationPopupSheet(*this));
        for (auto& entry : entries_)
            if (entry.button)
                styleTrigger(*entry.button, *this, entry.button->isChecked(), entry.menu);
    });
}

QPushButton& NavigationMenu::createTrigger(const QString& text, const QString& value, bool menu) {
    auto* button = menu ? static_cast<QPushButton*>(new NavMenuTrigger(text, this))
                        : new QPushButton(text, this);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setProperty("shadcnNavigationValue", value.isEmpty() ? text : value);
    styleTrigger(*button, *this, false, menu);
    button->setProperty("shadcnRadius", 8);
    new detail::FocusRing(*button);
    entries_.append({button->property("shadcnNavigationValue").toString(), button, nullptr, menu});
    list_->addWidget(button);
    const QPointer<QPushButton> observed(button);
    connect(button, &QPushButton::clicked, this, [this, observed] {
        for (int candidate = 0; candidate < static_cast<int>(entries_.size()); ++candidate) {
            if (entries_.at(candidate).button == observed) {
                choose(candidate);
                return;
            }
        }
    });
    button->installEventFilter(this);
    return *button;
}

QPushButton& NavigationMenu::addLink(const QString& text, const QString& value) {
    return createTrigger(text, value, false);
}

QPushButton& NavigationMenu::addMenu(const QString& text, const QString& value) {
    return createTrigger(text, value, true);
}

void NavigationMenu::setMenuContent(const QString& value, QWidget& content) {
    for (int index = 0; index < static_cast<int>(entries_.size()); ++index) {
        auto& entry = entries_[index];
        if (entry.value != value || !entry.menu) continue;
        content.setParent(popup_);
        popupLayout_->addWidget(&content);
        entry.content = &content;
        content.setVisible(current_ == index && popup_->isVisible());
        return;
    }
}

void NavigationMenu::setCurrentValue(const QString& value) {
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
        if (entries_.at(i).value == value) choose(i);
}

QString NavigationMenu::currentValue() const {
    return current_ >= 0 && current_ < static_cast<int>(entries_.size())
               ? entries_.at(current_).value : QString{};
}

QHBoxLayout& NavigationMenu::list() { return *list_; }

void NavigationMenu::choose(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()) ||
        !entries_.at(index).button || !entries_.at(index).button->isEnabled()) return;
    const auto& entry = entries_.at(index);
    if (entry.menu) {
        if (current_ == index && popup_->isVisible()) {
            popup_->hide();
            return;
        }
        current_ = index;
        for (int candidate = 0; candidate < static_cast<int>(entries_.size()); ++candidate) {
            if (entries_.at(candidate).content)
                entries_.at(candidate).content->setVisible(candidate == current_);
        }
        popup_->adjustSize();
        const auto popupSize = popup_->sizeHint().expandedTo(QSize(220, 1));
        const auto anchor = entry.button->mapToGlobal(QPoint(0, entry.button->height()));
        const auto top = entry.button->mapToGlobal(QPoint(0, 0));
        auto* screen = QApplication::screenAt(anchor);
        if (!screen) screen = QApplication::primaryScreen();
        const auto available = screen ? screen->availableGeometry()
                                      : QRect(anchor, QSize(popupSize.width(), popupSize.height()));
        const auto maxX = std::max(available.left(), available.right() - popupSize.width() + 1);
        const auto maxY = std::max(available.top(), available.bottom() - popupSize.height() + 1);
        auto x = std::clamp(anchor.x(), available.left(), maxX);
        auto y = anchor.y();
        if (y + popupSize.height() > available.bottom() + 1) y = top.y() - popupSize.height();
        y = std::clamp(y, available.top(), maxY);
        popup_->setGeometry(x, y, popupSize.width(), popupSize.height());
        popup_->show();
        popup_->raise();
        popup_->setFocus(Qt::PopupFocusReason);
    } else {
        popup_->hide();
        current_ = index;
        for (auto& item : entries_)
            if (item.content) item.content->hide();
    }
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
        if (entries_.at(i).button) {
            entries_.at(i).button->setChecked(i == current_);
            if (!entries_.at(i).menu) entries_.at(i).button->setAccessibleDescription(i == current_ ? tr("Current page") : QString());
        }
    emit currentChanged(currentValue());
}

bool NavigationMenu::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        if (watched == popup_) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape) {
                popup_->hide();
                if (current_ >= 0 && current_ < static_cast<int>(entries_.size()) &&
                    entries_.at(current_).button) {
                    entries_.at(current_).button->setFocus(Qt::PopupFocusReason);
                }
                event->accept();
                return true;
            }
        }
        auto* button = qobject_cast<QPushButton*>(watched);
        if (button) {
            auto* key = static_cast<QKeyEvent*>(event);
            int index = -1;
            for (int candidate = 0; candidate < static_cast<int>(entries_.size()); ++candidate) {
                if (entries_.at(candidate).button == button) {
                    index = candidate;
                    break;
                }
            }
            if (index >= 0) {
                int target = -1;
                if (key->key() == Qt::Key_Home) {
                    for (int candidate = 0; candidate < static_cast<int>(entries_.size()); ++candidate) {
                        if (entries_.at(candidate).button && entries_.at(candidate).button->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                } else if (key->key() == Qt::Key_End) {
                    for (int candidate = static_cast<int>(entries_.size()) - 1; candidate >= 0; --candidate) {
                        if (entries_.at(candidate).button && entries_.at(candidate).button->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                }
                else if (key->key() == Qt::Key_Right || key->key() == Qt::Key_Left) {
                    const auto rtl = layoutDirection() == Qt::RightToLeft;
                    const auto forward = (key->key() == Qt::Key_Right) != rtl;
                    int candidate = index;
                    const auto count = static_cast<int>(entries_.size());
                    for (int steps = 0; steps < count; ++steps) {
                        candidate = (candidate + (forward ? 1 : -1) + count) % count;
                        if (entries_.at(candidate).button && entries_.at(candidate).button->isEnabled()) {
                            target = candidate;
                            break;
                        }
                    }
                }
                if (target >= 0 && entries_.at(target).button && entries_.at(target).button->isEnabled()) {
                    entries_.at(target).button->setFocus(Qt::TabFocusReason);
                    choose(target);
                    event->accept();
                    return true;
                }
                if (key->key() == Qt::Key_Escape && popup_->isVisible()) {
                    popup_->hide();
                    event->accept();
                    return true;
                }
            }
        }
    }
    return QFrame::eventFilter(watched, event);
}

Menubar::Menubar(QWidget* parent) : QMenuBar(parent) {
    setNativeMenuBar(false);
    setMouseTracking(true);
    setStyleSheet(menubarSheet(*this));
    observeTheme(*this, [this] { setStyleSheet(menubarSheet(*this)); });
}

void Menubar::paintEvent(QPaintEvent* event) {
    QMenuBar::paintEvent(event);
}

DropdownMenu::DropdownMenu(QWidget* parent) : QMenu(parent), radioGroup_(new QActionGroup(this)) {
    setWindowFlag(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setStyleSheet(menuStyle(*this));
    observeTheme(*this, [this] { setStyleSheet(menuStyle(*this)); });
    setSeparatorsCollapsible(false);
    radioGroup_->setExclusive(true);
}

QAction& DropdownMenu::addItem(const QString& text, const std::function<void()>& callback) {
    auto* action = QMenu::addAction(text);
    if (callback) connect(action, &QAction::triggered, this, [callback] { callback(); });
    return *action;
}

QAction& DropdownMenu::addCheckboxItem(const QString& text, bool checked,
                                       const std::function<void(bool)>& callback) {
    auto* action = QMenu::addAction(text);
    action->setCheckable(true);
    action->setChecked(checked);
    if (callback) connect(action, &QAction::toggled, this, callback);
    return *action;
}

QAction& DropdownMenu::addRadioItem(const QString& text, bool checked,
                                    const std::function<void()>& callback) {
    auto* action = QMenu::addAction(text);
    action->setCheckable(true);
    action->setChecked(checked);
    radioGroup_->addAction(action);
    if (callback) connect(action, &QAction::triggered, this, [callback] { callback(); });
    return *action;
}

QAction& DropdownMenu::addLabel(const QString& text) {
    auto* action = QMenu::addAction(text);
    action->setEnabled(false);
    return *action;
}

void DropdownMenu::addSeparatorLine() { addSeparator(); }

QMenu& DropdownMenu::addSubmenu(const QString& text) {
    auto* menu = new DropdownMenu(this);
    menu->setTitle(text);
    addMenu(menu);
    return *menu;
}

ContextMenu::ContextMenu(QWidget* parent) : DropdownMenu(parent) {}

void ContextMenu::attach(QWidget& target) {
    detach();
    target_ = &target;
    target.installEventFilter(this);
}

void ContextMenu::detach() {
    if (target_) target_->removeEventFilter(this);
    target_.clear();
}

void ContextMenu::popupAt(const QPoint& globalPosition) { popup(globalPosition); }

bool ContextMenu::eventFilter(QObject* watched, QEvent* event) {
    if (watched == target_ && event->type() == QEvent::ContextMenu) {
        auto* context = static_cast<QContextMenuEvent*>(event);
        popup(context->globalPos());
        context->accept();
        return true;
    }
    return DropdownMenu::eventFilter(watched, event);
}

Carousel::Carousel(Qt::Orientation orientation, QWidget* parent)
    : QFrame(parent), orientation_(orientation), stack_(new QStackedWidget(this)),
      previous_(new Button({}, this)), next_(new Button({}, this)) {
    auto* outer = new QBoxLayout(orientation == Qt::Horizontal ? QBoxLayout::LeftToRight
                                                                : QBoxLayout::TopToBottom,
                                 this);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Carousel"));
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(8);
    previous_->setVariant(Variant::Outline);
    previous_->setButtonSize(ButtonSize::Icon);
    previous_->setProperty("shadcnRadius", button_metrics(ButtonSize::Icon).height / 2);
    previous_->setIcon(detail::glyph(detail::Glyph::ChevronLeft));
    next_->setVariant(Variant::Outline);
    next_->setButtonSize(ButtonSize::Icon);
    next_->setProperty("shadcnRadius", button_metrics(ButtonSize::Icon).height / 2);
    next_->setIcon(detail::glyph(detail::Glyph::ChevronRight));
    previous_->setAccessibleName(tr("Previous slide"));
    next_->setAccessibleName(tr("Next slide"));
    if (orientation_ == Qt::Horizontal) {
        outer->addWidget(previous_);
        outer->addWidget(stack_, 1);
        outer->addWidget(next_);
    } else {
        outer->addWidget(previous_, 0, Qt::AlignHCenter);
        outer->addWidget(stack_, 1);
        outer->addWidget(next_, 0, Qt::AlignHCenter);
    }
    previous_->installEventFilter(this);
    next_->installEventFilter(this);
    connect(previous_, &Button::clicked, this, &Carousel::scrollPrevious);
    connect(next_, &Button::clicked, this, &Carousel::scrollNext);
    connect(stack_, &QStackedWidget::currentChanged, this, [this](int index) {
        current_ = index;
        updateButtons();
        if (index >= 0) detail::announce(*this, tr("Slide %1 of %2").arg(index + 1).arg(stack_->count()));
        emit currentChanged(index);
    });
    updateButtons();
}

void Carousel::setOrientation(Qt::Orientation orientation) {
    if (orientation_ == orientation) return;
    orientation_ = orientation;
    if (auto* outer = qobject_cast<QBoxLayout*>(layout())) {
        outer->setDirection(orientation_ == Qt::Horizontal ? QBoxLayout::LeftToRight
                                                           : QBoxLayout::TopToBottom);
    }
}

void Carousel::addSlide(QWidget& slide) {
    slide.setParent(stack_);
    stack_->addWidget(&slide);
    if (current_ < 0) setCurrentIndex(0);
    updateButtons();
}

void Carousel::removeSlide(QWidget& slide) {
    const auto index = stack_->indexOf(&slide);
    if (index < 0) return;
    stack_->removeWidget(&slide);
    slide.setParent(nullptr);
    slide.hide();
    if (stack_->count() == 0) current_ = -1;
    else setCurrentIndex(std::min(current_, stack_->count() - 1));
    updateButtons();
}

void Carousel::setCurrentIndex(int index) {
    if (index < 0 || index >= stack_->count()) return;
    stack_->setCurrentIndex(index);
}

void Carousel::scrollPrevious() {
    if (!canScrollPrevious()) return;
    setCurrentIndex(current_ - 1);
}

void Carousel::scrollNext() {
    if (!canScrollNext()) return;
    setCurrentIndex(current_ + 1);
}

bool Carousel::canScrollPrevious() const noexcept { return current_ > 0; }
bool Carousel::canScrollNext() const noexcept { return current_ >= 0 && current_ + 1 < stack_->count(); }

void Carousel::updateButtons() {
    const auto back = canScrollPrevious();
    const auto forward = canScrollNext();
    // At either end the button in use turns off. Pass focus to the other one first, so the
    // arrow keys keep working instead of focus leaving the carousel.
    auto* passTo = !forward && back && next_->hasFocus() ? previous_
                   : !back && forward && previous_->hasFocus() ? next_ : nullptr;
    if (passTo) {
        passTo->setEnabled(true);
        passTo->setFocus();
    }
    previous_->setEnabled(back);
    next_->setEnabled(forward);
}

bool Carousel::scrollWithKey(int key) {
    const auto horizontal = orientation_ == Qt::Horizontal;
    const auto back = horizontal ? Qt::Key_Left : Qt::Key_Up;
    const auto forward = horizontal ? Qt::Key_Right : Qt::Key_Down;
    if (key != back && key != forward) return false;
    const auto mirrored = horizontal && layoutDirection() == Qt::RightToLeft;
    if ((key == forward) != mirrored) scrollNext(); else scrollPrevious();
    return true;
}

bool Carousel::eventFilter(QObject* watched, QEvent* event) {
    // A focused button takes arrow keys for itself, to move focus to its neighbour.
    if (event->type() == QEvent::KeyPress && (watched == previous_ || watched == next_)
        && scrollWithKey(static_cast<QKeyEvent*>(event)->key())) return true;
    return QFrame::eventFilter(watched, event);
}

void Carousel::keyPressEvent(QKeyEvent* event) {
    if (scrollWithKey(event->key())) event->accept();
    else QFrame::keyPressEvent(event);
}

Pagination::Pagination(QWidget* parent) : QFrame(parent), layout_(new QHBoxLayout(this)) {
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Pagination"));
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(3);
    previousText_ = tr("Previous");
    nextText_ = tr("Next");
    rebuild();
}

void Pagination::setPageCount(int count) {
    const auto next = std::max(1, count);
    if (pageCount_ == next) return;
    pageCount_ = next;
    currentPage_ = std::min(currentPage_, pageCount_);
    rebuild();
}

void Pagination::setCurrentPage(int page) {
    const auto next = std::clamp(page, 1, pageCount_);
    if (currentPage_ == next) return;
    currentPage_ = next;
    rebuild();
    emit pageChanged(currentPage_);
}

void Pagination::setShowEllipsis(bool show) {
    if (showEllipsis_ == show) return;
    showEllipsis_ = show;
    rebuild();
}

void Pagination::setPreviousText(const QString& text) {
    if (previousText_ == text) return;
    previousText_ = text;
    rebuild();
}

void Pagination::setNextText(const QString& text) {
    if (nextText_ == text) return;
    nextText_ = text;
    rebuild();
}

void Pagination::rebuild() {
    // The button in use may be one of these, so they stay until there is another to take over.
    QWidgetList replaced;
    while (layout_->count() > 0) {
        auto* item = layout_->takeAt(0);
        if (auto* widget = item->widget()) replaced << widget;
        delete item;
    }
    auto* held = window()->focusWidget();
    if (!replaced.contains(held)) held = nullptr;
    Button* current = nullptr;
    const auto addPage = [this, &current](int page) {
        auto* button = new Button(QString::number(page), this);
        button->setButtonSize(ButtonSize::IconSm);
        button->setVariant(page == currentPage_ ? Variant::Outline : Variant::Ghost);
        button->setAccessibleName(tr("Go to page %1").arg(page));
        if (page == currentPage_) {
            button->setAccessibleDescription(tr("Current page"));
            current = button;
        }
        connect(button, &Button::clicked, this, [this, page] { setCurrentPage(page); });
        layout_->addWidget(button);
    };
    auto* previous = new Button(previousText_, this);
    previous->setVariant(Variant::Ghost);
    previous->setButtonSize(ButtonSize::Sm);
    previous->setEnabled(currentPage_ > 1);
    previous->setAccessibleName(tr("Go to previous page"));
    connect(previous, &Button::clicked, this, [this] { setCurrentPage(currentPage_ - 1); });
    layout_->addWidget(previous);

    if (!showEllipsis_ || pageCount_ <= 7) {
        for (int page = 1; page <= pageCount_; ++page) addPage(page);
    } else {
        addPage(1);
        if (currentPage_ > 4) {
            auto* ellipsis = new QLabel(QString::fromUtf8("…"), this);
            ellipsis->setAccessibleName(tr("More pages"));
            layout_->addWidget(ellipsis);
        }
        const auto first = std::max(2, currentPage_ - 1);
        const auto last = std::min(pageCount_ - 1, currentPage_ + 1);
        for (int page = first; page <= last; ++page) addPage(page);
        if (currentPage_ < pageCount_ - 3) {
            auto* ellipsis = new QLabel(QString::fromUtf8("…"), this);
            ellipsis->setAccessibleName(tr("More pages"));
            layout_->addWidget(ellipsis);
        }
        addPage(pageCount_);
    }
    auto* next = new Button(nextText_, this);
    next->setVariant(Variant::Ghost);
    next->setButtonSize(ButtonSize::Sm);
    next->setEnabled(currentPage_ < pageCount_);
    next->setAccessibleName(tr("Go to next page"));
    connect(next, &Button::clicked, this, [this] { setCurrentPage(currentPage_ + 1); });
    layout_->addWidget(next);
    if (held) {
        auto* successor = held->accessibleName() == previous->accessibleName() && previous->isEnabled() ? previous
                          : held->accessibleName() == next->accessibleName() && next->isEnabled()       ? next
                                                                                                        : current;
        successor->show();
        successor->setFocus();
    }
    for (auto* widget : std::as_const(replaced)) {
        widget->hide();
        widget->deleteLater();
    }
    detail::tabInLayoutOrder(*this);
}

} // namespace shadcn
