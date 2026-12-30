// SPDX-License-Identifier: MIT
#include "jsx_view.hpp"

#include "code_font.hpp"
#include "focus_ring.hpp"
#include "jsx_style.hpp"
#include "kept_colour.hpp"

#include <shadcn/canvas.hpp>
#include <shadcn/sketch_canvas.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/widgets.hpp>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>
#include <vector>

namespace shadcn::jsx {

namespace {

bool fixedAcross(const QWidget& widget) { return widget.sizePolicy().horizontalPolicy() == QSizePolicy::Fixed; }

// ---- layout ----

/// Places children the way CSS does for block, flex and grid boxes.
class BoxLayout final : public QLayout {
public:
    BoxLayout(const BoxStyle& style, QWidget& owner) : QLayout(&owner), style_(style) {
        setContentsMargins(style.padding[0] + style.border[0], style.padding[1] + style.border[1],
                           style.padding[2] + style.border[2], style.padding[3] + style.border[3]);
    }
    ~BoxLayout() override {
        for (auto& child : children_) delete child.item;
    }

    void add(QWidget& widget, const BoxStyle& style) {
        addChildWidget(&widget);
        children_.push_back({new QWidgetItemV2(&widget), style});
        invalidate();
    }
    void addItem(QLayoutItem* item) override { children_.push_back({item, {}}); }
    int count() const override { return static_cast<int>(children_.size()); }
    QLayoutItem* itemAt(int index) const override {
        return index >= 0 && index < count() ? children_[static_cast<std::size_t>(index)].item : nullptr;
    }
    QLayoutItem* takeAt(int index) override {
        auto* item = itemAt(index);
        if (item) children_.erase(children_.begin() + index);
        return item;
    }

    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        const auto m = contentsMargins();
        return place({0, 0, std::max(0, width - m.left() - m.right()), 0}, false) + m.top() + m.bottom();
    }
    void invalidate() override {
        natural_ = least_ = -1;
        QLayout::invalidate();
    }
    QSize sizeHint() const override {
        if (natural_ < 0) natural_ = across(&BoxLayout::naturalWidth);
        return {natural_, heightForWidth(natural_)};
    }
    QSize minimumSize() const override {
        if (least_ < 0) least_ = across(&BoxLayout::leastWidth);
        const auto m = contentsMargins();
        return {least_, m.top() + m.bottom()};
    }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        place(rect.marginsRemoved(contentsMargins()), true);
    }

private:
    struct Child {
        QLayoutItem* item;
        BoxStyle style;
        [[nodiscard]] int marginsAcross() const { return style.margin[0] + style.margin[2]; }
        [[nodiscard]] int marginsDown() const { return style.margin[1] + style.margin[3]; }
    };
    using Line = std::vector<const Child*>;

    [[nodiscard]] bool isRow() const { return (style_.display == Display::Flex || style_.display == Display::InlineBox) && !style_.column; }
    [[nodiscard]] int gapAcross() const { return style_.gapX + style_.spaceX; }
    [[nodiscard]] int gapDown() const { return style_.gapY + style_.spaceY; }

    static int limited(const Child& child, int width) {
        return std::max(std::min(width, child.style.maxWidth.value_or(QWIDGETSIZE_MAX)), child.style.minWidth);
    }
    static int naturalWidth(const Child& child) { return limited(child, child.style.width.value_or(child.item->sizeHint().width())); }
    static int leastWidth(const Child& child) {
        return child.style.width ? naturalWidth(child) : limited(child, child.style.truncate ? 0 : child.item->minimumSize().width());
    }
    static int heightAt(const Child& child, int width) {
        const auto wanted = child.style.height ? *child.style.height
                            : child.item->hasHeightForWidth() ? child.item->heightForWidth(width) : child.item->sizeHint().height();
        return std::max(std::min(wanted, child.style.maxHeight.value_or(QWIDGETSIZE_MAX)), child.style.minHeight);
    }
    static int stretched(const Child& child, int height, int available) {
        return child.style.height ? height : std::max(height, std::min(available, child.item->maximumSize().height()));
    }

    template <typename Measure>
    [[nodiscard]] int across(Measure measure) const {
        int widest = 0, total = 0;
        for (const auto& child : children_) {
            const auto width = (*measure)(child) + child.marginsAcross();
            widest = std::max(widest, width);
            total += width;
        }
        const auto gaps = [&](int items) { return std::max(0, items - 1) * gapAcross(); };
        const bool oneLine = isRow() && !(style_.wrap && measure == &BoxLayout::leastWidth);
        const auto m = contentsMargins();
        return m.left() + m.right() + (style_.display == Display::Grid ? widest * style_.columns + gaps(style_.columns)
                                       : oneLine ? total + gaps(count()) : widest);
    }

    int place(const QRect& area, bool apply) const {
        if (style_.display == Display::Grid) return placeGrid(area, apply);
        if (!isRow()) return placeColumn(area, apply);
        std::vector<Line> lines(1);
        int used = 0;
        for (const auto& child : children_) {
            const auto width = (child.style.grow ? leastWidth(child) : naturalWidth(child)) + child.marginsAcross();
            if (style_.wrap && !lines.back().empty() && used + gapAcross() + width > area.width()) {
                lines.emplace_back();
                used = 0;
            }
            used += width + (lines.back().empty() ? 0 : gapAcross());
            lines.back().push_back(&child);
        }
        int y = area.top();
        for (const auto& line : lines) {
            if (&line != &lines.front()) y += gapDown();
            y += placeRow(line, {area.left(), y, area.width(), lines.size() == 1 ? area.height() : 0}, apply);
        }
        return y - area.top();
    }

    [[nodiscard]] std::vector<int> rowWidths(const Line& line, int room) const {
        std::vector<int> widths;
        int growers = 0, total = 0, slack = 0;
        for (const auto* child : line) {
            const bool share = child->style.part.has_value();
            widths.push_back(share ? limited(*child, static_cast<int>(*child->style.part * room))
                             : child->style.grow ? leastWidth(*child) : naturalWidth(*child));
            growers += child->style.grow ? 1 : 0;
            total += widths.back();
            slack += std::max(0, widths.back() - leastWidth(*child));
        }
        if (total > room && slack > 0) {
            const auto cut = std::min(1.0, static_cast<double>(total - room) / slack);
            for (std::size_t i = 0; i < line.size(); ++i)
                widths[i] -= static_cast<int>(std::ceil(std::max(0, widths[i] - leastWidth(*line[i])) * cut));
        } else if (total < room && growers > 0) {
            // Equal shares, except for those that need more than one.
            std::vector<bool> settled(line.size());
            int left = room;
            for (std::size_t i = 0; i < line.size(); ++i)
                if (!line[i]->style.grow) { settled[i] = true; left -= widths[i]; }
            for (bool again = true; again && growers > 0;) {
                again = false;
                for (std::size_t i = 0; i < line.size(); ++i)
                    if (!settled[i] && widths[i] > left / growers) {
                        settled[i] = again = true;
                        left -= widths[i];
                        if (--growers == 0) break;
                    }
            }
            for (std::size_t i = 0; i < line.size(); ++i)
                if (!settled[i]) widths[i] = limited(*line[i], left / growers);
        }
        return widths;
    }

    int placeRow(const Line& line, const QRect& area, bool apply) const {
        int room = area.width() - std::max(0, static_cast<int>(line.size()) - 1) * gapAcross();
        for (const auto* child : line) room -= child->marginsAcross();
        const auto widths = rowWidths(line, std::max(0, room));
        std::vector<int> heights;
        int tallest = 0;
        for (std::size_t i = 0; i < line.size(); ++i) {
            heights.push_back(heightAt(*line[i], widths[i]));
            tallest = std::max(tallest, heights.back() + line[i]->marginsDown());
        }
        if (!apply) return tallest;
        const auto across = std::max(tallest, area.height());
        const auto spare = std::max(0, room - std::accumulate(widths.cbegin(), widths.cend(), 0));
        int autos = 0;
        for (const auto* child : line) autos += (child->style.autoLeft ? 1 : 0) + (child->style.autoRight ? 1 : 0);
        double x = area.left(), between = gapAcross();
        if (autos == 0) {
            if (style_.justify == Align::Center) x += spare / 2.0;
            else if (style_.justify == Align::End) x += spare;
            else if (style_.justify == Align::Between && line.size() > 1) between += static_cast<double>(spare) / static_cast<double>(line.size() - 1);
        }
        for (std::size_t i = 0; i < line.size(); ++i) {
            const auto& child = *line[i];
            const auto align = child.style.self.value_or(style_.items);
            const auto free = across - child.marginsDown();
            const auto height = align == Align::Stretch ? stretched(child, heights[i], free) : heights[i];
            const auto y = area.top() + child.style.margin[1] + (align == Align::Center ? (free - height) / 2 : align == Align::End ? free - height : 0);
            x += child.style.margin[0] + (child.style.autoLeft ? static_cast<double>(spare) / autos : 0);
            child.item->widget()->setGeometry(static_cast<int>(std::lround(x)), y, widths[i], height);
            x += widths[i] + child.style.margin[2] + (child.style.autoRight ? static_cast<double>(spare) / autos : 0) + between;
        }
        return across;
    }

    int placeColumn(const QRect& area, bool apply) const {
        const bool block = style_.display == Display::Block;
        std::vector<QRect> places;
        int y = area.top(), below = 0, growers = 0;
        for (const auto& child : children_) {
            const auto room = std::max(0, area.width() - child.marginsAcross());
            const auto align = block ? (child.style.display == Display::InlineBox ? Align::Start : Align::Stretch) : child.style.self.value_or(style_.items);
            const bool fills = align == Align::Stretch && !child.style.width && !fixedAcross(*child.item->widget());
            const auto width = child.style.part ? limited(child, static_cast<int>(*child.style.part * room))
                               : fills ? limited(child, room) : child.style.width ? naturalWidth(child) : std::min(naturalWidth(child), room);
            const auto spare = std::max(0, room - width);
            const auto x = child.style.autoLeft ? (child.style.autoRight ? spare / 2 : spare)
                           : align == Align::Center ? spare / 2 : align == Align::End ? spare : 0;
            // Margins of neighbours in a block overlap.
            const auto above = child.style.margin[1];
            y += places.empty() ? above : gapDown() + (block ? std::max(below, above) : below + above);
            places.emplace_back(area.left() + child.style.margin[0] + x, y, width, heightAt(child, width));
            y += places.back().height();
            below = child.style.margin[3];
            growers += child.style.grow && !block ? 1 : 0;
        }
        y += below;
        if (apply) {
            const auto spare = std::max(0, area.top() + area.height() - y);
            const auto size = static_cast<int>(places.size());
            int shift = growers > 0 || block ? 0 : style_.justify == Align::Center ? spare / 2 : style_.justify == Align::End ? spare : 0;
            for (int i = 0; i < size; ++i) {
                const auto& child = children_[static_cast<std::size_t>(i)];
                auto& place = places[static_cast<std::size_t>(i)];
                if (!block && growers == 0 && child.style.autoTop) shift = spare;
                const auto apart = growers == 0 && !block && style_.justify == Align::Between && size > 1 ? spare * i / (size - 1) : 0;
                place.translate(0, shift + apart);
                if (!block && child.style.grow) {
                    place.setHeight(place.height() + spare / growers);
                    shift += spare / growers;
                }
                child.item->widget()->setGeometry(place);
            }
        }
        return y - area.top();
    }

    int placeGrid(const QRect& area, bool apply) const {
        const auto columns = style_.columns;
        const auto column = std::max(0.0, static_cast<double>(area.width() - (columns - 1) * gapAcross()) / columns);
        int y = area.top();
        for (std::size_t i = 0; i < children_.size();) {
            std::vector<QRect> places;
            int tallest = 0;
            const auto first = i;
            for (int at = 0; i < children_.size(); ++i) {
                const auto& child = children_[i];
                const auto span = std::min(child.style.span, columns);
                if (at + span > columns) break;
                const auto left = at * (column + gapAcross());
                const auto room = static_cast<int>(span * column + (span - 1) * gapAcross()) - child.marginsAcross();
                const bool fills = !child.style.width && !fixedAcross(*child.item->widget());
                const auto width = fills ? limited(child, std::max(0, room)) : naturalWidth(child);
                places.emplace_back(area.left() + static_cast<int>(std::lround(left)) + child.style.margin[0], y + child.style.margin[1], width, heightAt(child, width));
                tallest = std::max(tallest, places.back().height() + child.marginsDown());
                at += span;
            }
            for (std::size_t j = first; apply && j < i; ++j) {
                auto& place = places[j - first];
                const auto free = tallest - children_[j].marginsDown();
                if (style_.items == Align::Stretch) place.setHeight(stretched(children_[j], place.height(), free));
                else if (style_.items == Align::Center) place.translate(0, (free - place.height()) / 2);
                else if (style_.items == Align::End) place.translate(0, free - place.height());
                children_[j].item->widget()->setGeometry(place);
            }
            y += tallest + (i < children_.size() ? gapDown() : 0);
        }
        return y - area.top();
    }

    BoxStyle style_;
    std::vector<Child> children_;
    mutable int natural_ = -1;
    mutable int least_ = -1;
};

// ---- boxes ----

double cornerOf(const BoxStyle& style, const QSizeF& size) {
    const auto most = std::min(size.width(), size.height()) / 2;
    return style.radius < 0 ? most : std::min(style.radius, most);
}

void paintBox(QWidget& widget, const BoxStyle& style) {
    QPainter painter(&widget);
    painter.setRenderHint(QPainter::Antialiasing);
    if (!widget.isEnabled()) painter.setOpacity(.5);
    const QRectF rect = widget.rect();
    const auto corner = cornerOf(style, rect.size());
    const auto& fill = style.hoverFill.isSet() && widget.isEnabled() && widget.underMouse() ? style.hoverFill : style.fill;
    const auto& b = style.border;
    const bool even = std::all_of(b.cbegin(), b.cend(), [&](int width) { return width == b[0]; });
    if (fill.isSet()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill.in(widget));
        painter.drawRoundedRect(rect, corner, corner);
    }
    if (even && b[0] == 0) return;
    const auto line = style.borderColour.in(widget);
    if (even) {
        const auto half = b[0] / 2.0;
        painter.setPen(QPen(line, b[0]));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(rect.adjusted(half, half, -half, -half), std::max(0.0, corner - half), std::max(0.0, corner - half));
        return;
    }
    QPainterPath shape;
    shape.addRoundedRect(rect, corner, corner);
    painter.setClipPath(shape);
    painter.fillRect(QRectF(0, 0, b[0], rect.height()), line);
    painter.fillRect(QRectF(0, 0, rect.width(), b[1]), line);
    painter.fillRect(QRectF(rect.width() - b[2], 0, b[2], rect.height()), line);
    painter.fillRect(QRectF(0, rect.height() - b[3], rect.width(), b[3]), line);
}

QFont fontFor(const QWidget& widget, const TextStyle& style) {
    auto font = widget.font();
    if (style.mono) font.setFamilies({detail::inlineCodeFontFamily()});
    font.setPixelSize(std::clamp(style.pixels, 1, 500));
    font.setWeight(static_cast<QFont::Weight>(style.weight));
    font.setItalic(style.italic);
    font.setUnderline(style.underline);
    font.setStrikeOut(style.strike);
    return font;
}

int lineHeightOf(const TextStyle& style) { return style.lineHeight > 0 ? style.lineHeight : static_cast<int>(std::lround(style.pixels * 1.5)); }

class Box final : public QWidget {
public:
    Box(const BoxStyle& style, const TextStyle& text, QWidget& parent) : QWidget(&parent), style_(style), text_(text) {
        if (style.hoverFill.isSet()) setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        paintBox(*this, style_);
        if (text_.marker == Marker::None || style_.display != Display::Block) return;
        QPainter painter(this);
        painter.setFont(fontFor(*this, text_));
        painter.setPen(text_.colour.in(*this));
        for (int i = 0; layout() && i < layout()->count(); ++i) {
            const auto row = layout()->itemAt(i)->widget()->geometry();
            const auto mark = text_.marker == Marker::Disc ? QStringLiteral("\u2022") : QStringLiteral("%1.").arg(i + 1);
            painter.drawText(QRect(0, row.top(), row.left() - 7, lineHeightOf(text_)), Qt::AlignRight | Qt::AlignVCenter, mark);
        }
    }

private:
    BoxStyle style_;
    TextStyle text_;
};

/// A plain <button>, which looks the way its classes say.
class BoxButton final : public QAbstractButton {
public:
    BoxButton(const BoxStyle& style, QWidget& parent) : QAbstractButton(&parent), style_(style) {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        new detail::FocusRing(*this);
    }
    QSize sizeHint() const override { return layout()->sizeHint(); }
    QSize minimumSizeHint() const override { return layout()->minimumSize(); }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return layout()->heightForWidth(width); }

protected:
    void paintEvent(QPaintEvent*) override { paintBox(*this, style_); }
    void resizeEvent(QResizeEvent* event) override {
        QAbstractButton::resizeEvent(event);
        setProperty("shadcnRadius", cornerOf(style_, size()));
    }

private:
    BoxStyle style_;
};

// ---- text ----

struct Piece {
    QString text;
    TextStyle style;
    QUrl link;
};

/// Words in one or more styles that wrap together.
class TextRun final : public QLabel {
public:
    TextRun(QList<Piece> pieces, const TextStyle& base, bool truncate, std::function<void(const QUrl&)> open, QWidget& parent)
        : QLabel(&parent), pieces_(std::move(pieces)), base_(base), truncate_(truncate), open_(std::move(open)) {
        QString all;
        for (const auto& piece : pieces_) {
            all += piece.text;
            if (!piece.link.isEmpty() && (links_.isEmpty() || links_.last() != piece.link)) links_.append(piece.link);
        }
        setTextFormat(Qt::PlainText);
        setText(all);
        if (!links_.isEmpty()) {
            setFocusPolicy(Qt::StrongFocus);
            setMouseTracking(true);
        }
    }
    QSize sizeHint() const override {
        measure();
        return {natural_, heightForWidth(natural_)};
    }
    QSize minimumSizeHint() const override {
        measure();
        return {truncate_ ? 0 : least_, 0};
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        if (width != measuredWidth_) {
            QTextLayout layout;
            measuredHeight_ = lay(layout, width);
            measuredWidth_ = width;
        }
        return measuredHeight_;
    }

protected:
    bool event(QEvent* event) override {
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
            natural_ = least_ = measuredWidth_ = -1;
            updateGeometry();
        }
        return QLabel::event(event);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        if (!isEnabled()) painter.setOpacity(.5);
        if (truncate_ && natural_ > width()) {
            painter.setFont(fontFor(*this, base_));
            painter.setPen(base_.colour.in(*this));
            painter.drawText(QRect(0, 0, width(), lineHeightOf(base_)), Qt::AlignLeft | Qt::AlignVCenter,
                             painter.fontMetrics().elidedText(text(), Qt::ElideRight, width()));
            return;
        }
        QTextLayout layout;
        lay(layout, width());
        layout.draw(&painter, {});
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (linkAt(event->position()).isEmpty()) unsetCursor();
        else setCursor(Qt::PointingHandCursor);
        QLabel::mouseMoveEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        pressed_ = event->button() == Qt::LeftButton ? linkAt(event->position()) : QUrl();
        if (pressed_.isEmpty()) QLabel::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        const auto link = std::exchange(pressed_, {});
        if (!link.isEmpty() && linkAt(event->position()) == link) open_(link);
        else QLabel::mouseReleaseEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) open_(links_.value(current_));
        else QLabel::keyPressEvent(event);
    }
    void focusInEvent(QFocusEvent* event) override {
        QLabel::focusInEvent(event);
        keyboard_ = detail::isKeyboardFocus(event->reason());
        if (event->reason() == Qt::TabFocusReason) current_ = 0;
        else if (event->reason() == Qt::BacktabFocusReason) current_ = links_.size() - 1;
        update();
    }
    void focusOutEvent(QFocusEvent* event) override {
        QLabel::focusOutEvent(event);
        update();
    }
    bool focusNextPrevChild(bool next) override {
        const auto to = current_ + (next ? 1 : -1);
        if (!hasFocus() || to < 0 || to >= links_.size()) return QLabel::focusNextPrevChild(next);
        current_ = to;
        update();
        return true;
    }

private:
    int lay(QTextLayout& layout, double width) const {
        layout.setText(text());
        layout.setFont(fontFor(*this, base_));
        QList<QTextLayout::FormatRange> formats;
        int at = 0, line = 1;
        for (const auto& piece : pieces_) {
            QTextCharFormat format;
            format.setFont(fontFor(*this, piece.style));
            format.setForeground(piece.style.colour.in(*this));
            if (hasFocus() && keyboard_ && !piece.link.isEmpty() && piece.link == links_.value(current_))
                format.setBackground(detail::ringAlpha(detail::ringColor(detail::ringTheme(*this), Role::Ring), .3));
            formats.append({at, static_cast<int>(piece.text.size()), format});
            at += static_cast<int>(piece.text.size());
            line = std::max(line, lineHeightOf(piece.style));
        }
        layout.setFormats(formats);
        QTextOption option(base_.align);
        option.setWrapMode(truncate_ ? QTextOption::ManualWrap : QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        double y = 0;
        layout.beginLayout();
        for (auto row = layout.createLine(); row.isValid(); row = layout.createLine()) {
            row.setLineWidth(std::max(1.0, width));
            row.setPosition({0, y + (line - row.height()) / 2});
            y += line;
        }
        layout.endLayout();
        return static_cast<int>(std::lround(y));
    }
    void measure() const {
        if (natural_ >= 0) return;
        QTextLayout layout;
        lay(layout, 1e6);
        natural_ = 0;
        for (int i = 0; i < layout.lineCount(); ++i) natural_ = std::max(natural_, static_cast<int>(std::ceil(layout.lineAt(i).naturalTextWidth())) + 1);
        // The longest word.
        least_ = 0;
        for (const auto& piece : pieces_) {
            const QFontMetricsF metrics(fontFor(*this, piece.style));
            for (const auto& word : piece.text.split(QLatin1Char(' ')))
                least_ = std::max(least_, static_cast<int>(std::ceil(metrics.horizontalAdvance(word))) + 1);
        }
        least_ = std::min(least_, natural_);
    }
    [[nodiscard]] QUrl linkAt(const QPointF& point) const {
        if (links_.isEmpty()) return {};
        QTextLayout layout;
        lay(layout, width());
        for (int i = 0; i < layout.lineCount(); ++i) {
            const auto line = layout.lineAt(i);
            if (!line.naturalTextRect().contains(point)) continue;
            qsizetype from = 0;
            const auto cursor = line.xToCursor(point.x(), QTextLine::CursorOnCharacter);
            for (const auto& piece : pieces_) {
                if (cursor >= from && cursor < from + piece.text.size()) return piece.link;
                from += piece.text.size();
            }
        }
        return {};
    }

    QList<Piece> pieces_;
    TextStyle base_;
    bool truncate_;
    std::function<void(const QUrl&)> open_;
    QList<QUrl> links_;
    qsizetype current_ = 0;
    bool keyboard_ = false;
    QUrl pressed_;
    mutable int natural_ = -1, least_ = -1, measuredWidth_ = -1, measuredHeight_ = 0;
};

// ---- elements ----

/// How an element looks before its own classes. HTML elements follow Tailwind's reset, where
/// headings and lists look like plain text, and shadcn's compositions follow our own Card.
const QHash<QString, QString>& baseClasses() {
    static const QHash<QString, QString> table = {
        {QStringLiteral("strong"), QStringLiteral("inline font-bold")}, {QStringLiteral("b"), QStringLiteral("inline font-bold")},
        {QStringLiteral("em"), QStringLiteral("inline italic")}, {QStringLiteral("i"), QStringLiteral("inline italic")},
        {QStringLiteral("u"), QStringLiteral("inline underline")}, {QStringLiteral("s"), QStringLiteral("inline line-through")},
        {QStringLiteral("del"), QStringLiteral("inline line-through")}, {QStringLiteral("small"), QStringLiteral("inline text-[13px]")},
        {QStringLiteral("code"), QStringLiteral("inline font-mono")}, {QStringLiteral("kbd"), QStringLiteral("inline font-mono")},
        {QStringLiteral("samp"), QStringLiteral("inline font-mono")}, {QStringLiteral("pre"), QStringLiteral("block font-mono whitespace-pre")},
        {QStringLiteral("button"), QStringLiteral("inline-flex items-center justify-center text-center")},
        {QStringLiteral("table"), QStringLiteral("flex flex-col")}, {QStringLiteral("thead"), QStringLiteral("flex flex-col")},
        {QStringLiteral("tbody"), QStringLiteral("flex flex-col")}, {QStringLiteral("tfoot"), QStringLiteral("flex flex-col")},
        {QStringLiteral("tr"), QStringLiteral("flex items-center")}, {QStringLiteral("td"), QStringLiteral("flex-1")},
        {QStringLiteral("th"), QStringLiteral("flex-1 font-bold text-center")},
        {QStringLiteral("img"), QStringLiteral("flex items-center justify-center overflow-hidden bg-muted text-xs text-muted-foreground")},
        {QStringLiteral("Card"), QStringLiteral("flex flex-col gap-4 rounded-xl border bg-card py-4 text-sm text-card-foreground")},
        {QStringLiteral("CardHeader"), QStringLiteral("flex flex-col gap-2 px-4")},
        {QStringLiteral("CardTitle"), QStringLiteral("text-base font-medium")},
        {QStringLiteral("CardDescription"), QStringLiteral("text-sm text-muted-foreground")},
        {QStringLiteral("CardContent"), QStringLiteral("px-4")},
        {QStringLiteral("CardFooter"), QStringLiteral("flex items-center px-4")},
        {QStringLiteral("Alert"), QStringLiteral("flex flex-col gap-0.5 rounded-lg border bg-card px-4 py-3 text-sm text-card-foreground")},
        {QStringLiteral("AlertTitle"), QStringLiteral("font-medium")}, {QStringLiteral("AlertDescription"), QStringLiteral("text-muted-foreground")},
        {QStringLiteral("Table"), QStringLiteral("flex flex-col w-full text-sm")}, {QStringLiteral("TableHeader"), QStringLiteral("flex flex-col")},
        {QStringLiteral("TableBody"), QStringLiteral("flex flex-col")}, {QStringLiteral("TableFooter"), QStringLiteral("flex flex-col")},
        {QStringLiteral("TableRow"), QStringLiteral("flex items-center border-b")},
        {QStringLiteral("TableHead"), QStringLiteral("flex-1 px-2 py-2.5 font-medium")}, {QStringLiteral("TableCell"), QStringLiteral("flex-1 p-2")},
        {QStringLiteral("RadioGroup"), QStringLiteral("grid gap-3")},
    };
    return table;
}

bool isBlockTag(const QString& tag) {
    static const QSet<QString> tags = [] {
        QSet<QString> out;
        for (const char* name : {"", "div", "p", "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol", "li", "dl", "dt", "dd", "section", "article",
                                 "header", "footer", "main", "nav", "aside", "form", "fieldset", "legend", "figure", "figcaption", "blockquote", "address"})
            out.insert(QString::fromLatin1(name));
        return out;
    }();
    return tags.contains(tag) || baseClasses().contains(tag);
}

/// Not shown here: drawings, embedded pages and what belongs in a document's head.
bool isSkipped(const QString& tag) {
    // Canvas is the native graph control, not an HTML script surface.
    if (tag == QLatin1String("Canvas")) return false;
    for (const char* name : {"svg", "style", "script", "iframe", "object", "embed", "video", "audio", "canvas", "head", "title", "meta", "link", "template", "noscript"})
        if (tag.compare(QLatin1String(name), Qt::CaseInsensitive) == 0) return true;
    return false;
}

struct Made {
    QWidget* widget = nullptr;
    BoxStyle style;
};
struct Resolved {
    TextStyle text;
    BoxStyle box;
};

class Builder {
public:
    Builder(const QHash<QString, Component>& components, std::function<void(const QUrl&)> open) : components_(components), open_(std::move(open)) {}

    QWidget* document(const Node& root, QWidget& parent) {
        BoxStyle style;
        auto* box = new Box(style, {}, parent);
        box->hide();
        fill(*box, root.children, style, {});
        for (const auto& [label, target] : std::as_const(labels_))
            if (auto* control = ids_.value(target)) label->setBuddy(control);
        return box;
    }

private:
    using Control = QWidget* (Builder::*)(const Node&, Resolved&, QWidget&);

    static QString prop(const Node& node, const char* name) {
        const auto value = node.props.value(QLatin1String(name));
        return value.isValid() && value.typeId() != QMetaType::Nullptr && value.typeId() != QMetaType::Bool ? toText(value) : QString();
    }
    static bool flag(const Node& node, const char* name) { return isTruthy(node.props.value(QLatin1String(name))); }
    static QVariant initial(const Node& node, const char* controlled, const char* uncontrolled) {
        const auto value = node.props.value(QLatin1String(controlled));
        return value.isValid() ? value : node.props.value(QLatin1String(uncontrolled));
    }
    static double number(const QVariant& value, double fallback) {
        const auto found = toNumber(value);
        return std::isfinite(found) ? std::clamp(found, -1e9, 1e9) : fallback;
    }
    static QString label(const Node& node) { return node.plainText().simplified(); }

    static const QHash<QString, Control>& controls() {
        static const QHash<QString, Control> table = {
            {QStringLiteral("Canvas"), &Builder::canvas}, {QStringLiteral("Sketch"), &Builder::sketch},
            {QStringLiteral("Button"), &Builder::button}, {QStringLiteral("Badge"), &Builder::badge},
            {QStringLiteral("Input"), &Builder::input}, {QStringLiteral("input"), &Builder::input},
            {QStringLiteral("Textarea"), &Builder::textarea}, {QStringLiteral("textarea"), &Builder::textarea},
            {QStringLiteral("Checkbox"), &Builder::checkbox}, {QStringLiteral("Switch"), &Builder::toggle},
            {QStringLiteral("RadioGroupItem"), &Builder::radio}, {QStringLiteral("Slider"), &Builder::slider},
            {QStringLiteral("Select"), &Builder::select}, {QStringLiteral("select"), &Builder::select},
            {QStringLiteral("Progress"), &Builder::progress}, {QStringLiteral("progress"), &Builder::progress},
            {QStringLiteral("Separator"), &Builder::separator}, {QStringLiteral("hr"), &Builder::separator},
            {QStringLiteral("Avatar"), &Builder::avatar}, {QStringLiteral("Skeleton"), &Builder::skeleton},
            {QStringLiteral("Spinner"), &Builder::spinner}, {QStringLiteral("Kbd"), &Builder::kbd},
            {QStringLiteral("Tabs"), &Builder::tabs}, {QStringLiteral("Accordion"), &Builder::accordion},
        };
        return table;
    }
    [[nodiscard]] bool isControl(const Node& node) const { return components_.contains(node.tag) || controls().contains(node.tag); }

    static Resolved resolve(const Node& node, const TextStyle& inherited, const QWidget& widget) {
        Resolved out{inherited, {}};
        const auto radius = detail::ringTheme(widget).radius();
        out.box.display = isBlockTag(node.tag) ? Display::Block : Display::Inline;
        if (node.tag == QLatin1String("Alert") && prop(node, "variant") == QLatin1String("destructive"))
            applyClasses(baseClasses().value(node.tag) + QStringLiteral(" text-destructive"), out.text, out.box, radius);
        else
            applyClasses(baseClasses().value(node.tag), out.text, out.box, radius);
        applyClasses(prop(node, "className") + QLatin1Char(' ') + prop(node, "class"), out.text, out.box, radius);
        applyInline(node.props.value(QStringLiteral("style")).toMap(), out.text, out.box);
        if (flag(node, "hidden") || isSkipped(node.tag)) out.box.display = Display::Hidden;
        else if (out.box.display == Display::Inline && out.box.drawsBox()) out.box.display = Display::InlineBox;
        return out;
    }

    /// Whether the element is only words in a sentence.
    [[nodiscard]] bool isPhrase(const Node& node, const TextStyle& inherited, const QWidget& widget) const {
        if (node.isText || node.tag == QLatin1String("br")) return true;
        if (isControl(node) || isWordLabel(node)) return false;
        const auto look = resolve(node, inherited, widget);
        return look.box.display == Display::Hidden
               || (look.box.display == Display::Inline
                   && std::all_of(node.children.cbegin(), node.children.cend(), [&](const Node& child) { return isPhrase(child, look.text, widget); }));
    }
    [[nodiscard]] bool isWordLabel(const Node& node) const {
        return node.tag.compare(QLatin1String("label"), Qt::CaseInsensitive) == 0
               && std::all_of(node.children.cbegin(), node.children.cend(), [](const Node& child) { return child.isText; });
    }

    static void collect(const Node& node, const TextStyle& style, const QUrl& link, const QWidget& widget, QList<Piece>& pieces) {
        if (node.isText) {
            auto text = node.text;
            if (!style.keepSpace) {
                // Spaces and line breaks count as one space, also across two pieces.
                const auto isSpace = [](QChar c) { return c == QLatin1Char(' ') || c == QLatin1Char('\n') || c == QLatin1Char('\t') || c == QLatin1Char('\r'); };
                QString out;
                bool space = pieces.isEmpty() || pieces.last().text.endsWith(QLatin1Char(' ')) || pieces.last().text.endsWith(QChar::LineSeparator);
                for (const auto c : std::as_const(text)) {
                    if (!isSpace(c)) out += c;
                    else if (!space) out += QLatin1Char(' ');
                    space = isSpace(c);
                }
                text = out;
            } else {
                text.replace(QLatin1Char('\n'), QChar::LineSeparator);
            }
            if (style.letters == Case::Upper) text = text.toUpper();
            else if (style.letters == Case::Lower) text = text.toLower();
            else if (style.letters == Case::Title)
                for (qsizetype i = 0; i < text.size(); ++i)
                    if (i == 0 || text.at(i - 1).isSpace()) text[i] = text.at(i).toUpper();
            if (!text.isEmpty()) pieces.append({text, style, link});
            return;
        }
        if (node.tag == QLatin1String("br")) {
            pieces.append({QString(QChar::LineSeparator), style, link});
            return;
        }
        const auto look = resolve(node, style, widget);
        if (look.box.display == Display::Hidden) return;
        const QUrl target = node.tag == QLatin1String("a") ? QUrl(prop(node, "href")) : link;
        const auto scheme = target.scheme().toLower();
        const bool safe = scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("mailto");
        for (const auto& child : node.children) collect(child, look.text, safe ? target : QUrl(), widget, pieces);
    }

    TextRun* words(const QList<const Node*>& nodes, const TextStyle& style, bool truncate, QWidget& parent) {
        QList<Piece> pieces;
        for (const auto* node : nodes) collect(*node, style, {}, parent, pieces);
        if (!style.keepSpace)
            while (!pieces.isEmpty()) {
                auto& last = pieces.last().text;
                while (last.endsWith(QLatin1Char(' '))) last.chop(1);
                if (!last.isEmpty()) break;
                pieces.removeLast();
            }
        if (pieces.isEmpty()) return nullptr;
        return new TextRun(pieces, style, truncate, open_, parent);
    }

    void fill(QWidget& owner, const QList<Node>& children, const BoxStyle& style, const TextStyle& text) {
        auto* layout = new BoxLayout(style, owner);
        const bool block = style.display == Display::Block;
        QList<const Node*> phrase;
        std::vector<Made> line;  // what stands beside the words in a block
        bool spaced = false;
        const auto endPhrase = [&] {
            if (auto* run = words(phrase, text, style.truncate, owner)) {
                BoxStyle item;
                item.display = Display::Block;
                item.truncate = style.truncate;
                line.push_back({run, item});
            }
            phrase.clear();
        };
        const auto endLine = [&] {
            endPhrase();
            if (line.size() == 1 && line.front().style.display != Display::InlineBox) {
                layout->add(*line.front().widget, line.front().style);
            } else if (!line.empty()) {
                BoxStyle row;
                row.display = Display::Flex;
                row.wrap = true;
                row.items = Align::Center;
                row.gapX = spaced ? 4 : 0;
                row.justify = text.align == Qt::AlignHCenter ? Align::Center : text.align == Qt::AlignRight ? Align::End : Align::Start;
                auto* box = new Box(row, {}, owner);
                auto* inner = new BoxLayout(row, *box);
                for (const auto& made : line) inner->add(*made.widget, made.style);
                layout->add(*box, {});
            }
            line.clear();
            spaced = false;
        };
        bool first = true;
        for (const auto& child : children) {
            const bool words = isPhrase(child, text, owner);
            if (words && (block || child.isText)) {
                phrase.append(&child);
                if (child.isText && !child.text.isEmpty() && (child.text.front().isSpace() || child.text.back().isSpace())) spaced = true;
                continue;
            }
            auto made = element(child, text, owner, !first && style.divideX, !first && style.divideY);
            if (!made.widget) continue;
            first = false;
            if (block && made.style.display == Display::InlineBox) {
                endPhrase();
                line.push_back(made);
                continue;
            }
            endLine();
            layout->add(*made.widget, made.style);
        }
        endLine();
    }

    Made element(const Node& node, const TextStyle& inherited, QWidget& parent, bool divideX, bool divideY) {
        auto look = resolve(node, inherited, parent);
        if (look.box.display == Display::Hidden) return {};
        QWidget* widget = nullptr;
        if (isControl(node)) {
            if (look.box.display == Display::Inline) look.box.display = Display::InlineBox;
            widget = components_.contains(node.tag) ? components_.value(node.tag)(node.props, label(node))
                                                    : (this->*controls().value(node.tag))(node, look, parent);
            if (!widget) return {};
            widget->setParent(&parent);
        } else if (isWordLabel(node)) {
            auto* made = new Label(label(node), &parent);
            if (node.tag == QLatin1String("Label") && !prop(node, "className").contains(QLatin1String("text-"))) look.text.pixels = 14;
            if (node.tag == QLatin1String("Label") && !prop(node, "className").contains(QLatin1String("font-"))) look.text.weight = QFont::Medium;
            made->setFont(fontFor(*made, look.text));
            detail::keepColour(*made, *made, QPalette::WindowText, [colour = look.text.colour](const QWidget& w) { return colour.in(w); });
            if (const auto target = prop(node, "htmlFor"); !target.isEmpty()) labels_.append({made, target});
            look.box.display = Display::InlineBox;
            widget = made;
        } else {
            if (divideX) look.box.border[0] = std::max(1, look.box.border[0]);
            if (divideY) look.box.border[1] = std::max(1, look.box.border[1]);
            widget = container(node, look, parent);
            if (!widget) return {};
        }
        widget->setEnabled(!flag(node, "disabled"));
        if (const auto tip = prop(node, "title"); !tip.isEmpty()) widget->setToolTip(tip);
        if (const auto name = prop(node, "aria-label"); !name.isEmpty()) widget->setAccessibleName(name);
        if (const auto id = prop(node, "id"); !id.isEmpty()) ids_.insert(id, widget);
        // The parent spaces and sizes it from here on.
        return {widget, look.box};
    }

    QWidget* container(const Node& node, Resolved& look, QWidget& parent) {
        const bool pressable = node.tag == QLatin1String("button");
        const bool plain = !pressable && std::all_of(node.children.cbegin(), node.children.cend(),
                                                     [&](const Node& child) { return isPhrase(child, look.text, parent); });
        const auto empty = [](const Sides& sides) { return std::all_of(sides.cbegin(), sides.cend(), [](int n) { return n == 0; }); };
        const bool bare = !look.box.fill.isSet() && !look.box.hoverFill.isSet() && empty(look.box.border) && empty(look.box.padding);
        // An icon or component that is not known here takes no room.
        if (node.children.isEmpty() && !pressable && !isBlockTag(node.tag) && node.tag != QLatin1String("span") && !look.box.fill.isSet() && empty(look.box.border))
            return nullptr;
        // A paragraph needs no box around its words.
        if (plain && bare && (look.box.display == Display::Block || look.box.display == Display::Inline)) {
            if (look.box.display == Display::Block) {
                QList<const Node*> children;
                for (const auto& child : node.children) children.append(&child);
                if (auto* run = words(children, look.text, look.box.truncate, parent)) return run;
            } else if (auto* run = words({&node}, look.text, look.box.truncate, parent)) {
                return run;
            }
            if (!look.box.height && !look.box.width && look.box.minHeight == 0) return nullptr;
        }
        auto children = node.children;
        if (node.tag == QLatin1String("img")) {
            Node alt;
            alt.isText = true;
            alt.text = prop(node, "alt");
            children = {alt};
            for (const auto& [name, side] : {std::pair{"width", &look.box.width}, std::pair{"height", &look.box.height}})
                if (const auto size = number(node.props.value(QLatin1String(name)), 0); size > 0 && !*side) *side = static_cast<int>(std::min(size, 4000.0));
        }
        if (look.box.display == Display::Inline) look.box.display = Display::InlineBox;
        QWidget* box = nullptr;
        if (pressable) {
            auto* made = new BoxButton(look.box, parent);
            made->setText(label(node));
            box = made;
        } else {
            box = new Box(look.box, look.text, parent);
        }
        if (node.tag == QLatin1String("RadioGroup")) {
            auto* outer = std::exchange(radios_, new QButtonGroup(box));
            const auto chosen = std::exchange(radioValue_, toText(initial(node, "value", "defaultValue")));
            fill(*box, children, look.box, look.text);
            radios_ = outer;
            radioValue_ = chosen;
        } else {
            fill(*box, children, look.box, look.text);
        }
        if (pressable)
            for (auto* child : box->findChildren<QWidget*>()) child->setAttribute(Qt::WA_TransparentForMouseEvents);
        return box;
    }

    // ---- controls ----

    static Variant variantOf(const Node& node) {
        const auto name = prop(node, "variant");
        if (name == QLatin1String("destructive")) return Variant::Destructive;
        if (name == QLatin1String("outline")) return Variant::Outline;
        if (name == QLatin1String("secondary")) return Variant::Secondary;
        if (name == QLatin1String("ghost")) return Variant::Ghost;
        if (name == QLatin1String("link")) return Variant::Link;
        return Variant::Default;
    }

    static int surfaceHeight(const Node& node, Resolved& look, int fallback) {
        const auto height = prop(node,"height").toInt();
        look.box.display = Display::Block;
        const int pixels = height ? std::clamp(height,220,720) : fallback;
        look.box.height = pixels;
        return pixels;
    }
    QWidget* sketch(const Node& node, Resolved& look, QWidget& parent) {
        auto* pad = new SketchCanvas(&parent);
        pad->setFixedHeight(surfaceHeight(node,look,280));
        return pad;
    }
    QWidget* canvas(const Node& node, Resolved& look, QWidget& parent) {
        const int height=surfaceHeight(node,look,360);
        CanvasGraph graph;
        auto problem=[&](const QString& message) -> QWidget* {
            auto* hint=new QLabel(message,&parent);
            hint->setTextFormat(Qt::PlainText);
            hint->setWordWrap(true);
            look.box.height=48;
            return hint;
        };
        for (const auto& child : node.children) {
            if (child.isText && child.text.trimmed().isEmpty()) continue;
            if (child.tag=="Node") {
                if (graph.nodes.size()>=128) return problem(QObject::tr("Canvas supports up to 128 nodes."));
                CanvasNodeData n;
                n.id=prop(child,"id");
                n.title=prop(child,"title");
                if (n.title.isEmpty()) n.title=prop(child,"label");
                if (n.title.isEmpty()) n.title=label(child);
                if (n.title.isEmpty()) n.title=n.id;
                n.description=prop(child,"description");
                n.content=prop(child,"content");
                n.footer=prop(child,"footer");
                const auto i=graph.nodes.size();
                const auto coordinate=[&](const char* key,int fallback) {
                    bool ok=false;
                    const auto value=prop(child,key).toInt(&ok);
                    return ok ? std::clamp(value,-100000,100000) : fallback;
                };
                n.position={double(coordinate("x",int(i%3)*280)),double(coordinate("y",int(i/3)*180))};
                graph.nodes.append(n);
            } else if (child.tag=="Edge") {
                if (graph.edges.size()>=256) return problem(QObject::tr("Canvas supports up to 256 edges."));
                CanvasEdgeData edge;
                edge.id=prop(child,"id");
                if (edge.id.isEmpty()) edge.id=QStringLiteral("edge-%1").arg(graph.edges.size()+1);
                edge.sourceId=prop(child,"source"); edge.targetId=prop(child,"target");
                edge.label=prop(child,"label");
                graph.edges.append(edge);
            } else return problem(QObject::tr("Use Node and Edge children inside Canvas."));
        }
        auto* view=new Canvas(&parent);
        view->setMinimumWidth(0);
        view->setFixedHeight(height);
        const auto preset=prop(node,"preset").toLower();
        if (preset == "iris" || preset == "langflow") view->setPreset(CanvasPreset::Iris);
        if (preset == "blueprint" || preset == "flowise") view->setPreset(CanvasPreset::Blueprint);
        if (preset == "studio" || preset == "krea") view->setPreset(CanvasPreset::Studio);
        if (preset == "circuit" || preset == "comfyui") view->setPreset(CanvasPreset::Circuit);
        QString error;
        if (!view->setGraph(graph,&error)) {
            delete view;
            return problem(QObject::tr("Invalid graph: %1").arg(error));
        }
        view->clearHistory();
        view->fitView();
        return view;
    }
    QWidget* button(const Node& node, Resolved&, QWidget& parent) {
        auto* made = new Button(label(node), &parent);
        made->setVariant(variantOf(node));
        const auto size = prop(node, "size");
        made->setButtonSize(size == QLatin1String("sm") ? ButtonSize::Sm : size == QLatin1String("lg") ? ButtonSize::Lg
                            : size == QLatin1String("xs") ? ButtonSize::Xs : size == QLatin1String("icon") ? ButtonSize::Icon : ButtonSize::Default);
        return made;
    }
    QWidget* badge(const Node& node, Resolved&, QWidget& parent) {
        auto* made = new Badge(label(node), &parent);
        made->setVariant(variantOf(node));
        return made;
    }
    QWidget* input(const Node& node, Resolved& look, QWidget& parent) {
        const auto type = prop(node, "type");
        if (type == QLatin1String("hidden")) return nullptr;
        if (type == QLatin1String("checkbox")) return checkbox(node, look, parent);
        if (type == QLatin1String("radio")) return radio(node, look, parent);
        if (type == QLatin1String("range")) return slider(node, look, parent);
        auto* made = new Input(&parent);
        made->setPlaceholderText(prop(node, "placeholder"));
        if (const auto value = initial(node, "value", "defaultValue"); value.isValid()) made->setText(toText(value));
        if (type == QLatin1String("password")) made->setEchoMode(QLineEdit::Password);
        made->setReadOnly(flag(node, "readOnly"));
        if (node.tag == QLatin1String("Input")) look.box.display = Display::Block;
        return made;
    }
    QWidget* textarea(const Node& node, Resolved& look, QWidget& parent) {
        auto* made = new Textarea(&parent);
        made->setPlaceholderText(prop(node, "placeholder"));
        if (const auto value = initial(node, "value", "defaultValue"); value.isValid()) made->setPlainText(toText(value));
        made->setReadOnly(flag(node, "readOnly"));
        if (!look.box.height) look.box.height = std::max({64, look.box.minHeight, static_cast<int>(number(node.props.value(QStringLiteral("rows")), 0)) * 20 + 18});
        if (node.tag == QLatin1String("Textarea")) look.box.display = Display::Block;
        return made;
    }
    QWidget* checkbox(const Node& node, Resolved&, QWidget& parent) {
        auto* made = new Checkbox({}, &parent);
        made->setChecked(isTruthy(initial(node, "checked", "defaultChecked")));
        return made;
    }
    QWidget* toggle(const Node& node, Resolved&, QWidget& parent) {
        auto* made = new Switch(&parent);
        if (prop(node, "size") == QLatin1String("sm")) made->setSwitchSize(SwitchSize::Sm);
        made->setChecked(isTruthy(initial(node, "checked", "defaultChecked")));
        return made;
    }
    QWidget* radio(const Node& node, Resolved&, QWidget& parent) {
        auto* made = new RadioGroupItem({}, &parent);
        if (radios_) radios_->addButton(made);
        made->setChecked(isTruthy(initial(node, "checked", "defaultChecked")) || (radios_ && prop(node, "value") == radioValue_));
        return made;
    }
    QWidget* slider(const Node& node, Resolved& look, QWidget& parent) {
        const auto low = number(node.props.value(QStringLiteral("min")), 0), high = number(node.props.value(QStringLiteral("max")), 100);
        if (high <= low) return nullptr;
        auto* made = new Slider(low, high, &parent);
        if (const auto step = number(node.props.value(QStringLiteral("step")), 1); step > 0) made->setSingleStep(step);
        const auto value = initial(node, "value", "defaultValue");
        QVector<double> values;
        for (const auto& item : value.typeId() == QMetaType::QVariantList ? value.toList() : QVariantList{value})
            values.append(std::clamp(number(item, low), low, high));
        if (!values.isEmpty()) made->setValues(values);
        look.box.display = Display::Block;
        return made;
    }
    static void options(const Node& node, QList<const Node*>& items, Node& trigger, QString& placeholder) {
        for (const auto& child : node.children) {
            if (child.tag == QLatin1String("SelectItem") || child.tag == QLatin1String("option")) items.append(&child);
            if (child.tag == QLatin1String("SelectTrigger")) trigger = child;
            if (child.tag == QLatin1String("SelectValue")) placeholder = prop(child, "placeholder");
            options(child, items, trigger, placeholder);
        }
    }
    QWidget* select(const Node& node, Resolved& look, QWidget& parent) {
        QList<const Node*> items;
        Node trigger;
        QString placeholder;
        options(node, items, trigger, placeholder);
        applyClasses(prop(trigger, "className"), look.text, look.box, 0);
        look.box.display = Display::InlineBox;
        auto* made = new Select(&parent);
        made->setPlaceholderText(placeholder);
        const auto chosen = initial(node, "value", "defaultValue");
        int index = placeholder.isEmpty() ? 0 : -1;
        for (const auto* item : std::as_const(items)) {
            const auto value = item->props.contains(QStringLiteral("value")) ? prop(*item, "value") : label(*item);
            if (chosen.isValid() && value == toText(chosen)) index = made->count();
            made->addItem(label(*item), value);
            if (flag(*item, "disabled")) made->setItemEnabled(made->count() - 1, false);
        }
        made->setCurrentIndex(index);
        return made;
    }
    QWidget* progress(const Node& node, Resolved& look, QWidget& parent) {
        auto* made = new Progress(&parent);
        const auto most = std::max(1.0, number(node.props.value(QStringLiteral("max")), 100));
        made->setRange(0, 1000);
        made->setValue(static_cast<int>(std::clamp(number(node.props.value(QStringLiteral("value")), 0) / most, 0.0, 1.0) * 1000));
        look.box.display = Display::Block;
        return made;
    }
    QWidget* separator(const Node& node, Resolved& look, QWidget& parent) {
        look.box.display = Display::Block;
        return new Separator(prop(node, "orientation") == QLatin1String("vertical") ? Qt::Vertical : Qt::Horizontal, &parent);
    }
    QWidget* avatar(const Node& node, Resolved&, QWidget& parent) {
        auto* made = new Avatar(label(node), &parent);
        const auto size = prop(node, "size");
        made->setAvatarSize(size == QLatin1String("sm") ? AvatarSize::Sm : size == QLatin1String("lg") ? AvatarSize::Lg : AvatarSize::Default);
        return made;
    }
    QWidget* skeleton(const Node&, Resolved& look, QWidget& parent) {
        look.box.display = Display::Block;
        return new Skeleton(&parent);
    }
    QWidget* spinner(const Node&, Resolved&, QWidget& parent) { return new Spinner(&parent); }
    QWidget* kbd(const Node& node, Resolved&, QWidget& parent) { return new Kbd(label(node), &parent); }

    static void find(const Node& node, const char* tag, QList<const Node*>& found) {
        for (const auto& child : node.children) {
            if (child.tag == QLatin1String(tag)) found.append(&child);
            else find(child, tag, found);
        }
    }
    QWidget* tabs(const Node& node, Resolved& look, QWidget& parent) {
        auto* made = new Tabs(prop(node, "orientation") == QLatin1String("vertical") ? Qt::Vertical : Qt::Horizontal, &parent);
        QList<const Node*> triggers, pages;
        find(node, "TabsTrigger", triggers);
        find(node, "TabsContent", pages);
        QStringList names;
        for (const auto* trigger : std::as_const(triggers)) {
            const auto name = prop(*trigger, "value");
            if (names.contains(name)) continue;
            names.append(name);
            made->addTab(name, label(*trigger)).setEnabled(!flag(*trigger, "disabled"));
        }
        for (const auto* page : std::as_const(pages)) {
            const auto name = prop(*page, "value");
            if (names.removeAll(name) == 0) continue;  // no tab opens it, or it is there already
            auto& host = made->addContent(name);
            const auto style = resolve(*page, look.text, host);
            auto box = style.box;
            if (box.display == Display::Inline || box.display == Display::InlineBox) box.display = Display::Block;
            fill(host, page->children, box, style.text);
        }
        if (const auto value = initial(node, "value", "defaultValue"); value.isValid()) made->setCurrentValue(toText(value));
        look.box.display = Display::Block;
        return made;
    }
    QWidget* accordion(const Node& node, Resolved& look, QWidget& parent) {
        auto* made = new Accordion(&parent);
        made->setAllowsMultiple(prop(node, "type") == QLatin1String("multiple"));
        const auto open = initial(node, "value", "defaultValue");
        const auto opened = open.typeId() == QMetaType::QVariantList ? open.toList() : QVariantList{open};
        QList<const Node*> items;
        find(node, "AccordionItem", items);
        for (const auto* item : std::as_const(items)) {
            QList<const Node*> triggers, pages;
            find(*item, "AccordionTrigger", triggers);
            find(*item, "AccordionContent", pages);
            auto& row = made->addItem(triggers.isEmpty() ? QString() : label(*triggers.first()));
            if (!pages.isEmpty()) {
                TextStyle text = look.text;
                text.pixels = 14;
                text.lineHeight = 20;
                auto* box = new Box({}, {}, row);
                fill(*box, pages.first()->children, {}, text);
                row.content().addWidget(box);
            }
            row.setExpanded(std::any_of(opened.cbegin(), opened.cend(), [&](const QVariant& v) { return v.isValid() && toText(v) == prop(*item, "value"); }));
        }
        look.box.display = Display::Block;
        return made;
    }

    const QHash<QString, Component>& components_;
    std::function<void(const QUrl&)> open_;
    QHash<QString, QWidget*> ids_;
    QList<std::pair<Label*, QString>> labels_;
    QButtonGroup* radios_ = nullptr;
    QString radioValue_;
};

} // namespace

QWidget* render(const Node& root, const QHash<QString, Component>& components, std::function<void(const QUrl&)> openLink, QWidget& parent) {
    return Builder(components, std::move(openLink)).document(root, parent);
}

} // namespace shadcn::jsx
