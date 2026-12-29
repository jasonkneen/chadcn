// SPDX-License-Identifier: MIT
// Design source: shadcn/ui registry item.tsx, sidebar-menu.tsx and typography.
#include <shadcn/rows.hpp>

#include "focus_ring.hpp"
#include "kept_colour.hpp"
#include "scrollbar_style.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QAbstractItemModel>
#include <QEasingCurve>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScrollBar>
#include <QKeyEvent>
#include <QHideEvent>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextTable>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace shadcn {
namespace {

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style->theme();
    if (const auto* style = qobject_cast<const Style*>(QApplication::style())) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}
QColor colour(const QWidget& widget, Role role) {
    const auto value = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(value.r), static_cast<float>(value.g),
                            static_cast<float>(value.b), static_cast<float>(value.a));
}
QColor withAlpha(QColor value, double amount) {
    value.setAlphaF(static_cast<float>(
        std::clamp(static_cast<double>(value.alphaF()) * amount, 0.0, 1.0)));
    return value;
}
double radius(const QWidget& widget) {
    const auto fixed = widget.property("shadcnRadius");
    if (fixed.isValid()) return fixed.toDouble();
    return std::max(0.0, themeFor(widget).radius() - 2.0);
}
void rounded(QPainter& painter, const QRectF& rect, double cornerRadius, const QColor& fill,
             const QColor& border = QColor(Qt::transparent), double borderWidth = 1.0) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(border.alpha() == 0 ? Qt::NoPen : QPen(border, borderWidth));
    cornerRadius = std::min(cornerRadius, std::min(rect.width(), rect.height()) / 2.0);
    painter.drawRoundedRect(rect, cornerRadius, cornerRadius);
}
/// A font scaled from a base, so a text size change reaches the row rather than
/// being pinned to a point size the theme happened to set.
QFont scaledFont(const QFont& base, double factor, QFont::Weight weight) {
    auto font = base;
    if (font.pixelSize() > 0) font.setPixelSize(std::max(1, qRound(font.pixelSize() * factor)));
    else font.setPointSizeF(std::max(1.0, font.pointSizeF() * factor));
    font.setWeight(weight);
    return font;
}

/// The padding around a row's text, and the gap between the two lines. Compact
/// halves both, so a long list stays dense without becoming a different row.
int rowInset(bool compact) { return compact ? 10 : 14; }
int rowGap(bool compact) { return compact ? 8 : 16; }
constexpr int progressHeight = 4;
constexpr int progressGap = 6;

QStringList wrappedLines(const QString& text, const QFont& font, int width, int limit) {
    QStringList lines;
    QList<int> starts;
    QTextLayout layout(text, font);
    layout.beginLayout();
    while (lines.size() <= limit) {
        auto line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(width);
        const auto start = line.textStart();
        const auto length = line.textLength();
        if (length <= 0) break;
        starts.append(start);
        lines.append(text.mid(start, length).trimmed());
    }
    layout.endLayout();
    if (lines.size() > limit) {
        lines.resize(limit);
        lines.back() = QFontMetrics(font).elidedText(text.mid(starts.at(limit - 1)).trimmed(),
                                                     Qt::ElideRight, width);
    }
    return lines;
}

/// The chevron for a branch. Drawn rather than a button, because a hit target
/// drawn on a row is already on a target, and a second widget per row is what
/// this design avoids.
void paintChevron(QPainter& painter, const QRect& box, bool open, const QColor& tint) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(box.center());
    painter.setPen(QPen(tint, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    // A closed branch points right, an open one points down, so the rotation is
    // the whole difference between the two states.
    painter.rotate(open ? 90.0 : 0.0);
    // The chevron is drawn to fill most of its box. A small chevron inside a 16
    // pixel box is an anti-aliased smudge whose direction cannot be read, and a
    // reader cannot tell an open branch from a closed one.
    const auto reach = box.width() * 0.30;
    QPainterPath path;
    path.moveTo(-reach * 0.5, -reach);
    path.lineTo(reach, 0.0);
    path.lineTo(-reach * 0.5, reach);
    painter.drawPath(path);
    painter.restore();
}

}  // namespace

QVariant rowData(const QModelIndex& index, RowRole role) {
    if (!index.isValid()) return {};
    return index.data(static_cast<int>(role));
}

RowDelegate::RowDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void RowDelegate::setCompact(bool compact) {
    if (compact_ == compact) return;
    compact_ = compact;
}

void RowDelegate::setRowFont(const QFont& font) {
    if (font_ == font) return;
    font_ = font;
}

int RowDelegate::rowHeight() const {
    // Every row is the same height, whether or not it has a description. That is
    // what lets the view build only the rows on screen: a view whose rows differ
    // has to measure all of them to know where the next one starts. A description
    // occupies the second line whether or not it has text, so a row does not
    // change height when it gains one.
    const auto line = QFontMetrics(font_).lineSpacing();
    const auto track = progressShown_ ? progressHeight + progressGap : 0;
    if (presentation_ == ListPresentation::Cards) {
        const auto title = QFontMetrics(scaledFont(font_, 1.0, QFont::DemiBold)).lineSpacing();
        return 44 + title * 2 + line * 2 + 16 + track;
    }
    return std::max(compact_ ? 32 : 44, line * 2 + rowGap(compact_) + track);
}

QSize RowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const {
    if (presentation_ == ListPresentation::Cards) {
        return {option.rect.width(), rowHeight()};
    }
    return {0, rowHeight()};
}

void RowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                        const QModelIndex& index) const {
    // A paint without a widget has no theme to read, so it is not painted. Every
    // real paint comes from a view.
    const auto* widget = option.widget;
    if (!widget) return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    if (const auto* list = qobject_cast<const ListView*>(widget)) {
        const auto progress = list->revealProgress(index);
        painter->setOpacity(painter->opacity() * progress);
        bool reduced = false;
        const auto* style = Style::resolve(*widget);
        if (!style) style = qobject_cast<const Style*>(QApplication::style());
        reduced = style && style->motion() == MotionPolicy::Reduced;
        if (!reduced) painter->translate(0, 8.0 * (1.0 - progress));
    }

    const auto selected = option.state.testFlag(QStyle::State_Selected);
    const auto hovered = option.state.testFlag(QStyle::State_MouseOver);
    const auto heading = rowData(index, RowRole::Heading).toBool();
    // The ring is for the keyboard, so it follows the view's own record of how it
    // was focused. A mouse user does not get a ring they did not ask for.
    const auto keyboard = widget->property("shadcnKeyboardFocus").toBool();
    const auto ringed = keyboard && !detail::quietFocus() && option.state.testFlag(QStyle::State_HasFocus);

    // A heading labels the rows under it, so it is not a target: no fill, no
    // ring, and it never takes selection.
    if (!heading) {
        const auto cards = presentation_ == ListPresentation::Cards;
        const auto rect = cards ? QRectF(option.rect).adjusted(6, 6, -6, -6)
                                : QRectF(option.rect).adjusted(2, 1, -2, -1);
        if (selected) {
            // The selected row is the accent fill. Its text takes the accent
            // foreground, because the page foreground on an accent fill is the
            // usual way a themed list fails contrast, and it looks correct until
            // the text is measured.
            rounded(*painter, rect, cards ? themeFor(*widget).radius() * 1.4 : radius(*widget),
                    colour(*widget, Role::Accent));
        } else {
            auto fill = cards ? colour(*widget, Role::Card)
                                    : hovered ? withAlpha(colour(*widget, Role::Accent), .4)
                                              : colour(*widget, Role::Background);
            if (cards && hovered) {
                const auto tint = colour(*widget, Role::Accent);
                fill = QColor::fromRgbF(fill.redF() * .92F + tint.redF() * .08F,
                                        fill.greenF() * .92F + tint.greenF() * .08F,
                                        fill.blueF() * .92F + tint.blueF() * .08F);
            }
            const auto border = cards ? colour(*widget, Role::Border) : QColor(Qt::transparent);
            rounded(*painter, rect, cards ? themeFor(*widget).radius() * 1.4 : radius(*widget),
                    fill, border);
        }
        if (ringed) {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(withAlpha(colour(*widget, Role::Ring), .55), 2));
            painter->drawRoundedRect(QRectF(option.rect).adjusted(3, 2, -3, -2),
                                     radius(*widget) + 1, radius(*widget) + 1);
        }
    }

    const auto accentText = selected && !heading;
    const auto cards = presentation_ == ListPresentation::Cards;
    const auto foreground = colour(*widget, accentText ? Role::AccentForeground
                                                       : cards ? Role::CardForeground : Role::Foreground);
    const auto muted = colour(*widget, accentText ? Role::AccentForeground : Role::MutedForeground);

    if (presentation_ == ListPresentation::Cards) {
        const auto inset = 22; // Six pixels of cell gutter plus sixteen inside the card.
        const auto x = option.rect.left() + inset;
        const auto width = std::max(0, option.rect.width() - inset * 2);
        const auto titleFont = scaledFont(option.font, 1.0, QFont::DemiBold);
        const auto bodyFont = option.font;
        const auto title = index.data(Qt::DisplayRole).toString();
        const auto description = rowData(index, RowRole::Description).toString();
        const auto titleLines = wrappedLines(title, titleFont, width, 2);
        const auto descriptionLines = wrappedLines(description, bodyFont, width, 2);
        auto y = option.rect.top() + inset;
        painter->setFont(titleFont);
        painter->setPen(foreground);
        const auto titleLine = QFontMetrics(titleFont).lineSpacing();
        for (const auto& text : titleLines) {
            painter->drawText(QRect(x, y, width, titleLine), Qt::AlignLeft | Qt::AlignVCenter, text);
            y += titleLine;
        }
        if (!description.isEmpty()) {
            y += 8;
            painter->setFont(bodyFont);
            painter->setPen(muted);
            const auto descriptionLine = QFontMetrics(bodyFont).lineSpacing();
            for (const auto& text : descriptionLines) {
                painter->drawText(QRect(x, y, width, descriptionLine),
                                  Qt::AlignLeft | Qt::AlignVCenter, text);
                y += descriptionLine;
            }
        }
        bool hasProgress = false;
        const auto value = rowData(index, RowRole::Progress).toDouble(&hasProgress);
        if (progressShown_ && hasProgress && std::isfinite(value)) {
            const auto rail = QRectF(x, option.rect.bottom() - inset - progressHeight + 1,
                                     width, progressHeight);
            rounded(*painter, rail, 2, withAlpha(colour(*widget, Role::Primary), .22));
            if (value > 0) rounded(*painter,
                QRectF(rail.topLeft(), QSizeF(rail.width() * std::clamp(value, 0.0, 1.0), rail.height())),
                2, colour(*widget, Role::Primary));
        }
        painter->restore();
        return;
    }

    const auto inset = rowInset(compact_);
    const auto side = compact_ ? 16 : 20;
    auto x = option.rect.left() + inset;
    const auto right = option.rect.right() - inset;

    // The tree's own branch is drawn here rather than by a second delegate, so
    // the affordance and the row are one painting pass and cannot disagree.
    if (const auto* tree = qobject_cast<const TreeView*>(widget);
        tree && tree->disclosureRect(index).isValid()) {
        const auto box = tree->disclosureRect(index);
        paintChevron(*painter, box, tree->isExpanded(index),
                     hovered ? foreground : colour(*widget, Role::MutedForeground));
        x = box.right() + 8;
    }

    const auto leading = rowData(index, RowRole::Leading).value<QPixmap>();
    if (!leading.isNull()) {
        const auto box = QRect(x, option.rect.top() + (option.rect.height() - side) / 2, side, side);
        painter->drawPixmap(box, leading);
        x += side + 10;
    }

    // The trailing side is measured first, so the title knows how much room the
    // title does not get and cannot run under it.
    const auto bodyFont = option.font;
    const QFontMetrics bodyMetrics(bodyFont);
    const auto trailingText = rowData(index, RowRole::TrailingText).toString();
    const auto trailing = rowData(index, RowRole::Trailing).value<QPixmap>();
    auto trailingWidth = 0;
    if (!trailingText.isEmpty()) trailingWidth = bodyMetrics.horizontalAdvance(trailingText) + 12;
    if (!trailing.isNull()) trailingWidth += side;

    const auto title = index.data(Qt::DisplayRole).toString();
    const auto description = rowData(index, RowRole::Description).toString();
    const auto titleFont = scaledFont(bodyFont, heading ? 1.06 : 1.0,
                                      heading ? QFont::DemiBold : QFont::Medium);
    const QFontMetrics titleMetrics(titleFont);

    // The block is one or two lines and is centred as a unit, so a row with and
    // without a description both read as centred.
    const auto two = !description.isEmpty();
    const auto blockHeight =
        titleMetrics.lineSpacing() + (two ? bodyMetrics.lineSpacing() : 0);
    const auto available = std::max(0, right - x - trailingWidth);
    const auto trackSpace = progressShown_ ? progressHeight + progressGap : 0;
    auto y = option.rect.top() + std::max(0, (option.rect.height() - trackSpace - blockHeight) / 2);

    painter->setFont(titleFont);
    painter->setPen(heading ? muted : foreground);
    painter->drawText(QRect(x, y, available, titleMetrics.lineSpacing()),
                      Qt::AlignLeft | Qt::AlignVCenter,
                      titleMetrics.elidedText(title, Qt::ElideRight, available));
    if (two) {
        painter->setFont(bodyFont);
        painter->setPen(muted);
        painter->drawText(QRect(x, y + titleMetrics.lineSpacing(), available,
                                bodyMetrics.lineSpacing()),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          bodyMetrics.elidedText(description, Qt::ElideRight, available));
    }
    if (!trailingText.isEmpty()) {
        painter->setFont(bodyFont);
        painter->setPen(muted);
        painter->drawText(QRect(right - trailingWidth, option.rect.top(),
                                trailingWidth - 12, option.rect.height()),
                          Qt::AlignRight | Qt::AlignVCenter, trailingText);
    }
    if (!trailing.isNull()) {
        painter->drawPixmap(
            QRect(right - side, option.rect.top() + (option.rect.height() - side) / 2, side, side),
            trailing);
    }

    // The track sits at the row's foot, under the text block rather than beside
    // it, so it reads as belonging to the whole row. It is drawn only when the
    // caller said these rows carry progress, and only when the row reports some: a
    // rail on a row that has nothing to state says something the data does not say.
    bool hasProgress = false;
    const auto value = rowData(index, RowRole::Progress).toDouble(&hasProgress);
    if (progressShown_ && hasProgress && std::isfinite(value)) {
        const auto rail = QRectF(x, option.rect.bottom() + 1 - rowGap(compact_) / 2 - progressHeight,
                                 std::max(0, right - x), progressHeight);
        const auto corner = 2.0;
        // The rail is the primary at a fifth of its strength, not the muted fill.
        // Muted in the light theme is very nearly the page, so a rail in muted is not
        // a track a reader can see. The upstream progress component paints its own
        // track the same way, from the primary rather than from a neutral.
        const auto railColour = withAlpha(
            colour(*widget, accentText ? Role::AccentForeground : Role::Primary), .22);
        const auto fillColour = accentText ? colour(*widget, Role::AccentForeground)
                                           : colour(*widget, Role::Primary);
        rounded(*painter, rail, corner, railColour);
        if (value > 0) {
            const auto filled = std::clamp(value, 0.0, 1.0);
            rounded(*painter, QRectF(rail.topLeft(), QSizeF(rail.width() * filled, rail.height())),
                    corner, fillColour);
        }
    }
    painter->restore();
}

void RowDensity::setCompactBelow(int height) {
    compactBelow_ = height;
    compact_ = compactBelow_ > 0;
}

bool RowDensity::apply(int viewHeight) {
    // A breakpoint of zero means the caller does not want a density switch, so
    // the rows stay at the density the caller set directly.
    const auto wanted = compactBelow_ > 0 && viewHeight < compactBelow_;
    if (wanted == compact_) return false;
    compact_ = wanted;
    return true;
}

ListView::ListView(QWidget* parent) : QListView(parent), delegate_(new RowDelegate(this)) {
    setObjectName(QStringLiteral("shadcnListView"));
    setFrameShape(QFrame::NoFrame);
    setItemDelegate(delegate_);
    setMouseTracking(true);
    // The rows are all the same height, so the view can build only the rows on
    // screen. Without this it measures every row in the set to find the next one,
    // which is a whole library walked per repaint.
    setUniformItemSizes(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setTextElideMode(Qt::ElideRight);
    setWordWrap(false);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    detail::refreshScrollBars(*this);
    viewport()->setAutoFillBackground(false);
    viewport()->setAttribute(Qt::WA_Hover, true);
    delegate_->setRowFont(font());
    revealTimer_ = new QTimer(this);
    revealTimer_->setInterval(16);
    connect(revealTimer_, &QTimer::timeout, this, [this] { advanceReveal(); });
}

void ListView::setModel(QAbstractItemModel* itemModel) {
    cancelReveal();
    disconnect(revealResetConnection_);
    QListView::setModel(itemModel);
    if (itemModel)
        revealResetConnection_ = connect(itemModel, &QAbstractItemModel::modelAboutToBeReset,
                                         this, [this] { cancelReveal(); });
}

void ListView::setPresentation(ListPresentation presentation) {
    if (delegate_->presentation() == presentation) return;
    cancelReveal();
    delegate_->setPresentation(presentation);
    if (presentation == ListPresentation::Cards) {
        setViewMode(QListView::IconMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setResizeMode(QListView::Adjust);
        setSpacing(12);
        setContentsMargins(12, 12, 12, 12);
        setGridSize(QSize(280, 160));
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        updateCardGrid();
    } else {
        setViewMode(QListView::ListMode);
        setFlow(QListView::TopToBottom);
        setWrapping(false);
        setResizeMode(QListView::Adjust);
        setSpacing(0);
        setContentsMargins(0, 0, 0, 0);
        setGridSize(QSize());
    }
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

void ListView::updateCardGrid() {
    if (presentation() != ListPresentation::Cards) return;
    constexpr int gap = 12;
    const auto minimum = std::max(280, QFontMetrics(font()).horizontalAdvance(QStringLiteral("MMMMMMMMMMMMMMMM")));
    const auto width = std::max(1, viewport()->width());
    const auto columns = std::max(1, (width + gap) / (minimum + gap));
    const auto cardWidth = std::max(1, (width - gap * (columns - 1)) / columns);
    setGridSize(QSize(cardWidth, delegate_->rowHeight()));
}

void ListView::setCompact(bool compact) {
    // The caller's own choice takes the setting off the breakpoint. Two owners of one
    // setting is the bug: while the breakpoint still answers, a resize the caller
    // never asked for decides the density again, so a chosen row density lasts until
    // the window happens to be resized.
    density_.setCompactBelow(0);
    if (delegate_->compact() == compact) return;
    delegate_->setCompact(compact);
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

void ListView::setProgressVisible(bool visible) {
    if (delegate_->progressShown() == visible) return;
    delegate_->setProgressShown(visible);
    updateCardGrid();
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

void ListView::revealItems(bool animated) {
    cancelReveal();
    if (!animated || !isVisible() || !model() || viewport()->inherits("QOpenGLWidget")) return;
    const auto reduced = [&] {
        const auto* style = Style::resolve(*this);
        if (!style) style = qobject_cast<const Style*>(QApplication::style());
        return style && style->motion() == MotionPolicy::Reduced;
    }();
    for (const auto& rect : visibleRowRects()) {
        const auto index = indexAt(rect.center());
        if (!index.isValid()) continue;
        revealEntries_.append({QPersistentModelIndex(index),
                               reduced ? 0 : std::min(90, static_cast<int>(revealEntries_.size()) * 30),
                               reduced});
    }
    if (revealEntries_.isEmpty()) return;
    revealClock_.start();
    revealTimer_->start();
    viewport()->update();
}

qreal ListView::revealProgress(const QModelIndex& index) const {
    if (!revealClock_.isValid()) return 1.0;
    for (const auto& entry : revealEntries_) {
        if (entry.index != index) continue;
        const auto duration = entry.opacityOnly ? 100 : 180;
        const auto elapsed = revealClock_.elapsed() - entry.delay;
        if (elapsed <= 0) return 0.0;
        if (elapsed >= duration) return 1.0;
        if (entry.opacityOnly) return static_cast<qreal>(elapsed) / duration;
        QEasingCurve curve(QEasingCurve::BezierSpline);
        curve.addCubicBezierSegment(QPointF(.23, 1), QPointF(.32, 1), QPointF(1, 1));
        return curve.valueForProgress(static_cast<qreal>(elapsed) / duration);
    }
    return 1.0;
}

void ListView::cancelReveal() {
    if (revealTimer_) revealTimer_->stop();
    revealEntries_.clear();
    revealClock_.invalidate();
    if (viewport()) viewport()->update();
}

void ListView::advanceReveal() {
    const auto elapsed = revealClock_.elapsed();
    const auto complete = std::all_of(revealEntries_.cbegin(), revealEntries_.cend(),
        [elapsed](const RevealEntry& entry) {
            return elapsed >= entry.delay + (entry.opacityOnly ? 100 : 180);
        });
    if (complete) {
        cancelReveal();
        return;
    }
    viewport()->update();
}

void ListView::setCompactBelow(int breakpoint) {
    if (density_.compactBelow() == breakpoint) return;
    density_.setCompactBelow(breakpoint);
    static_cast<void>(density_.apply(QListView::height()));
    delegate_->setCompact(density_.compact());
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

QList<QRect> ListView::visibleRowRects() const {
    QList<QRect> result;
    if (!model() || model()->rowCount(rootIndex()) == 0) return result;
    QModelIndex first;
    if (presentation() == ListPresentation::Cards) {
        const auto cell = gridSize();
        const auto stepX = std::max(1, cell.width() / 2);
        const auto stepY = std::max(1, cell.height() / 2);
        for (int y = 0; y < viewport()->height() && !first.isValid(); y += stepY)
            for (int x = 0; x < viewport()->width() && !first.isValid(); x += stepX)
                first = indexAt(QPoint(x, y));
    }
    // Spacing can leave the top pixel between rows. Search only the viewport,
    // keeping discovery independent of the number of scrolled model rows.
    for (int y = 0; y < viewport()->height() && !first.isValid(); ++y)
        first = indexAt(QPoint(viewport()->width() / 2, y));
    if (!first.isValid()) return result;
    for (int row = first.row(); row < model()->rowCount(rootIndex()); ++row) {
        if (isRowHidden(row)) continue;
        const auto rect = visualRect(model()->index(row, modelColumn(), rootIndex()));
        if (!rect.isValid()) continue;
        if (rect.top() >= viewport()->height()) break;
        if (rect.intersects(viewport()->rect())) result.append(rect);
    }
    return result;
}

void ListView::resizeEvent(QResizeEvent* event) {
    QListView::resizeEvent(event);
    updateCardGrid();
    if (density_.apply(QWidget::height())) {
        delegate_->setCompact(density_.compact());
        scheduleDelayedItemsLayout();
        doItemsLayout();
    }
}

void ListView::keyPressEvent(QKeyEvent* event) {
    cancelReveal();
    QListView::keyPressEvent(event);
}

void ListView::hideEvent(QHideEvent* event) {
    cancelReveal();
    QListView::hideEvent(event);
}

bool ListView::event(QEvent* event) {
    switch (event->type()) {
    case QEvent::StyleChange:
        detail::refreshScrollBars(*this);
        // The rows are painted from theme roles, so a theme change is a repaint.
        // The rows are not re-requested, which is what keeps a theme switch off
        // the data path.
        viewport()->update();
        break;
    case QEvent::FontChange:
        delegate_->setRowFont(font());
        updateCardGrid();
        scheduleDelayedItemsLayout();
        doItemsLayout();
        break;
    case QEvent::FocusIn:
        setProperty("shadcnKeyboardFocus",
                    detail::isKeyboardFocus(static_cast<QFocusEvent*>(event)->reason()));
        break;
    default: break;
    }
    return QListView::event(event);
}

TreeView::TreeView(QWidget* parent) : QTreeView(parent), delegate_(new RowDelegate(this)) {
    setObjectName(QStringLiteral("shadcnTreeView"));
    new detail::FocusRing(*this);
    setFrameShape(QFrame::NoFrame);
    setHeaderHidden(true);
    setItemDelegate(delegate_);
    setMouseTracking(true);
    setUniformRowHeights(true);
    // Qt draws its own branch indicator in the space a decorated root reserves,
    // and this tree draws the affordance itself. Left on, the row carries two
    // chevrons: Qt's at the far left and the themed one beside the text, pointing
    // at each other.
    setRootIsDecorated(false);
    // A child inherits the affordance and its gap. Its own text inset then
    // aligns with the parent's text, at either density.
    setIndentation(disclosureSize() + 8);
    // A double click on a row should select it, not double its disclosure state
    // behind a single click the reader did not make.
    setExpandsOnDoubleClick(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setTextElideMode(Qt::ElideRight);
    setWordWrap(false);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    detail::refreshScrollBars(*this);
    viewport()->setAutoFillBackground(false);
    viewport()->setAttribute(Qt::WA_Hover, true);
    delegate_->setRowFont(font());
}

void TreeView::drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                       const QModelIndex& index) const {
    auto themed = option;
    // Keep the native row traversal and selection state, but let RowDelegate own
    // the selection surface instead of filling the full indentation gutter.
    themed.palette.setColor(QPalette::Highlight, Qt::transparent);
    QTreeView::drawRow(painter, themed, index);
}

void TreeView::drawBranches(QPainter*, const QRect&, const QModelIndex&) const {
    // RowDelegate paints the themed disclosure once, inside the row.
}

void TreeView::setCompact(bool compact) {
    // As on the list: the caller's choice takes the setting off the breakpoint, so a
    // resize cannot decide the density again.
    density_.setCompactBelow(0);
    if (delegate_->compact() == compact) return;
    delegate_->setCompact(compact);
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

void TreeView::setProgressVisible(bool visible) {
    if (delegate_->progressShown() == visible) return;
    delegate_->setProgressShown(visible);
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

void TreeView::setCompactBelow(int breakpoint) {
    if (density_.compactBelow() == breakpoint) return;
    density_.setCompactBelow(breakpoint);
    static_cast<void>(density_.apply(QTreeView::height()));
    delegate_->setCompact(density_.compact());
    scheduleDelayedItemsLayout();
    doItemsLayout();
    viewport()->update();
}

QList<QRect> TreeView::visibleRowRects() const {
    QList<QRect> result;
    if (!model()) return result;
    for (auto index = indexAt(QPoint(viewport()->width() / 2, 0)); index.isValid();
         index = indexBelow(index)) {
        const auto rect = visualRect(index);
        if (rect.top() >= viewport()->height()) break;
        if (rect.intersects(viewport()->rect())) result.append(rect);
    }
    return result;
}

QRect TreeView::disclosureRect(const QModelIndex& index) const {
    if (!index.isValid() || !index.model() || !index.model()->hasChildren(index)) return {};
    const auto rect = visualRect(index);
    if (!rect.isValid()) return {};
    // The affordance sits clear of the row's own chrome. The row's fill is inset
    // two pixels and stroked with a one pixel border, so an affordance placed on
    // the row's edge has a vertical stroke running beside the chevron in every
    // state, and that stroke is as tall as the affordance. It hides which way the
    // chevron points, which is the one thing the affordance exists to say.
    const auto size = disclosureSize();
    return {rect.left() + rowInset(delegate_->compact()), rect.center().y() - size / 2, size, size};
}

void TreeView::mousePressEvent(QMouseEvent* event) {
    // The affordance is a hit target inside the row, so a press on it toggles the
    // branch and does not also select the row. The press is consumed here so the
    // base class does not move the current index behind the reader's back.
    if (event->button() == Qt::LeftButton && toggleAt(event->position().toPoint())) {
        event->accept();
        return;
    }
    QTreeView::mousePressEvent(event);
}

bool TreeView::toggleAt(const QPoint& position) {
    const auto index = indexAt(position);
    if (!index.isValid()) return false;
    const auto box = disclosureRect(index);
    if (!box.contains(position)) return false;
    // Expansion belongs to the model, so a collapse survives a repaint and the
    // view never holds a second copy of the state.
    setExpanded(index, !isExpanded(index));
    return true;
}

void TreeView::resizeEvent(QResizeEvent* event) {
    QTreeView::resizeEvent(event);
    if (density_.apply(QWidget::height())) {
        delegate_->setCompact(density_.compact());
        scheduleDelayedItemsLayout();
        doItemsLayout();
    }
}

bool TreeView::event(QEvent* event) {
    switch (event->type()) {
    case QEvent::StyleChange:
        detail::refreshScrollBars(*this);
        viewport()->update();
        break;
    case QEvent::FontChange:
        delegate_->setRowFont(font());
        scheduleDelayedItemsLayout();
        doItemsLayout();
        break;
    case QEvent::FocusIn:
        setProperty("shadcnKeyboardFocus",
                    detail::isKeyboardFocus(static_cast<QFocusEvent*>(event)->reason()));
        break;
    default: break;
    }
    return QTreeView::event(event);
}

Prose::Prose(QWidget* parent) : QTextEdit(parent) {
    setObjectName(QStringLiteral("shadcnProse"));
    new detail::FocusRing(*this);
    setFrameShape(QFrame::NoFrame);
    setReadOnly(true);
    // A reader selects text and follows links, and never types. Dropping
    // TextEditable is what removes the caret and the keyboard editing that would
    // let a reader change the lesson.
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard |
                            Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    setFocusPolicy(Qt::StrongFocus);
    // A reader surface takes focus so it can be scrolled and reached with Tab, and a
    // blinking caret in a thing nobody is typing into is the clearest signal that the
    // surface is a form. Text stays selectable, so a reader can still mark and copy;
    // only the caret goes.
    setCursorWidth(0);
    detail::refreshScrollBars(*this);
    viewport()->setAutoFillBackground(false);
    // The surface is the page. A text edit's own base colour is the platform's
    // idea of a field, which is the one surface a reader never asked for.
    viewport()->setStyleSheet(
        QStringLiteral("background:%1").arg(colour(*this, Role::Background).name()));
    document()->setDocumentMargin(0);
    applyTypography();
}

void Prose::applyTypography() {
    const auto& theme = themeFor(*this);
    const auto hex = [this](Role role) {
        const auto foreground = colour(*this, role);
        const auto background = colour(*this, Role::Background);
        const auto alpha = foreground.alphaF();
        // Rich-text hexadecimal colours have no alpha. Composite translucent
        // roles onto the page rather than turning a ten-percent white border white.
        return QColor::fromRgbF(foreground.redF() * alpha + background.redF() * (1.0F - alpha),
                                foreground.greenF() * alpha + background.greenF() * (1.0F - alpha),
                                foreground.blueF() * alpha + background.blueF() * (1.0F - alpha)).name();
    };
    const auto px = [this](double factor) {
        return qMax(1, qRound(font().pixelSize() > 0 ? font().pixelSize() * factor
                                                     : font().pointSizeF() * factor));
    };
    Q_UNUSED(theme);
    // A document stylesheet rather than a hand-built block layout: the text
    // engine, the wrapping and the selection stay Qt's, and only the type scale
    // and the colours are the theme's.
    const auto body = QString::number(px(1.0));
    const auto h1 = QString::number(px(1.8));
    const auto h3 = QString::number(px(1.25));
    const auto corner = QString::number(std::max(1, qRound(radius(*this))));
    auto sheet = QStringLiteral("body { color:$fg; font-size:$body; line-height:150%; }"
                                "h1 { color:$fg; font-size:$h1; font-weight:600; margin-top:0.6em; margin-bottom:0.3em; }"
                                "h2 { color:$fg; font-size:$h1; font-weight:600; margin-top:0.6em; margin-bottom:0.3em; }"
                                "h3 { color:$fg; font-size:$h3; font-weight:600; margin-top:0.5em; margin-bottom:0.25em; }"
                                "h4, h5, h6 { color:$muted; font-size:$body; font-weight:600; }"
                                "p { margin-top:0; margin-bottom:0.7em; }"
                                "a { color:$primary; text-decoration:underline; }"
                                "ul, ol { margin-top:0; margin-bottom:0.7em; margin-left:1.4em; }"
                                // Qt's rich text draws a list's marker hard against its
                                // text, so an item reads as one run. Padding on the item
                                // is the one property that moves the marker left and the
                                // text right together; margin and text-indent move both
                                // the same way and leave the gap at nothing.
                                "li { margin-bottom:0.2em; padding-left:1.1em; }"
                                "code { color:$fg; background-color:$mutedFill; padding:1px 4px; border-radius:4px; }"
                                "pre { color:$fg; background-color:$mutedFill; padding:10px 12px; border-radius:$corner; }"
                                "pre code { background-color:transparent; padding:0; }"
                                "blockquote { color:$muted; margin:0 0 0.7em 0; padding-left:12px; }"
                                "table { border-collapse:collapse; margin-bottom:12px; }"
                                "td, th { padding:8px 12px; border:1px solid $border; }"
                                "th { color:$fg; font-weight:600; background-color:$mutedFill; }"
                                "hr { color:$border; height:1px; }");
    sheet.replace("$corner", corner).replace("$h3", h3).replace("$h1", h1)
        .replace("$body", body)
        .replace("$fg", hex(Role::Foreground)).replace("$mutedFill", hex(Role::Muted))
        .replace("$muted", hex(Role::MutedForeground)).replace("$primary", hex(Role::Primary))
        .replace("$border", hex(Role::Border));
    document()->setDefaultStyleSheet(sheet);
    // Text the HTML gives no colour is drawn in the palette's.
    detail::keepColour(*this, *this, QPalette::Text,
                       [](const QWidget& w) { return colour(w, Role::Foreground); });
    const auto shown = std::exchange(
        colours_, Colours{QColor(hex(Role::Foreground)), QColor(hex(Role::MutedForeground)),
                          QColor(hex(Role::Primary)), QColor(hex(Role::Muted)), QColor(hex(Role::Border))});
    if (shown.text.isValid() && shown != colours_) recolour(shown, colours_);
    // The viewport is the page as well, so a link that Qt paints for itself does
    // not leave a hole in the surface.
    viewport()->setStyleSheet(
        QStringLiteral("background:%1").arg(hex(Role::Background)));
    viewport()->update();
}

// A stylesheet only applies to HTML set after it, so text already in the document keeps the
// colours it was given. Replace those, and leave any colour the HTML chose for itself.
void Prose::recolour(const Colours& from, const Colours& to) {
    const auto update = [&](auto& format) {
        bool changed = false;
        const auto properties = format.properties();
        for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
            if (it.value().typeId() != QMetaType::QBrush) continue;
            const auto brush = it.value().template value<QBrush>();
            if (brush.style() != Qt::SolidPattern) continue;
            const auto was = brush.color();
            QColor now = was;
            if (it.key() == QTextFormat::ForegroundBrush) {
                // Some themes use one colour for links and text, so ask which this is.
                const bool link = format.toCharFormat().isAnchor();
                if (link && was == from.link) now = to.link;
                else if (was == from.text) now = to.text;
                else if (was == from.mutedText) now = to.mutedText;
                else if (was == from.link) now = to.link;
            } else if (was == from.fill) {
                now = to.fill;
            } else if (was == from.border) {
                now = to.border;
            }
            if (now == was) continue;
            format.setProperty(it.key(), QBrush(now));
            changed = true;
        }
        return changed;
    };
    auto* doc = document();
    const bool modified = doc->isModified();
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        struct Piece { int start; int end; QTextCharFormat format; };
        QList<Piece> pieces;
        for (auto it = block.begin(); !it.atEnd(); ++it)
            if (auto format = it.fragment().charFormat(); update(format))
                pieces.append({it.fragment().position(),
                               it.fragment().position() + it.fragment().length(), format});
        cursor.setPosition(block.position());
        if (auto format = block.blockFormat(); update(format)) cursor.setBlockFormat(format);
        if (auto format = block.charFormat(); update(format)) cursor.setBlockCharFormat(format);
        for (const auto& piece : pieces) {
            cursor.setPosition(piece.start);
            cursor.setPosition(piece.end, QTextCursor::KeepAnchor);
            cursor.setCharFormat(piece.format);
        }
    }
    const std::function<void(QTextFrame*)> visit = [&](QTextFrame* frame) {
        if (auto* table = qobject_cast<QTextTable*>(frame)) {
            if (auto format = table->format(); update(format)) table->setFormat(format);
            for (int row = 0; row < table->rows(); ++row)
                for (int column = 0; column < table->columns(); ++column) {
                    auto cell = table->cellAt(row, column);
                    if (auto format = cell.format(); update(format)) cell.setFormat(format);
                }
        }
        for (auto* child : frame->childFrames()) visit(child);
    };
    visit(doc->rootFrame());
    cursor.endEditBlock();
    doc->setModified(modified);
}

QList<int> Prose::headingLevels() const {
    QList<int> levels;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        const auto format = block.blockFormat();
        if (format.headingLevel() > 0) levels.append(format.headingLevel());
    }
    return levels;
}

QStringList Prose::headings() const {
    QStringList found;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().headingLevel() <= 0) continue;
        auto text = block.text();
        while (text.endsWith(QLatin1Char('\n')) || text.endsWith(QLatin1Char(' ')))
            text.chop(1);
        if (!text.isEmpty()) found.append(text);
    }
    return found;
}

void Prose::setReaderMode(bool reader) {
    if (isReadOnly() == reader) return;
    // Turning reader mode off keeps the text selectable. A surface that can be
    // typed into is not a different surface, it is the same one with the caret
    // back, so selection survives either way.
    setReadOnly(reader);
    // Editing brings the caret back, because a surface that can be typed into and
    // shows no caret is worse than one that does.
    setCursorWidth(reader ? 0 : 1);
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard |
                            (reader ? Qt::TextBrowserInteraction : Qt::TextEditable) |
                            Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    viewport()->update();
}

bool Prose::event(QEvent* event) {
    // The type scale and the colours are derived, so a theme change rebuilds the
    // document's stylesheet and recolours what is shown. The text, the selection and
    // the scroll position all survive.
    if (event->type() == QEvent::StyleChange) {
        detail::refreshScrollBars(*this);
        applyTypography();
    }
    if (event->type() == QEvent::FontChange) applyTypography();
    return QTextEdit::event(event);
}

void Prose::changeEvent(QEvent* event) {
    QTextEdit::changeEvent(event);
    if (event->type() == QEvent::FontChange) applyTypography();
}

}  // namespace shadcn
