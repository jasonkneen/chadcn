// SPDX-License-Identifier: MIT
// Adapted from shadcn/ui stock components and Nova styles.
#include <QAccessible>
#include <QApplication>
#include <QCheckBox>
#include <QCompleter>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <shadcn/data.hpp>
#include "accessibility.hpp"
#include "focus_ring.hpp"
#include "kept_colour.hpp"
#include "glyphs.hpp"
#include "numbers.hpp"
#include "scrollbar_style.hpp"
#include <stdexcept>

namespace shadcn {
namespace {
const Theme& theme(const QWidget& widget) {
    if (const auto* s = Style::resolve(widget))
        return s->theme();
    if (const auto* s = qobject_cast<const Style*>(QApplication::style()))
        return s->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}
QColor colour(const QWidget& widget, Role role) {
    const auto c = theme(widget).color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}
QString css(const QWidget& widget, Role role) {
    auto c = colour(widget, role);
    if (role == Role::Popover && qApp->property("shadcnOpaqueOverlays").toBool()) c.setAlpha(255);
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}
void rounded(QPainter& p, QRectF rect, const QColor& fill, const QColor& border,
             double radius = 10) {
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(fill);
    p.setPen(QPen(border, 1));
    p.drawRoundedRect(rect, radius, radius);
}
bool reduced(const QWidget& widget) {
    const auto* s = Style::resolve(widget);
    if (!s)
        s = qobject_cast<const Style*>(QApplication::style());
    return s && s->motion() == MotionPolicy::Reduced;
}

} // namespace

/// A vertical header that shows a checkbox per row instead of a row number,
/// matching upstream's row-selection column without adding a column to the
/// model. DataTable owns the state; this only draws it and reports clicks.
class RowCheckHeader : public QHeaderView {
  public:
    explicit RowCheckHeader(QWidget* parent) : QHeaderView(Qt::Vertical, parent) {
        setSectionResizeMode(QHeaderView::Fixed);
        setDefaultSectionSize(36);
        setFixedWidth(32);
    }
    std::function<bool(int)> isChecked;
    std::function<void(int)> onClicked;

  protected:
    void paintSection(QPainter* painter, const QRect& rect, int row) const override {
        const bool on = isChecked(row);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->fillRect(rect, colour(*this, on ? Role::Muted : Role::Background));
        if (row < count() - 1)
            painter->fillRect(QRect(rect.left(), rect.bottom(), rect.width(), 1), colour(*this, Role::Border));
        // The same box as Checkbox.
        const QPointF at(rect.left() + (rect.width() - 16) / 2.0, rect.top() + (rect.height() - 16) / 2.0);
        painter->translate(at);
        painter->setPen(QPen(colour(*this, on ? Role::Primary : Role::Input), 1));
        auto fill = colour(*this, on ? Role::Primary : Role::Input);
        if (!on) fill.setAlphaF(colour(*this, Role::Background).lightnessF() < .5F ? fill.alphaF() * .3F : 0);
        painter->setBrush(fill);
        painter->drawRoundedRect(QRectF(.5, .5, 15, 15), 4, 4);
        if (on) {
            painter->setPen(QPen(colour(*this, Role::PrimaryForeground), 1.75, Qt::SolidLine, Qt::RoundCap,
                                 Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            painter->drawPolyline(QPolygonF({{4, 8}, {7, 11}, {12, 5}}));
        }
        painter->restore();
    }
    void mousePressEvent(QMouseEvent* event) override {
        const auto row = logicalIndexAt(event->pos());
        if (row >= 0 && event->button() == Qt::LeftButton) onClicked(row);
        event->accept();
    }
};

/// Gives a checked row the muted background upstream uses for a selected row.
class CheckedRowDelegate : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<bool(int)> isChecked;

  protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        if (isChecked(index.row()) && option->widget)
            option->backgroundBrush = colour(*option->widget, Role::Muted);
    }
};

NativeSelect::NativeSelect(QWidget* parent) : QComboBox(parent) {
    setFocusPolicy(Qt::StrongFocus);
    new detail::FocusRing(*this);
    setMinimumHeight(32);
    setSizeAdjustPolicy(QComboBox::AdjustToContents);
    setMaxVisibleItems(12);
    refreshTheme();
}
void NativeSelect::setInvalid(bool invalid) {
    invalid_ = invalid;
    setProperty("shadcnInvalid", invalid);
    update();
}
QSize NativeSelect::sizeHint() const {
    auto size = QComboBox::sizeHint();
    return {std::max(100, size.width() + 12), std::max(32, fontMetrics().height() + 10)};
}
void NativeSelect::showPopup() {
    view()->setAccessibleName(accessibleName());
    QComboBox::showPopup();
}
void NativeSelect::refreshTheme() {
    auto p = palette();
    p.setColor(QPalette::Window, colour(*this, Role::Popover));
    p.setColor(QPalette::WindowText, colour(*this, Role::PopoverForeground));
    p.setColor(QPalette::Base, colour(*this, Role::Popover));
    p.setColor(QPalette::Text, colour(*this, Role::PopoverForeground));
    p.setColor(QPalette::Highlight, colour(*this, Role::Primary));
    p.setColor(QPalette::HighlightedText, colour(*this, Role::PrimaryForeground));
    setPalette(p);
    if (auto* v = view()) {
        v->setPalette(p);
        const auto sheet = QStringLiteral(
            "QAbstractItemView { background:%1; color:%2; border:1px solid %3; outline:0; padding:4px; }"
            "QAbstractItemView::item { padding:6px 10px; border-radius:4px; color:%2; }"
            "QAbstractItemView::item:hover { background:%4; color:%5; }"
            "QAbstractItemView::item:selected, QAbstractItemView::item:selected:active, QAbstractItemView::item:selected:!active {"
            "  background:%6; color:%7; }")
            .arg(css(*this, Role::Popover),
                 css(*this, Role::PopoverForeground),
                 css(*this, Role::Border),
                 css(*this, Role::Accent),
                 css(*this, Role::AccentForeground),
                 css(*this, Role::Primary),
                 css(*this, Role::PrimaryForeground));
        if (v->styleSheet() != sheet) v->setStyleSheet(sheet);
    }
}
void NativeSelect::changeEvent(QEvent* event) {
    QComboBox::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::ApplicationPaletteChange)
        refreshTheme();
}
void NativeSelect::paintEvent(QPaintEvent*) {
    QPainter p(this);
    if (!isEnabled())
        p.setOpacity(.5);
    const auto border = colour(*this, invalid_     ? Role::Destructive
                                      : hasFocus() && !detail::quietFocus() ? Role::Ring : Role::Input);
    auto fill = colour(*this, Role::Background);
    if (theme(*this).mode() == ColorMode::Dark) {
        fill = colour(*this, Role::Input);
        fill.setAlphaF(fill.alphaF() * .3f);
    }
    rounded(p, QRectF(rect()).adjusted(.5, .5, -.5, -.5), fill, border);
    const bool rtl = layoutDirection() == Qt::RightToLeft;
    const int arrow = rtl ? 15 : width() - 15;
    p.setPen(QPen(colour(*this, Role::MutedForeground), 1.5, Qt::SolidLine, Qt::RoundCap,
                  Qt::RoundJoin));
    QPainterPath path;
    path.moveTo(arrow - 4, height() / 2 - 2);
    path.lineTo(arrow, height() / 2 + 2);
    path.lineTo(arrow + 4, height() / 2 - 2);
    p.drawPath(path);
    if (!isEditable()) {
        p.setFont(font());
        p.setPen(colour(*this, currentIndex() < 0 ? Role::MutedForeground : Role::Foreground));
        const QString text = currentIndex() < 0 ? placeholderText() : currentText();
        const auto bounds = rect().adjusted(rtl ? 30 : 10, 0, rtl ? -10 : -30, 0);
        p.drawText(bounds, static_cast<int>(Qt::AlignVCenter | (rtl ? Qt::AlignRight : Qt::AlignLeft)),
                   fontMetrics().elidedText(text, Qt::ElideRight, bounds.width()));
    }
}
Select::Select(QWidget* parent) : NativeSelect(parent) {}
void Select::addGroup(const QString& label) {
    const auto previous = currentIndex();
    addItem(label);
    const int row = count() - 1;
    if (auto* model = qobject_cast<QStandardItemModel*>(this->model())) {
        auto* item = model->item(row);
        item->setFlags(Qt::NoItemFlags);
        auto f = font();
        f.setWeight(QFont::Medium);
        item->setFont(f);
        item->setForeground(colour(*this, Role::MutedForeground));
    }
    if (previous < 0)
        setCurrentIndex(-1);
}
void Select::setItemEnabled(int index, bool enabled) {
    if (auto* items = qobject_cast<QStandardItemModel*>(model());
        items && index >= 0 && index < items->rowCount()) {
        auto* item = items->item(index);
        item->setEnabled(enabled);
        item->setSelectable(enabled);
    }
}
void Select::showPopup() {
    view()->setStyleSheet(
        QString("QAbstractItemView { background: %1; color: %2; border: 1px solid %3; "
                "border-radius: 8px; padding: 4px; outline: 0; } QAbstractItemView::item { "
                "min-height: 24px; padding: 2px 8px; border-radius: 6px; } "
                "QAbstractItemView::item:selected { background: %4; color: %2; } "
                "QScrollBar:vertical { width: 8px; background: transparent; margin: 4px 2px; } "
                "QScrollBar::handle:vertical { background: %5; border-radius: 3px; min-height: 24px; } "
                "QScrollBar::add-line, QScrollBar::sub-line { height: 0; } "
                "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }")
            .arg(css(*this, Role::Popover), css(*this, Role::Foreground), css(*this, Role::Border),
                 css(*this, Role::Accent), css(*this, Role::Muted)));
    NativeSelect::showPopup();
}
Combobox::Combobox(QWidget* parent) : Select(parent) {
    setProperty("shadcnTextInput", true);
    setEditable(true);
    setInsertPolicy(QComboBox::NoInsert);
    lineEdit()->setClearButtonEnabled(true);
    lineEdit()->setTextMargins(6, 0, 0, 0);
    lineEdit()->setFrame(false);
    clearFieldFill();
    // The editable field is its own focusable control inside the combo, so it needs its own
    // name. Without one it is announced as an unnamed edit, and the combo's own name does
    // not cover it.
    lineEdit()->setAccessibleName(tr("Search"));
    // Qt's clear affordance has no object name of its own, so it is found by class. It is a
    // pointer target, so it also needs a target area and a name.
    for (auto* child : lineEdit()->findChildren<QWidget*>()) {
        if (child->metaObject()->className() != QLatin1String("QLineEditIconButton")) continue;
        child->setObjectName(QStringLiteral("shadcnComboboxClear"));
        child->setAccessibleName(tr("Clear the search field"));
        child->setMinimumSize(24, 24);
    }
    completer()->setCompletionMode(QCompleter::PopupCompletion);
    completer()->setCaseSensitivity(Qt::CaseInsensitive);
    completer()->setFilterMode(Qt::MatchContains);
    completer()->popup()->setAccessibleName(tr("Suggestions"));
    detail::announceCurrent(*completer()->popup());
}
void Combobox::clearFieldFill() {
    auto p = lineEdit()->palette();
    p.setColor(QPalette::Base, Qt::transparent);
    lineEdit()->setPalette(p);
}
void Combobox::changeEvent(QEvent* event) {
    Select::changeEvent(event);
    // QComboBox passes its own palette, whose base is the popup's, to the field.
    if (lineEdit() && (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange))
        clearFieldFill();
}
void Combobox::setPlaceholderText(const QString& text) {
    QComboBox::setPlaceholderText(text);
    lineEdit()->setPlaceholderText(text);
}

namespace {
// Reserve space on the trailing side without adding child widgets to the view.
// Leave selection, focus, and the main label to Qt's delegate.
constexpr int commandHintRole = Qt::UserRole + 3;
class CommandDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& opt, const QModelIndex& index) const override {
        const auto hint = index.data(commandHintRole).toString();
        if (hint.isEmpty()) return QStyledItemDelegate::paint(painter, opt, index);
        auto row = opt;
        const auto bounds = opt.rect.adjusted(8, 0, -8, 0);
        // Measure the actual item font. At fractional advances the rounded-down
        // integer width can elide even a short context label such as "128K".
        initStyleOption(&row, index);
        const QFontMetricsF metrics(row.font);
        const int needed = qCeil(metrics.horizontalAdvance(hint)) + 2;
        const int width = std::clamp(needed, 0, std::max(0, bounds.width() / 2));
        const int icon = row.icon.isNull() ? 0 : row.decorationSize.width() + 6;
        // Keep the full row rect so the selection extends behind the hint.
        row.text = metrics.elidedText(row.text, Qt::ElideRight, std::max(0, bounds.width() - width - icon - 12));
        const auto* style = row.widget ? row.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);
        painter->save();
        painter->setFont(row.font);
        painter->setPen(colour(*opt.widget, Role::MutedForeground));
        const QRect trailing(bounds.right() - width + 1, bounds.y(), width, bounds.height());
        painter->drawText(QStyle::visualRect(opt.direction, bounds, trailing), Qt::AlignCenter,
                          width >= needed ? hint : metrics.elidedText(hint, Qt::ElideRight, width));
        painter->restore();
    }
};
} // namespace

Command::Command(QWidget* parent)
    : QWidget(parent), search_(new Input(this)), list_(new QListWidget(this)),
      empty_(new QLabel(tr("No results found."), this)) {
    setObjectName(QStringLiteral("shadcnCommand"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    search_->setPlaceholderText(tr("Type a command or search..."));
    search_->setAccessibleName(tr("Search commands"));
    search_->installEventFilter(this);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setAccessibleName(tr("Commands"));
    list_->setItemDelegate(new CommandDelegate(list_));
    detail::announceCurrent(*list_);
    empty_->setTextFormat(Qt::PlainText);
    list_->setFocusPolicy(Qt::ClickFocus);  // the arrow keys reach it from the search field
    list_->setMouseTracking(true);
    list_->setMinimumHeight(120);
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setMinimumHeight(80);
    empty_->hide();
    layout->addWidget(search_);
    layout->addWidget(list_);
    layout->addWidget(empty_);
    setFocusProxy(search_);
    connect(search_, &Input::textChanged, this, &Command::filter);
    list_->installEventFilter(this);
    const auto activate = [this](QListWidgetItem* item) {
        if (item && (item->flags() & Qt::ItemIsEnabled))
            emit triggered(item->data(Qt::UserRole));
    };
    connect(list_, &QListWidget::itemClicked, this, activate);
    refreshTheme();
}
QListWidgetItem& Command::addItem(const QString& label, const QVariant& itemData,
                                  const QStringList& keywords) {
    auto* item = new QListWidgetItem(label, list_);
    item->setData(Qt::UserRole, itemData.isValid() ? itemData : QVariant(label));
    item->setData(Qt::UserRole + 1, keywords);
    filter(search_->text());
    return *item;
}
void Command::addGroup(const QString& label) {
    auto* item = new QListWidgetItem(label, list_);
    item->setFlags(Qt::NoItemFlags);
    item->setData(Qt::UserRole + 2, true);
    auto f = font();
    f.setPixelSize(12);
    item->setFont(f);
    item->setForeground(colour(*this, Role::MutedForeground));
}
void Command::setItems(const QList<CommandEntry>& entries) {
    list_->clear();
    QString group;
    for (const auto& entry : entries) {
        if (entry.group != group) {
            group = entry.group;
            if (!group.isEmpty()) addGroup(group);
        }
        auto* item = new QListWidgetItem(entry.label, list_);
        item->setData(Qt::UserRole, entry.value.isValid() ? entry.value : QVariant(entry.label));
        item->setData(Qt::UserRole + 1, entry.keywords);
        QStringList hints;
        if (!entry.metadata.isEmpty()) hints << entry.metadata;
        if (!entry.shortcut.isEmpty()) hints << entry.shortcut;
        if (!hints.isEmpty()) {
            item->setData(commandHintRole, hints.join(QStringLiteral("   ")));
            item->setData(Qt::AccessibleDescriptionRole, hints.join(QStringLiteral(", ")));
        }
    }
    filter(search_->text());
}
void Command::clearItems() {
    list_->clear();
    filter(search_->text());
}
void Command::setEmptyText(const QString& text) {
    empty_->setText(text);
}
void Command::filter(const QString& text) {
    QListWidgetItem* first = nullptr;
    QListWidgetItem* group = nullptr;
    bool groupVisible = false;
    for (int row = 0; row < list_->count(); ++row) {
        auto* item = list_->item(row);
        if (item->data(Qt::UserRole + 2).toBool()) {
            if (group)
                group->setHidden(!groupVisible);
            group = item;
            groupVisible = false;
            continue;
        }
        const auto haystack =
            item->text() + " " + item->data(Qt::UserRole + 1).toStringList().join(' ');
        const bool visible = haystack.contains(text, Qt::CaseInsensitive);
        item->setHidden(!visible);
        groupVisible |= visible;
        if (visible && (item->flags() & Qt::ItemIsEnabled) && !first)
            first = item;
    }
    if (group)
        group->setHidden(!groupVisible);
    list_->setCurrentItem(first);
    if (!first && empty_->isHidden()) detail::announce(*search_, empty_->text());
    empty_->setVisible(!first);
    list_->setVisible(first != nullptr);
}
bool Command::eventFilter(QObject* object, QEvent* event) {
    if ((object == search_ || object == list_) && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (object == search_ && (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up)) {
            QApplication::sendEvent(list_, event);
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            auto* item = list_->currentItem();
            if (item && !item->isHidden() && (item->flags() & Qt::ItemIsEnabled))
                emit triggered(item->data(Qt::UserRole));
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}
void Command::refreshTheme() {
    // Only the list has a stylesheet. One on this widget would restyle the search field too.
    const auto sheet = detail::themedScrollBarSheet(*list_) +
                       QString("QListWidget { background: transparent; color: %1; border: none; outline: 0; } "
                               "QListWidget::item { padding: 6px 8px; border-radius: 6px; } "
                               "QListWidget::item:selected { background: %2; color: %1; }")
                           .arg(css(*this, Role::Foreground), css(*this, Role::Accent));
    if (list_->styleSheet() != sheet) list_->setStyleSheet(sheet);
    for (int row = 0; row < list_->count(); ++row)
        if (auto* item = list_->item(row); item->data(Qt::UserRole + 2).toBool())
            item->setForeground(colour(*this, Role::MutedForeground));
    update();
}
void Command::paintEvent(QPaintEvent*) {
    // An embedded command list shares the surrounding popover's surface.
    // A second rounded outline cuts through the footer on compound pickers.
    if (qobject_cast<Popover*>(window())) return;
    if (auto* dialog = qobject_cast<Dialog*>(window()); dialog && parentWidget() == &dialog->panel()) return;
    QPainter p(this);
    rounded(p, QRectF(rect()).adjusted(.5, .5, -.5, -.5), colour(*this, Role::Popover),
            colour(*this, Role::Border), 8);
}
void Command::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange)
        refreshTheme();
}

Calendar::Calendar(QWidget* parent) : QCalendarWidget(parent) {
    setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    setHorizontalHeaderFormat(QCalendarWidget::ShortDayNames);
    setGridVisible(false);
    setFirstDayOfWeek(locale().firstDayOfWeek());
    setMinimumSize(252, 252);
    setAccessibleName(tr("Calendar"));
    if (auto* days = findChild<QTableView*>()) {
        days->setAccessibleName(tr("Days"));
        new detail::FocusRing(*days);
    }
    connect(this, &QCalendarWidget::clicked, this, &Calendar::choose);
    refreshTheme();
}
void Calendar::setRangeSelection(bool enabled) {
    rangeSelection_ = enabled;
    selectingEnd_ = false;
    updateCells();
}
void Calendar::setSelectedRange(QDate first, QDate last) {
    if (!first.isValid() || !last.isValid() || first > last || first < minimumDate() ||
        last > maximumDate())
        return;
    rangeStart_ = first;
    rangeEnd_ = last;
    setSelectedDate(first);
    selectingEnd_ = false;
    updateCells();
    emit rangeChanged(first, last);
}
void Calendar::choose(QDate date) {
    if (!rangeSelection_)
        return;
    if (!selectingEnd_) {
        rangeStart_ = date;
        rangeEnd_ = QDate{};
        selectingEnd_ = true;
    } else {
        rangeEnd_ = date;
        if (rangeStart_ > rangeEnd_)
            std::swap(rangeStart_, rangeEnd_);
        selectingEnd_ = false;
    }
    updateCells();
    emit rangeChanged(rangeStart_, rangeEnd_);
}
void Calendar::refreshTheme() {
    for (auto* child : findChildren<QWidget*>()) {
        if (child->objectName() == "qt_calendar_navigationbar")
            child->setStyleSheet(
                QString("QWidget#qt_calendar_navigationbar { background: %1; } QToolButton { "
                        "background: transparent; color: %2; border: none; border-radius: 6px; "
                        "padding: 4px; } "
                        // Qt draws a dropdown caret on the month button. The month and the year
                        // are separate controls here, so that caret lands between them and reads
                        // as a stray arrow rather than as part of either. The stock calendar puts
                        // one chevron at the end of a single month-and-year trigger, so the
                        // indicator is suppressed here rather than left floating mid-bar. The
                        // button still opens its menu on click.
                        "QToolButton#qt_calendar_monthbutton { padding-right: 4px; } "
                        "QToolButton#qt_calendar_monthbutton::menu-indicator { image: none; "
                        "width: 0px; height: 0px; } "
                        "QToolButton:hover { background: %3; }")
                    .arg(css(*this, Role::Background), css(*this, Role::Foreground),
                         css(*this, Role::Muted)));
    }
    QTextCharFormat heading;
    heading.setForeground(colour(*this, Role::MutedForeground));
    heading.setBackground(Qt::transparent);
    heading.setFontWeight(QFont::Normal);
    setHeaderTextFormat(heading);
    for (const auto day : {Qt::Saturday, Qt::Sunday})
        setWeekdayTextFormat(day, heading);
    for (const auto* name : {"qt_calendar_prevmonth", "qt_calendar_nextmonth"}) {
        if (auto* button = findChild<QToolButton*>(name)) {
            QPixmap image(32, 32);
            image.setDevicePixelRatio(2);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(colour(*this, Role::Foreground), 1.5, Qt::SolidLine,
                                Qt::RoundCap, Qt::RoundJoin));
            const bool previous = button->objectName().endsWith("prevmonth");
            QPolygonF points;
            points << QPointF(previous ? 10 : 6, 4) << QPointF(previous ? 6 : 10, 8)
                   << QPointF(previous ? 10 : 6, 12);
            painter.drawPolyline(points);
            painter.end();
            button->setArrowType(Qt::NoArrow);
            button->setIcon(QIcon(image));
            button->setIconSize(QSize(16, 16));
            // Qt gives these buttons Qt::NoFocus, so the only way to change month is a
            // pointer. Give them a place in the tab order, a name and a ring, so the
            // calendar is operable without a mouse. The chevron replaces the stock arrow,
            // so the name has to be supplied here.
            //
            // No minimum size is set: the navigation bar stylesheet pads these by 4 pixels,
            // so a 16 pixel chevron is already a 24 pixel target, which is the minimum.
            // Forcing them wider pushed them out to the edges of the bar and pulled them
            // away from the month and year they control.
            button->setFocusPolicy(Qt::StrongFocus);
            button->setAccessibleName(previous ? tr("Previous month") : tr("Next month"));
            button->setAccessibleDescription(
                    previous ? tr("Show the previous month") : tr("Show the next month"));
            if (!button->property("shadcnCalendarKeyboard").toBool()) {
                button->setProperty("shadcnCalendarKeyboard", true);
                new detail::FocusRing(*button);
                // HTML buttons activate on Enter; Qt tool buttons supply Space natively.
                for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
                    auto* activate = new QShortcut(QKeySequence(key), button);
                    activate->setContext(Qt::WidgetShortcut);
                    connect(activate, &QShortcut::activated, button, &QToolButton::click);
                }
            }
        }
    }
    updateCells();
}
void Calendar::changeEvent(QEvent* event) {
    QCalendarWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange)
        refreshTheme();
}
void Calendar::paintCell(QPainter* p, const QRect& rect, QDate date) const {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setFont(font());
    p->setPen(Qt::NoPen);
    p->fillRect(rect, colour(*this, Role::Background));
    const bool inRange = rangeSelection_ && rangeStart_.isValid() && rangeEnd_.isValid() &&
                         date >= rangeStart_ && date <= rangeEnd_;
    const bool endpoint = selectionMode() != QCalendarWidget::NoSelection &&
                          (rangeSelection_ ? (date == rangeStart_ || date == rangeEnd_)
                                           : date == selectedDate());
    const bool disabled = date < minimumDate() || date > maximumDate();
    if (inRange) {
        p->setBrush(colour(*this, Role::Muted));
        p->drawRect(rect);
    }
    if (endpoint || date == QDate::currentDate()) {
        p->setBrush(colour(*this, endpoint ? Role::Primary : Role::Muted));
        p->drawRoundedRect(rect.adjusted(1, 1, -1, -1), 6, 6);
    }
    p->setPen(colour(*this, endpoint                       ? Role::PrimaryForeground
                            : date.month() != monthShown() ? Role::MutedForeground
                                                           : Role::Foreground));
    if (disabled)
        p->setOpacity(.5);
    p->drawText(rect, Qt::AlignCenter, QString::number(date.day()));
    p->restore();
}
DatePicker::DatePicker(QWidget* parent)
    : Button(tr("Pick a date"), parent), calendar_(nullptr), popup_(new Popover(this)) {
    setVariant(Variant::Outline);
    setIcon(detail::glyph(detail::Glyph::ChevronDown));
    setTrailingIcon(true);
    popup_->setContentWidth(280);
    calendar_ = new Calendar(popup_);
    popup_->content().addWidget(calendar_);
    connect(this, &Button::clicked, this, [this] { popup_->showFor(*this); });
    connect(calendar_, &QCalendarWidget::clicked, this, [this](QDate date) {
        setDate(date);
        popup_->hide();
    });
    connect(calendar_, &QCalendarWidget::activated, this, [this](QDate date) {
        setDate(date);
        popup_->hide();
    });
}
void DatePicker::setDate(QDate date) {
    if (date.isValid() && (date < calendar_->minimumDate() || date > calendar_->maximumDate()))
        return;
    const auto selectionMode = date.isValid() ? QCalendarWidget::SingleSelection
                                              : QCalendarWidget::NoSelection;
    if (date_ == date && calendar_->selectionMode() == selectionMode)
        return;
    const bool changed = date_ != date;
    date_ = date;
    calendar_->setSelectionMode(selectionMode);
    if (date.isValid())
        calendar_->setSelectedDate(date);
    setText(date.isValid() ? locale().toString(date, QLocale::LongFormat) : tr("Pick a date"));
    if (changed)
        emit dateChanged(date);
    update();
}
QColor DatePicker::labelColour(const QColor& base) const {
    // Upstream pairs data-empty with text-muted-foreground: an unset date reads
    // as a placeholder, not as ordinary button text.
    return date_.isValid() ? base : colour(*this, Role::MutedForeground);
}

Field::Field(const QString& text, QWidget* parent)
    : QWidget(parent), layout_(new QVBoxLayout(this)), label_(new Label(text, this)),
      description_(new QLabel(this)), error_(new QLabel(this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(6);
    // Long labels must wrap instead of forcing a horizontal scroll bar
    // across the entire form and clipping the other editors' right edges.
    label_->setWordWrap(true);
    label_->setMinimumWidth(1);
    layout_->addWidget(label_);
    layout_->addWidget(description_);
    layout_->addWidget(error_);
    description_->setWordWrap(true);
    error_->setWordWrap(true);
    description_->setTextFormat(Qt::PlainText);
    error_->setTextFormat(Qt::PlainText);
    description_->hide();
    error_->hide();
    refreshTheme();
}
void Field::setControl(QWidget* control) {
    if (control_ == control)
        return;
    if (control_) {
        auto* old = control_.data();
        layout_->removeWidget(old);
        old->hide();
        old->setParent(nullptr);
        label_->setBuddy(nullptr);
        control_.clear();
    }
    if (control) {
        control->setParent(this);
        layout_->insertWidget(1, control);
        control_ = control;
        label_->setBuddy(control);
        if (control->accessibleName().isEmpty())
            control->setAccessibleName(label_->text());
    }
}
void Field::setLabel(const QString& text) {
    label_->setText(text);
    if (control_)
        control_->setAccessibleName(text);
}
void Field::setDescription(const QString& text) {
    description_->setText(text);
    description_->setVisible(!text.isEmpty());
    if (control_ && error_->text().isEmpty())
        control_->setAccessibleDescription(text);
}
void Field::setError(const QString& text) {
    if (error_->text() != text && !text.isEmpty()) detail::announce(*this, tr("%1: %2").arg(label_->text(), text));
    error_->setText(text);
    error_->setVisible(!text.isEmpty());
    if (control_) {
        control_->setProperty("invalid", !text.isEmpty());
        control_->setAccessibleDescription(text.isEmpty() ? description_->text() : text);
        QAccessibleEvent event(control_, QAccessible::DescriptionChanged);
        QAccessible::updateAccessibility(&event);
    }
}
QString Field::error() const {
    return error_->text();
}
void Field::setValidator(std::function<QString()> validator) {
    validator_ = std::move(validator);
}
bool Field::validate() {
    setError(validator_ && control_ && control_->isEnabled() ? validator_() : QString{});
    return error_->text().isEmpty();
}
void Field::refreshTheme() {
    detail::keepColour(*description_, *this, QPalette::WindowText,
                       [](const QWidget& w) { return colour(w, Role::MutedForeground); });
    detail::keepColour(*error_, *this, QPalette::WindowText,
                       [](const QWidget& w) { return colour(w, Role::Destructive); });
}
void Field::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange)
        refreshTheme();
}
Form::Form(QWidget* parent) : QWidget(parent), layout_(new QVBoxLayout(this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(20);
}
Field& Form::addField(const QString& label, QWidget* control) {
    auto* field = new Field(label, this);
    field->setControl(control);
    fields_.append(field);
    layout_->addWidget(field);
    return *field;
}
bool Form::validate() {
    bool valid = true;
    QWidget* first = nullptr;
    for (const auto& field : fields_)
        if (field && !field->validate()) {
            valid = false;
            if (!first)
                first = field->control();
        }
    if (first)
        first->setFocus();
    return valid;
}
void Form::submit() {
    if (validate())
        emit submitted();
}

InputOTP::InputOTP(int length, QWidget* parent) : QLineEdit(parent), length_(length) {
    if (length < 1 || length > 32)
        throw std::invalid_argument("InputOTP length must be between 1 and 32");
    setMaxLength(length);
    setFrame(false);
    setAlphanumeric(false);
    setAccessibleName(tr("Verification code"));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    blink_.setInterval(std::max(100, QApplication::cursorFlashTime() / 2));
    connect(&blink_, &QTimer::timeout, this, [this] {
        caret_ = !caret_;
        if (hasFocus())
            update();
    });
    connect(this, &QLineEdit::textChanged, this, [this](const QString& text) {
        emit codeChanged(text);
        if (text.size() == length_)
            emit completed(text);
        update();
    });
    connect(this, &QLineEdit::cursorPositionChanged, this, [this] {
        caret_ = true;
        update();
    });
}
bool InputOTP::allowed(QChar c) const {
    return (c >= '0' && c <= '9') ||
           (alphanumeric_ && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')));
}
QString InputOTP::code() const {
    return text();
}
bool InputOTP::setCode(const QString& code) {
    if (code.size() > length_ ||
        !std::all_of(code.begin(), code.end(), [this](QChar c) { return allowed(c); }))
        return false;
    setText(code);
    return true;
}
void InputOTP::setAlphanumeric(bool enabled) {
    alphanumeric_ = enabled;
    const auto pattern = enabled ? QString("[A-Za-z0-9]{0,%1}") : QString("[0-9]{0,%1}");
    auto* old = validator();
    setValidator(new QRegularExpressionValidator(QRegularExpression(pattern.arg(length_)), this));
    if (old && old->parent() == this)
        delete old;
    const auto value = text();
    if (!std::all_of(value.begin(), value.end(), [this](QChar c) { return allowed(c); }))
        clear();
}
bool InputOTP::event(QEvent* event) {
    const bool result = QLineEdit::event(event);
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut ||
        event->type() == QEvent::Show || event->type() == QEvent::Hide ||
        event->type() == QEvent::StyleChange || event->type() == QEvent::EnabledChange) {
        if (isVisible() && hasFocus() && isEnabled() && !reduced(*this))
            blink_.start();
        else {
            blink_.stop();
            caret_ = true;
        }
        update();
    }
    return result;
}
QSize InputOTP::sizeHint() const {
    return {length_ * 32 + 2, 34};
}
void InputOTP::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font());
    if (!isEnabled())
        p.setOpacity(.5);
    const int cursor = std::min(cursorPosition(), length_ - 1);
    const auto text = this->text();
    for (int index = 0; index < length_; ++index) {
        const int visual = layoutDirection() == Qt::RightToLeft ? length_ - index - 1 : index;
        QRectF cell(visual * 32 + .5, .5, 32, height() - 1);
        rounded(p, cell, colour(*this, Role::Background),
                colour(*this, hasFocus() && index == cursor && !detail::quietFocus() ? Role::Ring : Role::Input),
                index == 0 || index == length_ - 1 ? 8 : 0);
        if (selectionStart() >= 0 && index >= selectionStart() &&
            index < selectionStart() + selectedText().size()) {
            p.fillRect(cell.adjusted(2, 2, -2, -2), colour(*this, Role::Accent));
        }
        p.setPen(colour(*this, Role::Foreground));
        if (index < text.size())
            p.drawText(cell, Qt::AlignCenter, text.mid(index, 1));
        else if (hasFocus() && index == cursor && caret_)
            p.drawLine(QPointF(cell.center().x(), 9), QPointF(cell.center().x(), height() - 9));
    }
}
void InputOTP::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QLineEdit::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    int index = static_cast<int>(event->position().x()) / 32;
    if (layoutDirection() == Qt::RightToLeft)
        index = length_ - 1 - index;
    selectionAnchor_ = std::clamp(index, 0, static_cast<int>(text().size()));
    setCursorPosition(selectionAnchor_);
    event->accept();
}
void InputOTP::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) {
        int index = static_cast<int>(event->position().x()) / 32;
        if (layoutDirection() == Qt::RightToLeft)
            index = length_ - 1 - index;
        index = std::clamp(index, 0, static_cast<int>(text().size()));
        setSelection(selectionAnchor_, index - selectionAnchor_);
        event->accept();
    } else
        QLineEdit::mouseMoveEvent(event);
}

Table::Table(QWidget* parent) : QTableView(parent) {
    new detail::FocusRing(*this);
    // The arrow keys go from cell to cell. Tab would too, round and round without an end.
    setTabKeyNavigation(false);
    setShowGrid(false);
    setFrameShape(QFrame::NoFrame);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setAlternatingRowColors(false);
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(36);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setStretchLastSection(true);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    horizontalHeader()->setFixedHeight(40);
    refreshTheme();
}
void Table::refreshTheme() {
    auto p = palette();
    p.setColor(QPalette::Base, colour(*this, Role::Background));
    p.setColor(QPalette::Text, colour(*this, Role::Foreground));
    p.setColor(QPalette::Highlight, colour(*this, Role::Muted));
    p.setColor(QPalette::HighlightedText, colour(*this, Role::Foreground));
    setPalette(p);
    auto hover = colour(*this, Role::Muted);
    hover.setAlphaF(hover.alphaF() * .5F);
    // Qt adds about 4px beside the text of an item, which makes 8 in all, as in the headings.
    const auto tableSheet = QStringLiteral(
        "QTableView { background:%1; color:%2; selection-background-color:%3; selection-color:%2; outline:0; }"
        "QTableView::item { padding:6px 4px; }"
        "QTableView::item:hover { background:%4; color:%2; }"
        "QTableView::item:selected, QTableView::item:selected:active, QTableView::item:selected:!active {"
        "  background:%3; color:%2; }"
        "QTableCornerButton::section { background:%1; border:none; border-bottom:1px solid %5; }")
        .arg(css(*this, Role::Background), css(*this, Role::Foreground), css(*this, Role::Muted),
             hover.name(QColor::HexArgb), css(*this, Role::Border));
    if (styleSheet() != tableSheet) setStyleSheet(tableSheet);
    const auto headerSheet = QStringLiteral(
        "QHeaderView::section { background:%1; color:%2; border:none; border-bottom:"
        "1px solid %3; padding:8px; font-weight:500; }")
        .arg(css(*this, Role::Background), css(*this, Role::Foreground),
             css(*this, Role::Border));
    if (horizontalHeader()->styleSheet() != headerSheet)
        horizontalHeader()->setStyleSheet(headerSheet);
}
void Table::changeEvent(QEvent* event) {
    QTableView::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::ApplicationPaletteChange)
        refreshTheme();
}

void Table::paintEvent(QPaintEvent* event) {
    QTableView::paintEvent(event);
    // A line under every row but the last.
    QPainter painter(viewport());
    const auto* rows = verticalHeader();
    for (int place = 0; place < rows->count() - 1; ++place) {
        const auto row = rows->logicalIndex(place);
        if (!isRowHidden(row))
            painter.fillRect(0, rowViewportPosition(row) + rowHeight(row) - 1, viewport()->width(), 1,
                             colour(*this, Role::Border));
    }
}

TableCaption::TableCaption(const QString& text, QWidget* parent) : QLabel(text, parent) {
    setWordWrap(true);
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    refreshTheme();
}
void TableCaption::refreshTheme() {
    auto p = palette();
    p.setColor(QPalette::WindowText, colour(*this, Role::MutedForeground));
    setPalette(p);
    auto f = font();
    f.setPixelSize(14);
    setFont(f);
}
void TableCaption::changeEvent(QEvent* event) {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::ApplicationPaletteChange)
        refreshTheme();
}

TableFooter::TableFooter(QWidget* parent)
    : QFrame(parent), label_(new QLabel(this)), layout_(new QHBoxLayout(this)) {
    setFrameStyle(QFrame::NoFrame);
    label_->setTextFormat(Qt::PlainText);
    layout_->setContentsMargins(8, 8, 8, 8);
    layout_->addWidget(label_);
    layout_->addStretch(1);
    refreshTheme();
    label_->setFont(font());
}
void TableFooter::setText(const QString& text) { label_->setText(text); }
QString TableFooter::text() const { return label_->text(); }
void TableFooter::addWidget(QWidget& widget) {
    layout_->addWidget(&widget);
    // Given outright, because an inherited font is lost at the next theme change when any
    // ancestor has a stylesheet.
    if (!widget.testAttribute(Qt::WA_SetFont)) widget.setFont(font());
}
void TableFooter::refreshTheme() {
    auto p = palette();
    p.setColor(QPalette::WindowText, colour(*this, Role::Foreground));
    setPalette(p);
    auto f = font();
    f.setPixelSize(14);
    f.setWeight(QFont::Medium);
    setFont(f);
}
void TableFooter::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    auto fill = colour(*this, Role::Muted);
    fill.setAlphaF(fill.alphaF() * .5F);
    painter.fillRect(rect(), fill);
    painter.fillRect(0, 0, width(), 1, colour(*this, Role::Border));
}
void TableFooter::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::ApplicationPaletteChange)
        refreshTheme();
}

DataTable::DataTable(QWidget* parent) : Table(parent), proxy_(new QSortFilterProxyModel(this)) {
    proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    proxy_->setSortCaseSensitivity(Qt::CaseInsensitive);
    QTableView::setModel(proxy_);
    // Rows keep the model's order until someone sorts them.
    horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    setSortingEnabled(true);
}
void DataTable::setSourceModel(QAbstractItemModel* model) {
    checked_.clear();
    proxy_->setSourceModel(model);
}
void DataTable::setFilter(const QString& text, int column) {
    proxy_->setFilterKeyColumn(column);
    proxy_->setFilterFixedString(text);
}
void DataTable::setRowSelectionEnabled(bool enabled) {
    if (rowSelectionEnabled_ == enabled) return;
    rowSelectionEnabled_ = enabled;
    if (!selectAll_) {
        const auto isChecked = [this](int row) { return rowSelectionEnabled_ && isRowChecked(row); };
        auto* header = new RowCheckHeader(this);
        header->isChecked = isChecked;
        header->onClicked = [this](int row) { toggleRow(row); };
        setVerticalHeader(header);
        auto* delegate = new CheckedRowDelegate(this);
        delegate->isChecked = isChecked;
        setItemDelegate(delegate);

        selectAll_ = new Checkbox({}, this);
        selectAll_->setAccessibleName(tr("Select all rows"));
        connect(selectAll_, &QCheckBox::clicked, this, [this] {
            const bool on = checkedRowCount() < proxy_->rowCount();
            for (int row = 0; row < proxy_->rowCount(); ++row) setRowChecked(row, on);
            refreshChecks();
            emit rowCheckedChanged(-1, on);
        });
        for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved})
            connect(proxy_, signal, this, &DataTable::refreshChecks);
        connect(proxy_, &QAbstractItemModel::modelReset, this, &DataTable::refreshChecks);
    }
    verticalHeader()->setVisible(enabled);
    selectAll_->setVisible(enabled);
    updateGeometries();
    refreshChecks();
}
QList<int> DataTable::checkedRows() const {
    QList<int> rows;
    for (const auto& index : checked_)
        if (index.isValid()) rows << index.row();
    std::ranges::sort(rows);
    return rows;
}
int DataTable::checkedRowCount() const {
    int count = 0;
    for (int row = 0; row < proxy_->rowCount(); ++row) count += isRowChecked(row);
    return count;
}
bool DataTable::isRowChecked(int row) const {
    return checked_.contains(QPersistentModelIndex(proxy_->mapToSource(proxy_->index(row, 0))));
}
void DataTable::setRowChecked(int row, bool on) {
    const QPersistentModelIndex record(proxy_->mapToSource(proxy_->index(row, 0)));
    checked_.removeAll(record);
    if (on) checked_ << record;
}
void DataTable::toggleRow(int row) {
    const bool on = !isRowChecked(row);
    setRowChecked(row, on);
    refreshChecks();
    emit rowCheckedChanged(proxy_->mapToSource(proxy_->index(row, 0)).row(), on);
}
void DataTable::refreshChecks() {
    const auto checked = checkedRowCount();
    selectAll_->setTristate(false);
    selectAll_->setCheckState(checked == 0                     ? Qt::Unchecked
                              : checked == proxy_->rowCount() ? Qt::Checked
                                                              : Qt::PartiallyChecked);
    verticalHeader()->viewport()->update();
    viewport()->update();
}
void DataTable::updateGeometries() {
    Table::updateGeometries();
    if (!selectAll_) return;
    const auto* rows = verticalHeader();
    const auto size = selectAll_->sizeHint();
    selectAll_->setGeometry(rows->x() + (rows->width() - size.width()) / 2,
                            horizontalHeader()->y() + (horizontalHeader()->height() - size.height()) / 2,
                            size.width(), size.height());
    selectAll_->raise();
}
void DataTable::keyPressEvent(QKeyEvent* event) {
    if (rowSelectionEnabled_ && event->key() == Qt::Key_Space && currentIndex().isValid()) {
        toggleRow(currentIndex().row());
        event->accept();
        return;
    }
    Table::keyPressEvent(event);
}

Chart::Chart(QWidget* parent)
    : QWidget(parent), animation_(new QVariantAnimation(this)), tooltip_(new QLabel(this)) {
    setMouseTracking(true);
    setMinimumSize(160, 120);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Chart"));
    tooltip_->setTextFormat(Qt::PlainText);
    tooltip_->setAttribute(Qt::WA_TransparentForMouseEvents);
    tooltip_->setContentsMargins(10, 7, 10, 7);
    auto tooltipFont = font();
    tooltipFont.setPixelSize(12);
    tooltip_->setFont(tooltipFont);
    tooltip_->hide();
    refreshTooltip();
    animation_->setStartValue(0.0);
    animation_->setEndValue(1.0);
    // A tooltip is triggered by hover, so it is a high-frequency interaction. The
    // prescription for those is instant feedback or a transition of 150ms or less;
    // the previous 500ms read as lag between pointing and reading.
    animation_->setDuration(150);
    animation_->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        amount_ = value.toDouble();
        update();
    });
}
void Chart::setChartType(ChartType type) {
    type_ = type;
    animate();
}
std::expected<void, ValueError> Chart::setSeries(QList<ChartSeries> series) {
    for (const auto& row : series)
        for (double value : row.values)
            if (!std::isfinite(value))
                return std::unexpected(ValueError::NonFinite);
    series_ = std::move(series);
    hover_ = -1;
    tooltip_->hide();
    QStringList descriptions;
    for (const auto& row : series_) {
        QStringList values;
        for (double value : row.values)
            values << detail::fullNumber(value);
        descriptions << row.name + ": " + values.join(", ");
    }
    setAccessibleDescription(descriptions.join(". "));
    animate();
    return {};
}
void Chart::setLabels(QStringList labels) {
    labels_ = std::move(labels);
    update();
}
void Chart::setLegendVisible(bool visible) {
    legend_ = visible;
    update();
}
QSize Chart::sizeHint() const {
    return {480, 280};
}
QRectF Chart::plotRect() const {
    if (type_ == ChartType::HorizontalBar) {
        int labelWidth = 0;
        for (const auto& label : labels_)
            labelWidth = std::max(labelWidth, fontMetrics().horizontalAdvance(label));
        return QRectF(rect()).adjusted(std::min(width()/3, labelWidth + 18), 10,
                                      -std::min(width()/4, 84), legend_ ? -30 : -10);
    }
    return QRectF(rect()).adjusted(44, 12, -12, legend_ ? -54 : -30);
}
void Chart::refreshTooltip() {
    tooltip_->setStyleSheet(QString("QLabel { background: %1; color: %2; border: 1px solid %3; "
                                    "border-radius: 8px; }")
                                .arg(css(*this, Role::Popover), css(*this, Role::PopoverForeground),
                                     css(*this, Role::Border)));
}
void Chart::animate() {
    animation_->stop();
    if (isVisible() && !reduced(*this)) {
        animation_->start();
    } else {
        amount_ = 1;
        update();
    }
}
bool Chart::event(QEvent* event) {
    const bool result = QWidget::event(event);
    if (event->type() == QEvent::Hide) {
        animation_->stop();
        amount_ = 1;
        tooltip_->hide();
    } else if (event->type() == QEvent::StyleChange) {
        if (reduced(*this)) {
            animation_->stop();
            amount_ = 1;
        }
        refreshTooltip();
        update();
    }
    return result;
}
void Chart::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    auto font = this->font();
    font.setPixelSize(12);
    p.setFont(font);
    const auto area = plotRect();
    if (area.width() <= 0 || area.height() <= 0)
        return;
    if (series_.isEmpty()) {
        p.setPen(colour(*this, Role::MutedForeground));
        p.drawText(rect(), Qt::AlignCenter, tr("No data"));
        return;
    }
    qsizetype count = 0;
    double low = 0, high = 0;
    for (const auto& row : series_) {
        count = std::max(count, row.values.size());
        for (double v : row.values) {
            low = std::min(low, v);
            high = std::max(high, v);
        }
    }
    if (count == 0) {
        p.setPen(colour(*this, Role::MutedForeground));
        p.drawText(rect(), Qt::AlignCenter, tr("No data"));
        return;
    }
    const double scale = std::max({std::abs(low), std::abs(high), 1.0});
    low /= scale;
    high /= scale;
    if (high == low) high = low + 1;
    const auto y = [&](double value) {
        return area.bottom() -
               ((value / scale * amount_ - low) / (high - low)) * area.height();
    };
    const double step = area.width() / static_cast<double>(std::max<qsizetype>(1, count));
    if (type_ == ChartType::HorizontalBar) {
        const double band = area.height()/count;
        const double lane = band/series_.size();
        const double zero = area.left() - low/(high-low)*area.width();
        p.setPen(QPen(colour(*this, Role::Border), 1));
        p.drawLine(QPointF(zero,area.top()),QPointF(zero,area.bottom()));
        for (qsizetype i=0; i<count; ++i) {
            const double top = area.top()+i*band;
            p.setPen(colour(*this,Role::Foreground));
            const auto label = p.fontMetrics().elidedText(labels_.value(i),Qt::ElideMiddle,int(area.left())-14);
            p.drawText(QRectF(4,top,area.left()-14,band),Qt::AlignRight|Qt::AlignVCenter,label);
            for (qsizetype j=0; j<series_.size(); ++j) {
                const auto& row = series_.at(j);
                if (i>=row.values.size()) continue;
                const double value = row.values.at(i);
                const double length = (value/scale)/(high-low)*area.width()*amount_;
                const double h = std::min(22.,lane*.68);
                const double center = top + (j+.5)*lane;
                p.setPen(Qt::NoPen);
                p.setBrush(colour(*this,row.colour));
                p.drawRoundedRect(QRectF(std::min(zero,zero+length),center-h/2,std::abs(length),h),3,3);
                p.setPen(colour(*this,Role::Foreground));
                const int room = width()-int(area.right())-6;
                const auto number = p.fontMetrics().elidedText(detail::fullNumber(value),Qt::ElideRight,room);
                p.drawText(QRectF(area.right()+4,top+j*lane,room,lane),Qt::AlignRight|Qt::AlignVCenter,number);
            }
        }
    } else if (type_ == ChartType::Pie) {
        double sum = 0;
        for (double v : series_.first().values)
            sum += std::max(0.0, v / scale);
        if (sum <= 0)
            return;
        const int diameter = static_cast<int>(std::min(area.width(), area.height()));
        const QRect pie(static_cast<int>(area.center().x()) - diameter / 2,
                        static_cast<int>(area.center().y()) - diameter / 2, diameter, diameter);
        double angle = 90;
        for (qsizetype i = 0; i < series_.first().values.size(); ++i) {
            const double span =
                (std::max(0.0, series_.first().values[i] / scale) / sum) * 360 * amount_;
            p.setBrush(colour(*this, static_cast<Role>(static_cast<int>(Role::Chart1) + i % 5)));
            p.setPen(QPen(colour(*this, Role::Background), 2));
            p.drawPie(pie, qRound(angle * 16), qRound(-span * 16));
            angle -= span;
        }
    } else {
        for (int i = 0; i <= 4; ++i) {
            const double yy = area.top() + area.height() * i / 4;
            p.setPen(QPen(colour(*this, Role::Border), 1, Qt::DashLine));
            p.drawLine(QPointF(area.left(), yy), QPointF(area.right(), yy));
            p.setPen(colour(*this, Role::MutedForeground));
            const double value = std::clamp(high - (high - low) * i / 4, low, high) * scale;
            p.drawText(QRectF(0, yy - 9, area.left() - 8, 18), Qt::AlignRight | Qt::AlignVCenter,
                       detail::shortNumber(value));
        }
        for (qsizetype s = 0; s < series_.size(); ++s) {
            const auto& row = series_[s];
            const auto ink = colour(*this, row.colour);
            QPainterPath path;
            for (qsizetype i = 0; i < row.values.size(); ++i) {
                const double x = area.left() + step * (static_cast<double>(i) + .5);
                const double yy = y(row.values[i]);
                if (type_ == ChartType::Bar) {
                    const double barWidth = step * .75 / static_cast<double>(series_.size());
                    const double xx = x - step * .375 + barWidth * static_cast<double>(s);
                    p.setPen(Qt::NoPen);
                    p.setBrush(ink);
                    p.drawRoundedRect(
                        QRectF(xx, std::min(yy, y(0)), barWidth - 1, std::abs(y(0) - yy)), 3, 3);
                } else {
                    if (i == 0)
                        path.moveTo(x, yy);
                    else
                        path.lineTo(x, yy);
                }
            }
            if (type_ != ChartType::Bar && !row.values.isEmpty()) {
                if (type_ == ChartType::Area) {
                    auto filled = path;
                    filled.lineTo(
                        area.left() + step * (static_cast<double>(row.values.size()) - .5), y(0));
                    filled.lineTo(area.left() + step * .5, y(0));
                    filled.closeSubpath();
                    auto fill = ink;
                    fill.setAlphaF(.2f);
                    p.fillPath(filled, fill);
                }
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(ink, 2));
                p.drawPath(path);
            }
        }
        p.setPen(colour(*this, Role::MutedForeground));
        for (qsizetype i = 0; i < labels_.size() && i < count; ++i) {
            if (count > 12 && i % (count / 12 + 1) != 0)
                continue;
            p.drawText(
                QRectF(area.left() + step * static_cast<double>(i), area.bottom() + 8, step, 18),
                Qt::AlignCenter,
                fontMetrics().elidedText(labels_[i], Qt::ElideRight,
                                         std::max(1, static_cast<int>(step) - 4)));
        }
    }
    if (legend_) {
        int x = 44;
        for (const auto& row : series_) {
            p.setPen(Qt::NoPen);
            p.setBrush(colour(*this, row.colour));
            p.drawRoundedRect(QRectF(x, height() - 20, 8, 8), 2, 2);
            p.setPen(colour(*this, Role::Foreground));
            p.drawText(x + 14, height() - 12, row.name);
            x += fontMetrics().horizontalAdvance(row.name) + 36;
        }
    }
}
void Chart::mouseMoveEvent(QMouseEvent* event) {
    const auto area = plotRect();
    qsizetype count = 0;
    for (const auto& series : series_)
        count = std::max(count, series.values.size());
    if (count == 0 || !area.contains(event->position())) {
        tooltip_->hide();
        hover_ = -1;
        return;
    }
    auto index = std::clamp(static_cast<int>((event->position().x() - area.left()) /
                                                   area.width() * static_cast<double>(count)),
                                  0, static_cast<int>(count) - 1);
    if (type_ == ChartType::HorizontalBar)
        index = std::clamp(int((event->position().y()-area.top())/area.height()*count),0,int(count)-1);
    if (type_ == ChartType::Pie) {
        const auto delta = event->position() - area.center();
        const auto radius = std::min(area.width(), area.height()) / 2;
        if (std::hypot(delta.x(), delta.y()) > radius) {
            tooltip_->hide();
            hover_ = -1;
            return;
        }
        const auto& values = series_.first().values;
        double scale = 1;
        for (double value : values) scale = std::max(scale, value);
        double sum = 0;
        for (double value : values) sum += std::max(0.0, value / scale);
        const double angle = std::fmod(std::atan2(delta.y(), delta.x()) + 2.5 * std::numbers::pi,
                                      2 * std::numbers::pi);
        const double target = angle / (2 * std::numbers::pi) * sum;
        double cumulative = 0;
        index = -1;
        for (qsizetype i = 0; i < values.size(); ++i) {
            cumulative += std::max(0.0, values[i] / scale);
            if (target < cumulative) { index = static_cast<int>(i); break; }
        }
        if (index < 0) { tooltip_->hide(); hover_ = -1; return; }
    }
    if (index != hover_) {
        hover_ = index;
        QStringList lines;
        if (index < labels_.size())
            lines << labels_[index];
        for (const auto& series : series_) {
            if (index < series.values.size())
                lines << series.name + ": " + detail::fullNumber(series.values[index]);
            if (type_ == ChartType::Pie) break;
        }
        tooltip_->setText(lines.join('\n'));
        tooltip_->adjustSize();
    }
    const auto point = event->position().toPoint() + QPoint(12, 12);
    tooltip_->move(std::clamp(point.x(), 4, std::max(4, width() - tooltip_->width() - 4)),
                   std::clamp(point.y(), 4, std::max(4, height() - tooltip_->height() - 4)));
    tooltip_->show();
    tooltip_->raise();
}
void Chart::leaveEvent(QEvent* event) {
    hover_ = -1;
    tooltip_->hide();
    QWidget::leaveEvent(event);
}

namespace {
/// Blend two role colours toward each other. The heatmap ramp is built from the
/// empty fill and the primary fill rather than from hard-coded greys, so a
/// caller that customises the theme gets a ramp in their own colours.
QColor mix(const QColor& from, const QColor& to, double t) {
    const auto f = static_cast<float>(std::clamp(t, 0.0, 1.0));
    return QColor::fromRgbF(float(from.redF() + (to.redF() - from.redF()) * f),
                            float(from.greenF() + (to.greenF() - from.greenF()) * f),
                            float(from.blueF() + (to.blueF() - from.blueF()) * f),
                            float(from.alphaF() + (to.alphaF() - from.alphaF()) * f));
}
} // namespace

namespace {
constexpr double kHeatmapCell = 12.0;
constexpr double kHeatmapGap = 3.0;
constexpr int kHeatmapLegend = 22;
constexpr qint64 kHeatmapMaxWeeks = (QWIDGETSIZE_MAX - 28) / 15;
} // namespace

Heatmap::Heatmap(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Activity heatmap"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // The grid paints its own cells and its own selection ring, so the platform
    // focus frame would describe the whole widget rather than the selected cell.
    new detail::FocusRing(*this);
}

std::expected<void, ValueError> Heatmap::setDays(QList<HeatmapDay> days) {
    for (const auto& day : days) {
        if (!std::isfinite(day.value)) return std::unexpected(ValueError::NonFinite);
        if (!day.date.isValid()) return std::unexpected(ValueError::OutOfRange);
    }
    if (!days.isEmpty()) {
        const auto [first, last] = std::minmax_element(days.begin(), days.end(),
            [](const HeatmapDay& a, const HeatmapDay& b) { return a.date < b.date; });
        // Leave room for either weekday origin and keep every size/index in range.
        if (!first->date.addDays(-6).isValid() || !last->date.addDays(6).isValid() ||
            first->date.daysTo(last->date) > (kHeatmapMaxWeeks - 1) * 7 ||
            days.size() > std::numeric_limits<int>::max())
            return std::unexpected(ValueError::OutOfRange);
    }
    input_ = std::move(days);
    relayout();
    return {};
}

void Heatmap::setMaximum(double maximum) {
    if (!std::isfinite(maximum) || maximum <= 0) return;
    maximum_ = maximum;
    relayout();
}

void Heatmap::setLevelCount(int count) {
    levelCount_ = std::clamp(count, 1, 4);
    relayout();
}

void Heatmap::setStartOfWeek(Qt::DayOfWeek day) {
    if (day < Qt::Monday || day > Qt::Sunday || day == startOfWeek_) return;
    startOfWeek_ = day;
    relayout();
}

void Heatmap::setWeekdayLabelsVisible(bool visible) {
    weekdayLabels_ = visible;
    updateGeometry();
    update();
}

void Heatmap::setLegendVisible(bool visible) {
    legend_ = visible;
    updateGeometry();
    update();
}

void Heatmap::setAccessiblePrefix(const QString& prefix) {
    prefix_ = prefix;
    if (selected_.x() >= 0) announceSelection();
}

void Heatmap::relayout() {
    // Weeks are columns and weekdays are rows, the layout a contribution graph
    // uses. A day before the first column's start-of-week and a day after the
    // last one get an empty cell rather than a shifted column, so the first and
    // last weeks are as wide as every other week.
    cells_.clear();
    index_.clear();
    std::sort(input_.begin(), input_.end(),
              [](const HeatmapDay& a, const HeatmapDay& b) { return a.date < b.date; });
    if (input_.isEmpty()) {
        weeks_ = 0;
        selected_ = {-1, -1};
        hovered_ = {-1, -1};
        updateGeometry();
        update();
        return;
    }
    const auto first = input_.first().date;
    const auto last = input_.last().date;
    firstWeekStart_ = first.addDays(-((first.dayOfWeek() - startOfWeek_ + 7) % 7));
    const auto lastWeekStart = last.addDays(-((last.dayOfWeek() - startOfWeek_ + 7) % 7));
    // Both starts are the same weekday, so the span is a whole number of weeks
    // and the count is that span plus the week the first day falls in.
    weeks_ = int(firstWeekStart_.daysTo(lastWeekStart) / 7) + 1;

    cells_.reserve(static_cast<size_t>(input_.size()));
    for (const auto& day : input_) {
        auto found = index_.constFind(day.date);
        if (found == index_.constEnd()) {
            const auto offset = static_cast<int>(cells_.size());
            cells_.push_back({day.date});
            index_.insert(day.date, offset);
            found = index_.constFind(day.date);
        }
        auto& cell = cells_[static_cast<size_t>(*found)];
        cell.value = day.value;
        // Four buckets over the caller's maximum, with the lowest non-empty
        // bucket starting above empty rather than at it. A day with any value is
        // never drawn as an empty cell, because that would say "nothing happened"
        // about a day that did.
        const auto fraction = std::clamp(day.value / maximum_, 0.0, 1.0);
        cell.level = fraction <= 0 ? 1
                                   : std::min(levelCount_, 1 + int(fraction * levelCount_));
    }
    if (selected_.x() >= weeks_) selected_ = {-1, -1};
    if (hovered_.x() >= weeks_) hovered_ = {-1, -1};
    if (selected_.x() < 0) selected_ = cellFor(last);
    announceSelection();
    updateGeometry();
    update();
}

QSize Heatmap::sizeHint() const {
    return {int(weeks_ * (kHeatmapCell + kHeatmapGap)) + (weekdayLabels_ ? 28 : 0),
            int(7 * (kHeatmapCell + kHeatmapGap)) + (legend_ ? kHeatmapLegend : 0) + 2};
}

QSize Heatmap::minimumSizeHint() const {
    auto hint = sizeHint();
    hint.setWidth(std::min(hint.width(), 160));
    return hint;
}

QRectF Heatmap::cellRect(int week, int day) const {
    const auto labelWidth = weekdayLabels_ ? 28.0 : 0.0;
    const auto pitch = (height() - (legend_ ? kHeatmapLegend : 0)) / 7.0 - kHeatmapGap;
    return {labelWidth + week * (kHeatmapCell + kHeatmapGap), day * (pitch + kHeatmapGap),
            kHeatmapCell, pitch};
}

QPoint Heatmap::cellAt(const QPointF& position) const {
    const auto x = position.x() - (weekdayLabels_ ? 28.0 : 0.0) + 1;
    const auto y = position.y() + 1;
    const auto pitch = (height() - (legend_ ? kHeatmapLegend : 0)) / 7.0;
    if (pitch <= 0 || !std::isfinite(x) || !std::isfinite(y) ||
        x < 0 || x >= weeks_ * (kHeatmapCell + kHeatmapGap) || y < 0 || y >= pitch * 7)
        return {-1, -1};
    const auto week = static_cast<int>(x / (kHeatmapCell + kHeatmapGap));
    const auto day = static_cast<int>(y / pitch);
    if (cellRect(week, day).adjusted(-1, -1, 1, 1).contains(position)) return {week, day};
    return {-1, -1};
}

const Heatmap::Cell* Heatmap::cellAt(QPoint cell) const {
    if (cell.x() < 0 || cell.x() >= weeks_ || cell.y() < 0 || cell.y() >= 7) return nullptr;
    return cellForDate(firstWeekStart_.addDays(cell.x() * 7 + cell.y()));
}

const Heatmap::Cell* Heatmap::cellForDate(const QDate& date) const {
    const auto found = index_.constFind(date);
    if (found == index_.constEnd()) return nullptr;
    return &cells_[static_cast<size_t>(*found)];
}

QColor Heatmap::levelColour(int level) const {
    if (level <= 0) return colour(*this, Role::Muted);
    const auto primary = colour(*this, Role::Primary);
    // The ramp mixes the muted fill toward the primary fill. The steps are
    // spaced so each level is visibly distinct from its neighbour at a glance.
    // The steps are the smallest moves that clear 3:1 against the page in both
    // colour modes, measured with the alpha composited rather than read from the
    // token. Level 0 is the empty swatch and carries no requirement of its own.
    static constexpr double steps[] = {0.0, 0.45, 0.60, 0.78, 1.0};
    const auto step = steps[std::clamp(level, 0, 4)];
    return mix(colour(*this, Role::Muted), primary, step);
}

QPoint Heatmap::cellFor(const QDate& date) const {
    const auto* entry = cellForDate(date);
    if (!entry) return {-1, -1};
    const auto offset = int(firstWeekStart_.daysTo(date));
    return {offset / 7, offset % 7};
}

QString Heatmap::cellText(QPoint cell) const {
    const auto* entry = cellAt(cell);
    if (!entry) return {};
    return prefix_.isEmpty()
        ? tr("%1: %2").arg(entry->date.toString(Qt::ISODate), QString::number(entry->value))
        : tr("%1, %2: %3").arg(prefix_, entry->date.toString(Qt::ISODate),
                               QString::number(entry->value));
}

void Heatmap::setSelectedCell(QPoint cell) {
    if (cell.x() < 0 || cell.x() >= weeks_ || cell.y() < 0 || cell.y() >= 7) return;
    if (selected_ == cell) return;
    selected_ = cell;
    announceSelection();
    if (hasFocus()) detail::announce(*this, accessibleDescription());
    update();
    if (const auto* entry = cellAt(cell))
        emit selectionChanged(entry->date, entry->value);
}

QString Heatmap::weekdayLabel(int row) const {
    // Only alternate rows are labelled, as a contribution graph does, so the
    // axis does not repeat seven identical short words. An unlabelled row
    // returns empty rather than a name the grid never shows.
    if (!weekdayLabels_ || row < 0 || row > 6 || row % 2 != 0) return {};
    // A row holds the weekday startOfWeek_ + row. The names are indexed
    // Monday-first from zero while Qt numbers Monday as one, so the row is
    // offset by the start of the week and brought back to a zero-based name.
    // Using the row index directly would label a Monday row "Tue".
    static const QStringList names{ tr("Mon"), tr("Tue"), tr("Wed"), tr("Thu"),
                                    tr("Fri"), tr("Sat"), tr("Sun") };
    return names.at(int((startOfWeek_ + row - 1) % 7));
}

void Heatmap::announceSelection() {
    // The grid is one focus stop, so the selected cell's date and value are the
    // widget's own description. Without this the widget would be announced as an
    // unlabelled group and the values would be unreachable.
    setAccessibleDescription(cellText(selected_));
}

void Heatmap::moveSelection(int weeks, int days) {
    if (weeks_ == 0) return;
    if (selected_.x() < 0) {
        setSelectedCell({weeks_ - 1, 6});
        return;
    }
    // Wrapping at the edges keeps every cell reachable without a scroll.
    auto column = selected_.x() + weeks;
    auto row = selected_.y() + days;
    column = ((column % weeks_) + weeks_) % weeks_;
    row = ((row % 7) + 7) % 7;
    setSelectedCell({column, row});
}

void Heatmap::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto font = this->font();
    font.setPixelSize(11);
    painter.setFont(font);
    if (weeks_ == 0) {
        painter.setPen(colour(*this, Role::MutedForeground));
        painter.drawText(rect(), Qt::AlignCenter, tr("No activity"));
        return;
    }
    if (weekdayLabels_) {
        painter.setPen(colour(*this, Role::MutedForeground));
        for (int day = 0; day < 7; ++day) {
            const auto label = weekdayLabel(day);
            if (label.isEmpty()) continue;
            const auto bounds = cellRect(0, day);
            painter.drawText(QRectF(0, bounds.top(), 24, bounds.height()),
                             Qt::AlignRight | Qt::AlignVCenter, label);
        }
    }
    const auto radius = std::min({3.0, theme(*this).radius(), kHeatmapCell / 2.0});
    const auto visibleWeeks = std::clamp(
        static_cast<int>(std::ceil((width() - (weekdayLabels_ ? 28.0 : 0.0)) /
                                   (kHeatmapCell + kHeatmapGap))), 0, weeks_);
    for (int week = 0; week < visibleWeeks; ++week) {
        for (int day = 0; day < 7; ++day) {
            const auto* entry = cellAt(QPoint(week, day));
            const auto bounds = cellRect(week, day);
            if (!entry) continue;
            painter.setBrush(levelColour(entry->level));
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(bounds, radius, radius);
        }
    }
    // The hovered cell gets a subtle outline and the selected cell a stronger
    // one, so neither state is signalled by colour alone.
    if (hovered_ != selected_ && hovered_.x() >= 0) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(colour(*this, Role::MutedForeground), 1));
        painter.drawRoundedRect(cellRect(hovered_.x(), hovered_.y()), radius, radius);
    }
    if (selected_.x() >= 0) {
        const auto bounds = cellRect(selected_.x(), selected_.y());
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(colour(*this, Role::Ring), 2));
        painter.drawRoundedRect(bounds.adjusted(-1, -1, 1, 1), radius + 1, radius + 1);
    }
    if (legend_) {
        painter.setPen(colour(*this, Role::MutedForeground));
        const auto top = cellRect(0, 6).bottom() + kHeatmapGap;
        painter.drawText(QRectF(0, top, 40, 18), Qt::AlignLeft | Qt::AlignVCenter, tr("Less"));
        auto left = 40.0;
        for (int level = 0; level <= levelCount_; ++level) {
            painter.setBrush(levelColour(level));
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(QRectF(left, top + 3, kHeatmapCell, kHeatmapCell),
                                    radius, radius);
            left += kHeatmapCell + kHeatmapGap;
        }
        painter.setPen(colour(*this, Role::MutedForeground));
        painter.drawText(QRectF(left, top, 60, 18), Qt::AlignLeft | Qt::AlignVCenter, tr("More"));
    }
}

void Heatmap::mousePressEvent(QMouseEvent* event) {
    const auto cell = cellAt(event->position());
    if (cell.x() < 0) { QWidget::mousePressEvent(event); return; }
    setSelectedCell(cell);
    if (const auto* entry = cellAt(cell)) emit cellActivated(entry->date, entry->value);
    event->accept();
}

void Heatmap::mouseMoveEvent(QMouseEvent* event) {
    const auto cell = cellAt(event->position());
    if (cell == hovered_) return;
    hovered_ = cell;
    if (cellAt(cell)) {
        setToolTip(cellText(cell));
        setAccessibleDescription(cellText(cell));
    } else {
        setToolTip({});
        announceSelection();
    }
    update();
    QWidget::mouseMoveEvent(event);
}

void Heatmap::leaveEvent(QEvent* event) {
    hovered_ = {-1, -1};
    setToolTip({});
    announceSelection();
    update();
    QWidget::leaveEvent(event);
}

void Heatmap::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Left: moveSelection(-1, 0); break;
    case Qt::Key_Right: moveSelection(1, 0); break;
    case Qt::Key_Up: moveSelection(0, -1); break;
    case Qt::Key_Down: moveSelection(0, 1); break;
    case Qt::Key_Home: setSelectedCell({0, selected_.y() < 0 ? 0 : selected_.y()}); break;
    case Qt::Key_End: setSelectedCell({weeks_ - 1, selected_.y() < 0 ? 6 : selected_.y()}); break;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space:
        if (const auto* entry = cellAt(selected_))
            emit cellActivated(entry->date, entry->value);
        else return;
        break;
    default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}

bool Heatmap::event(QEvent* event) {
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        // Level colours come from the theme, so a theme change has to repaint.
        announceSelection();
        update();
    }
    return QWidget::event(event);
}

void Heatmap::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) { updateGeometry(); update(); }
}
} // namespace shadcn
