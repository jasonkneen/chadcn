// SPDX-License-Identifier: MIT
#include <shadcn/werk_changes.hpp>
#include "werk_editor_layout.hpp"
#include "werk_highlighter.hpp"
#include <shadcn/werk_icons.hpp>

#include <shadcn/controls.hpp>
#include <shadcn/overlays.hpp>
#include <shadcn/rows.hpp>

#include "accessibility.hpp"
#include "code_font.hpp"
#include "focus_ring.hpp"
#include "scrollbar_style.hpp"

#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QHash>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QSyntaxHighlighter>
#include <QTableView>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

#include <algorithm>
#include <limits>
#include <utility>

namespace shadcn {
namespace {

QColor colour(const QWidget& widget, Role role) {
    return detail::ringColor(detail::ringTheme(widget), role);
}

QColor ink(const QWidget& widget, QColor color, double weight) {
    const auto fg = colour(widget, Role::Foreground);
    const auto mix = [weight](int a, int b) { return qRound(weight * a + (1 - weight) * b); };
    return {mix(color.red(), fg.red()), mix(color.green(), fg.green()), mix(color.blue(), fg.blue())};
}

QColor success(const QWidget& widget) { return ink(widget, QColor(22, 163, 74), .65); }
QColor failure(const QWidget& widget) { return ink(widget, colour(widget, Role::Destructive), .8); }

QFont sizedFont(const QWidget& widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget.font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

QFont codeFont(const QWidget& widget, int pixels = 12) {
    auto font = sizedFont(widget, pixels);
    font.setFamily(detail::inlineCodeFontFamily());
    font.setStyleHint(QFont::Monospace);
    return font;
}

bool themeEvent(QEvent* event) {
    return event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange;
}

bool enterKey(int key) { return key == Qt::Key_Return || key == Qt::Key_Enter; }

QString tip(const QString& text) {
    // Qt tooltips auto-detect markup. Never pass a path, source line or title through directly.
    return text.isEmpty() ? QString{} : Qt::convertFromPlainText(text, Qt::WhiteSpacePre);
}

QLabel* plainLabel(QWidget* parent, const QString& text = {}) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    return label;
}

QLabel* mutedLabel(QWidget* parent, const QString& text = {}) {
    auto* label = plainLabel(parent, text);
    label->setForegroundRole(QPalette::PlaceholderText);
    label->setFont(sizedFont(*parent, 12));
    label->setMinimumHeight(17);
    return label;
}

class Symbol final : public QWidget {
public:
    Symbol(QWidget* parent, const QString& name) : QWidget(parent), name_(name), icon_(werkIcon(name)) {
        setFixedSize(14, 14);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(name_ == u"circle-check" ? success(*this) : name_ == u"circle-x" ? failure(*this)
                                                                                     : colour(*this, Role::Foreground));
        icon_.paint(&painter, rect());
    }
private:
    QString name_;
    QIcon icon_;
};

QWidget* symbol(QWidget* parent, const char* name) { return new Symbol(parent, QString::fromLatin1(name)); }

Button* action(QWidget* parent, const QString& text, Variant variant = Variant::Ghost,
               ButtonSize size = ButtonSize::Xs, const char* icon = nullptr) {
    auto* button = new Button(text, parent);
    // Button paints icons from its size metrics. Sm supplies the 14px icon even on xs actions.
    const bool smallIcon = icon && size == ButtonSize::Xs;
    button->setButtonSize(smallIcon ? ButtonSize::Sm : size);
    button->setFont(sizedFont(*parent, smallIcon ? 12 : 13));
    if (smallIcon) button->setFixedHeight(24);
    button->setVariant(variant);
    button->setAutoDefault(false);
    button->setIconSize({14, 14});
    if (icon) button->setIcon(werkIcon(icon));
    return button;
}

Button* iconButton(QWidget* parent, const QString& name, const char* icon) {
    auto* button = action(parent, {}, Variant::Outline, ButtonSize::Xs, icon);
    button->setAccessibleName(name);
    button->setToolTip(name);
    return button;
}

class BranchButton final : public Button {
public:
    explicit BranchButton(QWidget* parent) : Button({}, parent) {
        setButtonSize(ButtonSize::Sm);
        setVariant(Variant::Outline);
        setTrailingIcon(true);
        setIconSize({14, 14});
        setIcon(werkIcon("chevron-down"));
        setFont(codeFont(*this));
    }
    QSize sizeHint() const override { return Button::sizeHint() + QSize(6, 0); }
};

class FoldButton final : public Button {
public:
    explicit FoldButton(QWidget* parent) : Button({}, parent) {
        setVariant(Variant::Ghost);
        setButtonSize(ButtonSize::Sm);
        setIconSize({14, 14});
        setFont(sizedFont(*parent, 13));
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return Button::sizeHint() - QSize(6, 0); }
    QSize minimumSizeHint() const override { return {28, 28}; }
};

Button* foldButton(QWidget* parent) { return new FoldButton(parent); }

void disclosure(Button& button, bool expanded, const QString& what) {
    detail::setAccess(button, detail::Access::Disclosure);
    button.setIcon(werkIcon(expanded ? "chevron-down" : "chevron-right"));
    button.setToolTip(tip(expanded ? QObject::tr("Collapse %1").arg(what) : QObject::tr("Expand %1").arg(what)));
}

QVBoxLayout* column(QWidget* parent, int gap = 12) {
    auto* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(gap);
    return layout;
}

QHBoxLayout* row(QBoxLayout& layout) {
    auto* line = new QHBoxLayout;
    line->setSpacing(8);
    layout.addLayout(line);
    return line;
}

void setupBox(Card& card) {
    card.layout()->setContentsMargins(0, 15, 0, 15);
    card.content().setContentsMargins(15, 0, 15, 0);
    card.content().setSpacing(12);
}

// The web toolbars are wrapping rows with an optional spacer before the end actions.
// Let Qt propagate their height-for-width rather than imposing a desktop minimum width.
class ToolRow final : public QLayout {
public:
    ~ToolRow() override { while (auto* item = takeAt(0)) delete item; }
    void addItem(QLayoutItem* item) override { items_.append(item); }
    void addWidget(QWidget* widget, int stretch = 0) {
        if (stretch) expanding_ = count();
        QLayout::addWidget(widget);
    }
    void addStretch() { spacer_ = count(); }
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem* itemAt(int i) const override { return items_.value(i); }
    QLayoutItem* takeAt(int i) override { return i >= 0 && i < count() ? items_.takeAt(i) : nullptr; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(width); }
    QSize minimumSize() const override {
        QSize result(0, 0);
        for (auto* item : items_) result = result.expandedTo(item->minimumSize());
        return result;
    }
    QSize sizeHint() const override {
        int width = 0;
        for (auto* item : items_) if (!item->isEmpty()) width += (width ? 8 : 0) + item->sizeHint().width();
        return {width, arrange(geometry().width() > 0 ? geometry().width() : width)};
    }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        const int height = arrange(rect.width(), &rect);
        if (height != height_) {
            height_ = height;
            if (auto* owner = parentWidget()) owner->updateGeometry();
        }
    }
private:
    int arrange(int width, const QRect* bounds = nullptr) const {
        int top = 0, start = 0, used = 0, height = 0;
        const auto finish = [&](int end) {
            if (!height) return;
            int x = 0;
            if (bounds) for (int i = start; i < end; ++i) {
                auto* item = itemAt(i);
                if (item->isEmpty()) continue;
                if (i == spacer_) x += width - used;
                auto size = item->sizeHint().boundedTo({width, height});
                if (i == expanding_) size.rwidth() += width - used;
                const QRect cell(bounds->x() + x, bounds->y() + top + (height - size.height()) / 2,
                                 size.width(), size.height());
                item->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), *bounds, cell));
                x += size.width() + 8;
            }
            top += height + 8;
            start = end;
            used = height = 0;
        };
        for (int i = 0; i < count(); ++i) {
            auto* item = itemAt(i);
            if (item->isEmpty()) continue;
            const auto size = item->sizeHint();
            if (used && used + 8 + size.width() > width) finish(i);
            used += (used ? 8 : 0) + std::min(width, size.width());
            height = std::max(height, size.height());
        }
        finish(count());
        return std::max(0, top - 8);
    }
    QList<QLayoutItem*> items_;
    int spacer_ = -1, expanding_ = -1, height_ = 0;
};

ToolRow* toolbar(QBoxLayout& layout) {
    auto* tools = new ToolRow;
    tools->setContentsMargins(0, 0, 0, 0);
    layout.addLayout(tools);
    return tools;
}

// Unlike QLabel::setWordWrap, this also makes very long, unbroken paths fit
// the allocated width. The full text remains available to assistive clients.
class PathLabel final : public QLabel {
public:
    explicit PathLabel(QWidget* parent) : QLabel(parent) {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(32);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(contentsRect(), Qt::AlignLeading | Qt::AlignVCenter,
                         fontMetrics().elidedText(text(), Qt::ElideMiddle, contentsRect().width()));
    }
};

int absoluteLine(int start, int block) {
    return start + std::min(block, std::numeric_limits<int>::max() - start);
}

} // namespace

CodeEditor::CodeEditor(QWidget* parent)
    : QPlainTextEdit(parent), gutter_(new QWidget(this)) {
    auto* doc = new QTextDocument(this);
    doc->setDocumentLayout(new detail::EditorLayout(doc));
    setDocument(doc);
    highlighter_ = new detail::SourceHighlighter(*this, [this] { return effectiveLanguage(); });
    setAccessibleName(tr("Code editor"));
    setFrameShape(QFrame::NoFrame);
    setFont(codeFont(*this));
    viewport()->setAutoFillBackground(false);
    setTabChangesFocus(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    document()->setDocumentMargin(8);
    setTabStopDistance(fontMetrics().horizontalAdvance(u' ') * 4);
    gutter_->setCursor(Qt::PointingHandCursor);
    gutter_->setAccessibleName(tr("Line numbers"));
    gutter_->installEventFilter(this);
    new detail::FocusRing(*this, true);
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] {
        updateGutter();
        updateHighlight();
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::cursorMoved);
    connect(this, &QPlainTextEdit::updateRequest, gutter_, [this] { gutter_->update(); });
    updateTheme();
    updateGutter();
}

void CodeEditor::setFilePath(const QString& path) {
    if (path_ == path) return;
    path_ = path;
    setAccessibleDescription(path);
    if (language_ == Language::Auto) highlighter_->rehighlight();
}

void CodeEditor::setLanguage(Language language) {
    if (language_ == language) return;
    language_ = language;
    highlighter_->rehighlight();
}

CodeEditor::Language CodeEditor::effectiveLanguage() const {
    return language_ == Language::Auto ? detail::sourceLanguage(path_) : language_;
}

void CodeEditor::setStartLine(int line) {
    start_ = std::max(1, line);
    updateGutter();
    updateHighlight();
    cursorMoved();
}

int CodeEditor::currentLine() const { return absoluteLine(start_, textCursor().blockNumber()); }

void CodeEditor::cursorMoved() {
    const int line = currentLine();
    if (line == current_) return;
    current_ = line;
    gutter_->update();
    emit currentLineChanged(line);
}

void CodeEditor::setLineNumbersVisible(bool visible) {
    numbers_ = visible;
    updateGutter();
}

void CodeEditor::highlightLines(int first, int last) {
    first_ = first;
    last_ = last;
    updateHighlight();
}

bool CodeEditor::goToLine(int line) {
    if (line < start_ || line - start_ >= blockCount()) return false;
    setTextCursor(QTextCursor(document()->findBlockByNumber(line - start_)));
    ensureCursorVisible();
    return true;
}

void CodeEditor::updateTheme() {
    auto p = palette();
    p.setColor(QPalette::Base, colour(*this, Role::Background));
    p.setColor(QPalette::Text, colour(*this, Role::Foreground));
    if (palette() != p) setPalette(p);
    detail::refreshScrollBars(*this);
    highlighter_->rehighlight();
    updateHighlight();
    gutter_->update();
}

void CodeEditor::updateHighlight() {
    QList<QTextEdit::ExtraSelection> selections;
    if (first_ > 0 && last_ >= std::max(start_, first_)) {
        auto block = document()->findBlockByNumber(std::max(0, first_ - start_));
        QTextEdit::ExtraSelection item;
        item.format.setBackground(detail::ringAlpha(colour(*this, Role::Ring), 0.17));
        item.format.setProperty(QTextFormat::FullWidthSelection, true);
        while (block.isValid() && block.blockNumber() <= last_ - start_) {
            item.cursor = QTextCursor(block);
            selections.append(item);
            block = block.next();
        }
    }
    setExtraSelections(selections);
}

void CodeEditor::updateGutter() {
    const auto last = absoluteLine(start_, blockCount() - 1);
    const int digits = std::max(3, static_cast<int>(QString::number(last).size()));
    const int w = numbers_ ? qRound(QFontMetricsF(font()).horizontalAdvance(u'0') * (digits + 2)) : 0;
    const bool rtl = layoutDirection() == Qt::RightToLeft;
    const QMargins margins(rtl ? 1 : w + 1, 1, rtl ? w + 1 : 1, 1);
    if (viewportMargins() != margins) setViewportMargins(margins);
    const auto box = viewport()->geometry();
    gutter_->setGeometry(rtl ? box.right() + 1 : box.left() - w, box.top(), w, box.height());
    gutter_->setVisible(numbers_);
    gutter_->update();
}

void CodeEditor::resizeEvent(QResizeEvent* event) {
    QPlainTextEdit::resizeEvent(event);
    updateGutter();
}

void CodeEditor::changeEvent(QEvent* event) {
    QPlainTextEdit::changeEvent(event);
    if (themeEvent(event)) updateTheme();
    if (event->type() == QEvent::FontChange || event->type() == QEvent::LayoutDirectionChange) {
        setTabStopDistance(fontMetrics().horizontalAdvance(u' ') * 4);
        updateGutter();
    }
}

void CodeEditor::keyPressEvent(QKeyEvent* event) {
    if (enterKey(event->key()) && (isReadOnly() || event->modifiers().testFlag(Qt::ControlModifier))) {
        event->accept();
        emit lineActivated(currentLine());
        return;
    }
    QPlainTextEdit::keyPressEvent(event);
}

bool CodeEditor::event(QEvent* event) {
    if (event->type() != QEvent::Paint) {
        const bool result = QPlainTextEdit::event(event);
        if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) update();
        return result;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto box = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
    const auto radius = detail::ringTheme(*this).radius();
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour(*this, Role::Background));
    painter.drawRoundedRect(box, radius, radius);
    if (numbers_) {
        painter.save();
        painter.setClipRect(gutter_->geometry());
        painter.setBrush(colour(*this, Role::Muted));
        painter.drawRoundedRect(box, radius, radius);
        painter.restore();
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(colour(*this, hasFocus() && !detail::quietFocus() ? Role::Ring : Role::Border));
    painter.drawRoundedRect(box, radius, radius);
    return true;
}

bool CodeEditor::eventFilter(QObject* watched, QEvent* event) {
    if (watched == gutter_ && event->type() == QEvent::Paint) {
        QPainter painter(gutter_);
        painter.setFont(font());
        painter.setPen(colour(*this, Role::MutedForeground));
        auto block = firstVisibleBlock();
        auto y = blockBoundingGeometry(block).translated(contentOffset()).top();
        while (block.isValid() && y < gutter_->height()) {
            const auto line = absoluteLine(start_, block.blockNumber());
            if (block.isVisible()) {
                painter.drawText(QRect(4, qRound(y), gutter_->width() - 11, std::max(20, fontMetrics().height())),
                                 Qt::AlignRight | Qt::AlignVCenter, QString::number(line));
                y += blockBoundingRect(block).height();
            }
            block = block.next();
        }
        return true;
    }
    if (watched == gutter_ && event->type() == QEvent::MouseButtonPress) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            const auto cursor = cursorForPosition(QPoint(0, mouse->position().toPoint().y()));
            const auto line = absoluteLine(start_, cursor.blockNumber());
            setFocus(Qt::MouseFocusReason);
            goToLine(line);
            emit lineActivated(line);
            return true;
        }
    }
    return QPlainTextEdit::eventFilter(watched, event);
}

namespace {
class DiffSegment final : public Toggle {
public:
    DiffSegment(const QString& name, QWidget* parent) : Toggle(name, parent) {
        setFont(sizedFont(*this, 13, QFont::Medium));
        setToggleSize(ToggleSize::Sm);
    }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text()) + 22, 26}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (isChecked()) {
            const auto& theme = detail::ringTheme(*this);
            const bool dark = theme.mode() == ColorMode::Dark;
            const auto radius = std::max(0.0, theme.radius() - 2.0);
            painter.setPen(dark ? colour(*this, Role::Input) : QColor(0, 0, 0, 12));
            painter.setBrush(dark ? detail::ringAlpha(colour(*this, Role::Input), .3) : colour(*this, Role::Background));
            painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
        }
        painter.setPen(colour(*this, isChecked() || underMouse() ? Role::Foreground : Role::MutedForeground));
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
};
} // namespace

void DiffLayout::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour(*this, Role::Muted));
    const auto radius = detail::ringTheme(*this).radius();
    painter.drawRoundedRect(rect(), radius, radius);
}

DiffLayout::DiffLayout(QWidget* parent) : QWidget(parent), group_(new ToggleGroup(Qt::Horizontal, this)) {
    setAccessibleName(tr("Diff layout"));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto* layout = column(this);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->addWidget(group_);
    group_->setSpacing(0);
    const auto add = [this](const QString& key, const QString& name, const QString& description) {
        auto* toggle = new DiffSegment(name, group_);
        toggle->setAccessibleName(description);
        toggle->setToolTip(description);
        group_->addToggle(*toggle, key);
    };
    add(QStringLiteral("inline"), tr("Unified"), tr("Unified diff"));
    add(QStringLiteral("split"), tr("Split"), tr("Side-by-side diff"));
    setMode(mode_);
    connect(group_, &ToggleGroup::valuesChanged, this, [this](const QStringList& values) {
        if (values.isEmpty()) setMode(mode_);
        else setMode(values.first() == u"split" ? Mode::SideBySide : Mode::Unified);
    });
}

void DiffLayout::setMode(Mode mode) {
    const bool changed = mode != mode_;
    mode_ = mode;
    {
        const QSignalBlocker blocker(group_);
        group_->setCheckedValues({mode == Mode::Unified ? QStringLiteral("inline") : QStringLiteral("split")});
    }
    if (changed) emit modeChanged(mode);
}

namespace {

// A physical line includes its terminator in comparisons. In particular an
// empty file has no lines and a trailing LF doesn't invent an extra empty row.
QList<QStringView> physicalLines(QStringView source) {
    QList<QStringView> lines;
    while (!source.isEmpty()) {
        const auto lf = source.indexOf(u'\n');
        const auto length = lf < 0 ? source.size() : lf + 1;
        lines.append(source.first(length));
        source = source.sliced(length);
    }
    return lines;
}

struct Comparison {
    QList<DiffViewer::Line> lines;
    int added = 0, removed = 0;
};

// Sparse LCS: increasing subsequence of matching new positions, visited in
// descending order per old line so a line cannot match twice. An all-duplicate
// input must not allocate an N*M table (or N*M match records). Beyond a fixed
// match budget pair equal lines by occurrence instead; unique anchors still
// match, and the result is a valid, though not necessarily minimal, edit script.
Comparison compareLines(QString original, QString modified) {
    using Kind = DiffViewer::Kind;
    original.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    modified.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    const auto a = physicalLines(original);
    const auto b = physicalLines(modified);
    int first = 0, endA = static_cast<int>(a.size()), endB = static_cast<int>(b.size());
    while (first < endA && first < endB && a.at(first) == b.at(first)) ++first;
    while (endA > first && endB > first && a.at(endA - 1) == b.at(endB - 1)) { --endA; --endB; }

    struct Occurrences { QList<int> positions; int used = 0; };
    QHash<QStringView, Occurrences> matches;
    for (int j = first; j < endB; ++j) matches[b.at(j)].positions.append(j);
    constexpr qsizetype budget = 262144;
    qsizetype pairs = 0;
    for (int i = first; i < endA && pairs <= budget; ++i) {
        const auto it = matches.constFind(a.at(i));
        if (it != matches.cend()) pairs += it->positions.size();
    }
    struct Match { int oldIndex, newIndex, previous; };
    QList<Match> chain;
    QList<int> tails;
    const auto record = [&](int i, int j) {
        auto tail = std::lower_bound(tails.begin(), tails.end(), j, [&](int index, int value) {
            return chain.at(index).newIndex < value;
        });
        if (tail != tails.end() && chain.at(*tail).newIndex == j) return;
        const int previous = tail == tails.begin() ? -1 : *(tail - 1);
        const int next = static_cast<int>(chain.size());
        chain.append({i, j, previous});
        if (tail == tails.end()) tails.append(next);
        else *tail = next;
    };
    for (int i = first; i < endA; ++i) {
        auto it = matches.find(a.at(i));
        if (it == matches.end()) continue;
        const auto& positions = it->positions;
        if (pairs <= budget) {
            for (auto j = positions.crbegin(); j != positions.crend(); ++j) record(i, *j);
        } else if (it->used < positions.size()) record(i, positions.at(it->used++));
    }
    if (!tails.isEmpty()) {
        int index = tails.last();
        for (auto it = tails.rbegin(); it != tails.rend(); ++it) {
            *it = index;
            index = chain.at(index).previous;
        }
    }
    Comparison result;
    int i = 0, j = 0;
    const auto append = [&](Kind kind) {
        const auto text = kind == Kind::Added ? b.at(j) : a.at(i);
        const bool missing = !text.endsWith(u'\n');
        const int oldLine = kind == Kind::Added ? 0 : ++i;
        const int newLine = kind == Kind::Removed ? 0 : ++j;
        result.lines.append({kind, oldLine, newLine, (missing ? text : text.chopped(1)).toString(), missing});
        if (kind == Kind::Added) ++result.added;
        if (kind == Kind::Removed) ++result.removed;
    };
    const auto gap = [&](int toA, int toB) {
        while (i < toA) append(Kind::Removed);
        while (j < toB) append(Kind::Added);
    };
    while (i < first) append(Kind::Context);
    for (const int index : std::as_const(tails)) {
        gap(chain.at(index).oldIndex, chain.at(index).newIndex);
        append(Kind::Context);
    }
    gap(endA, endB);
    while (i < a.size()) append(Kind::Context);
    return result;
}

} // namespace

class DiffViewer::Model final : public QAbstractTableModel {
public:
    struct Row { int left, right, hidden = 0; };
    explicit Model(DiffViewer* owner) : QAbstractTableModel(owner), viewer(owner) {}
    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : static_cast<int>(rows.size());
    }
    int columnCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : (split ? 4 : 3);
    }
    bool numberColumn(int col) const { return split ? (col % 2 == 0) : (col < 2); }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        if (numberColumn(section)) return section == 0 ? tr("Old line") : tr("New line");
        if (!split) return tr("Unified diff");
        return section == 1 ? tr("Original") : tr("Working copy");
    }
    const Line* at(const Row& item, int col) const {
        const int n = split && col >= 2 ? item.right : item.left;
        return n < 0 || item.hidden ? nullptr : &diff.lines.at(n);
    }
    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid()) return {};
        const auto& item = rows.at(index.row());
        const int col = index.column();
        const bool number = numberColumn(col);
        if (item.hidden > 0) {
            if (role == Qt::BackgroundRole) return colour(*viewer, Role::Muted);
            if (role == Qt::ForegroundRole) return colour(*viewer, Role::MutedForeground);
            if (role == Qt::AccessibleTextRole || role == Qt::ToolTipRole || (role == Qt::DisplayRole && !number))
                return tr("⋯ Show %1 unchanged lines").arg(item.hidden);
            return {};
        }
        const auto* line = at(item, col);
        if (!line) return role == Qt::BackgroundRole ? QVariant(detail::ringAlpha(colour(*viewer, Role::Muted), .55)) : QVariant{};
        const bool changed = line->kind != Kind::Context;
        if (role == Qt::TextAlignmentRole && number) return int(Qt::AlignRight | Qt::AlignVCenter);
        if (role == Qt::ForegroundRole && number) return colour(*viewer, Role::MutedForeground);
        if (role == Qt::BackgroundRole && changed)
            return line->kind == Kind::Added ? detail::ringAlpha(QColor(22, 163, 74), .14)
                                             : detail::ringAlpha(colour(*viewer, Role::Destructive), .12);
        if (role == Qt::ToolTipRole) return tip(line->text);
        if (role != Qt::DisplayRole && role != Qt::AccessibleTextRole) return {};
        if (number) {
            const int n = col == 0 ? line->oldLine : line->newLine;
            return n ? QVariant(n) : QVariant{};
        }
        if (role == Qt::AccessibleTextRole) {
            if (line->kind == Kind::Added) return tr("Added %1: %2").arg(line->newLine).arg(line->text);
            if (line->kind == Kind::Removed) return tr("Removed %1: %2").arg(line->oldLine).arg(line->text);
            return line->text;
        }
        const auto sign = line->kind == Kind::Added ? QStringLiteral("+ ")
                        : line->kind == Kind::Removed ? QStringLiteral("− ") : QStringLiteral("  ");
        auto text = sign + line->text;
        text.replace(u'\t', QStringLiteral("    "));
        if (changed && line->noFinalNewline) text += tr(" ⟵ No final newline");
        return text;
    }

    void project() {
        rows.clear();
        changes.clear();
        const auto& lines = diff.lines;
        const int count = static_cast<int>(lines.size());
        for (int i = 0; i < count;) {
            const int start = i;
            if (lines.at(i).kind == Kind::Context) {
                while (i < count && lines.at(i).kind == Kind::Context) ++i;
                const int keep = std::clamp(context, 0, i - start);
                const int from = start + (start > 0 ? keep : 0);
                const int to = i - (i < count ? keep : 0);
                const bool fold = context >= 0 && (start > 0 || i < count) && to - from >= 3 && !revealed.contains(from);
                for (int n = start; n < i;) {
                    if (fold && n == from) {
                        rows.append({from, from, to - from});
                        n = to;
                    } else {
                        rows.append({n, n});
                        ++n;
                    }
                }
                continue;
            }
            changes.append(rowCount());
            while (i < count && lines.at(i).kind == Kind::Removed) ++i;
            const int middle = i;
            while (i < count && lines.at(i).kind == Kind::Added) ++i;
            if (split) {
                for (int n = 0; n < std::max(middle - start, i - middle); ++n)
                    rows.append({n < middle - start ? start + n : -1, n < i - middle ? middle + n : -1});
            } else {
                for (int n = start; n < i; ++n) rows.append({n, n});
            }
        }
    }
    void reset(Comparison next, bool sideBySide) {
        beginResetModel();
        diff = std::move(next);
        split = sideBySide;
        project();
        endResetModel();
    }
    DiffViewer* viewer;
    Comparison diff;
    QList<Row> rows;
    QList<int> changes;
    QSet<int> revealed;
    bool split = false, numbers = true;
    int context = 3;
};

// Keep the three/four-column model for navigation, selection and copy. A sign is
// its own fixed-width field, not part of the indentation or wrapped source text.
class DiffViewer::Delegate final : public QStyledItemDelegate {
public:
    explicit Delegate(Model* model) : QStyledItemDelegate(model), model_(model) {}

    static int signWidth(const QFont& font) { return qRound(2.4 * QFontMetricsF(font).horizontalAdvance(u'0')); }

    static int sourceLines(const QString& text, const QFont& font, int width, QPainter* painter = nullptr,
                           const QPoint& origin = {}, const QList<QTextLayout::FormatRange>& formats = {}) {
        if (text.isEmpty()) return 1;
        QTextLayout layout(text, font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        option.setTabStopDistance(4 * QFontMetricsF(font).horizontalAdvance(u' '));
        layout.setTextOption(option);
        layout.setFormats(formats);
        layout.beginLayout();
        int lines = 0;
        while (true) {
            auto line = layout.createLine();
            if (!line.isValid()) break;
            line.setLineWidth(std::max(1, width));
            line.setPosition(QPointF(0, 20 * lines + (20 - line.height()) / 2));
            if (++lines >= 16) break;
        }
        layout.endLayout();
        if (painter) layout.draw(painter, origin);
        return lines;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto& owner = *model_->viewer;
        const auto r = option.rect;
        const int col = index.column();
        const auto& row = model_->rows.at(index.row());
        const auto* line = model_->at(row, col);
        painter->save();
        painter->setClipRect(r, Qt::IntersectClip);
        const auto bg = index.data(Qt::BackgroundRole).value<QColor>();
        if (bg.isValid()) painter->fillRect(r, bg);
        if (option.state & QStyle::State_Selected) painter->fillRect(r, detail::ringAlpha(colour(owner, Role::Ring), .17));
        if (model_->split && col == (model_->numbers ? 2 : 3))
            painter->fillRect(r.x(), r.y(), 1, r.height(), colour(owner, Role::Border));
        painter->setFont(option.font);
        painter->setPen(colour(owner, Role::MutedForeground));
        const QRect first(r.x(), r.y() + 1, r.width(), 20);
        if (model_->numberColumn(col)) {
            painter->drawText(first, Qt::AlignRight | Qt::AlignVCenter, index.data().toString());
        } else if (row.hidden) {
            painter->drawText(first, Qt::AlignLeading | Qt::AlignVCenter, index.data().toString());
        } else if (line) {
            const auto text = index.data().toString();
            const int sign = signWidth(option.font);
            if (line->kind != Kind::Context) {
                painter->setPen(line->kind == Kind::Added ? success(owner) : failure(owner));
                painter->drawText(QRect(first.topLeft(), QSize(sign, 20)), Qt::AlignCenter, text.left(1));
            }
            painter->setPen(colour(owner, Role::Foreground));
            const auto code = text.mid(2);
            sourceLines(code, option.font, r.width() - sign - 4, painter, first.topLeft() + QPoint(sign, 0),
                        detail::SourceHighlighter::diffFormats(owner, code));
        }
        painter->restore();
    }
private:
    Model* model_;
};

DiffViewer::DiffViewer(QWidget* parent) : QWidget(parent), model_(new Model(this)), view_(new QTableView(this)) {
    setAccessibleName(tr("Diff viewer"));
    view_->setAccessibleName(tr("File differences"));
    view_->setAccessibleDescription(tr("F7 and Shift+F7 navigate changes. Enter opens a line or expands context."));
    view_->setFont(codeFont(*this));
    view_->setFrameShape(QFrame::NoFrame);
    view_->setShowGrid(false);
    view_->setWordWrap(true);
    view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    view_->setTabKeyNavigation(false);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    view_->setModel(model_);
    view_->setItemDelegate(new Delegate(model_));
    view_->verticalHeader()->hide();
    view_->verticalHeader()->setMinimumSectionSize(1);
    view_->verticalHeader()->setDefaultSectionSize(22);
    view_->horizontalHeader()->hide();
    view_->horizontalHeader()->setMinimumSectionSize(1);
    view_->viewport()->setAutoFillBackground(false);
    view_->viewport()->installEventFilter(this);
    view_->installEventFilter(this);
    connect(view_, &QTableView::clicked, this, &DiffViewer::activate);
    setFocusProxy(view_);
    new detail::FocusRing(*view_);
    detail::refreshScrollBars(*view_);
    column(this, 0)->addWidget(view_);
    configureColumns();
}

void DiffViewer::setDiff(const QString& original, const QString& modified) {
    model_->revealed.clear();
    model_->reset(compareLines(original, modified), model_->split);
    configureColumns();
    view_->scrollToTop();
    emit diffChanged(additions(), deletions());
}
const QList<DiffViewer::Line>& DiffViewer::lines() const { return model_->diff.lines; }
int DiffViewer::additions() const { return model_->diff.added; }
int DiffViewer::deletions() const { return model_->diff.removed; }
int DiffViewer::changeCount() const { return static_cast<int>(model_->changes.size()); }
DiffLayout::Mode DiffViewer::mode() const {
    return model_->split ? DiffLayout::Mode::SideBySide : DiffLayout::Mode::Unified;
}
void DiffViewer::setMode(DiffLayout::Mode mode) {
    if (mode == this->mode()) return;
    model_->reset(model_->diff, mode == DiffLayout::Mode::SideBySide);
    configureColumns();
    emit modeChanged(mode);
}
void DiffViewer::setLineNumbersVisible(bool visible) {
    model_->numbers = visible;
    configureColumns();
}
bool DiffViewer::lineNumbersVisible() const { return model_->numbers; }
void DiffViewer::setContextLines(int count) {
    count = std::max(-1, count);
    if (count == model_->context) return;
    model_->context = count;
    model_->revealed.clear();
    model_->reset(model_->diff, model_->split);
    configureColumns();
}
int DiffViewer::contextLines() const { return model_->context; }

void DiffViewer::configureColumns() {
    const QFontMetricsF fm(view_->font());
    const int gutter = qRound(std::max(3.4 * fm.horizontalAdvance(u'0'), fm.horizontalAdvance(QString::number(lines().size()))));
    for (int col = 0; col < model_->columnCount(); ++col) {
        const bool number = model_->numberColumn(col);
        view_->setColumnHidden(col, number && !model_->numbers);
        view_->horizontalHeader()->setSectionResizeMode(col, number ? QHeaderView::Fixed : QHeaderView::Stretch);
        if (number) view_->setColumnWidth(col, gutter);
    }
    layout()->setContentsMargins(0, model_->split && changeCount() ? 32 : 9, 0, 0);
    setMinimumHeight(changeCount() ? 0 : 26);
    view_->setVisible(changeCount() != 0);
    updateRows();
    update();
}

void DiffViewer::updateRows() {
    if (!changeCount()) return;
    const int limit = 320 - layout()->contentsMargins().top();
    const int rows = model_->rowCount();
    int height = 0;
    // Do not shape an entire large file on each resize. The table stays virtualised.
    if (rows <= 500) {
        const auto font = view_->font();
        const int inset = Delegate::signWidth(font) + 4;
        for (int i = 0; i < rows; ++i) {
            int count = 1;
            for (int col = model_->split ? 1 : 2; col < model_->columnCount(); col += 2) {
                if (!isVisible() || model_->rows.at(i).hidden) continue;
                const auto text = model_->index(i, col).data().toString().mid(2);
                count = std::max(count, Delegate::sourceLines(text, font, view_->columnWidth(col) - inset));
            }
            const int h = 2 + 20 * count;
            if (view_->rowHeight(i) != h) view_->setRowHeight(i, h);
            height += h;
        }
    } else {
        view_->verticalHeader()->resetDefaultSectionSize();
        view_->verticalHeader()->setDefaultSectionSize(22);
        height = limit;
    }
    view_->setFixedHeight(std::min(limit, height));
}

void DiffViewer::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(0, 0, width(), 1, colour(*this, Role::Border));
    painter.setFont(sizedFont(*this, 12));
    painter.setPen(colour(*this, Role::MutedForeground));
    if (!changeCount()) {
        painter.drawText(rect().adjusted(0, 9, 0, 0), Qt::AlignLeading | Qt::AlignVCenter, tr("No changes"));
    } else if (model_->split) {
        const int mid = view_->columnViewportPosition(model_->numbers ? 2 : 3);
        painter.fillRect(0, 9, width(), 23, colour(*this, Role::Muted));
        painter.fillRect(mid, 9, 1, 23, colour(*this, Role::Border));
        painter.drawText(QRect(6, 9, mid - 6, 23), Qt::AlignVCenter | Qt::AlignLeft, tr("Original"));
        painter.drawText(QRect(mid + 7, 9, width() - mid - 7, 23), Qt::AlignVCenter | Qt::AlignLeft, tr("Working copy"));
    }
}

void DiffViewer::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) configureColumns();
    if (themeEvent(event)) {
        detail::refreshScrollBars(*view_);
        view_->viewport()->update();
    }
}

void DiffViewer::activate(const QModelIndex& index) {
    if (!index.isValid()) return;
    const auto item = model_->rows.at(index.row());
    if (item.hidden) {
        const int r = index.row();
        model_->revealed.insert(item.left);
        model_->reset(model_->diff, model_->split);
        configureColumns();
        view_->setCurrentIndex(model_->index(r, model_->split ? 1 : 2));
        return;
    }
    const int oldLine = item.left < 0 ? 0 : lines().at(item.left).oldLine;
    const int newLine = item.right < 0 ? 0 : lines().at(item.right).newLine;
    emit lineActivated(oldLine, newLine);
}

void DiffViewer::navigate(bool forward) {
    const auto& targets = model_->changes;
    if (targets.isEmpty()) return;
    const int current = view_->currentIndex().row();
    int target;
    if (forward) {
        const auto it = std::upper_bound(targets.cbegin(), targets.cend(), current);
        target = it == targets.cend() ? targets.first() : *it;
    } else {
        const auto it = std::lower_bound(targets.cbegin(), targets.cend(), current);
        target = it == targets.cbegin() ? targets.last() : *(it - 1);
    }
    const int col = !model_->split ? 2 : (model_->rows.at(target).left < 0 ? 3 : 1);
    const auto index = model_->index(target, col);
    view_->setCurrentIndex(index);
    view_->scrollTo(index, QAbstractItemView::PositionAtCenter);
}
void DiffViewer::nextChange() { navigate(true); }
void DiffViewer::previousChange() { navigate(false); }

bool DiffViewer::eventFilter(QObject* watched, QEvent* event) {
    if (watched == view_->viewport() && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        updateRows();
        update();
    }
    if (watched == view_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_F7) {
            navigate(!key->modifiers().testFlag(Qt::ShiftModifier));
            return true;
        }
        if (enterKey(key->key()) || key->key() == Qt::Key_Space) {
            activate(view_->currentIndex());
            return true;
        }
        if (key->matches(QKeySequence::Copy)) {
            const int col = view_->currentIndex().column();
            auto indices = view_->selectionModel()->selectedRows(col);
            std::sort(indices.begin(), indices.end());
            QStringList text;
            for (const auto& index : std::as_const(indices)) {
                if (const auto* line = model_->at(model_->rows.at(index.row()), col)) text.append(line->text);
            }
            if (!text.isEmpty()) QApplication::clipboard()->setText(text.join(u'\n'));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

namespace {

struct Counts {
    int added, removed;
    [[nodiscard]] qint64 total() const { return qint64(added) + removed; }
    [[nodiscard]] QString plus() const { return QStringLiteral("+%1").arg(added); }
    [[nodiscard]] QString minus() const { return QStringLiteral("−%1").arg(removed); }
    [[nodiscard]] QString label() const { return plus() + u' ' + minus(); }
};

QFont countsFont(const QWidget& widget) {
    auto font = codeFont(widget);
    font.setWeight(QFont::DemiBold);
    return font;
}

QSize countsSize(const QWidget& widget, Counts counts, bool show, bool meter, bool squares = true) {
    const auto fm = QFontMetrics(countsFont(widget));
    int width = squares ? (meter ? 33 : 48) : 0;
    if (show) {
        if (squares) width += 6;
        if (!meter || counts.added) width += fm.horizontalAdvance(counts.plus());
        if (!meter || counts.removed) width += fm.horizontalAdvance(counts.minus());
        if (!meter || (counts.added && counts.removed)) width += 6;
    }
    return {width, std::max(20, fm.height())};
}

void paintCounts(QWidget& widget, Counts counts, bool show, bool meter, int blocks, bool squares = true) {
    QPainter p(&widget);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(countsFont(widget));
    if (!widget.isEnabled()) p.setOpacity(.5);
    const auto green = success(widget);
    const auto red = failure(widget);
    const int h = widget.height();
    const auto place = [&](int x, int y, int w, int height) {
        return QStyle::visualRect(widget.layoutDirection(), widget.rect(), QRect(x, y, w, height));
    };
    int x = 0;
    if (show) {
        const auto write = [&](const QString& text, const QColor& ink) {
            const int w = p.fontMetrics().horizontalAdvance(text);
            p.setPen(ink);
            p.drawText(place(x, 0, w, h), Qt::AlignCenter, text);
            x += w + 6;
        };
        if (!meter || counts.added) write(counts.plus(), green);
        if (!meter || counts.removed) write(counts.minus(), red);
    }
    if (!squares) return;
    const auto total = counts.total();
    if (!total) blocks = 0;
    int plus = total ? qRound(double(counts.added) / double(total) * blocks) : 0;
    if (meter && blocks > 1 && counts.added && counts.removed) plus = std::clamp(plus, 1, blocks - 1);
    const int side = meter ? 5 : 8;
    const auto empty = colour(widget, Role::Border);
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 5; ++i) {
        p.setBrush(i < plus ? green : i < blocks ? red : empty);
        const int height = meter ? 6 : 8;
        p.drawRoundedRect(place(x, (h - height) / 2, side, height), meter ? 1 : 2, meter ? 1 : 2);
        x += side + 2;
    }
}

} // namespace

DiffMeter::DiffMeter(QWidget* parent) : QAbstractButton(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
    new detail::FocusRing(*this);
    updateLabel();
}
void DiffMeter::setCounts(int additions, int deletions) {
    additions = std::max(0, additions);
    deletions = std::max(0, deletions);
    if (added_ == additions && removed_ == deletions) return;
    added_ = additions;
    removed_ = deletions;
    updateLabel();
    emit countsChanged(added_, removed_);
}
void DiffMeter::setShowCounts(bool show) {
    showCounts_ = show;
    updateGeometry();
    update();
}
void DiffMeter::setDetail(const QString& detail) {
    detail_ = detail;
    updateLabel();
}
void DiffMeter::updateLabel() {
    const auto label = Counts{added_, removed_}.label();
    setAccessibleName(label);
    setAccessibleDescription(detail_);
    setToolTip(tip(detail_.isEmpty() ? label : label + u'\n' + detail_));
    updateGeometry();
    update();
}
int DiffMeter::litBlocks() const {
    const auto total = Counts{added_, removed_}.total();
    if (!total) return 0;
    if (total <= 8) return 1;
    if (total <= 25) return 2;
    if (total <= 80) return 3;
    if (total <= 220) return 4;
    return 5;
}
QSize DiffMeter::sizeHint() const { return countsSize(*this, {added_, removed_}, showCounts_, true).expandedTo({24, 24}); }
void DiffMeter::paintEvent(QPaintEvent*) {
    paintCounts(*this, {added_, removed_}, showCounts_, true, litBlocks());
}
void DiffMeter::keyPressEvent(QKeyEvent* event) {
    if (enterKey(event->key())) {
        event->accept();
        if (!event->isAutoRepeat()) click();
    } else QAbstractButton::keyPressEvent(event);
}

DiffStat::DiffStat(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setAccessibleName(Counts{0, 0}.label());
    new detail::FocusRing(*this);
}
void DiffStat::setCounts(int additions, int deletions) {
    additions = std::max(0, additions);
    deletions = std::max(0, deletions);
    if (added_ == additions && removed_ == deletions) return;
    added_ = additions;
    removed_ = deletions;
    const auto label = Counts{added_, removed_}.label();
    setAccessibleName(label);
    setToolTip(label);
    updateGeometry();
    update();
    emit countsChanged(added_, removed_);
}
void DiffStat::setCompact(bool compact) {
    compact_ = compact;
    setFocusPolicy(compact && squares_ ? Qt::StrongFocus : Qt::NoFocus);
    updateGeometry();
    update();
}
void DiffStat::setSquaresVisible(bool visible) {
    squares_ = visible;
    setCompact(compact_);
}
bool DiffStat::showCounts() const { return !compact_ || !squares_ || underMouse() || hasFocus(); }
QSize DiffStat::sizeHint() const { return countsSize(*this, {added_, removed_}, showCounts(), false, squares_); }
void DiffStat::paintEvent(QPaintEvent*) {
    paintCounts(*this, {added_, removed_}, showCounts(), false, 5, squares_);
}
bool DiffStat::event(QEvent* event) {
    const auto result = QWidget::event(event);
    if (compact_ && (event->type() == QEvent::Enter || event->type() == QEvent::Leave ||
                     event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        updateGeometry();
        update();
    }
    return result;
}

namespace {
constexpr int rowKey = Qt::UserRole + 20;

QStandardItem* itemRow(const QString& title, const QString& description = {}, const QString& trailing = {}) {
    auto* item = new QStandardItem(title);
    item->setEditable(false);
    if (!description.isEmpty()) item->setData(description, int(RowRole::Description));
    if (!trailing.isEmpty()) item->setData(trailing, int(RowRole::TrailingText));
    item->setData(QStringList{title, description, trailing}.join(u' ').trimmed(), Qt::AccessibleTextRole);
    return item;
}

QString age(const QDateTime& time) {
    if (!time.isValid()) return {};
    const auto seconds = std::max<qint64>(0, time.secsTo(QDateTime::currentDateTimeUtc()));
    if (seconds < 60) return QObject::tr("now");
    if (seconds < 3600) return QObject::tr("%1m").arg(seconds / 60);
    if (seconds < 86400) return QObject::tr("%1h").arg(seconds / 3600);
    return QObject::tr("%1d").arg(seconds / 86400);
}

class CommitDelegate final : public QStyledItemDelegate {
public:
    explicit CommitDelegate(TreeView* tree) : QStyledItemDelegate(tree), tree_(tree) {}
    static int rowHeight(const QModelIndex& index) {
        return index.parent().isValid() ? 48 : (index.row() == 0 ? 24 : 34);
    }
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        return {0, rowHeight(index)};
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const bool group = !index.parent().isValid();
        auto box = option.rect;
        if (group && index.row() > 0) box.adjust(0, 10, 0, 0);
        const auto muted = colour(*tree_, Role::MutedForeground);
        const auto fg = colour(*tree_, Role::Foreground);
        const auto hint = rowData(index, RowRole::TrailingText).toString();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if ((option.state & QStyle::State_MouseOver) || (!group && (option.state & QStyle::State_Selected))) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(colour(*tree_, Role::Accent));
            painter->drawRoundedRect(box, 5, 5);
        }
        if (!group) box.adjust(8, 0, -8, 0);
        painter->setPen(fg);
        const auto& icon = group ? (tree_->isExpanded(index) ? down_ : right_) : dot_;
        icon.paint(painter, QRect(box.x(), box.y() + (box.height() - 14) / 2, 14, 14));
        box.adjust(22, 0, 0, 0);
        painter->setFont(sizedFont(*tree_, 12, QFont::Medium));
        const int width = painter->fontMetrics().horizontalAdvance(hint) + (group ? 16 : 0);
        const QRect end(box.right() - width + 1, box.y() + (box.height() - 22) / 2, width, 22);
        if (group) {
            painter->setBrush(colour(*tree_, Role::Secondary));
            painter->setPen(Qt::NoPen);
            painter->drawRoundedRect(end, 11, 11);
        }
        painter->setPen(group ? colour(*tree_, Role::SecondaryForeground) : muted);
        painter->drawText(end, Qt::AlignCenter, hint);
        box.adjust(0, 0, -width - 6, 0);
        const auto draw = [&](const QRect& area, const QString& text, int pixels, const QColor& color) {
            painter->setPen(color);
            painter->setFont(sizedFont(*tree_, pixels, QFont::Medium));
            painter->drawText(area, Qt::AlignLeading | Qt::AlignVCenter,
                              painter->fontMetrics().elidedText(text, Qt::ElideRight, area.width()));
        };
        if (group) draw(box, index.data().toString(), 12, muted);
        else {
            draw(box.adjusted(0, 5, 0, -24), index.data().toString(), 13, fg);
            draw(box.adjusted(0, 26, 0, -5), rowData(index, RowRole::Description).toString(), 12, muted);
        }
        painter->restore();
    }
private:
    TreeView* tree_;
    const QIcon down_ = werkIcon("chevron-down"), right_ = werkIcon("chevron-right"), dot_ = werkIcon("circle-dot");
};
} // namespace

CommitTimeline::CommitTimeline(QWidget* parent)
    : QWidget(parent), search_(new Input(this)), tree_(new TreeView(this)),
      model_(new QStandardItemModel(this)), empty_(plainLabel(this)) {
    setAccessibleName(tr("Commit timeline"));
    auto* layout = column(this);
    auto* tools = row(*layout);
    auto* title = plainLabel(this, tr("Commits"));
    title->setFont(sizedFont(*this, 14, QFont::DemiBold));
    tools->addWidget(title, 1);
    auto* refresh = action(this, tr("Refresh"), Variant::Ghost, ButtonSize::Xs, "retry");
    refresh->setAccessibleName(tr("Refresh commits"));
    tools->addWidget(refresh);
    search_->setAccessibleName(tr("Search commits"));
    search_->setPlaceholderText(tr("Subject, hash or author…"));
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);
    tree_->setAccessibleName(tr("Commit history"));
    tree_->setModel(model_);
    tree_->setCompact(true);
    tree_->setUniformRowHeights(false);
    tree_->setIndentation(0);
    tree_->setItemDelegate(new CommitDelegate(tree_));
    tree_->setEditTriggers(QTreeView::NoEditTriggers);
    layout->addWidget(tree_);
    empty_->setForegroundRole(QPalette::PlaceholderText);
    empty_->setFont(sizedFont(*this, 12));
    layout->addWidget(empty_);
    connect(refresh, &Button::clicked, this, &CommitTimeline::refreshRequested);
    connect(search_, &Input::textChanged, this, [this](const QString& query) {
        rebuild();
        emit filterChanged(query);
    });
    connect(search_, &Input::returnPressed, this, [this] {
        if (!matches_) return;
        const auto root = model_->index(0, 0);
        tree_->setExpanded(root, true);
        tree_->setCurrentIndex(model_->index(0, 0, root));
        tree_->setFocus(Qt::ShortcutFocusReason);
    });
    connect(tree_, &TreeView::clicked, this, [this](const QModelIndex& index) {
        if (!index.parent().isValid()) tree_->setExpanded(index, !tree_->isExpanded(index));
        else if (!tree_->style()->styleHint(QStyle::SH_ItemView_ActivateItemOnSingleClick, nullptr, tree_))
            emit commitActivated(index.data(rowKey).toString());
    });
    connect(tree_, &TreeView::activated, this, [this](const QModelIndex& index) {
        if (index.parent().isValid()) emit commitActivated(index.data(rowKey).toString());
    });
    const auto remember = [this](const QModelIndex& index, bool open) {
        if (filter().isEmpty()) (index.data(rowKey).toBool() ? localOpen_ : baseOpen_) = open;
        updateHeight();
    };
    connect(tree_, &TreeView::expanded, this, [remember](const QModelIndex& index) { remember(index, true); });
    connect(tree_, &TreeView::collapsed, this, [remember](const QModelIndex& index) { remember(index, false); });
    rebuild();
}

void CommitTimeline::setCommits(const QList<Commit>& commits, const QString& base, int ahead) {
    commits_ = commits;
    base_ = base;
    split_ = std::clamp(ahead, 0, static_cast<int>(commits_.size()));
    if (!base.isEmpty()) {
        for (int i = 0; i < commits_.size(); ++i) {
            if (commits_.at(i).refs.contains(base)) {
                split_ = i;
                break;
            }
        }
    }
    rebuild();
}
void CommitTimeline::setFilter(const QString& query) { search_->setText(query); }
QString CommitTimeline::filter() const { return search_->text(); }

void CommitTimeline::rebuild() {
    const auto previous = tree_->currentIndex().data(rowKey).toString();
    const auto query = filter().trimmed();
    const QSignalBlocker blocker(tree_);
    model_->clear();
    matches_ = 0;
    // Split the complete log *before* filtering: a query can hide the base commit.
    for (const bool local : {true, false}) {
        const int from = local ? 0 : split_;
        const int to = local ? split_ : static_cast<int>(commits_.size());
        QStandardItem* group = nullptr;
        QStandardItem* selected = nullptr;
        for (int i = from; i < to; ++i) {
            const auto& commit = commits_.at(i);
            if (!query.isEmpty() && !commit.subject.contains(query, Qt::CaseInsensitive) &&
                !commit.hash.contains(query, Qt::CaseInsensitive) && !commit.author.contains(query, Qt::CaseInsensitive)) continue;
            if (!group) {
                const auto title = local ? tr("Not pushed") : base_.isEmpty() ? tr("Commits") : tr("Already on %1").arg(base_);
                group = itemRow(title);
                group->setData(true, int(RowRole::Heading));
                group->setData(local, rowKey);
            }
            auto detail = commit.hash.left(7) + QStringLiteral(" · ") + commit.author;
            if (!i) detail.prepend(QStringLiteral("HEAD · "));
            auto* item = itemRow(commit.subject, detail, age(commit.time));
            item->setToolTip(tip(commit.subject + u'\n' + detail + u'\n' + commit.time.toString(Qt::ISODate)));
            item->setData(commit.hash, rowKey);
            group->appendRow(item);
            if (!previous.isEmpty() && previous == commit.hash) selected = item;
            ++matches_;
        }
        if (!group) continue;
        group->setData(QString::number(group->rowCount()), int(RowRole::TrailingText));
        model_->appendRow(group);
        const bool expanded = !query.isEmpty() || (local ? localOpen_ : baseOpen_);
        tree_->setExpanded(group->index(), expanded);
        if (expanded && selected) tree_->setCurrentIndex(selected->index());
    }
    updateHeight();
    tree_->setVisible(matches_ != 0);
    empty_->setVisible(!matches_);
    empty_->setText(query.isEmpty() ? tr("No commits yet") : tr("No matching commits"));
}

void CommitTimeline::updateHeight() {
    int height = 0;
    for (int i = 0; i < model_->rowCount(); ++i) {
        const auto index = model_->index(i, 0);
        height += CommitDelegate::rowHeight(index);
        if (tree_->isExpanded(index)) height += std::min(8, model_->rowCount(index)) * 48;
    }
    tree_->setFixedHeight(std::min(height, 320));
}

ChangesBar::ChangesBar(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Changes"));
    auto* layout = column(this);
    auto* summary = toolbar(*layout);
    leading_ = new QWidget(this);
    column(leading_);
    leading_->hide();
    summary->addWidget(leading_);
    review_ = foldButton(this);
    review_->setIcon(werkIcon("chevron-right"));
    summary->addWidget(review_);
    meter_ = new DiffMeter(this);
    meter_->setShowCounts(true);
    meter_->setDetail(tr("Review uncommitted changes"));
    summary->addWidget(meter_);
    summary->addStretch();
    commit_ = action(this, tr("Commit"), Variant::Outline, ButtonSize::Sm);
    push_ = action(this, {}, Variant::Outline, ButtonSize::Sm);
    summary->addWidget(commit_);
    summary->addWidget(push_);
    auto* form = toolbar(*layout);
    message_ = new Input(this);
    message_->setAccessibleName(tr("Commit message"));
    message_->setPlaceholderText(tr("Commit message"));
    message_->installEventFilter(this);
    form->addWidget(message_, 1);
    queued_ = new PathLabel(this);
    form->addWidget(queued_, 1);
    cancel_ = action(this, tr("Cancel"));
    cancel_->setAccessibleName(tr("Cancel commit"));
    agent_ = action(this, tr("Ask agent"), Variant::Outline, ButtonSize::Xs, "sparkles");
    agent_->setAccessibleName(tr("Ask agent to commit"));
    submit_ = action(this, {}, Variant::Default, ButtonSize::Sm);
    form->addWidget(cancel_);
    form->addWidget(agent_);
    form->addWidget(submit_);
    connect(review_, &Button::clicked, this, [this](bool checked) {
        if (review_->isCheckable()) review_->setChecked(!checked); // whoever shows the review says when it is open
        emit reviewRequested();
    });
    connect(meter_, &DiffMeter::clicked, this, &ChangesBar::reviewRequested);
    connect(commit_, &Button::clicked, this, &ChangesBar::startCommit);
    connect(push_, &Button::clicked, this, &ChangesBar::pushRequested);
    connect(cancel_, &Button::clicked, this, &ChangesBar::cancelCommit);
    connect(agent_, &Button::clicked, this, [this] { requestCommit(true); });
    connect(submit_, &Button::clicked, this, &ChangesBar::submitCommit);
    connect(message_, &Input::returnPressed, this, &ChangesBar::submitCommit);
    connect(message_, &Input::textChanged, this, &ChangesBar::refresh);
    refresh();
}
void ChangesBar::setLeadingWidget(QWidget* widget) {
    if (auto* item = leading_->layout()->takeAt(0)) {
        item->widget()->hide();
        delete item;
    }
    if (widget) {
        leading_->layout()->addWidget(widget);
        widget->show();
    }
    leading_->setVisible(widget != nullptr);
}
void ChangesBar::setReviewExpanded(bool expanded) {
    review_->setCheckable(true);
    detail::setAccess(*review_, detail::Access::Disclosure);
    review_->setChecked(expanded);
    review_->setIcon(werkIcon(expanded ? "chevron-down" : "chevron-right"));
}
void ChangesBar::setChanges(int files, int additions, int deletions) {
    files_ = std::max(0, files);
    meter_->setCounts(files_ ? additions : 0, files_ ? deletions : 0);
    if (!files_) cancelCommit();
    else refresh();
}
void ChangesBar::setUnpushed(int commits) {
    unpushed_ = std::max(0, commits);
    refresh();
}
void ChangesBar::setBusy(bool busy) {
    busy_ = busy;
    flushQueue();
}
void ChangesBar::setRunning(bool running) {
    running_ = running;
    flushQueue();
}
bool ChangesBar::hasQueuedCommit() const { return queuedAgent_ || !queuedMessage_.isEmpty(); }
void ChangesBar::startCommit() {
    if (busy_ || !files_ || hasQueuedCommit()) return;
    editing_ = true;
    refresh();
    message_->setFocus(Qt::ShortcutFocusReason);
}
void ChangesBar::submitCommit() { requestCommit(false); }
void ChangesBar::cancelCommit() {
    const bool wasQueued = hasQueuedCommit();
    const bool restoreFocus = message_->hasFocus() || cancel_->hasFocus();
    editing_ = queuedAgent_ = false;
    queuedMessage_.clear();
    message_->clear();
    refresh();
    if (restoreFocus && files_) commit_->setFocus(Qt::ShortcutFocusReason);
    if (wasQueued) emit queuedChanged(false);
}
void ChangesBar::requestCommit(bool agent) {
    const auto text = message_->text().trimmed();
    if (!editing_ || !files_ || busy_ || (!agent && text.isEmpty())) return;
    editing_ = false;
    if (running_) {
        queuedAgent_ = agent;
        if (!agent) queuedMessage_ = text;
    }
    message_->clear();
    refresh();
    if (running_) emit queuedChanged(true);
    else if (agent) emit agentCommitRequested();
    else emit commitRequested(text);
}
void ChangesBar::flushQueue() {
    if (busy_ || running_ || !hasQueuedCommit()) {
        refresh();
        return;
    }
    const auto message = queuedMessage_;
    const bool agent = queuedAgent_;
    QPointer<ChangesBar> self(this);
    cancelCommit();
    if (!self || !files_) return;
    if (agent) emit agentCommitRequested();
    else emit commitRequested(message);
}
void ChangesBar::refresh() {
    const bool queued = hasQueuedCommit();
    review_->setText(!files_ ? tr("No changes") : files_ == 1 ? tr("1 file changed") : tr("%1 files changed").arg(files_));
    review_->setEnabled(files_ > 0);
    leading_->setEnabled(!editing_ && !queued && !busy_);
    review_->setAccessibleName(files_ ? tr("Review changes: %1").arg(review_->text()) : review_->text());
    meter_->setVisible(files_ && (meter_->additions() || meter_->deletions()));
    commit_->setVisible(files_ && !editing_ && !queued);
    commit_->setEnabled(!busy_);
    push_->setText(tr("Push %1").arg(unpushed_));
    push_->setVisible(unpushed_ > 0);
    push_->setEnabled(!busy_);
    message_->setVisible(editing_);
    message_->setEnabled(!busy_);
    queued_->setVisible(queued);
    queued_->setText(queuedAgent_ ? tr("Agent commit · queued") : tr("Queued: %1").arg(queuedMessage_));
    queued_->setToolTip(tip(queued_->text()));
    cancel_->setVisible(editing_ || queued);
    agent_->setVisible(editing_);
    agent_->setEnabled(!busy_);
    submit_->setVisible(editing_);
    submit_->setEnabled(!busy_ && !message_->text().trimmed().isEmpty());
    submit_->setText(running_ ? tr("Queue commit") : tr("Commit"));
}
bool ChangesBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == message_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        cancelCommit();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

ChangeCard::ChangeCard(QWidget* parent) : Card(parent) {
    setAccessibleName(tr("File change"));
    auto* header = toolbar(content());
    fold_ = foldButton(this);
    fold_->setCheckable(true);
    fold_->setFont(codeFont(*this));
    header->addWidget(fold_);
    stat_ = new DiffStat(this);
    header->addWidget(stat_);
    header->addStretch();
    open_ = shadcn::action(this, tr("Open"), Variant::Ghost, ButtonSize::Xs, "pencil");
    header->addWidget(open_);
    viewed_ = new Checkbox(tr("Viewed"), this);
    viewed_->setFont(sizedFont(*this, 12));
    header->addWidget(viewed_);
    auto* nav = row(content());
    prev_ = iconButton(this, tr("Previous edit"), "chevron-left");
    next_ = iconButton(this, tr("Next edit"), "chevron-right");
    position_ = plainLabel(this);
    nav->addWidget(prev_);
    nav->addWidget(position_);
    nav->addWidget(next_);
    nav->addStretch();
    viewer_ = new DiffViewer(this);
    content().addWidget(viewer_);
    setupBox(*this);
    connect(open_, &Button::clicked, this, [this] { emit openRequested(path_); });
    connect(viewed_, &Checkbox::toggled, this, &ChangeCard::viewedChanged);
    connect(prev_, &Button::clicked, this, [this] { setCurrentEdit(index_ - 1); });
    connect(next_, &Button::clicked, this, [this] { setCurrentEdit(index_ + 1); });
    connect(fold_, &Button::toggled, this, [this](bool expanded) {
        disclosure(*fold_, expanded, tr("file"));
        viewer_->setVisible(expanded);
        const bool multi = expanded && editCount() > 1;
        position_->setVisible(multi);
        prev_->setVisible(multi);
        next_->setVisible(multi);
        emit expandedChanged(expanded);
    });
    setExpanded(true);
    open_->hide();
}
void ChangeCard::setChange(const QString& path, const QString& original, const QString& modified) {
    load(path, {{original, modified}}, false);
}
void ChangeCard::setEdits(const QString& path, const QList<Edit>& edits) { load(path, edits, true); }
void ChangeCard::load(const QString& path, const QList<Edit>& edits, bool snippets) {
    const bool newFile = path_ != path;
    path_ = path;
    edits_ = edits;
    fold_->setText(QString(path).replace(u'&', QStringLiteral("&&")));
    fold_->setToolTip(tip(path));
    open_->setAccessibleName(tr("Open %1").arg(path));
    open_->setVisible(!path.isEmpty() && (snippets || !edits.first().modified.isEmpty()));
    if (newFile) setViewed(false);
    viewer_->setLineNumbersVisible(!snippets);
    index_ = -1;
    if (!edits.isEmpty()) setCurrentEdit(0);
    else viewer_->setDiff({}, {});
    qint64 added = viewer_->additions(), removed = viewer_->deletions();
    for (int i = 1; i < editCount(); ++i) {
        const auto comparison = compareLines(edits.at(i).original, edits.at(i).modified);
        added += comparison.added;
        removed += comparison.removed;
    }
    constexpr auto limit = qint64(std::numeric_limits<int>::max());
    stat_->setCounts(static_cast<int>(std::min(added, limit)), static_cast<int>(std::min(removed, limit)));
    const bool multi = editCount() > 1 && isExpanded();
    prev_->setVisible(multi);
    next_->setVisible(multi);
    position_->setVisible(multi);
}
int ChangeCard::editCount() const { return static_cast<int>(edits_.size()); }
void ChangeCard::setCurrentEdit(int index) {
    if (index < 0 || index >= editCount() || index_ == index) return;
    index_ = index;
    const auto& edit = edits_.at(index);
    viewer_->setDiff(edit.original, edit.modified);
    prev_->setEnabled(index > 0);
    next_->setEnabled(index + 1 < editCount());
    position_->setText(tr("Edit %1 of %2").arg(index + 1).arg(editCount()));
    emit currentEditChanged(index);
}
void ChangeCard::setExpanded(bool expanded) { fold_->setChecked(expanded); }
bool ChangeCard::isExpanded() const { return fold_->isChecked(); }
void ChangeCard::setViewed(bool viewed) { viewed_->setChecked(viewed); }
bool ChangeCard::isViewed() const { return viewed_->isChecked(); }

ConflictResolver::ConflictResolver(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Resolve conflicts"));
    auto* layout = column(this);
    auto* header = toolbar(*layout);
    header->addWidget(symbol(this, "file"));
    file_ = new PathLabel(this);
    file_->setFont(codeFont(*this));
    file_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    header->addWidget(file_);
    header->addStretch();
    auto* badge = new Badge({}, this);
    badge->setVariant(Variant::Secondary);
    status_ = badge;
    header->addWidget(status_);
    prev_ = iconButton(this, tr("Previous conflict"), "chevron-left");
    next_ = iconButton(this, tr("Next conflict"), "chevron-right");
    header->addWidget(prev_);
    header->addWidget(next_);
    editor_ = new CodeEditor(this);
    editor_->setAccessibleName(tr("Edit conflict markers and result"));
    layout->addWidget(editor_, 1);
    auto* choices = toolbar(*layout);
    ours_ = action(this, tr("Keep mine"), Variant::Outline, ButtonSize::Sm);
    theirs_ = action(this, tr("Keep incoming"), Variant::Outline, ButtonSize::Sm);
    both_ = action(this, tr("Keep both"), Variant::Outline, ButtonSize::Sm);
    all_ = new Checkbox(tr("Apply to all"), this);
    all_->setFont(sizedFont(*this, 12));
    choices->addWidget(ours_);
    choices->addWidget(theirs_);
    choices->addWidget(both_);
    choices->addWidget(all_);
    choices->addStretch();
    auto* footer = toolbar(*layout);
    undo_ = action(this, tr("Undo"), Variant::Outline);
    reset_ = action(this, tr("Reset"), Variant::Ghost, ButtonSize::Xs, "retry");
    resolve_ = action(this, tr("Mark resolved"), Variant::Default, ButtonSize::Sm, "check");
    footer->addWidget(undo_);
    footer->addWidget(reset_);
    footer->addStretch();
    footer->addWidget(resolve_);
    connect(prev_, &Button::clicked, this, [this] { setCurrentConflict(current_ - 1); });
    connect(next_, &Button::clicked, this, [this] { setCurrentConflict(current_ + 1); });
    const auto bind = [this](Button* button, Choice choice) {
        connect(button, &Button::clicked, this, [this, choice] { apply(choice, all_->isChecked()); });
    };
    bind(ours_, Choice::Ours);
    bind(theirs_, Choice::Theirs);
    bind(both_, Choice::Both);
    connect(undo_, &Button::clicked, editor_, &CodeEditor::undo);
    connect(editor_, &CodeEditor::undoAvailable, this, [this](bool available) {
        undo_->setEnabled(!locked_ && available);
    });
    connect(reset_, &Button::clicked, this, &ConflictResolver::reset);
    connect(resolve_, &Button::clicked, this, &ConflictResolver::markResolved);
    connect(editor_, &CodeEditor::textChanged, this, &ConflictResolver::scan);
    connect(editor_, &CodeEditor::currentLineChanged, this, [this](int line) {
        const auto it = std::lower_bound(blocks_.cbegin(), blocks_.cend(), line - 1,
                                         [](Block b, int n) { return b.last < n; });
        if (it != blocks_.cend() && line - 1 >= it->first) {
            current_ = static_cast<int>(it - blocks_.cbegin());
            refresh();
        }
    });
    refresh();
}

void ConflictResolver::setConflict(const QString& path, const QString& text, Operation operation) {
    path_ = path;
    file_->setText(path);
    file_->setToolTip(tip(path));
    crlf_ = text.contains(u"\r\n");
    original_ = text;
    original_.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    editor_->setFilePath(path);
    const bool rebase = operation == Operation::Rebase;
    const bool stash = operation == Operation::Stash;
    ours_->setText(stash ? tr("Keep committed") : rebase ? tr("Keep incoming") : tr("Keep mine"));
    theirs_->setText(stash ? tr("Keep my work") : rebase ? tr("Keep mine") : tr("Keep incoming"));
    ours_->setToolTip(tr("Keep the first side, above the separator"));
    theirs_->setToolTip(tr("Keep the second side, below the separator"));
    all_->setChecked(false);
    current_ = 0;
    editor_->setPlainText(original_);
    setCurrentConflict(0);
}

QString ConflictResolver::result() const {
    auto text = editor_->document()->toRawText();
    text.replace(QChar::ParagraphSeparator, u'\n');
    if (crlf_) text.replace(u'\n', QStringLiteral("\r\n"));
    return text;
}
int ConflictResolver::conflictCount() const { return static_cast<int>(blocks_.size()); }
bool ConflictResolver::canResolve() const {
    return !locked_ && !path_.isEmpty() && !malformed_ && blocks_.isEmpty();
}
void ConflictResolver::setLocked(bool locked) {
    locked_ = locked;
    editor_->setReadOnly(locked);
    refresh();
}
void ConflictResolver::setCurrentConflict(int index) {
    if (index < 0 || index >= conflictCount()) return;
    current_ = index;
    editor_->goToLine(blocks_.at(index).first + 1);
    refresh();
}

// Scan text blocks once. Store line numbers, never stale cursors into a previous
// document. diff3's optional base is a boundary, not part of either choice.
void ConflictResolver::scan() {
    const int previous = conflictCount();
    blocks_.clear();
    malformed_ = false;
    Block open{-1, -1, -1, -1};
    for (auto block = editor_->document()->begin(); block.isValid(); block = block.next()) {
        if (block.length() < 8) continue;
        const auto text = block.text();
        if (text.size() > 7 && !text.at(7).isSpace()) continue;
        const auto mark = QStringView(text).first(7);
        const int n = block.blockNumber();
        if (mark == u"<<<<<<<") {
            if (open.first >= 0) malformed_ = true;
            open = {n, -1, -1, -1};
        } else if (mark == u"|||||||") {
            if (open.first < 0 || open.oursEnd >= 0) malformed_ = true;
            else open.oursEnd = n;
        } else if (mark == u"=======") {
            if (open.first < 0 || open.divider >= 0) malformed_ = true;
            else {
                if (open.oursEnd < 0) open.oursEnd = n;
                open.divider = n;
            }
        } else if (mark == u">>>>>>>") {
            if (open.divider < 0) malformed_ = true;
            else {
                open.last = n;
                blocks_.append(open);
            }
            open = {-1, -1, -1, -1};
        }
    }
    if (open.first >= 0) malformed_ = true;
    current_ = blocks_.isEmpty() ? -1 : std::clamp(current_, 0, conflictCount() - 1);
    refresh();
    if (previous != conflictCount()) emit conflictCountChanged(conflictCount());
    emit resultChanged();
}

void ConflictResolver::refresh() {
    const int count = conflictCount();
    const bool available = !locked_ && count && !malformed_;
    status_->setText(malformed_ ? tr("Incomplete markers · edit to repair")
                              : count ? tr("Conflict %1 of %2").arg(current_ + 1).arg(count) : tr("No conflicts left"));
    prev_->setEnabled(current_ > 0);
    next_->setEnabled(current_ + 1 < count);
    for (auto* button : {ours_, theirs_, both_}) button->setEnabled(available);
    all_->setEnabled(available && count > 1);
    if (!all_->isEnabled()) all_->setChecked(false);
    resolve_->setEnabled(canResolve());
    undo_->setEnabled(!locked_ && editor_->document()->isUndoAvailable());
    reset_->setEnabled(!locked_ && editor_->document()->isModified());
    if (current_ < 0) editor_->highlightLines(0, 0);
    else {
        const auto& block = blocks_.at(current_);
        editor_->highlightLines(block.first + 1, block.last + 1);
    }
}
bool ConflictResolver::choose(Choice choice) { return apply(choice, false); }
bool ConflictResolver::chooseAll(Choice choice) { return apply(choice, true); }
bool ConflictResolver::apply(Choice choice, bool all) {
    if (locked_ || current_ < 0 || malformed_) return false;
    auto* doc = editor_->document();
    const auto text = doc->toRawText();
    const auto offset = [doc](int line) {
        const auto block = doc->findBlockByNumber(line);
        return block.isValid() ? block.position() : doc->characterCount() - 1;
    };
    // Reverse order preserves the locations of preceding markers. One undo
    // restores the entire batch, including labels and any common ancestor.
    const int first = all ? 0 : current_;
    const int last = all ? conflictCount() - 1 : current_;
    QTextCursor edit(doc);
    edit.beginEditBlock();
    for (int i = last; i >= first; --i) {
        const auto& block = blocks_.at(i);
        const int ours = offset(block.first + 1), theirs = offset(block.divider + 1);
        QString kept;
        if (choice != Choice::Theirs) kept += text.mid(ours, offset(block.oursEnd) - ours);
        if (choice != Choice::Ours) kept += text.mid(theirs, offset(block.last) - theirs);
        edit.setPosition(offset(block.first));
        edit.setPosition(offset(block.last + 1), QTextCursor::KeepAnchor);
        if (kept.isEmpty()) edit.removeSelectedText();
        else edit.insertText(kept);
    }
    edit.endEditBlock();
    setCurrentConflict(current_);
    return true;
}
void ConflictResolver::reset() {
    if (locked_) return;
    all_->setChecked(false);
    editor_->setPlainText(original_);
    setCurrentConflict(0);
}
void ConflictResolver::markResolved() {
    if (canResolve()) emit resolveRequested(path_, result());
}

namespace {
QString checkStatus(ChecksList::Status status) {
    using Status = ChecksList::Status;
    switch (status) {
    case Status::Passed: return QObject::tr("Passed");
    case Status::Failed: return QObject::tr("Failed");
    case Status::Pending: return QObject::tr("Pending");
    case Status::Skipped: return QObject::tr("Skipped");
    case Status::Cancelled: return QObject::tr("Cancelled");
    }
    return {};
}
} // namespace

ChecksList::ChecksList(QWidget* parent)
    : QWidget(parent), heading_(action(this, {})), rows_(nullptr) {
    setAccessibleName(tr("Checks"));
    auto* layout = column(this, 10);
    auto* line = row(*layout);
    heading_->setText(tr("Checks"));
    line->addWidget(heading_);
    line->addStretch();
    summary_ = mutedLabel(this);
    line->addWidget(summary_);
    heading_->setCheckable(true);
    heading_->setChecked(true);
    connect(heading_, &Button::toggled, this, [this](bool expanded) {
        rows_->setVisible(expanded && !checks_.isEmpty());
        disclosure(*heading_, expanded, summary());
        emit collapsedChanged(!expanded);
    });
    rebuild();
}
void ChecksList::setChecks(const QList<Check>& checks) {
    checks_ = checks;
    rebuild();
    emit checksChanged();
}
void ChecksList::setFixEnabled(bool enabled) {
    if (fixEnabled_ == enabled) return;
    fixEnabled_ = enabled;
    rebuild();
}
void ChecksList::setCollapsed(bool collapsed) { heading_->setChecked(!collapsed); }
bool ChecksList::isCollapsed() const { return !heading_->isChecked(); }
QString ChecksList::summary() const {
    if (checks_.isEmpty()) return tr("No checks reported");
    int failing = 0, pending = 0, passing = 0;
    for (const auto& check : checks_) {
        if (check.status == Status::Failed) ++failing;
        if (check.status == Status::Pending) ++pending;
        if (check.status == Status::Passed) ++passing;
    }
    QStringList parts;
    if (failing) parts.append(tr("%1 failing").arg(failing));
    if (pending) parts.append(tr("%1 pending").arg(pending));
    if (passing) parts.append(tr("%1 passing").arg(passing));
    return parts.isEmpty() ? tr("%1 skipped or cancelled").arg(checks_.size()) : parts.join(QStringLiteral(" · "));
}
bool ChecksList::hasFailures() const {
    return std::any_of(checks_.cbegin(), checks_.cend(), [](const Check& c) { return c.status == Status::Failed; });
}
void ChecksList::rebuild() {
    summary_->setText(summary());
    heading_->setEnabled(!checks_.isEmpty());
    heading_->setAccessibleName(tr("Checks, %1").arg(summary()));
    disclosure(*heading_, !isCollapsed(), summary());
    if (rows_) {
        layout()->removeWidget(rows_);
        rows_->hide();
        rows_->setEnabled(false);
        rows_->deleteLater();
    }
    rows_ = new QWidget(this);
    auto* list = column(rows_, 10);
    for (int i = 0; i < checks_.size(); ++i) {
        const auto& check = checks_.at(i);
        auto* line = row(*list);
        const bool failed = check.status == Status::Failed, passed = check.status == Status::Passed;
        line->addWidget(symbol(rows_, failed ? "circle-x" : passed ? "circle-check" : "circle"));
        const auto name = check.workflow.isEmpty() ? check.name : check.workflow + QStringLiteral(" / ") + check.name;
        auto* title = new PathLabel(rows_);
        title->setText(name);
        title->setToolTip(tip(name));
        line->addWidget(title, 1);
        auto status = checkStatus(check.status);
        if (check.seconds >= 0 && check.status != Status::Pending) {
            const auto time = check.seconds < 60 ? tr("%1s").arg(check.seconds) : tr("%1m").arg(qRound(check.seconds / 60.0));
            status += QStringLiteral(" · ") + time;
        }
        auto* detail = mutedLabel(rows_, status);
        detail->setMinimumHeight(24);
        line->addWidget(detail);
        if (failed && fixEnabled_) {
            auto* fix = action(rows_, tr("Fix"), Variant::Outline, ButtonSize::Xs, "wrench");
            fix->setAccessibleName(tr("Ask agent to fix %1").arg(name));
            line->addWidget(fix);
            connect(fix, &Button::clicked, this, [this, i] { emit fixRequested(i); });
        }
        if (!check.link.isEmpty() && check.link.isValid()) {
            auto* open = action(rows_, tr("Open"), Variant::Outline, ButtonSize::Xs, "eye");
            open->setAccessibleName(tr("Open check %1").arg(name));
            line->addWidget(open);
            connect(open, &Button::clicked, this, [this, i, link = check.link] { emit openRequested(i, link); });
        }
    }
    layout()->addWidget(rows_);
    rows_->setVisible(!isCollapsed() && !checks_.isEmpty());
}

PullRequestCard::PullRequestCard(QWidget* parent) : Card(parent) {
    setAccessibleName(tr("Pull request"));
    setupBox(*this);
    auto* header = toolbar(content());
    fold_ = foldButton(this);
    fold_->setCheckable(true);
    disclosure(*fold_, false, tr("pull request"));
    header->addWidget(fold_);
    state_ = new Badge({}, this);
    header->addWidget(state_);
    header->addStretch();
    open_ = shadcn::action(this, tr("Open"), Variant::Outline, ButtonSize::Xs, "eye");
    header->addWidget(open_);
    auto* review = new QWidget(this);
    auto* reviewLine = new QHBoxLayout(review);
    reviewLine->setContentsMargins(0, 0, 0, 0);
    reviewLine->setSpacing(8);
    reviewLine->addWidget(symbol(review, "circle-dot"));
    summary_ = new PathLabel(review);
    reviewLine->addWidget(summary_, 1);
    content().addWidget(review);
    details_ = new QWidget(this);
    auto* layout = column(details_);
    auto* metaLine = row(*layout);
    author_ = mutedLabel(details_);
    metaLine->addWidget(author_);
    meta_ = new PathLabel(details_);
    meta_->setFont(codeFont(*this));
    metaLine->addWidget(meta_, 1);
    thread_ = shadcn::action(details_, tr("Open thread"));
    metaLine->addWidget(thread_);
    body_ = plainLabel(details_);
    body_->setWordWrap(true);
    body_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(body_);
    checks_ = new ChecksList(details_);
    layout->addWidget(checks_);
    content().addWidget(details_);
    details_->hide();
    connect(fold_, &Button::toggled, this, [this](bool expanded) {
        details_->setVisible(expanded);
        disclosure(*fold_, expanded, tr("pull request"));
        emit expandedChanged(expanded);
    });
    connect(open_, &Button::clicked, this, [this] { emit openRequested(request_.url); });
    connect(thread_, &Button::clicked, this, [this] { emit threadRequested(request_.threadId); });
    connect(checks_, &ChecksList::checksChanged, this, [this] {
        request_.checks = checks_->checks();
        updateSummary();
    });
    setPullRequest({});
}
void PullRequestCard::setPullRequest(const PullRequest& request) {
    request_ = request;
    const auto title = request.number > 0 ? QStringLiteral("#%1 ").arg(request.number) + request.title : request.title;
    fold_->setText(QString(title).replace(u'&', QStringLiteral("&&")));
    fold_->setToolTip(tip(title));
    switch (request.state) {
    case State::Draft: state_->setText(tr("Draft")); break;
    case State::Open: state_->setText(tr("Open")); break;
    case State::Merged: state_->setText(tr("Merged")); break;
    case State::Closed: state_->setText(tr("Closed")); break;
    }
    open_->setVisible(!request.url.isEmpty() && request.url.isValid());
    open_->setAccessibleName(tr("Open pull request %1").arg(title));
    thread_->setVisible(!request.threadId.isEmpty());
    auto meta = request.branch;
    if (!request.base.isEmpty()) meta += QStringLiteral(" → ") + request.base;
    author_->setVisible(!request.author.isEmpty());
    author_->setText(u'@' + request.author);
    meta_->setText(meta);
    meta_->setToolTip(tip(meta));
    body_->setText(request.body);
    body_->setVisible(!request.body.isEmpty());
    checks_->setChecks(request.checks);
}
void PullRequestCard::updateSummary() {
    QStringList parts;
    if (request_.state == State::Open || request_.state == State::Draft) {
        switch (request_.review) {
        case Review::None: break;
        case Review::Required: parts.append(tr("Review required")); break;
        case Review::Approved: parts.append(tr("Approved")); break;
        case Review::ChangesRequested: parts.append(tr("Changes requested")); break;
        }
    }
    summary_->parentWidget()->setVisible(!parts.isEmpty());
    summary_->setText(parts.join(QStringLiteral(" · ")));
    summary_->setToolTip(tip(summary_->text()));
    state_->setVariant(needsAttention() ? Variant::Destructive : Variant::Secondary);
}
bool PullRequestCard::needsAttention() const {
    return (request_.state == State::Open || request_.state == State::Draft) &&
           (request_.review == Review::ChangesRequested || checks_->hasFailures());
}
void PullRequestCard::setExpanded(bool expanded) { fold_->setChecked(expanded); }
bool PullRequestCard::isExpanded() const { return fold_->isChecked(); }

namespace {
// Branch rows carry a nonnegative index in the caller's list. Other rows are
// commands; their meaning is independent of filtering and the visible order.
enum BranchCommand { Create = -1, NewWorktree = -2, Bring = -3, Stash = -4, CommitFirst = -5,
                     Move = -6, GoTo = -7, Back = -8 };
}

BranchPicker::BranchPicker(QWidget* parent)
    : QWidget(parent), trigger_(new BranchButton(this)), popup_(new Popover(this)),
      search_(new Input(popup_)), note_(new PathLabel(popup_)), results_(new ListView(popup_)),
      model_(new QStandardItemModel(popup_)) {
    setAccessibleName(tr("Branch picker"));
    column(this)->addWidget(trigger_);
    setFocusProxy(trigger_);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    popup_->setAccessibleName(tr("Choose a branch"));
    popup_->setContentWidth(356);
    popup_->content().setSpacing(8);
    search_->setAccessibleName(tr("Filter or create branches"));
    search_->setPlaceholderText(tr("Find or create a branch…"));
    search_->setClearButtonEnabled(true);
    popup_->content().addWidget(search_);
    popup_->content().addWidget(note_);
    results_->setAccessibleName(tr("Branches and worktree actions"));
    results_->setModel(model_);
    detail::announceCurrent(*results_);
    results_->setCompact(true);
    results_->setEditTriggers(QListView::NoEditTriggers);
    results_->setMaximumHeight(176);
    popup_->content().addWidget(results_);
    search_->installEventFilter(this);
    results_->installEventFilter(this);
    connect(trigger_, &Button::clicked, this, &BranchPicker::open);
    connect(search_, &Input::textChanged, this, [this] {
        pending_ = -1;
        populate();
    });
    connect(results_, &ListView::clicked, this, [this](const QModelIndex& index) { activate(index.row(), false); });
    setCurrentBranch({});
}
void BranchPicker::setBranches(const QList<Branch>& branches, const QString& current) {
    branches_ = branches;
    setCurrentBranch(current);
}
void BranchPicker::setCurrentBranch(const QString& current) {
    const bool changed = current_ != current;
    current_ = current;
    pending_ = -1;
    const auto label = current.isEmpty() ? tr("Choose branch") : current;
    auto display = trigger_->fontMetrics().elidedText(label, Qt::ElideRight, trigger_->fontMetrics().horizontalAdvance(u'0') * 24);
    display.replace(u'&', QStringLiteral("&&"));
    trigger_->setText(display);
    trigger_->setAccessibleName(current.isEmpty() ? label : tr("Switch branch, current: %1").arg(current));
    trigger_->setToolTip(tip(label));
    populate();
    if (changed) emit currentBranchChanged(current_);
}
void BranchPicker::setDirtyCount(int files) {
    dirty_ = std::max(0, files);
    pending_ = -1;
    populate();
}
void BranchPicker::setBusy(bool busy) {
    busy_ = busy;
    pending_ = -1;
    populate();
}
void BranchPicker::open() {
    pending_ = -1;
    search_->clear();
    populate();
    popup_->showFor(*trigger_);
    search_->setFocus(Qt::PopupFocusReason);
    emit opened();
}
void BranchPicker::closePopup() { popup_->hide(); }

bool BranchPicker::validBranchName(const QString& name) {
    if (name.isEmpty() || name == u"HEAD" || name == u"@" || name.startsWith(u'-') || name.endsWith(u'.') ||
        name.contains(u"..") || name.contains(u"@{")) return false;
    for (const auto c : name) {
        if (c.isSpace() || c.unicode() < 32 || c.unicode() == 127 || QStringView(u"~^:?*[\\").contains(c)) return false;
    }
    for (const auto part : QStringView(name).split(u'/')) {
        if (part.isEmpty() || part.startsWith(u'.') || part.endsWith(u".lock")) return false;
    }
    return true;
}

void BranchPicker::populate() {
    model_->clear();
    const auto add = [this](const QString& title, int key, const QString& hint = {}) {
        auto* item = itemRow(title, {}, hint);
        item->setData(key, rowKey);
        item->setToolTip(tip(hint.isEmpty() ? title : title + u'\n' + hint));
        model_->appendRow(item);
    };
    if (pending_ >= 0) {
        const auto& branch = branches_.at(pending_);
        if (!branch.heldBy.isEmpty()) {
            note_->setText(tr("%1 is checked out in %2").arg(branch.name, branch.heldBy));
            add(tr("Move branch here"), Move, tr("Ask agent"));
            add(tr("Go to %1").arg(branch.heldBy), GoTo);
        } else {
            note_->setText(tr("%1 uncommitted · switch to %2?").arg(dirty_).arg(branch.name));
            add(tr("Bring changes along"), Bring);
            add(tr("Stash, then switch"), Stash, tr("Ask agent"));
            add(tr("Commit, then switch"), CommitFirst, tr("Ask agent"));
        }
        add(tr("Back"), Back);
    } else {
        const auto query = search_->text().trimmed();
        const bool exact = query == current_ || std::any_of(branches_.cbegin(), branches_.cend(),
            [&](const Branch& branch) { return branch.name == query; });
        if (!busy_ && !exact && validBranchName(query)) add(tr("Create %1").arg(query), Create);
        for (const bool current : {true, false}) {
            for (int i = 0; i < branches_.size(); ++i) {
                const auto& branch = branches_.at(i);
                if ((branch.name == current_) != current || !branch.name.contains(query, Qt::CaseInsensitive)) continue;
                auto hint = branch.isDefault ? tr("default") : QString{};
                if (!branch.heldBy.isEmpty()) hint = branch.heldBy;
                if (current) hint = tr("current");
                add(branch.name, i, hint);
            }
        }
        note_->setText(busy_ ? tr("Switching is busy · Ctrl+Enter for worktree")
                            : model_->rowCount() ? tr("Enter to select · Ctrl+Enter for worktree") : tr("No matching branches"));
        add(tr("New worktree…"), NewWorktree);
    }
    note_->setToolTip(tip(note_->text()));
    results_->setCurrentIndex(model_->index(0, 0));
    results_->scrollToTop();
}

void BranchPicker::activate(int rowIndex, bool worktree) {
    const auto index = model_->index(rowIndex, 0);
    if (!index.isValid()) return;
    const int key = index.data(rowKey).toInt();
    if (key == Back) {
        pending_ = -1;
        populate();
        search_->setFocus(Qt::ShortcutFocusReason);
        return;
    }
    if (key == NewWorktree) {
        closePopup();
        emit worktreeRequested({});
        return;
    }
    if (key == Create) {
        const auto name = search_->text().trimmed();
        if (!busy_ && validBranchName(name)) {
            closePopup();
            emit createRequested(name);
        }
        return;
    }
    const int at = key >= 0 ? key : pending_;
    if (at < 0 || at >= branches_.size()) return;
    const auto branch = branches_.at(at);
    if (branch.name == current_) return;
    if (key >= 0 && worktree && branch.heldBy.isEmpty()) {
        closePopup();
        emit worktreeRequested(branch.name);
        return;
    }
    if (busy_) return;
    if (key >= 0 && (dirty_ || !branch.heldBy.isEmpty())) {
        pending_ = key;
        populate();
        return;
    }
    closePopup();
    if (key == GoTo) emit goToWorktreeRequested(branch.heldBy);
    else {
        const auto intent = key == Stash ? SwitchAction::StashFirst : key == CommitFirst ? SwitchAction::CommitFirst
                          : key == Move ? SwitchAction::MoveHere : SwitchAction::Checkout;
        emit switchRequested(branch.name, intent);
    }
}

bool BranchPicker::eventFilter(QObject* watched, QEvent* event) {
    if ((watched == search_ || watched == results_) && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            closePopup();
            return true;
        }
        const int index = results_->currentIndex().row();
        if (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down) {
            const int count = model_->rowCount();
            const int direction = key->key() == Qt::Key_Down ? 1 : -1;
            if (count) results_->setCurrentIndex(model_->index((index + count + direction) % count, 0));
            return true;
        }
        if (enterKey(key->key()) || (watched == results_ && key->key() == Qt::Key_Space)) {
            if (!key->isAutoRepeat()) activate(index, key->modifiers().testFlag(Qt::ControlModifier));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace shadcn
