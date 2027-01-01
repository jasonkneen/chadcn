// SPDX-License-Identifier: MIT
// Design source: Werk page, panel-header, settings-group, app-rail, window-bar,
// machine-switch and the mobile primitives, rows, workspaces and sheet.
#include <shadcn/werk_layout.hpp>

#include <shadcn/navigation.hpp>
#include <shadcn/werk_icons.hpp>

#include "accessibility.hpp"
#include "focus_ring.hpp"
#include "surface_paint.hpp"
#include "kept_colour.hpp"

#include <QContextMenuEvent>
#include <QHash>
#include <QIconEngine>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QWindow>

#include <algorithm>
#include <utility>

namespace shadcn {

WebArtifact::WebArtifact(QWidget* parent) : QWidget(parent) {
    frame_.setSingleShot(true);
    frame_.setInterval(40);
    connect(&frame_, &QTimer::timeout, this, [this] {
        if (isVisible() && !snapshot_.isEmpty()) present(snapshot_);
    });
}

void WebArtifact::publish(QJsonObject snapshot) {
    if (snapshot_ == snapshot) return;
    snapshot_ = std::move(snapshot);
    if (isVisible() && !frame_.isActive()) frame_.start();
}

void WebArtifact::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    frame_.start();
}

void WebArtifact::hideEvent(QHideEvent* e) {
    frame_.stop();
    suspend();
    QWidget::hideEvent(e);
}

namespace {

QColor ink(const QWidget& widget, Role role) {
    return detail::ringColor(detail::ringTheme(widget), role);
}

QFont type(const QWidget& widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget.font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

// QToolTip auto-detects rich text, and Qt button/menu labels interpret ampersands.
QString tip(const QString& text) {
    if (!text.contains('<')) return text;
    return QStringLiteral("<span>%1</span>").arg(text.toHtmlEscaped().replace("\n", "<br>"));
}

QString literal(QString text) { return text.replace("&", "&&"); }

void colourLabel(QLabel& label, Role role) {
    detail::keepColour(label, label, QPalette::WindowText,
                       [role](const QWidget& widget) { return ink(widget, role); });
}

class ElidedLabel final : public QLabel {
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }
protected:
    void paintEvent(QPaintEvent* event) override {
        if (fontMetrics().horizontalAdvance(text()) <= width()) return QLabel::paintEvent(event);
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(rect(), Qt::AlignLeading | Qt::AlignVCenter | Qt::TextSingleLine,
                         fontMetrics().elidedText(text(), Qt::ElideRight, width()));
    }
};

QLabel* label(QWidget* owner, int size, QFont::Weight weight, Role role, bool wrap = true) {
    QLabel* result = wrap ? new QLabel(owner) : new ElidedLabel(owner);
    result->setTextFormat(Qt::PlainText);
    result->setFont(type(*owner, size, weight));
    result->setWordWrap(wrap);
    colourLabel(*result, role);
    result->hide();
    return result;
}

void put(QLabel& target, const QString& text) {
    target.setText(text);
    target.setVisible(!text.isEmpty());
}

class Counter final : public QLabel {
public:
    Counter(QWidget* owner, bool segment) : QLabel(owner), segment_(segment) {
        setTextFormat(Qt::PlainText);
        setFont(type(*owner, 11));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAlignment(Qt::AlignCenter);
        colourLabel(*this, Role::SecondaryForeground);
        hide();
    }
    QSize sizeHint() const override { return {std::max(17, fontMetrics().horizontalAdvance(text()) + 8), 17}; }
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent* event) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(segment_ ? detail::ringAlpha(palette().color(foregroundRole()), .09) : ink(*this, Role::Secondary));
        const auto radius = std::min(6., detail::ringTheme(*this).smallRadius());
        painter.drawRoundedRect(rect(), radius, radius);
        painter.end();
        QLabel::paintEvent(event);
    }
private:
    bool segment_;
};

QLabel* counter(QWidget* owner, bool segment = false) { return new Counter(owner, segment); }

QVBoxLayout* column(QWidget* owner, int gap) {
    auto* layout = new QVBoxLayout(owner);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(gap);
    return layout;
}

QHBoxLayout* line(int gap = 8) {
    auto* layout = new QHBoxLayout;
    layout->setSpacing(gap);
    return layout;
}

// A group of edits can outgrow a stacked row too. Measure before laying
// out the card so the next divider always clears the last control.
class RowControls final : public QHBoxLayout {
public:
    RowControls() { setSpacing(8); }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        if (wraps(width)) return column({0, 0, width, 0}, false);
        return QHBoxLayout::hasHeightForWidth() ? QHBoxLayout::heightForWidth(width) : sizeHint().height();
    }
    int minimumHeightForWidth(int width) const override { return heightForWidth(width); }
    void setGeometry(const QRect& area) override {
        if (!wraps(area.width())) return QHBoxLayout::setGeometry(area);
        QLayout::setGeometry(area);
        column(area, true);
    }
    bool wraps(int width) const {
        int edits = 0, room = 0;
        for (int i = 0; i < count(); ++i) {
            auto* item = itemAt(i);
            if (item->isEmpty()) continue;
            const bool edit = qobject_cast<Input*>(item->widget());
            if (edit) ++edits;
            if (room) room += spacing();
            room += edit ? std::min(144, item->sizeHint().width()) : item->sizeHint().width();
        }
        return edits > 1 && room > width;
    }
private:
    int column(const QRect& area, bool apply) const {
        int y = 0;
        for (int i = 0; i < count(); ++i) {
            auto* item = itemAt(i);
            if (item->isEmpty()) continue;
            if (y) y += spacing();
            const int width = std::min(area.width(), item->expandingDirections().testFlag(Qt::Horizontal)
                ? item->maximumSize().width() : item->sizeHint().width());
            const int height = item->hasHeightForWidth() ? item->heightForWidth(width) : item->sizeHint().height();
            if (apply) item->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), area,
                                                            {area.x(), area.y() + y, width, height}));
            y += height;
        }
        return y;
    }
};

// Direct child layouts, not clipping wrapper widgets. Measure at the actual
// container width so parent layouts can reserve the second line *before* resize.
class ResponsivePair final : public QHBoxLayout {
public:
    ResponsivePair(QLayout* first, QLayout* second, int basis, int gap, int lineGap,
                   bool section = false)
        : first_(first), second_(second), basis_(basis), gap_(gap), lineGap_(lineGap),
          section_(section) {
        setSpacing(gap);
        addLayout(first);
        addLayout(second);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return place({0, 0, width, 0}, false); }
    int minimumHeightForWidth(int width) const override { return heightForWidth(width); }
    QSize minimumSize() const override {
        return first_->minimumSize().expandedTo(second_->minimumSize());
    }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        place(rect, true);
    }
private:
    static int heightAt(QLayout* layout, int width) {
        if (layout->isEmpty()) return 0;
        if (layout->hasHeightForWidth()) return layout->heightForWidth(width);
        return layout->sizeHint().height();
    }
    int place(const QRect& area, bool apply) const {
        const int width = std::max(0, area.width());
        int controls = second_->sizeHint().width();
        const bool both = !first_->isEmpty() && !second_->isEmpty();
        int basis = basis_;
        // An expanding input can give up width before pushing it onto a new line.
        if (both && !section_ && second_->expandingDirections().testFlag(Qt::Horizontal)
            && second_->minimumSize().width() < controls) {
            basis = std::min(basis, first_->sizeHint().width());
            controls = std::clamp(width - first_->sizeHint().width() - gap_, second_->minimumSize().width(), controls);
        }
        const auto* row = dynamic_cast<RowControls*>(second_);
        const bool stacked = both && (section_ ? width < std::max(768, basis + gap_ + second_->minimumSize().width())
                                               : width < std::max(basis, first_->minimumSize().width()) + gap_ + controls ||
                                                 (row && row->wraps(controls)));
        const int firstWidth = !both || stacked ? width : (section_ ? basis : width - gap_ - controls);
        const int offset = both ? (stacked ? 0 : firstWidth + gap_)
                                : (section_ || second_->isEmpty() ? 0 : std::max(0, width - controls));
        // Once the controls move below their label they have the full line.
        // The side-by-side calculation may have shrunk them to their minimum.
        const bool expand = section_ || (stacked && second_->expandingDirections().testFlag(Qt::Horizontal));
        const int secondWidth = expand ? width - offset : std::min(controls, width - offset);
        const int h1 = heightAt(first_, firstWidth);
        const int h2 = heightAt(second_, secondWidth);
        const int height = stacked ? h1 + lineGap_ + h2 : std::max(h1, h2);
        if (apply) {
            const auto direction = parentWidget()->layoutDirection();
            const int top = area.y() + (section_ ? 0 : std::max(0, area.height() - height) / 2);
            const int y1 = stacked || section_ ? top : top + (height - h1) / 2;
            const int y2 = stacked ? top + h1 + lineGap_ : top + (section_ ? 0 : (height - h2) / 2);
            first_->setGeometry(QStyle::visualRect(direction, area, {area.x(), y1, firstWidth, h1}));
            second_->setGeometry(QStyle::visualRect(direction, area, {area.x() + offset, y2, secondWidth, h2}));
        }
        return height;
    }
    QLayout* first_;
    QLayout* second_;
    int basis_, gap_, lineGap_;
    bool section_;
};

QRect visual(const QWidget& widget, const QRect& logical) {
    return QStyle::visualRect(widget.layoutDirection(), widget.rect(), logical);
}

void drawDot(QPainter& painter, const QWidget& owner, const QPoint& center, bool halo = false) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    if (halo) {
        painter.setBrush(ink(owner, Role::Card));
        painter.drawEllipse(center, 5, 5);
    }
    painter.setBrush(ink(owner, Role::Primary));
    painter.drawEllipse(center, 3, 3);
}

QIcon arrow(bool pointsLeft) {
    return pointsLeft ? werkIcon("chevron-left") : werkIcon("chevron-right");
}

// Bottom docking uses the same tintable panel glyph, turned toward the bottom edge.
class BottomPanelIcon final : public QIconEngine {
public:
    QIconEngine* clone() const override { return new BottomPanelIcon; }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        painter->save();
        painter->translate(QRectF(rect).center());
        painter->rotate(-90);
        werkIcon("panel-left").paint(painter, {-rect.height() / 2, -rect.width() / 2, rect.height(), rect.width()},
                                     Qt::AlignCenter, mode, state);
        painter->restore();
    }
};

QList<NavigationItem> destinations(const QList<NavigationItem>& supplied) {
    QSet<QString> seen;
    QList<NavigationItem> result;
    for (auto item : supplied) {
        if (item.id.isEmpty() || seen.contains(item.id)) continue;
        seen.insert(item.id);
        if (item.label.isEmpty()) item.label = item.id;
        result.append(std::move(item));
    }
    return result;
}

int indexOf(const QList<NavigationItem>& items, const QString& id) {
    for (int i = 0; i < items.size(); ++i)
        if (items[i].id == id) return i;
    return -1;
}

QString selection(const QList<NavigationItem>& items, const QString& preferred) {
    QString fallback;
    for (const auto& item : items) {
        if (!item.enabled) continue;
        if (item.id == preferred) return preferred;
        if (fallback.isEmpty()) fallback = item.id;
    }
    return fallback;
}

// Reuse surviving rows (and their focus, tab extras and signal connections) when
// the caller supplies a fresh snapshot or reorders the list.
template<class Row, class Create>
void reconcile(QBoxLayout& layout, QList<NavigationItem>& items, QList<Row*>& rows,
               const QList<NavigationItem>& supplied, Create create) {
    QHash<QString, Row*> old;
    for (int i = 0; i < items.size(); ++i) {
        layout.removeWidget(rows[i]);
        old.insert(items[i].id, rows[i]);
    }
    items = destinations(supplied);
    rows.clear();
    for (const auto& item : std::as_const(items)) {
        auto* row = old.take(item.id);
        if (!row) row = create(item.id);
        layout.addWidget(row);
        rows.append(row);
    }
    for (auto* row : std::as_const(old)) {
        row->setEnabled(false);
        row->hide();
        row->deleteLater();
    }
}

QString monogram(const QString& name) {
    QTextBoundaryFinder grapheme(QTextBoundaryFinder::Grapheme, name);
    return name.left(grapheme.toNextBoundary()).toUpper();
}

} // namespace

class NavigationStrip::StripButton final : public Button {
public:
    StripButton(Kind kind, QWidget* parent) : Button({}, parent), kind_(kind) {
        setVariant(Variant::Ghost);
        setCursor(Qt::PointingHandCursor);
        setCheckable(true);
        detail::setAccess(*this, kind == Kind::Tabs ? detail::Access::Tab : detail::Access::Current);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (kind == Kind::Rail) return;
        auto* row = new QHBoxLayout(this);
        row->addStretch();
        graphic_ = new QWidget(this);
        graphic_->setAttribute(Qt::WA_TransparentForMouseEvents);
        row->addWidget(graphic_);
        title_ = label(this, 12, QFont::Medium, Role::MutedForeground, false);
        count_ = counter(this, true);
        extra = line(4);
        title_->setAttribute(Qt::WA_TransparentForMouseEvents);
        count_->setAttribute(Qt::WA_TransparentForMouseEvents);
        row->addWidget(title_);
        row->addLayout(extra);
        row->addWidget(count_);
        row->addStretch();
        connect(this, &Button::toggled, this, [this] { updateInk(); });
    }
    void configure(const NavigationItem& item, bool captions, bool inlineLabels, bool narrow) {
        item_ = item;
        captions_ = captions;
        inlineLabels_ = inlineLabels;
        setEnabled(item.enabled);
        setAccessibleName(item.label);
        QStringList details;
        if (item.count >= 0) details << QString::number(item.count);
        if (!item.attention.isEmpty()) details << item.attention;
        setAccessibleDescription(details.join(QStringLiteral(" · ")));
        details.prepend(item.label);
        setToolTip(tip(details.join(QStringLiteral(" · "))));
        if (title_) {
            const bool mobile = kind_ == Kind::Bottom;
            const int padding = mobile ? 5 : narrow ? 4 : 9;
            layout()->setContentsMargins(padding, 0, padding, 0);
            layout()->setSpacing(mobile ? 6 : narrow ? 3 : 5);
            const bool iconOnly = kind_ == Kind::Tabs && !captions && !item.icon.isNull();
            const int size = mobile || iconOnly ? 16 : 14;
            graphic_->setFixedSize(size, size);
            graphic_->setVisible(!item.icon.isNull());
            put(*title_, iconOnly ? QString{} : item.caption.isEmpty() ? item.label : item.caption);
            put(*count_, item.count >= 0 ? QString::number(item.count) : QString{});
            updateInk();
        }
        updateGeometry();
        update();
    }
    QSize sizeHint() const override {
        if (kind_ == Kind::Rail) {
            if (!captions_) return {32, 32};
            if (!inlineLabels_) return {64, 72};
            const QFontMetrics fm(type(*this, 13, QFont::DemiBold));
            return {std::max(32, fm.horizontalAdvance(item_.label) + 16), 32};
        }
        if (kind_ == Kind::Bottom) return {120, 38};
        return layout()->sizeHint().expandedTo({0, 26});
    }
    QSize minimumSizeHint() const override {
        if (kind_ != Kind::Rail) return layout()->minimumSize().expandedTo({32, sizeHint().height()});
        return {32, sizeHint().height()};
    }
    QHBoxLayout* extra = nullptr;
protected:
    // Selection is committed once by the strip, never toggled off on a second click.
    void nextCheckState() override {}
    bool event(QEvent* event) override {
        const auto result = Button::event(event);
        if (title_ && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) updateInk();
        return result;
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) painter.setOpacity(.45);
        const bool hot = isEnabled() && (underMouse() || isDown());
        const auto& theme = detail::ringTheme(*this);
        const auto radius = theme.surfaces().smallRadius >= 0 ? theme.smallRadius() : std::max(0., theme.radius() - 2);
        painter.setPen(Qt::NoPen);
        if (kind_ != Kind::Rail) {
            if (isChecked()) {
                const bool dark = theme.mode() == ColorMode::Dark;
                const auto input = ink(*this, Role::Input);
                const auto& style = theme.surfaces();
                const auto fill = dark && !style.outlined ? detail::ringAlpha(input, .3) : ink(*this, Role::Background);
                detail::paintSurface(painter, rect(), radius, fill, dark || style.outlined ? input : QColor(Qt::transparent), style.borderWidth);
            }
            painter.setPen(ink(*this, isChecked() || hot ? Role::Foreground : Role::MutedForeground));
            if (!item_.icon.isNull()) item_.icon.paint(&painter, graphic_->geometry());
            if (!item_.attention.isEmpty()) drawDot(painter, *this, visual(*this, {width() - 6, 6, 1, 1}).topLeft());
            return;
        }
        if (hot || isChecked()) {
            const auto& style = theme.surfaces();
            const auto shadow = isChecked() ? style.xs : HardShadow{};
            detail::paintSurface(painter, detail::surfaceFace(rect(), shadow), radius,
                                 ink(*this, isChecked() ? Role::Primary : Role::Accent), ink(*this, Role::Border),
                                 isChecked() && style.outlined ? style.borderWidth : 0, shadow);
        }
        painter.setPen(ink(*this, isChecked() ? Role::PrimaryForeground : Role::Foreground));
        const QRect tile(0, 0, width(), 32);
        if (item_.icon.isNull() || (inlineLabels_ && captions_)) {
            painter.setFont(type(*this, 13, QFont::DemiBold));
            const auto text = inlineLabels_ && captions_ ? item_.label : monogram(item_.label);
            painter.drawText(tile, Qt::AlignCenter, painter.fontMetrics().elidedText(text, Qt::ElideRight, width() - 4));
        } else {
            item_.icon.paint(&painter, {width() / 2 - 8, 8, 16, 16});
        }
        if (captions_ && !inlineLabels_) {
            painter.setFont(type(*this, 11, QFont::Medium));
            const auto& caption = item_.caption.isEmpty() ? item_.label : item_.caption;
            painter.drawText(QRect(4, 37, width() - 8, 30), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWrapAnywhere, caption);
        }
        const int edge = width() - 4;
        if (!item_.attention.isEmpty()) {
            drawDot(painter, *this, visual(*this, {edge, 4, 1, 1}).topLeft(), true);
        } else if (item_.count > 0) {
            const auto badge = item_.count > 99 ? QStringLiteral("99+") : QString::number(item_.count);
            painter.setFont(type(*this, 10, QFont::DemiBold));
            const int w = std::max(15, painter.fontMetrics().horizontalAdvance(badge) + 7);
            const auto box = visual(*this, {std::min(edge - w / 2, width() - w - 1), tile.y(), w, 15});
            painter.setPen(QPen(ink(*this, Role::Card), 1));
            painter.setBrush(ink(*this, Role::Primary));
            painter.drawRoundedRect(box, 7.5, 7.5);
            painter.setPen(ink(*this, Role::PrimaryForeground));
            painter.drawText(box, Qt::AlignCenter, badge);
        }
    }
private:
    void updateInk() {
        const auto role = isChecked() || underMouse() ? Role::Foreground : Role::MutedForeground;
        colourLabel(*title_, role);
        colourLabel(*count_, role);
    }
    Kind kind_;
    NavigationItem item_;
    bool captions_ = false;
    bool inlineLabels_ = false;
    QWidget* graphic_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* count_ = nullptr;
};

NavigationStrip::NavigationStrip(Kind kind, QWidget* parent)
    : QFrame(parent), kind_(kind), outer_(column(this, 0)),
      strip_(new QBoxLayout(kind == Kind::Rail ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight)) {
    detail::setAccess(*this, kind == Kind::Tabs ? detail::Access::TabList : detail::Access::Group);
    captions_ = kind == Kind::Tabs;
    strip_->setContentsMargins(0, 0, 0, 0);
    strip_->setSpacing(kind == Kind::Rail ? 4 : 0);
    if (kind == Kind::Rail) {
        auto* viewport = new ScrollArea(this);
        viewport->setFocusPolicy(Qt::NoFocus);
        viewport->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* list = new QWidget;
        list->setLayout(strip_);
        strip_->setAlignment(Qt::AlignTop);
        viewport->setWidget(list);
        list->setAutoFillBackground(false);
        viewport->viewport()->setAutoFillBackground(false);
        viewport->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        outer_->addWidget(viewport, 1);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        setFixedWidth(47);
    } else {
        outer_->addLayout(strip_);
        outer_->setContentsMargins(3, 3, 3, 3);
        setSizePolicy(kind == Kind::Tabs ? QSizePolicy::Maximum : QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
}

void NavigationStrip::setItems(const QList<NavigationItem>& items) {
    reconcile(*strip_, items_, buttons_, items, [this](const QString& id) {
        auto* button = new StripButton(kind_, strip_->parentWidget());
        button->installEventFilter(this);
        connect(button, &Button::clicked, this, [this, id] {
            QPointer<NavigationStrip> guard(this);
            setCurrentValue(id);
            if (guard) emit activated(id);
        });
        return button;
    });
    if (kind_ == Kind::Rail) showCaptions(captions_, inlineLabels_);
    else for (int i = 0; i < buttons_.size(); ++i) refresh(i);
    select(selection(items_, current_));
}

void NavigationStrip::addItem(const NavigationItem& item) {
    if (item.id.isEmpty() || button(item.id)) return;
    auto next = items_;
    next.append(item);
    setItems(next);
}

void NavigationStrip::removeItem(const QString& id) {
    const int i = indexOf(items_, id);
    if (i < 0) return;
    auto next = items_;
    next.removeAt(i);
    setItems(next);
}

QAbstractButton* NavigationStrip::button(const QString& id) const {
    return buttons_.value(indexOf(items_, id));
}

void NavigationStrip::refresh(int index) {
    buttons_[index]->configure(items_[index], captions_, inlineLabels_, narrow_);
}

void NavigationStrip::select(const QString& id) {
    const bool changed = current_ != id;
    current_ = id;
    for (int i = 0; i < items_.size(); ++i) {
        const bool current = items_[i].id == id;
        buttons_[i]->setChecked(current);
        buttons_[i]->setFocusPolicy(current ? Qt::StrongFocus : Qt::ClickFocus);
    }
    if (kind_ == Kind::Rail) {
        if (auto* active = button(id))
            findChild<ScrollArea*>(Qt::FindDirectChildrenOnly)->ensureWidgetVisible(active, 0, 4);
    }
    if (changed) emit currentChanged(id);
}

void NavigationStrip::setCurrentValue(const QString& id) {
    const int i = indexOf(items_, id);
    if (i >= 0 && items_[i].enabled && id != current_) select(items_[i].id);
}

void NavigationStrip::setCount(const QString& id, int count) {
    const int i = indexOf(items_, id);
    if (i < 0) return;
    items_[i].count = count;
    refresh(i);
}

void NavigationStrip::setAttention(const QString& id, const QString& text) {
    const int i = indexOf(items_, id);
    if (i < 0) return;
    items_[i].attention = text;
    refresh(i);
}

void NavigationStrip::setItemEnabled(const QString& id, bool enabled) {
    const int i = indexOf(items_, id);
    if (i < 0 || items_[i].enabled == enabled) return;
    items_[i].enabled = enabled;
    refresh(i);
    select(selection(items_, current_));
}

void NavigationStrip::showCaptions(bool visible, bool inlineLabels) {
    captions_ = visible;
    inlineLabels_ = inlineLabels;
    int span = 32;
    for (int i = 0; i < buttons_.size(); ++i) {
        refresh(i);
        span = std::max(span, buttons_[i]->sizeHint().width());
    }
    if (kind_ == Kind::Rail) setFixedWidth(std::min(144, span) + (narrow_ ? 9 : 15));
}

void NavigationStrip::setNarrow(bool narrow) {
    narrow_ = narrow;
    if (kind_ == Kind::Rail) {
        outer_->setContentsMargins(narrow ? QMargins(4, 6, 5, 6) : QMargins(7, 7, 8, 7));
        showCaptions(captions_, inlineLabels_);
    } else {
        setSizePolicy(narrow ? QSizePolicy::Expanding : QSizePolicy::Maximum, QSizePolicy::Fixed);
        for (int i = 0; i < buttons_.size(); ++i) refresh(i);
    }
}

bool NavigationStrip::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::KeyPress) return QFrame::eventFilter(watched, event);
    const auto* key = static_cast<QKeyEvent*>(event);
    if (key->modifiers() != Qt::NoModifier) return false;
    const int n = static_cast<int>(buttons_.size());
    int i = 0;
    while (i < n && buttons_[i] != watched) ++i;
    if (i == n) return false;
    const bool rail = kind_ == Kind::Rail;
    const int next = rail ? Qt::Key_Down : isRightToLeft() ? Qt::Key_Left : Qt::Key_Right;
    const int previous = rail ? Qt::Key_Up : isRightToLeft() ? Qt::Key_Right : Qt::Key_Left;
    int step = 1;
    if (key->key() == Qt::Key_Home) i = -1;
    else if (key->key() == Qt::Key_End) { i = n; step = -1; }
    else if (key->key() == previous) step = -1;
    else if (key->key() != next) return false;
    for (int tried = 0; tried < n; ++tried) {
        i = (i + step + n) % n;
        if (buttons_[i]->isEnabled() && !buttons_[i]->isHidden()) {
            buttons_[i]->setFocus(Qt::TabFocusReason);
            break;
        }
    }
    return true;
}

void NavigationStrip::paintEvent(QPaintEvent* event) {
    QFrame::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const auto radius = detail::ringTheme(*this).radius();
    if (kind_ == Kind::Rail) {
        if (property("shadcnSharedEdge").toBool()) return;
        painter.setBrush(detail::ringAlpha(ink(*this, Role::Muted), .42));
        painter.drawRoundedRect(visual(*this, rect().adjusted(0, -qRound(radius), qRound(radius), 0)), radius, radius);
        const auto w = qRound(detail::ringTheme(*this).surfaces().dividerWidth);
        painter.fillRect(visual(*this, {width() - w, 0, w, height()}), ink(*this, Role::Border));
    } else {
        painter.setBrush(ink(*this, Role::Muted));
        painter.drawRoundedRect(rect().adjusted(0, 0, 0, 3 - outer_->contentsMargins().bottom()), radius, radius);
    }
}

AppRail::AppRail(QWidget* parent)
    : NavigationStrip(Kind::Rail, parent), header_(column(nullptr, 4)), footer_(column(nullptr, 4)) {
    setAccessibleName(tr("Workspaces"));
    setCompact(false);
    outer().setSpacing(4);
    header_->setAlignment(Qt::AlignHCenter);
    footer_->setAlignment(Qt::AlignHCenter);
    outer().insertLayout(0, header_);
    outer().addLayout(footer_);
}

void AppRail::setLabelsVisible(bool visible) {
    if (visible == labelsVisible_) return;
    labelsVisible_ = visible;
    showCaptions(visible, inline_);
    emit labelsVisibleChanged(visible);
}

void AppRail::setInlineLabels(bool enabled) {
    inline_ = enabled;
    showCaptions(labelsVisible_, inline_);
}

void AppRail::setCompact(bool compact) { setNarrow(compact); }

void AppRail::contextMenuEvent(QContextMenuEvent* event) {
    auto* menu = new DropdownMenu(this);
    menu->addCheckboxItem(tr("Show names"), labelsVisible_, [this](bool on) { setLabelsVisible(on); });
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->popup(event->globalPos());
    event->accept();
}

PanelAction::PanelAction(const QString& labelText, const QIcon& icon, QWidget* parent)
    : Button({}, parent) {
    setVariant(Variant::Ghost);
    setButtonSize(ButtonSize::IconSm);
    setIcon(icon);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setLabel(labelText);
}

void PanelAction::setLabel(const QString& labelText) {
    label_ = labelText;
    setAccessibleName(label_);
    setToolTip(tip(attention_.isEmpty() ? label_ : label_ + "\n" + attention_));
}

void PanelAction::setAttention(const QString& text) {
    attention_ = text;
    setAccessibleDescription(text);
    setLabel(label_);
    update();
}

QColor PanelAction::labelColour(const QColor& base) const {
    if (qobject_cast<WindowBar*>(parentWidget()))
        return isCheckable() && !isChecked() ? ink(*this, Role::MutedForeground) : base;
    // Only a ghost action paints its own checked surface. Explicit variants
    // already supply a matched foreground and fill in Button::paintEvent.
    return isChecked() && variant() == Variant::Ghost ? ink(*this, Role::PrimaryForeground) : base;
}

void PanelAction::paintEvent(QPaintEvent* event) {
    const bool selected = isChecked() && !qobject_cast<WindowBar*>(parentWidget());
    if (variant() == Variant::Ghost && (selected || (menu() && menu()->isVisible()))) {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink(*this, selected ? Role::Primary : Role::Accent));
        const auto radius = detail::ringTheme(*this).radius() * .8;
        painter.drawRoundedRect(rect(), radius, radius);
    }
    Button::paintEvent(event);
    if (attention_.isEmpty() || !isEnabled()) return;
    QPainter painter(this);
    drawDot(painter, *this, visual(*this, {width() - 6, 6, 1, 1}).topLeft(), true);
}

PanelHeader::PanelHeader(QWidget* parent)
    : QFrame(parent), title_(label(this, 13, QFont::DemiBold, Role::Foreground, false)),
      count_(counter(this)), titleSlot_(line(6)), actions_(line(8)), content_(column(nullptr, 8)) {
    auto* root = column(this, 0);
    auto* top = line();
    top->setContentsMargins(12, 9, 12, 9);
    top->addStrut(28);
    auto* heading = line(8);
    titleSlot_->addWidget(title_);
    heading->addLayout(titleSlot_);
    heading->addWidget(count_);
    top->addLayout(heading);
    top->addStretch();
    top->addLayout(actions_);
    content_->setContentsMargins(8, 0, 8, 8);
    root->addLayout(top);
    root->addLayout(content_);
    root->addWidget(new Separator(Qt::Horizontal, this));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void PanelHeader::setCompact(bool enabled) {
    auto* row = layout()->itemAt(0)->layout();
    const int y = enabled ? 4 : 9;
    row->setContentsMargins(12, y, 12, y);
    content_->setContentsMargins(8, 0, 8, enabled ? 0 : 8);
}

void PanelHeader::setTitle(const QString& text) {
    put(*title_, text);
    setAccessibleName(text);
}

void PanelHeader::setCount(int count) {
    put(*count_, count > 0 ? QString::number(count) : QString{});
    setAccessibleDescription(count_->text());
}

PanelAction& PanelHeader::addAction(const QString& text, const QIcon& icon) {
    auto* action = new PanelAction(text, icon, this);
    actions_->addWidget(action);
    return *action;
}

PanelSubTabs::PanelSubTabs(QWidget* parent) : NavigationStrip(Kind::Tabs, parent) {
    setAccessibleName(tr("Panel views"));
}

void PanelSubTabs::addTab(const QString& id, const QString& text, int count) {
    addItem({id, text, {}, count});
}

QHBoxLayout* PanelSubTabs::extra(const QString& id) const {
    auto* tab = static_cast<StripButton*>(button(id));
    return tab ? tab->extra : nullptr;
}

PageHeader::PageHeader(QWidget* parent)
    : QWidget(parent), back_(new Button(tr("Back"), this)),
      title_(label(this, 18, QFont::DemiBold, Role::Foreground)),
      description_(label(this, 12, QFont::Normal, Role::MutedForeground)),
      actions_(line()), content_(column(nullptr, 8)) {
    auto* root = column(this, 8);
    back_->setVariant(Variant::Ghost);
    back_->setButtonSize(ButtonSize::Sm);
    back_->setIcon(arrow(!isRightToLeft()));
    back_->hide();
    connect(back_, &Button::clicked, this, &PageHeader::backRequested);
    root->addWidget(back_, 0, Qt::AlignLeading);
    title_->setProperty("inspectPart", "title");
    description_->setProperty("inspectPart", "description");
    title_->setObjectName("werkPageTitle");
    description_->setObjectName("werkPageDescription");
    auto titleFont = title_->font();
    titleFont.setLetterSpacing(QFont::PercentageSpacing, 98);
    title_->setFont(titleFont);
    title_->setMinimumHeight(26);
    description_->setMinimumHeight(17);
    auto* heading = column(nullptr, 2);
    heading->addWidget(title_);
    heading->addWidget(description_);
    root->addLayout(new ResponsivePair(heading, actions_, 224, 12, 8));
    root->addLayout(content_);
}

void PageHeader::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange) back_->setIcon(arrow(!isRightToLeft()));
}

void PageHeader::setTitle(const QString& text) {
    put(*title_, text);
    setAccessibleName(text);
}

void PageHeader::setDescription(const QString& text) {
    put(*description_, text);
    setAccessibleDescription(text);
}

void PageHeader::setBackVisible(bool visible) { back_->setVisible(visible); }

PageActions::PageActions(QWidget* parent)
    : QWidget(parent), status_(label(this, 12, QFont::Normal, Role::MutedForeground)), actions_(line()) {
    auto* copy = column(nullptr, 0);
    copy->addWidget(status_);
    column(this, 0)->addLayout(new ResponsivePair(copy, actions_, 160, 8, 8));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void PageActions::setStatus(const QString& text) {
    put(*status_, text);
    setAccessibleDescription(text);
}

Button& PageActions::addButton(const QString& text, Variant variant) {
    auto* button = new Button(literal(text), this);
    button->setAccessibleName(text);
    button->setVariant(variant);
    button->setButtonSize(ButtonSize::Sm);
    actions_->addWidget(button);
    return *button;
}

SettingsRow::SettingsRow(QWidget* parent)
    : QWidget(parent), title_(new Label({}, this)),
      description_(label(this, 13, QFont::Normal, Role::MutedForeground)), leading_(line()), controls_(new RowControls) {
    auto* root = column(this, 0);
    root->setContentsMargins(0, 12, 0, 12);
    title_->setProperty("inspectPart", "title");
    description_->setProperty("inspectPart", "description");
    title_->setMinimumHeight(19);
    description_->setMinimumHeight(17);
    title_->setFont(type(*this, 13, QFont::Medium));
    title_->setWordWrap(true);
    title_->hide();
    colourLabel(*title_, Role::CardForeground);
    auto* text = column(nullptr, 2);
    text->addWidget(title_);
    text->addWidget(description_);
    auto* heading = line(12);
    heading->addLayout(leading_);
    heading->addLayout(text, 1);
    root->addLayout(new ResponsivePair(heading, controls_, 160, 12, 10));
}

void SettingsRow::setTitle(const QString& text) {
    if (buddy_ && namesBuddy_) {
        namesBuddy_ = buddy_->accessibleName() == accessibleName();
        if (namesBuddy_) buddy_->setAccessibleName(text);
    }
    put(*title_, buddy_ ? literal(text) : text);
    setAccessibleName(text);
}

void SettingsRow::setDescription(const QString& text) {
    if (buddy_ && describesBuddy_) {
        describesBuddy_ = buddy_->accessibleDescription() == accessibleDescription();
        if (describesBuddy_) buddy_->setAccessibleDescription(text);
    }
    put(*description_, text);
    setAccessibleDescription(text);
}

void SettingsRow::addControl(QWidget& control) {
    controls_->addWidget(&control);
    if (buddy_) return;
    buddy_ = &control;
    namesBuddy_ = control.accessibleName().isEmpty();
    describesBuddy_ = control.accessibleDescription().isEmpty();
    if (namesBuddy_) control.setAccessibleName(accessibleName());
    if (describesBuddy_) control.setAccessibleDescription(accessibleDescription());
    title_->setBuddy(&control);
    title_->setText(literal(accessibleName()));
}

SettingsCard::SettingsCard(QWidget* parent) : QFrame(parent), content_(column(this, 1)) {
    syncSurface();
}

void SettingsCard::syncSurface() {
    const auto& style = detail::ringTheme(*this).surfaces();
    const auto space = detail::shadowSpace(style.normal);
    const int stroke = qCeil(style.borderWidth);
    content_->setSpacing(qRound(style.dividerWidth));
    content_->setContentsMargins(14 + stroke, stroke, 14 + stroke + space.width(), stroke + space.height());
}

void SettingsCard::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange) syncSurface();
}

SettingsRow& SettingsCard::addRow(const QString& title, const QString& description) {
    auto* row = new SettingsRow(this);
    row->setTitle(title);
    row->setDescription(description);
    content_->addWidget(row);
    return *row;
}

void SettingsCard::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto& theme = detail::ringTheme(*this);
    const auto& style = theme.surfaces();
    const auto face = detail::surfaceFace(rect(), style.normal);
    detail::paintSurface(painter, face, theme.radius(), ink(*this, Role::Card), ink(*this, Role::Border), style.borderWidth, style.normal);
    const int divider = qRound(style.dividerWidth);
    if (!divider) return;
    bool first = true;
    for (int i = 0; i < content_->count(); ++i) {
        const auto* item = content_->itemAt(i);
        if (item->isEmpty()) continue;
        if (!first) painter.fillRect(QRectF(style.borderWidth, item->geometry().top() - divider,
                                             face.width() - 2 * style.borderWidth, divider), ink(*this, Role::Border));
        first = false;
    }
}

SettingsGroup::SettingsGroup(QWidget* parent) : SettingsGroup(Placement::Above, parent) {}

SettingsGroup::SettingsGroup(Placement placement, QWidget* parent)
    : QWidget(parent), hint_(label(this, 13, QFont::Normal, Role::MutedForeground)),
      title_(label(this, 13, QFont::DemiBold, Role::Foreground)), count_(counter(this)),
      actions_(line()), content_(column(nullptr, 12)) {
    auto* root = column(this, 7);
    auto* heading = column(nullptr, 4);
    auto* titleLine = line(10);
    title_->setProperty("inspectPart", "title");
    count_->setProperty("inspectPart", "count");
    title_->setMinimumHeight(20);
    count_->setFont(type(*this, 13));
    titleLine->addWidget(title_);
    titleLine->addWidget(count_);
    if (placement == Placement::Above) titleLine->addWidget(hint_);
    titleLine->addStretch();
    heading->addLayout(titleLine);
    if (placement == Placement::Above) {
        root->addLayout(new ResponsivePair(heading, actions_, 224, 8, 8));
        root->addLayout(content_);
    } else {
        heading->addWidget(hint_);
        root->setSpacing(0);
        root->setContentsMargins(0, 0, 0, 24);
        root->addWidget(new Separator(Qt::Horizontal, this));
        root->addSpacing(24);
        auto* body = column(nullptr, 12);
        actions_->setAlignment(Qt::AlignLeading);
        body->addLayout(actions_);
        body->addLayout(content_);
        root->addLayout(new ResponsivePair(heading, body, 220, 40, 12, true));
    }
}

void SettingsGroup::setTitle(const QString& text) {
    put(*title_, text);
    setAccessibleName(text);
}

void SettingsGroup::setHint(const QString& text) {
    put(*hint_, text);
    setAccessibleDescription(text);
}

void SettingsGroup::setCount(int count) { put(*count_, count >= 0 ? QString::number(count) : QString{}); }

SettingsCard& SettingsGroup::addCard() {
    auto* card = new SettingsCard(this);
    content_->addWidget(card);
    return *card;
}

SettingsSection::SettingsSection(QWidget* parent) : SettingsSection(Placement::Beside, parent) {}
SettingsSection::SettingsSection(Placement placement, QWidget* parent) : SettingsGroup(placement, parent) {}
void SettingsSection::setHintToolTip(const QString& text) { hint_->setToolTip(tip(text)); }

NavigationHistory::NavigationHistory(QObject* parent) : QObject(parent) {}

void NavigationHistory::visit(const QString& location) {
    if (location.isEmpty() || location == currentValue()) return;
    constexpr int limit = 100;
    entries_.resize(index_ + 1);
    entries_.append(location);
    if (entries_.size() > limit) entries_.removeFirst();
    index_ = count() - 1;
    emit changed();
}

void NavigationHistory::replaceCurrent(const QString& location) {
    if (index_ < 0) return visit(location);
    if (location.isEmpty() || location == currentValue()) return;
    entries_[index_] = location;
    if (canGoForward() && entries_[index_ + 1] == location) entries_.removeAt(index_ + 1);
    if (canGoBack() && entries_[index_ - 1] == location) entries_.removeAt(index_--);
    emit changed();
}

void NavigationHistory::step(int delta) {
    if (index_ + delta < 0 || index_ + delta >= entries_.size()) return;
    index_ += delta;
    const auto location = currentValue();
    QPointer<NavigationHistory> guard(this);
    emit changed();
    if (guard && currentValue() == location) emit navigationRequested(location);
}

void NavigationHistory::back() { step(-1); }
void NavigationHistory::forward() { step(1); }
void NavigationHistory::clear() {
    if (entries_.isEmpty()) return;
    entries_.clear();
    index_ = -1;
    emit changed();
}

WindowBar::WindowBar(QWidget* parent)
    : QFrame(parent), history_(new NavigationHistory(this)),
      sidebar_(new PanelAction({}, {}, this)), back_(new PanelAction(tr("Back"), {}, this)),
      forward_(new PanelAction(tr("Forward"), {}, this)), panel_(new PanelAction({}, {}, this)),
      content_(line()), actions_(line(2)) {
    setAccessibleName(tr("Window navigation"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* bar = new QHBoxLayout(this);
    setCompact(false);
    bar->addWidget(sidebar_);
    bar->addWidget(back_);
    bar->addWidget(forward_);
    bar->addLayout(content_, 1);
    bar->addLayout(actions_);
    bar->addWidget(panel_);
    sidebar_->setCheckable(true);
    panel_->setCheckable(true);
    connect(sidebar_, &Button::toggled, this, [this](bool open) {
        refreshActions();
        emit sidebarToggled(open);
    });
    connect(panel_, &Button::toggled, this, [this](bool open) {
        refreshActions();
        emit panelToggled(open);
    });
    connect(back_, &Button::clicked, history_, &NavigationHistory::back);
    connect(forward_, &Button::clicked, history_, &NavigationHistory::forward);
    connect(history_, &NavigationHistory::changed, this, [this] {
        back_->setEnabled(history_->canGoBack());
        forward_->setEnabled(history_->canGoForward());
    });
    back_->setEnabled(false);
    forward_->setEnabled(false);
    refreshActions();
}

void WindowBar::setCompact(bool compact) {
    layout()->setContentsMargins(compact ? QMargins(4, 6, 4, 7) : QMargins(7, 7, 7, 8));
    layout()->setSpacing(compact ? 1 : 4);
}

void WindowBar::paintEvent(QPaintEvent*) {
    if (property("shadcnSharedEdge").toBool()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto radius = detail::ringTheme(*this).radius();
    painter.setPen(Qt::NoPen);
    painter.setBrush(detail::ringAlpha(ink(*this, Role::Muted), .42));
    painter.drawRoundedRect(rect().adjusted(0, 0, 0, qRound(radius)), radius, radius);
    const auto h = qRound(detail::ringTheme(*this).surfaces().dividerWidth);
    painter.fillRect(0, height() - h, width(), h, ink(*this, Role::Border));
}

void WindowBar::refreshActions() {
    const bool rtl = isRightToLeft();
    back_->setIcon(arrow(!rtl));
    forward_->setIcon(arrow(rtl));
    sidebar_->setIcon(rtl ? werkIcon("panel-right") : werkIcon("panel-left"));
    sidebar_->setLabel(sidebarOpen() ? tr("Hide sidebar") : tr("Show sidebar"));
    const bool bottom = dock_ == PanelDock::Bottom;
    panel_->setIcon(bottom ? QIcon(new BottomPanelIcon) : rtl ? werkIcon("panel-left") : werkIcon("panel-right"));
    if (bottom) panel_->setLabel(panelOpen() ? tr("Hide bottom panel") : tr("Show bottom panel"));
    else if (rtl) panel_->setLabel(panelOpen() ? tr("Hide left panel") : tr("Show left panel"));
    else panel_->setLabel(panelOpen() ? tr("Hide right panel") : tr("Show right panel"));
    panel_->setAttention(panelOpen() ? QString{} : attention_);
}

void WindowBar::setSidebarOpen(bool open) { sidebar_->setChecked(open); }
void WindowBar::setPanelOpen(bool open) { panel_->setChecked(open); }
void WindowBar::setPanelDock(PanelDock dock) { dock_ = dock; refreshActions(); }
void WindowBar::setPanelAttention(const QString& text) { attention_ = text; refreshActions(); }

void WindowBar::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange) refreshActions();
}

void WindowBar::mousePressEvent(QMouseEvent* event) {
    if (draggable_ && event->button() == Qt::LeftButton && !childAt(event->position().toPoint())) {
        if (auto* handle = window()->windowHandle(); handle && handle->startSystemMove()) {
            event->accept();
            return;
        }
    }
    QFrame::mousePressEvent(event);
}

WorkspaceSwitcher::WorkspaceSwitcher(QWidget* parent) : Button({}, parent) {
    setVariant(Variant::Outline);
    setButtonSize(ButtonSize::Sm);
    setFont(type(*this, 13));
    setTrailingIcon(true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto* popup = new DropdownMenu(this);
    popup->setMinimumWidth(160);
    setMenu(popup);
    setWorkspaces({});
}

void WorkspaceSwitcher::setWorkspaces(const QList<NavigationItem>& items) {
    items_ = destinations(items);
    const auto next = selection(items_, current_);
    const bool changed = current_ != next;
    current_ = next;
    auto* popup = static_cast<DropdownMenu*>(menu());
    popup->clear();
    for (const auto& item : std::as_const(items_)) {
        auto& action = popup->addRadioItem({}, item.id == current_, [this, id = item.id] { setCurrentValue(id); });
        action.setIcon(item.icon);
        action.setEnabled(item.enabled);
        action.setData(item.id);
    }
    setEnabled(!current_.isEmpty());
    refresh();
    if (changed) emit currentChanged(next);
}

void WorkspaceSwitcher::setCurrentValue(const QString& id) {
    const int i = indexOf(items_, id);
    if (i < 0 || !items_[i].enabled || current_ == id) return;
    current_ = id;
    refresh();
    emit currentChanged(id);
}

void WorkspaceSwitcher::refresh() {
    QStringList notices;
    QString active = tr("Workspace");
    QIcon icon;
    const auto choices = menu()->actions();
    for (int i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const bool selected = item.id == current_;
        auto text = item.label;
        if (item.count >= 0) text += QStringLiteral(" (%1)").arg(item.count);
        if (selected) {
            active = item.label;
            icon = item.icon;
        } else if (!item.attention.isEmpty()) {
            notices << QStringLiteral("%1: %2").arg(item.label, item.attention);
            text += QStringLiteral(" · ") + item.attention;
        }
        if (!item.caption.isEmpty()) text += '\n' + item.caption;
        choices[i]->setText(literal(text));
        choices[i]->setChecked(selected);
    }
    attention_ = !notices.isEmpty();
    setIcon(icon.isNull() ? werkIcon("chevron-down") : icon);
    setTrailingIcon(icon.isNull());
    setText(literal(active));
    setAccessibleName(current_.isEmpty() ? active : tr("Workspace: %1").arg(active));
    setAccessibleDescription(notices.join(QStringLiteral(" · ")));
    notices.prepend(accessibleName());
    setToolTip(tip(notices.join('\n')));
    updateGeometry();
    update();
}

QSize WorkspaceSwitcher::sizeHint() const {
    const int i = indexOf(items_, current_);
    const bool leading = i >= 0 && !items_[i].icon.isNull();
    return Button::sizeHint() + QSize((attention_ ? 16 : 0) + (leading ? 24 : 4), 0);
}

void WorkspaceSwitcher::paintEvent(QPaintEvent* event) {
    Button::paintEvent(event);
    QPainter painter(this);
    if (!isEnabled()) painter.setOpacity(.5);
    const int i = indexOf(items_, current_);
    if (i >= 0 && !items_[i].icon.isNull()) {
        painter.setPen(ink(*this, Role::Foreground));
        werkIcon("chevron-down").paint(&painter, visual(*this, {width() - 22, height() / 2 - 8, 16, 16}));
    }
    if (attention_) drawDot(painter, *this, visual(*this, {width() - 32, height() / 2, 1, 1}).topLeft());
}

MobileNavigation::MobileNavigation(QWidget* parent) : NavigationStrip(Kind::Bottom, parent) {
    setAccessibleName(tr("Primary navigation"));
    setBottomInset(0);
}

void MobileNavigation::setBottomInset(int pixels) {
    // Leave a small buffer above the device's home indicator when an inset is supplied.
    outer().setContentsMargins(3, 3, 3, 3 + (pixels > 0 ? pixels + 4 : 0));
}

class MobileListRow::RowButton final : public Button {
public:
    explicit RowButton(QWidget* parent) : Button({}, parent) {
        setVariant(Variant::Ghost);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
    }
    void refresh() {
        setAccessibleName(title);
        QStringList lines;
        for (const auto& part : {description, detailText, attention})
            if (!part.isEmpty()) lines.append(part);
        setAccessibleDescription(lines.join(QStringLiteral(" · ")));
        lines.prepend(title);
        setToolTip(tip(lines.join('\n')));
        updateGeometry();
        update();
    }
    QSize sizeHint() const override { return {260, description.isEmpty() ? (tile ? 52 : 40) : 58}; }
    QSize minimumSizeHint() const override { return {96, sizeHint().height()}; }
    QString title, description, detailText, attention;
    bool destructive = false;
    bool tile = false;
    bool chevron = true;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) painter.setOpacity(.45);
        const auto radius = std::max(0., detail::ringTheme(*this).radius() - 2);
        if (isChecked() || (isEnabled() && (underMouse() || isDown()))) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(ink(*this, isChecked() ? Role::Secondary : Role::Accent));
            painter.drawRoundedRect(rect(), radius, radius);
        }
        const int mid = height() / 2;
        const auto muted = ink(*this, Role::MutedForeground);
        const auto main = ink(*this, destructive ? Role::Destructive : isChecked() ? Role::SecondaryForeground : Role::Foreground);
        int start = 10;
        int end = width() - 10;
        if (tile) {
            const auto box = visual(*this, {start, mid - 16, 32, 32});
            painter.setPen(Qt::NoPen);
            painter.setBrush(ink(*this, isChecked() ? Role::Primary : Role::Secondary));
            painter.drawRoundedRect(box, radius, radius);
            painter.setPen(ink(*this, isChecked() ? Role::PrimaryForeground : Role::SecondaryForeground));
            if (icon().isNull()) {
                painter.setFont(type(*this, 11, QFont::DemiBold));
                painter.drawText(box, Qt::AlignCenter, monogram(title));
            } else icon().paint(&painter, box.adjusted(8, 8, -8, -8));
            start += 42;
        } else if (!icon().isNull()) {
            painter.setPen(main);
            icon().paint(&painter, visual(*this, {start, mid - 8, 16, 16}));
            start += 26;
        }
        if (chevron) {
            painter.setPen(main);
            arrow(isRightToLeft()).paint(&painter, visual(*this, {end - 16, mid - 8, 16, 16}));
            end -= 26;
        }
        const auto drawLine = [&](const QString& text, const QRect& area, const QColor& colour) {
            if (area.width() <= 0) return;
            painter.setPen(colour);
            painter.drawText(visual(*this, area), Qt::AlignLeading | Qt::AlignVCenter | Qt::TextSingleLine,
                             painter.fontMetrics().elidedText(text, Qt::ElideRight, area.width()));
        };
        const int pixels = property("shadcnUseWidgetFont").toBool() ? font().pixelSize() : 14;
        const auto caption = type(*this, qRound(pixels*12.0/14));
        if (!detailText.isEmpty()) {
            painter.setFont(caption);
            const int w = std::min(width() / 3, painter.fontMetrics().horizontalAdvance(detailText));
            drawLine(detailText, {end - w, mid - 10, w, 20}, muted);
            end -= w + 10;
        }
        if (!attention.isEmpty()) {
            drawDot(painter, *this, visual(*this, {end - 3, mid, 1, 1}).topLeft());
            end -= 16;
        }
        painter.setFont(type(*this, pixels, QFont::Medium));
        drawLine(title, {start, mid - (description.isEmpty() ? 10 : 19), end - start, 19}, main);
        if (!description.isEmpty()) {
            painter.setFont(caption);
            drawLine(description, {start, mid + 2, end - start, 17}, muted);
        }
    }
};

MobileListRow::MobileListRow(QWidget* parent)
    : QFrame(parent), button_(new RowButton(this)), actions_(line(4)) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 1);
    row->setSpacing(4);
    row->addWidget(button_, 1);
    row->addLayout(actions_);
    setFocusProxy(button_);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(button_, &Button::clicked, this, &MobileListRow::clicked);
}

QAbstractButton& MobileListRow::button() { return *button_; }
void MobileListRow::setTitle(const QString& title) { button_->title = title; button_->refresh(); }
void MobileListRow::setDescription(const QString& text) { button_->description = text; button_->refresh(); }
void MobileListRow::setDetail(const QString& text) { button_->detailText = text; button_->refresh(); }
void MobileListRow::setAttention(const QString& text) { button_->attention = text; button_->refresh(); }
void MobileListRow::setIcon(const QIcon& icon) { button_->setIcon(icon); update(); }
void MobileListRow::setTileVisible(bool visible) { button_->tile = visible; button_->refresh(); }
void MobileListRow::setDestructive(bool destructive) {
    button_->destructive = destructive;
    button_->setProperty("shadcnDestructive", destructive);
    button_->update();
}
void MobileListRow::setChevronVisible(bool visible) { button_->chevron = visible; button_->update(); }
void MobileListRow::setDividerVisible(bool visible) {
    divider_ = visible;
    layout()->setContentsMargins(0, 0, 0, visible ? 1 : 0);
    update();
}

PanelAction& MobileListRow::addAction(const QString& text, const QIcon& icon) {
    auto* action = new PanelAction(text, icon, this);
    actions_->addWidget(action);
    return *action;
}

void MobileListRow::paintEvent(QPaintEvent*) {
    if (!divider_) return;
    const int start = button_->tile ? 52 : button_->icon().isNull() ? 10 : 36;
    QPainter painter(this);
    painter.fillRect(visual(*this, {start, height() - 1, width() - start - 16, 1}), ink(*this, Role::Border));
}

MobileActionSheet::MobileActionSheet(QWidget* parent) : Drawer(parent) {
    duration_ = 200;
    setCloseButtonVisible(true);
    auto* scroll = new ScrollArea(panel_);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto* body = new QWidget;
    body_ = column(body, 6);
    body_->setAlignment(Qt::AlignTop);
    scroll->setWidget(body);
    body->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    content().addWidget(scroll);
}

void MobileActionSheet::setTall(bool tall) {
    tall_ = tall;
    arrangePanel();
}

QRect MobileActionSheet::panelGeometry() const {
    const int limit = qRound(height() * (tall_ ? .90 : .82));
    const int h = tall_ ? limit : std::min(limit, std::max(160, panelHeightForWidth(width())));
    return {0, height() - h, width(), h};
}

MobileListRow& MobileActionSheet::addAction(const QString& id, const QString& text, const QIcon& icon,
                                           const QString& description, bool destructive) {
    auto* row = new MobileListRow(body_->parentWidget());
    row->setTitle(text);
    row->setIcon(icon);
    row->setDescription(description);
    row->setDestructive(destructive);
    row->setChevronVisible(false);
    row->setDividerVisible(false);
    body_->addWidget(row);
    connect(row, &MobileListRow::clicked, this, [this, id] {
        QPointer<MobileActionSheet> guard(this);
        emit triggered(id);
        if (guard && closeOnAction_) accept();
    });
    return *row;
}

MobileWorkspaceSwitcher::MobileWorkspaceSwitcher(QWidget* parent)
    : QWidget(parent), filters_(line()), heading_(label(this, 14, QFont::DemiBold, Role::CardForeground, false)),
      list_(column(nullptr, 5)), scroll_(new ScrollArea(this)), add_(new Button(tr("Add workspace"), this)) {
    auto* root = column(this, 10);
    root->addLayout(filters_);
    auto* top = line();
    top->addWidget(heading_, 1);
    add_->setButtonSize(ButtonSize::Xs);
    add_->setVariant(Variant::Outline);
    add_->setIcon(werkIcon("plus"));
    add_->setFont(type(*this, 13));
    top->addWidget(add_);
    root->addLayout(top);
    auto* list = new QWidget;
    list->setLayout(list_);
    list_->setAlignment(Qt::AlignTop);
    scroll_->setWidget(list);
    scroll_->setFocusPolicy(Qt::NoFocus);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setAutoFillBackground(false);
    scroll_->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll_);
    root->addStretch();
    setAccessibleName(tr("Workspaces"));
    connect(add_, &Button::clicked, this, &MobileWorkspaceSwitcher::addRequested);
    setWorkspaces({});
}

void MobileWorkspaceSwitcher::setWorkspaces(const QList<NavigationItem>& items) {
    reconcile(*list_, items_, rows_, items, [this](const QString& id) {
        auto* entry = new MobileListRow(list_->parentWidget());
        entry->button().setCheckable(true);
        detail::setAccess(entry->button(), detail::Access::Current);
        entry->setChevronVisible(false);
        entry->setDividerVisible(false);
        entry->setTileVisible(true);
        auto& quick = entry->addAction({}, werkIcon("pencil"));
        connect(&quick, &Button::clicked, this, [this, id] { emit newThreadRequested(id); });
        connect(entry, &MobileListRow::clicked, this, [this, id] {
            QPointer<MobileWorkspaceSwitcher> guard(this);
            setCurrentValue(id);
            if (guard) emit activated(id);
        });
        return entry;
    });
    put(*heading_, items_.isEmpty() ? tr("No workspaces yet") : tr("Workspaces"));
    for (int i = 0; i < items_.size(); ++i) {
        auto* entry = rows_[i];
        const auto& item = items_[i];
        entry->setEnabled(item.enabled);
        entry->setTitle(item.label);
        entry->setIcon(item.icon);
        QStringList details;
        if (!item.caption.isEmpty()) details << item.caption;
        if (item.count >= 0) details << (item.count == 1 ? tr("1 thread") : tr("%1 threads").arg(item.count));
        if (!item.attention.isEmpty()) details << item.attention;
        entry->setDescription(details.join(QStringLiteral(" · ")));
        auto* quick = static_cast<PanelAction*>(entry->actions().itemAt(0)->widget());
        quick->setLabel(tr("New thread in %1").arg(item.label));
    }
    scroll_->setVisible(!items_.isEmpty());
    scroll_->setFixedHeight(std::min(220, list_->sizeHint().height()));
    setCurrentValue(selection(items_, current_));
}

MobileListRow* MobileWorkspaceSwitcher::row(const QString& id) const {
    return rows_.value(indexOf(items_, id));
}

void MobileWorkspaceSwitcher::setCurrentValue(const QString& id) {
    const int index = indexOf(items_, id);
    if (index < 0 ? !id.isEmpty() || !selection(items_, {}).isEmpty() : !items_[index].enabled) return;
    const bool changed = current_ != id;
    current_ = id;
    for (int i = 0; i < rows_.size(); ++i) rows_[i]->button().setChecked(i == index);
    if (index >= 0) scroll_->ensureWidgetVisible(rows_[index], 0, 0);
    if (changed) emit currentChanged(id);
}

} // namespace shadcn
