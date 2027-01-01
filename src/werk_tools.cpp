// SPDX-License-Identifier: MIT
// Native controls adapted from Werk's terminal, settings, vim, ports and mcp views.
#include <shadcn/werk_tools.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/data.hpp>

#include "accessibility.hpp"
#include "code_font.hpp"
#include "focus_ring.hpp"
#include "scrollbar_style.hpp"

#include <QAction>
#include <QButtonGroup>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>

#include <algorithm>
#include <array>
#include <functional>
#include <utility>

namespace shadcn {

detail::ToolRow::ToolRow(QWidget* parent) : QHBoxLayout(parent) {
    setContentsMargins(0, 0, 0, 0);
    setSpacing(8);
}

QSize detail::ToolRow::minimumSize() const { return {0, QHBoxLayout::minimumSize().height()}; }
QSize detail::ToolRow::sizeHint() const {
    const auto hint = QHBoxLayout::sizeHint();
    return {hint.width(), heightForWidth(geometry().width() > 0 ? geometry().width() : hint.width())};
}
int detail::ToolRow::heightForWidth(int width) const { return arrange(QRect(0, 0, width, 0), false); }
void detail::ToolRow::setGeometry(const QRect& rect) {
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int detail::ToolRow::arrange(const QRect& rect, bool place) const {
    struct Cell { QLayoutItem* item; int width; int height; bool grow; };
    QList<Cell> line;
    int used = 0, growers = 0, y = rect.y();
    auto flush = [&] {
        if (line.isEmpty()) return;
        int height = 0;
        for (auto& cell : line) {
            if (cell.grow && growers) {
                const int extra = (rect.width() - used) / growers--;
                used += extra;
                cell.width += extra;
            }
            if (cell.item->hasHeightForWidth()) cell.height = cell.item->heightForWidth(cell.width);
            height = std::max(height, cell.height);
        }
        if (place) {
            int x = rect.x();
            for (const auto& cell : std::as_const(line)) {
                cell.item->setGeometry({x, y + (height - cell.height) / 2, cell.width, cell.height});
                x += cell.width + spacing();
            }
        }
        line.clear();
        used = growers = 0;
        y += height + spacing();
    };
    for (int i = 0; i < count(); ++i) {
        auto* item = itemAt(i);
        const bool spacer = item->spacerItem() != nullptr;
        if (item->isEmpty() && !spacer) continue;
        const bool grow = spacer || stretch(i) > 0;
        const QSize hint = item->sizeHint();
        const int basis = grow && !spacer ? std::max(132, item->minimumSize().width()) : hint.width();
        const int width = std::min(rect.width(), basis);
        if (!line.isEmpty() && used + spacing() + width > rect.width()) flush();
        if (spacer && line.isEmpty()) continue;
        if (!line.isEmpty()) used += spacing();
        line.append(Cell{item, width, hint.height(), grow});
        used += width;
        growers += grow;
    }
    flush();
    return std::max(0, y - rect.y() - spacing());
}

namespace {

bool themeEvent(const QEvent* event) {
    return event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange ||
           event->type() == QEvent::ApplicationPaletteChange;
}

QFont textFont(QFont font, int pixels, QFont::Weight weight = QFont::Normal) {
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

void mutedText(QLabel& label) {
    label.setFont(textFont(label.font(), 12));
    label.setForegroundRole(QPalette::PlaceholderText);
}

class IconLabel final : public QLabel {
public:
    IconLabel(const char* name, QWidget* parent) : QLabel(parent), icon_(werkIcon(name)) {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return text().isEmpty() ? QSize(16, 16) : QLabel::sizeHint(); }
    void paintEvent(QPaintEvent* event) override {
        if (!text().isEmpty()) return QLabel::paintEvent(event);
        QPainter painter(this);
        icon_.paint(&painter, rect());
    }
private:
    QIcon icon_;
};

void monospace(QWidget& widget) {
    auto font = widget.font();
    font.setFamily(detail::inlineCodeFontFamily());
    widget.setFont(font);
}

Button* smallButton(QWidget* parent, const QString& label, const QString& name) {
    auto* button = new Button(label, parent);
    button->setVariant(Variant::Ghost);
    button->setButtonSize(ButtonSize::Xs);
    button->setAccessibleName(name);
    button->setToolTip(name);
    return button;
}

Button* iconButton(QWidget* parent, const char* icon, const QString& name) {
    auto* button = smallButton(parent, {}, name);
    button->setButtonSize(ButtonSize::IconXs);
    button->setIcon(werkIcon(icon));
    return button;
}

Toggle* smallToggle(QWidget* parent, const QString& label, const QString& name) {
    auto* toggle = new Toggle(label, parent);
    toggle->setToggleSize(ToggleSize::Sm);
    toggle->setFixedHeight(24);
    toggle->setAccessibleName(name);
    toggle->setToolTip(name);
    return toggle;
}

// The marker lets a search leave annotations belonging to the host alone.
constexpr int searchMark = QTextFormat::UserProperty + 0x5710;

QList<QTextEdit::ExtraSelection> unmarked(QPlainTextEdit& view) {
    auto selections = view.extraSelections();
    selections.removeIf([](const auto& selection) { return selection.format.hasProperty(searchMark); });
    return selections;
}

// A subset of Werk's shared/terminal-themes.ts. Each row supplies base, text,
// selection, selected text, then the eight normal and eight bright ANSI inks.
struct TerminalColors {
    QRgb base;
    QRgb text;
    QRgb highlight;
    QRgb highlighted;
    std::array<QRgb, 16> inks;
    bool operator==(const TerminalColors&) const = default;
};

struct Preset {
    const char* name;
    const char* label;
    bool light;
    TerminalColors colors;
};

constexpr Preset presets[] = {
    {"ghostty", "Ghostty Dark", false,
     {0x282c34, 0xffffff, 0x4d5566, 0xffffff,
      {0x1d1f21, 0xcc6666, 0xb5bd68, 0xf0c674, 0x81a2be, 0xb294bb, 0x8abeb7, 0xc5c8c6,
       0x666666, 0xd54e53, 0xb9ca4a, 0xe7c547, 0x7aa6da, 0xc397d8, 0x70c0b1, 0xeaeaea}}},
    {"Dracula", "Dracula", false,
     {0x282a36, 0xf8f8f2, 0x44475a, 0xffffff,
      {0x21222c, 0xff5555, 0x50fa7b, 0xf1fa8c, 0xbd93f9, 0xff79c6, 0x8be9fd, 0xf8f8f2,
       0x6272a4, 0xff6e6e, 0x69ff94, 0xffffa5, 0xd6acff, 0xff92df, 0xa4ffff, 0xffffff}}},
    {"Catppuccin Mocha", "Catppuccin Mocha", false,
     {0x1e1e2e, 0xcdd6f4, 0x585b70, 0xcdd6f4,
      {0x45475a, 0xf38ba8, 0xa6e3a1, 0xf9e2af, 0x89b4fa, 0xf5c2e7, 0x94e2d5, 0xa6adc8,
       0x585b70, 0xf37799, 0x89d88b, 0xebd391, 0x74a8fc, 0xf2aede, 0x6bd7ca, 0xbac2de}}},
    {"tango", "Tango Light", true,
     {0xffffff, 0x2e3434, 0xaccef7, 0x2e3434,
      {0x2e3436, 0xcc0000, 0x1b7a1b, 0x6d5a00, 0x3465a4, 0x75507b, 0x05727e, 0x6a6a6a,
       0x555753, 0xef2929, 0x1b7a1b, 0x6d5a00, 0x204a87, 0xad7fa8, 0x034b50, 0x3d3d3d}}},
    {"Catppuccin Latte", "Catppuccin Latte", true,
     {0xeff1f5, 0x4c4f69, 0xacb0be, 0x4c4f69,
      {0x5c5f77, 0xd20f39, 0x2c7120, 0x895305, 0x1e66f5, 0xea76cb, 0x126776, 0xacb0be,
       0x6c6f85, 0xde293e, 0x49af3d, 0xeea02d, 0x456eff, 0xfe85d8, 0x2d9fa8, 0xbcc0cc}}},
};

TerminalColors colorsFor(const QWidget& widget, const QString& name) {
    for (const auto& preset : presets)
        if (name == QLatin1StringView(preset.name)) return preset.colors;
    const auto& theme = detail::ringTheme(widget);
    auto colors = theme.mode() == ColorMode::Dark ? presets[0].colors : presets[3].colors;
    colors.base = detail::ringColor(theme, Role::Background).rgb();
    colors.text = detail::ringColor(theme, Role::Foreground).rgb();
    colors.highlight = detail::ringColor(theme, Role::Primary).rgb();
    colors.highlighted = detail::ringColor(theme, Role::PrimaryForeground).rgb();
    const auto mix = [fg = colors.text](QRgb ink) {
        return qRgb((3 * qRed(ink) + 2 * qRed(fg)) / 5, (3 * qGreen(ink) + 2 * qGreen(fg)) / 5,
                    (3 * qBlue(ink) + 2 * qBlue(fg)) / 5);
    };
    colors.inks[6] = mix(0x0891b2);
    colors.inks[3] = mix(0xd97706);
    colors.inks[2] = mix(0x16a34a);
    return colors;
}

QPixmap swatch(const QWidget& widget, const TerminalColors& colors) {
    const auto& theme = detail::ringTheme(widget);
    QPixmap image(90, 46);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(detail::ringColor(theme, Role::Border));
    painter.setBrush(QColor::fromRgb(colors.base));
    painter.drawRoundedRect(QRectF(.5, .5, 44, 22), theme.radius(), theme.radius());
    painter.setPen(Qt::NoPen);
    int x = 8;
    for (const auto ink : {colors.inks[6], colors.inks[3], colors.inks[2]}) {
        painter.setBrush(QColor::fromRgb(ink));
        painter.drawEllipse(QRect(x, 8, 7, 7));
        x += 11;
    }
    return image;
}

} // namespace

TerminalSearch::TerminalSearch(QWidget* parent)
    : QWidget(parent), input_(new Input(this)), matchCase_(smallToggle(this, QStringLiteral("Aa"), tr("Match case"))),
      regex_(smallToggle(this, QStringLiteral(".*"), tr("Use regular expression"))), count_(new Label({}, this)),
      previous_(iconButton(this, "chevron-up", tr("Previous match (Shift+Enter)"))),
      next_(iconButton(this, "chevron-down", tr("Next match (Enter)"))) {
    auto* close = iconButton(this, "x", tr("Close find (Esc)"));
    setAccessibleName(tr("Find in terminal"));
    setFocusProxy(input_);
    input_->setAccessibleName(accessibleName());
    input_->setPlaceholderText(accessibleName());
    input_->setFont(textFont(input_->font(), 12));
    mutedText(*count_);
    auto* row = new detail::ToolRow(this);
    row->addWidget(input_, 1);
    auto* actions = new detail::ToolRow;
    actions->addWidget(matchCase_);
    actions->addWidget(regex_);
    actions->addWidget(count_);
    actions->addWidget(previous_);
    actions->addWidget(next_);
    actions->addWidget(close);
    row->addLayout(actions);
    input_->installEventFilter(this);
    for (int i = 0; i < actions->count(); ++i) actions->itemAt(i)->widget()->installEventFilter(this);
    connect(input_, &Input::textChanged, this, [this] { refresh(); });
    connect(matchCase_, &Toggle::toggled, this, [this] { refresh(); });
    connect(regex_, &Toggle::toggled, this, [this] { refresh(); });
    connect(previous_, &Button::clicked, this, &TerminalSearch::findPrevious);
    connect(next_, &Button::clicked, this, &TerminalSearch::findNext);
    connect(close, &Button::clicked, this, &TerminalSearch::dismiss);
    refresh();
}

TerminalSearch::~TerminalSearch() {
    if (target_ && !matches_.isEmpty()) target_->setExtraSelections(unmarked(*target_));
}

void TerminalSearch::setTarget(QPlainTextEdit* view) {
    if (target_ == view) return;
    disconnect(textConnection_);
    disconnect(destroyConnection_);
    if (target_) target_->setExtraSelections(unmarked(*target_));
    target_ = view;
    if (view) {
        textConnection_ = connect(view, &QPlainTextEdit::textChanged, this, [this] {
            if (!dismissed_ && !query().isEmpty()) refresh(true);
        });
        destroyConnection_ = connect(view, &QObject::destroyed, this, [this] {
            target_.clear();
            refresh();
        });
    }
    refresh();
}

QString TerminalSearch::query() const { return input_->text(); }
void TerminalSearch::setQuery(const QString& text) { input_->setText(text); }
bool TerminalSearch::caseSensitive() const { return matchCase_->isChecked(); }
void TerminalSearch::setCaseSensitive(bool enabled) { matchCase_->setChecked(enabled); }
bool TerminalSearch::regularExpression() const { return regex_->isChecked(); }
void TerminalSearch::setRegularExpression(bool enabled) { regex_->setChecked(enabled); }
int TerminalSearch::matchCount() const { return static_cast<int>(matches_.size()); }

void TerminalSearch::open() {
    dismissed_ = false;
    show();
    input_->setFocus(Qt::ShortcutFocusReason);
    input_->selectAll();
    refresh();
}

void TerminalSearch::dismiss() {
    if (dismissed_) return;
    dismissed_ = true;
    hide();
    refresh();
    emit dismissed();
}

void TerminalSearch::refresh(bool preserveMatch) {
    const int position = preserveMatch && current_ >= 0 ? matches_.at(current_).selectionStart() : -1;
    matches_.clear();
    QString error;
    int index = 0;
    if (!dismissed_ && target_ && !query().isEmpty()) {
        QRegularExpression pattern(regularExpression() ? query() : QRegularExpression::escape(query()));
        if (!caseSensitive()) pattern.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
        if (!pattern.isValid()) {
            error = pattern.errorString();
        } else {
            auto found = pattern.globalMatch(target_->toPlainText());
            while (found.hasNext()) {
                const auto match = found.next();
                if (!match.capturedLength()) continue; // No visible extent, e.g. a lone ^.
                QTextCursor cursor(target_->document());
                cursor.setPosition(static_cast<int>(match.capturedStart()));
                cursor.setPosition(static_cast<int>(match.capturedEnd()), QTextCursor::KeepAnchor);
                if (cursor.selectionStart() == position) index = matchCount();
                matches_.append(cursor);
            }
        }
    }
    input_->setError(error);
    showMatch(matches_.isEmpty() ? -1 : index, !preserveMatch);
}

void TerminalSearch::showMatch(int index, bool reveal) {
    current_ = index;
    previous_->setEnabled(index >= 0);
    next_->setEnabled(index >= 0);
    if (dismissed_ || query().isEmpty()) count_->clear();
    else if (input_->isInvalid()) count_->setText(tr("Invalid pattern"));
    else if (index < 0) count_->setText(tr("No matches"));
    else count_->setText(tr("%1 / %2").arg(index + 1).arg(matchCount()));
    count_->setAccessibleName(count_->text());
    decorate();
    if (reveal && target_ && index >= 0) {
        auto cursor = matches_.at(index);
        cursor.clearSelection();
        target_->setTextCursor(cursor);
        target_->ensureCursorVisible();
    }
    emit resultsChanged(index, matchCount());
}

void TerminalSearch::decorate() {
    if (!target_) return;
    auto selections = unmarked(*target_);
    const auto palette = target_->palette();
    for (int i = 0; i < matchCount(); ++i) {
        QTextCharFormat format;
        format.setProperty(searchMark, true);
        if (i == current_) {
            format.setBackground(palette.text());
            format.setForeground(palette.base());
        } else format.setBackground(detail::ringAlpha(QColor(217, 119, 6), .28));
        selections.append(QTextEdit::ExtraSelection{matches_.at(i), format});
    }
    target_->setExtraSelections(selections);
}

void TerminalSearch::findNext() {
    if (matchCount()) showMatch((current_ + 1) % matchCount(), true);
}

void TerminalSearch::findPrevious() {
    if (matchCount()) showMatch(current_ ? current_ - 1 : matchCount() - 1, true);
}

bool TerminalSearch::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (key->key() == Qt::Key_Escape || (watched == input_ && enter)) {
            event->accept();
            if (event->type() == QEvent::ShortcutOverride) return true;
            if (!enter) dismiss();
            else if (key->modifiers().testFlag(Qt::ShiftModifier)) findPrevious();
            else findNext();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TerminalSearch::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (themeEvent(event)) decorate();
}

// Keep only the current graphics state and an incomplete control sequence between
// writes. Text and its logical color indexes live in the bounded document itself.
struct InteractiveTerminal::Renderer {
    enum class State { Text, Escape, Intermediate, Csi, String, StringEscape };
    enum Property { Ink = QTextFormat::UserProperty + 0x5700, Paper, Faint, Reverse };
    State state = State::Text;
    QString parameters;
    bool carriageReturn = false;
    QTextCharFormat style;
    TerminalColors colors{};

    void reset() {
        state = State::Text;
        parameters.clear();
        carriageReturn = false;
        style = QTextCharFormat();
    }

    QColor color(uint value) const {
        if (value < 16) return QColor::fromRgb(colors.inks[value]);
        if (value > 255) return QColor::fromRgb(value); // Truecolor, encoded as 0xffRRGGBB.
        if (value >= 232) {
            const int level = 8 + (static_cast<int>(value) - 232) * 10;
            return QColor(level, level, level);
        }
        constexpr std::array levels{0, 95, 135, 175, 215, 255};
        value -= 16;
        return QColor(levels[value / 36], levels[(value / 6) % 6], levels[value % 6]);
    }

    QTextCharFormat resolve(QTextCharFormat format) const {
        auto fg = format.hasProperty(Ink) ? color(format.property(Ink).toUInt()) : QColor::fromRgb(colors.text);
        auto bg = format.hasProperty(Paper) ? color(format.property(Paper).toUInt()) : QColor::fromRgb(colors.base);
        const bool reverse = format.boolProperty(Reverse);
        if (reverse) std::swap(fg, bg);
        if (format.boolProperty(Faint)) fg.setAlphaF(.65F);
        if (reverse || format.hasProperty(Ink) || format.boolProperty(Faint)) format.setForeground(fg);
        if (reverse || format.hasProperty(Paper)) format.setBackground(bg);
        return format;
    }

    void setColors(QTextDocument* document, const TerminalColors& next) {
        if (colors == next) return;
        colors = next;
        // Do not modify the fragment list while walking it. Recolor in place so
        // selection and scrollback survive a theme switch, with no raw log replay.
        struct Run { int start; int length; QTextCharFormat format; };
        QList<Run> changes;
        for (auto block = document->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto fragment = it.fragment();
                const auto old = fragment.charFormat();
                const auto updated = resolve(old);
                if (updated != old) changes.append({fragment.position(), fragment.length(), updated});
            }
        }
        QTextCursor cursor(document);
        cursor.beginEditBlock();
        for (const auto& run : std::as_const(changes)) {
            cursor.setPosition(run.start);
            cursor.setPosition(run.start + run.length, QTextCursor::KeepAnchor);
            cursor.setCharFormat(run.format);
        }
        cursor.endEditBlock();
    }

    void graphics() {
        const auto parts = parameters.split(QLatin1Char(';'));
        const auto number = [&parts](qsizetype i) {
            if (i >= parts.size()) return -1;
            if (parts.at(i).isEmpty()) return 0;
            bool ok = false;
            const int result = parts.at(i).toInt(&ok);
            return ok ? result : -1;
        };
        for (qsizetype i = 0; i < parts.size(); ++i) {
            const int code = number(i);
            if (code == 0) style = QTextCharFormat();
            else if (code == 1) style.setFontWeight(QFont::Bold);
            else if (code == 2) style.setProperty(Faint, true);
            else if (code == 22) {
                style.clearProperty(QTextFormat::FontWeight);
                style.clearProperty(Faint);
            } else if (code == 3 || code == 23) style.setFontItalic(code == 3);
            else if (code == 4 || code == 24) style.setFontUnderline(code == 4);
            else if (code == 7 || code == 27) style.setProperty(Reverse, code == 7);
            else if (code == 9 || code == 29) style.setFontStrikeOut(code == 9);
            else if (code == 39 || code == 49) style.clearProperty(code == 39 ? Ink : Paper);
            else if (code >= 30 && code <= 37) style.setProperty(Ink, code - 30);
            else if (code >= 40 && code <= 47) style.setProperty(Paper, code - 40);
            else if (code >= 90 && code <= 97) style.setProperty(Ink, code - 90 + 8);
            else if (code >= 100 && code <= 107) style.setProperty(Paper, code - 100 + 8);
            else if (code == 38 || code == 48) {
                const int role = code == 38 ? Ink : Paper;
                const int mode = number(++i);
                if (mode == 5) {
                    const int index = number(++i);
                    if (index >= 0 && index < 256) style.setProperty(role, index);
                } else if (mode == 2) {
                    const int r = number(++i);
                    const int g = number(++i);
                    const int b = number(++i);
                    if (std::min({r, g, b}) >= 0 && std::max({r, g, b}) <= 255)
                        style.setProperty(role, qRgb(r, g, b));
                }
            }
        }
    }

    void eraseLine(QTextCursor& cursor) {
        cursor.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        carriageReturn = false;
    }

    void control(QTextCursor& cursor, char16_t ch) {
        // OSC, DCS, APC and similar strings are discarded, even across chunks.
        // In particular they never reach a URL handler, clipboard or window title.
        if (state == State::String || state == State::StringEscape) {
            if (ch == 7 || ch == 0x9c || (ch == u'\\' && state == State::StringEscape)) state = State::Text;
            else state = ch == 0x1b ? State::StringEscape : State::String;
        } else if (ch == 0x1b) state = State::Escape;
        else if (ch == 0x9b || (state == State::Escape && ch == u'[')) {
            state = State::Csi;
            parameters.clear();
        } else if (ch == 0x9d || (state == State::Escape && QStringView(u"]P_X^").contains(ch))) {
            state = State::String;
        } else if (state == State::Escape || state == State::Intermediate) {
            state = ch >= 0x20 && ch <= 0x2f ? State::Intermediate : State::Text;
        } else if (state == State::Csi) {
            if (ch >= 0x40 && ch <= 0x7e) {
                if (ch == u'm') graphics();
                else if (ch == u'K' && (carriageReturn || parameters == u"2" || parameters == u"1")) eraseLine(cursor);
                state = State::Text;
            } else if (parameters.size() < 128) parameters.append(ch);
        } else if (ch == u'\r') carriageReturn = true;
        else if (ch == u'\n') {
            carriageReturn = false;
            cursor.insertBlock();
        } else if (ch == u'\b' && !carriageReturn && !cursor.atBlockStart()) cursor.deletePreviousChar();
    }

    void append(QTextDocument* document, const QString& chunk) {
        QTextCursor cursor(document);
        cursor.movePosition(QTextCursor::End);
        cursor.beginEditBlock();
        for (qsizetype i = 0; i < chunk.size();) {
            const auto start = i;
            if (state == State::Text) {
                while (i < chunk.size()) {
                    const auto ch = chunk.at(i).unicode();
                    if ((ch < 0x20 && ch != u'\t') || (ch >= 0x7f && ch <= 0x9f)) break;
                    ++i;
                }
            }
            if (i == start) control(cursor, chunk.at(i++).unicode());
            else {
                // Delay CR until text arrives: a CRLF split across writes is one newline.
                if (carriageReturn) eraseLine(cursor);
                cursor.insertText(chunk.sliced(start, i - start), resolve(style));
            }
        }
        cursor.endEditBlock();
    }
};

namespace {

class LogFrame final : public QWidget {
public:
    LogFrame(QPlainTextEdit* view, QWidget* parent) : QWidget(parent), view_(view) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(6, 6, 6, 6);
        layout->addWidget(view);
    }
    QSize sizeHint() const override { return {QWidget::sizeHint().width(), 180}; }
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(view_->palette().base());
        painter.setPen(detail::ringColor(theme, Role::Border));
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), theme.radius(), theme.radius());
    }
private:
    QPlainTextEdit* view_;
};

} // namespace

InteractiveTerminal::InteractiveTerminal(QWidget* parent)
    : QWidget(parent), search_(new TerminalSearch(this)), view_(new QPlainTextEdit(this)),
      prompt_(nullptr), input_(nullptr), renderer_(std::make_unique<Renderer>()) {
    setAccessibleName(tr("Terminal"));
    view_->setAccessibleName(tr("Terminal output"));
    view_->setReadOnly(true);
    view_->setUndoRedoEnabled(false);
    view_->setMaximumBlockCount(10000);
    view_->setFrameShape(QFrame::NoFrame);
    view_->setLineWrapMode(QPlainTextEdit::NoWrap);
    view_->setTabChangesFocus(true);
    auto* frame = new LogFrame(view_, this);
    view_->document()->setDocumentMargin(7);
    view_->setFont(textFont(view_->font(), 13));
    monospace(*view_);
    detail::refreshScrollBars(*view_);
    new detail::FocusRing(*view_);
    auto* line = new QHBoxLayout;
    line->setSpacing(8);
    prompt_ = new IconLabel("terminal", this);
    input_ = new Input(this);
    input_->setAccessibleName(tr("Terminal input"));
    input_->setAccessibleDescription(tr("Submit with Enter. Up and Down browse history. Find with Ctrl+F."));
    input_->setFont(textFont(input_->font(), 12));
    monospace(*input_);
    auto* send = new Button(tr("Send"), this);
    send->setButtonSize(ButtonSize::Sm);
    send->setAccessibleName(tr("Submit line"));
    send->setToolTip(send->accessibleName());
    line->addWidget(prompt_);
    line->addWidget(input_, 1);
    line->addWidget(send);
    auto* stack = new QVBoxLayout(this);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(12);
    stack->addWidget(search_);
    stack->addWidget(frame, 1);
    stack->addLayout(line);
    search_->dismiss();
    search_->setTarget(view_);
    setFocusProxy(input_);
    input_->installEventFilter(this);
    view_->installEventFilter(this);
    send->installEventFilter(this);
    connect(send, &Button::clicked, this, &InteractiveTerminal::submit);
    connect(input_, &Input::returnPressed, this, &InteractiveTerminal::submit);
    connect(search_, &TerminalSearch::dismissed, this, [this] { input_->setFocus(Qt::ShortcutFocusReason); });
    applyTheme();
}

InteractiveTerminal::~InteractiveTerminal() = default;
QString InteractiveTerminal::output() const { return view_->toPlainText(); }
void InteractiveTerminal::setPrompt(const QString& text) { prompt_->setText(text); }

void InteractiveTerminal::setOutput(const QString& text) {
    renderer_->reset();
    view_->clear();
    appendOutput(text);
}

void InteractiveTerminal::appendOutput(const QString& chunk) {
    if (chunk.isEmpty()) return;
    auto* bar = view_->verticalScrollBar();
    const bool follow = bar->value() == bar->maximum() && !view_->textCursor().hasSelection();
    renderer_->append(view_->document(), chunk);
    if (follow) bar->setValue(bar->maximum());
}

void InteractiveTerminal::clearOutput() {
    setOutput({});
    emit outputCleared();
}

void InteractiveTerminal::setHistory(const QStringList& lines) {
    history_ = lines.sliced(std::max<qsizetype>(0, lines.size() - 500));
    historyIndex_ = history_.size();
    draft_.clear();
}

void InteractiveTerminal::stepHistory(int delta) {
    if (history_.isEmpty()) return;
    if (historyIndex_ == history_.size()) draft_ = input_->text();
    historyIndex_ = std::clamp<qsizetype>(historyIndex_ + delta, 0, history_.size());
    input_->setText(historyIndex_ == history_.size() ? draft_ : history_.at(historyIndex_));
}

void InteractiveTerminal::submit() {
    if (!input_->isEnabled() || input_->isReadOnly()) return;
    const auto line = input_->text();
    if (!line.trimmed().isEmpty() && (history_.isEmpty() || history_.last() != line)) {
        history_.append(line);
        if (history_.size() > 500) history_.removeFirst();
    }
    historyIndex_ = history_.size();
    draft_.clear();
    input_->clear();
    input_->setFocus();
    emit lineSubmitted(line);
}

bool InteractiveTerminal::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride)
        return QWidget::eventFilter(watched, event);
    const auto* press = static_cast<QKeyEvent*>(event);
    const auto key = press->key();
    const auto mods = press->modifiers();
    const bool ctrl = mods == Qt::ControlModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier);
    const bool browse = watched == input_ && mods == Qt::NoModifier && (key == Qt::Key_Up || key == Qt::Key_Down);
    const bool interrupt = watched == input_ && mods == Qt::ControlModifier && key == Qt::Key_C && !input_->hasSelectedText();
    const bool esc = mods == Qt::NoModifier && key == Qt::Key_Escape;
    if (!browse && !interrupt && !esc && !(ctrl && (key == Qt::Key_F || key == Qt::Key_K)))
        return QWidget::eventFilter(watched, event);
    event->accept();
    if (event->type() == QEvent::ShortcutOverride) return true;
    if (browse) stepHistory(key == Qt::Key_Up ? -1 : 1);
    else if (interrupt) {
        input_->clear();
        historyIndex_ = history_.size();
        draft_.clear();
        emit interruptRequested();
    } else if (key == Qt::Key_K) clearOutput();
    else if (key == Qt::Key_F) search_->open();
    else if (!search_->isHidden()) search_->dismiss();
    else if (auto* widget = qobject_cast<QWidget*>(watched)) widget->clearFocus();
    return true;
}

void InteractiveTerminal::applyTheme() {
    const auto colors = colorsFor(*this, themeName_);
    auto p = view_->palette();
    p.setColor(QPalette::Base, QColor::fromRgb(colors.base));
    p.setColor(QPalette::Text, QColor::fromRgb(colors.text));
    p.setColor(QPalette::Highlight, QColor::fromRgb(colors.highlight));
    p.setColor(QPalette::HighlightedText, QColor::fromRgb(colors.highlighted));
    view_->setPalette(p);
    view_->parentWidget()->update();
    renderer_->setColors(view_->document(), colors);
}

void InteractiveTerminal::setThemeName(const QString& name) {
    if (themeName_ == name || !TerminalThemePicker::themeNames().contains(name)) return;
    themeName_ = name;
    applyTheme();
    emit themeChanged(themeName_);
}

void InteractiveTerminal::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (themeEvent(event)) {
        detail::refreshScrollBars(*view_);
        applyTheme();
    }
}

TerminalThemePicker::TerminalThemePicker(QWidget* parent)
    : QWidget(parent), primary_(new Select(this)), light_(new Select(this)), separate_(new Switch(this)),
      overrideLabel_(new Label(tr("Light override"), this)), swatch_(new QLabel(this)) {
    setAccessibleName(tr("Terminal theme"));
    setFocusProxy(primary_);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    swatch_->setFixedSize(45, 23);
    row->addWidget(swatch_);
    for (auto* chooser : {primary_, light_}) {
        chooser->setFont(textFont(chooser->font(), 12, QFont::Medium));
        chooser->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        chooser->addItem(tr("Automatic"), QStringLiteral("auto"));
        for (const auto& preset : presets)
            chooser->addItem(QString::fromLatin1(preset.label), QString::fromLatin1(preset.name));
        row->addWidget(chooser, 1);
    }
    light_->setAccessibleName(tr("Light terminal theme"));
    light_->setCurrentIndex(light_->findData(QStringLiteral("tango")));
    separate_->setAccessibleName(tr("Separate light theme"));
    separate_->setToolTip(separate_->accessibleName());
    overrideLabel_->setBuddy(separate_);
    row->addWidget(overrideLabel_);
    row->addWidget(separate_);
    updateTheme();
    auto changed = [this] {
        updateTheme();
        emit preferencesChanged(themeName(), lightThemeName());
    };
    connect(primary_, &Select::currentIndexChanged, this, changed);
    connect(light_, &Select::currentIndexChanged, this, changed);
    connect(separate_, &Switch::toggled, this, changed);
}

QStringList TerminalThemePicker::themeNames() {
    QStringList names{QStringLiteral("auto")};
    for (const auto& preset : presets) names.append(QString::fromLatin1(preset.name));
    return names;
}

QString TerminalThemePicker::themeName() const { return primary_->currentData().toString(); }
QString TerminalThemePicker::lightThemeName() const { return separate_->isChecked() ? light_->currentData().toString() : QString(); }
QString TerminalThemePicker::effectiveThemeName() const { return effective_; }

void TerminalThemePicker::setThemeName(const QString& name) {
    const auto index = primary_->findData(name);
    if (index >= 0) primary_->setCurrentIndex(index);
}

void TerminalThemePicker::setLightThemeName(const QString& name) {
    if (lightThemeName() == name) return;
    const auto index = light_->findData(name);
    if (!name.isEmpty() && index < 0) return;
    if (!separate_->isChecked() && !name.isEmpty()) {
        const QSignalBlocker block(light_);
        light_->setCurrentIndex(index);
    } else if (!name.isEmpty()) light_->setCurrentIndex(index);
    separate_->setChecked(!name.isEmpty());
}

void TerminalThemePicker::setLightOverrideVisible(bool visible) {
    separate_->setVisible(visible);
    overrideLabel_->setVisible(visible);
    updateTheme();
}

void TerminalThemePicker::updateTheme() {
    light_->setVisible(!separate_->isHidden() && separate_->isChecked());
    primary_->setAccessibleName(separate_->isChecked() ? tr("Dark terminal theme") : tr("Terminal theme"));
    const auto* active = separate_->isChecked() && detail::ringTheme(*this).mode() == ColorMode::Light ? light_ : primary_;
    const auto name = active->currentData().toString();
    swatch_->setPixmap(swatch(*this, colorsFor(*this, name)));
    swatch_->setAccessibleName(tr("Current palette: %1").arg(active->currentText()));
    if (name == effective_) return;
    effective_ = name;
    emit themeChanged(name);
}

void TerminalThemePicker::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (themeEvent(event)) updateTheme();
}

namespace {

constexpr auto chordModifiers = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier;

Qt::KeyboardModifier modifierFor(Qt::Key key) {
    switch (key) {
    case Qt::Key_Shift: return Qt::ShiftModifier;
    case Qt::Key_Control: return Qt::ControlModifier;
    case Qt::Key_Alt: return Qt::AltModifier;
    case Qt::Key_Meta: return Qt::MetaModifier;
    case Qt::Key_AltGr: return Qt::GroupSwitchModifier;
    default: return Qt::NoModifier;
    }
}

QKeySequence chord(const QKeyEvent& event) {
    const auto key = event.keyCombination().key();
    if (key == Qt::Key_unknown || key == 0 || modifierFor(key) != Qt::NoModifier) return {};
    return QKeySequence(QKeyCombination(event.modifiers() & chordModifiers, key == Qt::Key_Backtab ? Qt::Key_Tab : key));
}

QString keyLabel(Qt::Key key) {
    switch (key) {
    case Qt::Key_unknown: return {};
    case Qt::Key_Control: return QStringLiteral("Ctrl");
    case Qt::Key_Meta: return QStringLiteral("Meta");
    case Qt::Key_Shift: return QStringLiteral("Shift");
    case Qt::Key_Alt: return QStringLiteral("Alt");
    case Qt::Key_Return: return QStringLiteral("Enter");
    case Qt::Key_CapsLock: return QStringLiteral("Caps");
    default: return QKeySequence(key).toString(QKeySequence::PortableText);
    }
}

class MapKey final : public Button {
public:
    MapKey(Qt::Key key, QWidget* parent) : Button(keyLabel(key), parent) {
        setButtonSize(ButtonSize::Xs);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(28);
        setAccessibleName(keyLabel(key));
        switch (key) {
        case Qt::Key_Left: setIcon(werkIcon("chevron-left")); break;
        case Qt::Key_Up: setIcon(werkIcon("chevron-up")); break;
        case Qt::Key_Down: setIcon(werkIcon("chevron-down")); break;
        case Qt::Key_Right: setIcon(werkIcon("chevron-right")); break;
        default: break;
        }
    }
protected:
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        const bool lit = variant() == Variant::Default || isDown();
        const bool bound = property("bound").toBool();
        const auto fill = lit ? Role::Primary : bound ? Role::Background : Role::Muted;
        const auto textRole = lit ? Role::PrimaryForeground : bound ? Role::Foreground : Role::MutedForeground;
        const auto edge = underMouse() || (hasFocus() && !detail::quietFocus()) ? Role::Ring : lit ? Role::Primary : Role::Input;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(detail::ringColor(theme, edge));
        painter.drawRoundedRect(rect(), 5, 5);
        painter.setBrush(detail::ringColor(theme, fill));
        painter.drawRoundedRect(rect().adjusted(1, 1, -1, -2), 4, 4);
        if (!icon().isNull()) {
            icon().paint(&painter, QRect((width() - 13) / 2, (height() - 13) / 2, 13, 13));
            return;
        }
        const int pixels = property("shadcnUseWidgetFont").toBool() ? qRound(font().pixelSize()*11.0/14) : 11;
        auto face = textFont(font(), pixels, bound && !lit ? QFont::DemiBold : QFont::Medium);
        const auto extent = QFontMetrics(face).horizontalAdvance(text());
        if (extent > width() - 3) face.setStretch(std::clamp((width() - 3) * 100 / std::max(1, extent), 50, 100));
        painter.setFont(face);
        painter.setPen(detail::ringColor(theme, textRole));
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
};

bool containsKey(const QKeySequence& sequence, Qt::Key key) {
    const auto modifier = modifierFor(key);
    for (int i = 0; i < sequence.count(); ++i) {
        const auto combination = sequence[static_cast<uint>(i)];
        if (combination.key() == key) return true;
        if (modifier != Qt::NoModifier && combination.keyboardModifiers().testFlag(modifier)) return true;
    }
    return false;
}

bool containsKey(const ShortcutEntry& entry, Qt::Key key) {
    if (containsKey(entry.sequence, key)) return true;
    return std::any_of(entry.alternatives.cbegin(), entry.alternatives.cend(),
                       [key](const auto& alternate) { return containsKey(alternate, key); });
}

QString shortcutLabel(const ShortcutEntry& entry, QKeySequence::SequenceFormat format = QKeySequence::NativeText) {
    QStringList labels;
    if (!entry.sequence.isEmpty()) labels.append(entry.sequence.toString(format));
    for (const auto& other : entry.alternatives)
        if (!other.isEmpty()) labels.append(other.toString(format));
    return labels.join(ShortcutList::tr(" or "));
}

// QAbstractButton treats '&' as a mnemonic, even for caller-supplied plain text.
QString buttonLabel(QString text) { return text.replace(QLatin1Char('&'), QStringLiteral("&&")); }

} // namespace

KeyboardMap::KeyboardMap(QWidget* parent) : KeyboardMap(Layout::Full, parent) {}

KeyboardMap::KeyboardMap(Layout mode, QWidget* parent)
    : QWidget(parent), layoutMode_(mode), status_(new Label({}, this)),
      clear_(smallButton(this, tr("Clear"), tr("Clear shortcut filters"))) {
    setAccessibleName(tr("Interactive keyboard map"));
    setAccessibleDescription(tr("Press a shortcut to inspect it. Arrow keys move between keys, Enter selects, Escape clears."));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* stack = new QVBoxLayout(this);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(4);
    auto addRow = [this, stack](std::initializer_list<Qt::Key> keys) {
        auto* row = new QHBoxLayout;
        row->setSpacing(5);
        stack->addLayout(row);
        QList<Button*> buttons;
        for (const auto key : keys) {
            auto* button = new MapKey(key, this);
            button->setCheckable(true);
            button->setFocusPolicy(Qt::ClickFocus);
            button->setProperty("key", static_cast<int>(key));
            button->installEventFilter(this);
            connect(button, &Button::clicked, this, [this, key] {
                setSelectedKey(selected_ == key ? Qt::Key_unknown : key);
            });
            const bool wide = key == Qt::Key_Shift || key == Qt::Key_Return || key == Qt::Key_Control || key == Qt::Key_Meta;
            row->addWidget(button, key == Qt::Key_Space ? 25 : wide ? 16 : 10);
            keys_.insert(key, button);
            buttons.append(button);
        }
        rows_.append(buttons);
    };
    if (mode == Layout::Compact) {
        addRow({Qt::Key_1, Qt::Key_2, Qt::Key_3, Qt::Key_4, Qt::Key_5, Qt::Key_6, Qt::Key_7, Qt::Key_8, Qt::Key_9, Qt::Key_0});
        addRow({Qt::Key_Q, Qt::Key_W, Qt::Key_E, Qt::Key_R, Qt::Key_T, Qt::Key_Y, Qt::Key_U, Qt::Key_I, Qt::Key_O, Qt::Key_P});
        addRow({Qt::Key_A, Qt::Key_S, Qt::Key_D, Qt::Key_F, Qt::Key_G, Qt::Key_H, Qt::Key_J, Qt::Key_K, Qt::Key_L});
        addRow({Qt::Key_Shift, Qt::Key_Z, Qt::Key_X, Qt::Key_C, Qt::Key_V, Qt::Key_B, Qt::Key_N, Qt::Key_M, Qt::Key_Return});
        addRow({Qt::Key_Control, Qt::Key_Meta, Qt::Key_Alt, Qt::Key_Space, Qt::Key_Left, Qt::Key_Up, Qt::Key_Down, Qt::Key_Right});
    } else {
        addRow({Qt::Key_Escape, Qt::Key_F1, Qt::Key_F2, Qt::Key_F3, Qt::Key_F4, Qt::Key_F5, Qt::Key_F6,
                Qt::Key_F7, Qt::Key_F8, Qt::Key_F9, Qt::Key_F10, Qt::Key_F11, Qt::Key_F12, Qt::Key_Delete});
        addRow({Qt::Key_QuoteLeft, Qt::Key_1, Qt::Key_2, Qt::Key_3, Qt::Key_4, Qt::Key_5, Qt::Key_6,
                Qt::Key_7, Qt::Key_8, Qt::Key_9, Qt::Key_0, Qt::Key_Minus, Qt::Key_Equal, Qt::Key_Backspace});
        addRow({Qt::Key_Tab, Qt::Key_Q, Qt::Key_W, Qt::Key_E, Qt::Key_R, Qt::Key_T, Qt::Key_Y, Qt::Key_U,
                Qt::Key_I, Qt::Key_O, Qt::Key_P, Qt::Key_BracketLeft, Qt::Key_BracketRight, Qt::Key_Backslash});
        addRow({Qt::Key_CapsLock, Qt::Key_A, Qt::Key_S, Qt::Key_D, Qt::Key_F, Qt::Key_G, Qt::Key_H,
                Qt::Key_J, Qt::Key_K, Qt::Key_L, Qt::Key_Semicolon, Qt::Key_Apostrophe, Qt::Key_Return});
        addRow({Qt::Key_Shift, Qt::Key_Z, Qt::Key_X, Qt::Key_C, Qt::Key_V, Qt::Key_B, Qt::Key_N, Qt::Key_M,
                Qt::Key_Comma, Qt::Key_Period, Qt::Key_Slash, Qt::Key_Up, Qt::Key_End});
        addRow({Qt::Key_Control, Qt::Key_Meta, Qt::Key_Alt, Qt::Key_Space, Qt::Key_Home, Qt::Key_PageUp,
                Qt::Key_PageDown, Qt::Key_Left, Qt::Key_Down, Qt::Key_Right});
    }
    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 8, 0, 0);
    footer->setSpacing(8);
    mutedText(*status_);
    status_->setWordWrap(true);
    status_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    footer->addWidget(status_, 1);
    footer->addWidget(clear_);
    stack->addLayout(footer);
    rows_.first().first()->setFocusPolicy(Qt::StrongFocus);
    setFocusProxy(rows_.first().first());
    connect(clear_, &Button::clicked, this, &KeyboardMap::clearSelection);
    connect(clear_, &Button::clicked, this, &KeyboardMap::clearRequested);
    refresh();
}

void KeyboardMap::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int gap = std::clamp(window()->width() / 200, 2, 5);
    for (int i = 0; i < rows_.size(); ++i) {
        auto* row = layout()->itemAt(i)->layout();
        if (row->spacing() != gap) row->setSpacing(gap);
        if (layoutMode_ == Layout::Compact && i == 2) {
            const int inset = width() / 20;
            row->setContentsMargins(inset, 0, inset, 0);
        }
    }
}

void KeyboardMap::setShortcuts(const QList<ShortcutEntry>& shortcuts) {
    shortcuts_ = shortcuts;
    for (auto it = keys_.cbegin(); it != keys_.cend(); ++it) {
        QStringList labels;
        for (const auto& entry : shortcuts)
            if (containsKey(entry, it.key())) labels.append(entry.label);
        const auto description = labels.isEmpty() ? tr("Unbound") : labels.join(QStringLiteral(", "));
        it.value()->setAccessibleDescription(description);
        it.value()->setToolTip(keyLabel(it.key()) + QStringLiteral(" · ") + description);
        it.value()->setProperty("bound", !labels.isEmpty());
        it.value()->update();
    }
    refresh();
}

Button* KeyboardMap::keyButton(Qt::Key key) const { return keys_.value(key); }

void KeyboardMap::setSelectedKey(Qt::Key key) {
    if (key != Qt::Key_unknown && !keys_.contains(key)) return;
    const bool changed = selected_ != key;
    selected_ = key;
    preview_ = {};
    refresh();
    if (changed) emit selectedKeyChanged(key);
}

void KeyboardMap::clearSelection() { setSelectedKey(Qt::Key_unknown); }

void KeyboardMap::setPreview(const QKeySequence& sequence) {
    if (preview_ == sequence) return;
    preview_ = sequence;
    refresh();
}

void KeyboardMap::refresh() {
    const auto inspect = hovered_ != Qt::Key_unknown ? hovered_ : selected_;
    QList<const ShortcutEntry*> related;
    for (const auto& entry : std::as_const(shortcuts_))
        if (inspect != Qt::Key_unknown && containsKey(entry, inspect)) related.append(&entry);
    for (auto it = keys_.cbegin(); it != keys_.cend(); ++it) {
        const bool primary = preview_.isEmpty() ? it.key() == inspect : containsKey(preview_, it.key());
        const bool partner = preview_.isEmpty() && std::any_of(related.cbegin(), related.cend(),
            [key = it.key()](const auto* entry) { return containsKey(*entry, key); });
        auto* button = it.value();
        button->setChecked(it.key() == selected_);
        button->setVariant(primary ? Variant::Default : partner ? Variant::Secondary :
                           button->property("bound").toBool() ? Variant::Outline : Variant::Ghost);
    }
    if (!preview_.isEmpty()) {
        QString label = preview_.toString(QKeySequence::PortableText);
        for (const auto& entry : std::as_const(shortcuts_)) {
            if (entry.sequence != preview_ && !entry.alternatives.contains(preview_)) continue;
            label += QStringLiteral(" · ") + entry.label;
            break;
        }
        status_->setText(label);
    } else if (inspect == Qt::Key_unknown) status_->setText(tr("Click a key or press a shortcut with the map focused."));
    else if (related.size() == 1) status_->setText(tr("%1 · 1 matching shortcut").arg(keyLabel(inspect)));
    else status_->setText(tr("%1 · %2 matching shortcuts").arg(keyLabel(inspect)).arg(related.size()));
    clear_->setEnabled(layoutMode_ == Layout::Compact || selected_ != Qt::Key_unknown || !preview_.isEmpty());
}

bool KeyboardMap::eventFilter(QObject* watched, QEvent* event) {
    auto* button = qobject_cast<Button*>(watched);
    if (!button) return QWidget::eventFilter(watched, event);
    const auto key = static_cast<Qt::Key>(button->property("key").toInt());
    switch (event->type()) {
    case QEvent::FocusIn:
        if (focusProxy() != button) {
            if (auto* previous = focusProxy()) previous->setFocusPolicy(Qt::ClickFocus);
            button->setFocusPolicy(Qt::StrongFocus);
            setFocusProxy(button);
        }
        [[fallthrough]];
    case QEvent::Enter:
        if (layoutMode_ == Layout::Compact) break;
        hovered_ = key;
        refresh();
        break;
    case QEvent::FocusOut:
        for (auto* cap : std::as_const(keys_)) cap->setDown(false);
        [[fallthrough]];
    case QEvent::Leave:
        if (hovered_ == key) {
            hovered_ = Qt::Key_unknown;
            refresh();
        }
        break;
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ShortcutOverride: {
        auto* press = static_cast<QKeyEvent*>(event);
        const int code = press->key();
        if (code == Qt::Key_Tab || code == Qt::Key_Backtab) break;
        if (press->modifiers() == Qt::NoModifier) {
            if (code == Qt::Key_Return || code == Qt::Key_Enter || code == Qt::Key_Space) break;
            if (event->type() == QEvent::KeyPress && code >= Qt::Key_Left && code <= Qt::Key_Down) {
                const int dx = (code == Qt::Key_Right) - (code == Qt::Key_Left);
                const int dy = (code == Qt::Key_Down) - (code == Qt::Key_Up);
                for (qsizetype i = 0; i < rows_.size(); ++i) {
                    const auto col = rows_.at(i).indexOf(button);
                    if (col < 0) continue;
                    const auto& row = rows_.at(std::clamp<qsizetype>(i + dy, 0, rows_.size() - 1));
                    const auto next = col + (layoutDirection() == Qt::RightToLeft ? -dx : dx);
                    row.at(std::clamp<qsizetype>(next, 0, row.size() - 1))->setFocus(Qt::TabFocusReason);
                    return true;
                }
            }
        }
        if (event->type() == QEvent::ShortcutOverride) event->accept();
        else if (event->type() == QEvent::KeyPress) keyPressEvent(press);
        else keyReleaseEvent(press);
        return true;
    }
    default: break;
    }
    return QWidget::eventFilter(watched, event);
}

void KeyboardMap::keyPressEvent(QKeyEvent* event) {
    const auto key = event->keyCombination().key();
    if (event->isAutoRepeat()) return;
    hovered_ = Qt::Key_unknown;
    if (key == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        clearSelection();
        return;
    }
    if (auto* button = keyButton(key)) button->setDown(true);
    const auto sequence = chord(*event);
    if (sequence.isEmpty()) return;
    if (keyButton(key)) setSelectedKey(key);
    emit shortcutPressed(sequence);
}

void KeyboardMap::keyReleaseEvent(QKeyEvent* event) {
    if (event->isAutoRepeat()) return;
    if (auto* button = keyButton(event->keyCombination().key())) button->setDown(false);
}

ShortcutRecorder::ShortcutRecorder(QWidget* parent) : Button({}, parent) {
    setAccessibleName(tr("Record shortcut"));
    setAccessibleDescription(tr("Press to record one shortcut. Escape cancels. Backspace clears."));
    setButtonSize(ButtonSize::Sm);
    connect(this, &Button::clicked, this, [this] {
        if (recording_) cancelRecording();
        else startRecording();
    });
    refresh();
}

void ShortcutRecorder::refresh() {
    setVariant(recording_ ? Variant::Default : Variant::Outline);
    const auto value = sequence_.isEmpty() ? tr("Record shortcut") : sequence_.toString(QKeySequence::PortableText);
    const auto label = recording_ ? tr("Press keys… Esc cancels") : value;
    setToolTip(tr("Record shortcut · Backspace clears · Escape cancels"));
    setText(buttonLabel(label));
    setAccessibleName(tr("Shortcut: %1").arg(label));
}

void ShortcutRecorder::setSequence(const QKeySequence& sequence) {
    const auto next = sequence.isEmpty() ? QKeySequence() : QKeySequence(sequence[0]);
    const bool changed = sequence_ != next;
    sequence_ = next;
    const bool wasRecording = std::exchange(recording_, false);
    refresh();
    if (wasRecording) emit recordingChanged(false);
    if (changed) emit sequenceChanged(next);
}

void ShortcutRecorder::startRecording() {
    if (recording_ || !isEnabled()) return;
    setFocus(Qt::OtherFocusReason);
    recording_ = true;
    refresh();
    emit recordingChanged(true);
}

void ShortcutRecorder::cancelRecording() {
    if (!recording_) return;
    recording_ = false;
    refresh();
    emit recordingChanged(false);
}

void ShortcutRecorder::clear() { setSequence({}); }

bool ShortcutRecorder::event(QEvent* event) {
    if (event->type() == QEvent::Hide || (event->type() == QEvent::EnabledChange && !isEnabled())) cancelRecording();
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
        const auto* press = static_cast<QKeyEvent*>(event);
        const auto key = press->key();
        const bool erase = press->modifiers() == Qt::NoModifier && (key == Qt::Key_Backspace || key == Qt::Key_Delete);
        if (recording_ || erase) {
            event->accept();
            if (event->type() == QEvent::ShortcutOverride || press->isAutoRepeat()) return true;
            if (erase) clear();
            else if (key == Qt::Key_Escape && press->modifiers() == Qt::NoModifier) cancelRecording();
            else if (const auto sequence = chord(*press); !sequence.isEmpty()) setSequence(sequence);
            return true;
        }
    }
    return Button::event(event);
}

void ShortcutRecorder::focusOutEvent(QFocusEvent* event) {
    cancelRecording();
    Button::focusOutEvent(event);
}

namespace {

void paintBinding(QPainter& painter, const Theme& theme, const QRect& rect, const QString& text) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(detail::ringColor(theme, Role::Border));
    painter.setBrush(detail::ringColor(theme, Role::Background));
    painter.drawRoundedRect(QRectF(rect).adjusted(.5, .5, -.5, -.5), 4, 4);
    painter.setPen(detail::ringColor(theme, Role::MutedForeground));
    painter.drawText(rect, Qt::AlignCenter, text);
}

} // namespace

VimKeyHint::VimKeyHint(const QString& keys, QWidget* parent) : Kbd(keys, parent) {
    setFont(textFont(font(), 11, QFont::DemiBold));
    monospace(*this);
    setFixedHeight(21);
    if (keys.isEmpty()) hide();
}

void VimKeyHint::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    paintBinding(painter, detail::ringTheme(*this), rect(), text());
}

void VimKeyHint::setKeys(const QString& keys) {
    setText(keys);
    setAccessibleName(keys);
    setVisible(enabled_ && !keys.isEmpty());
}

void VimKeyHint::setVimEnabled(bool enabled) {
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    setVisible(enabled_ && !keys().isEmpty());
}

VimIndicator::VimIndicator(QWidget* parent)
    : QWidget(parent), modeLabel_(new Badge({}, this)), prefix_(new VimKeyHint({}, this)),
      problem_(new Badge({}, this)), choices_(new QWidget(this)) {
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    setFocusPolicy(Qt::StrongFocus);
    detail::setAccess(*this, detail::Access::Group);
    new detail::FocusRing(*this);
    auto* row = new detail::ToolRow(this);
    row->setSpacing(4);
    auto* grid = new QGridLayout(choices_);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(4);
    row->addWidget(modeLabel_);
    row->addWidget(prefix_);
    row->addWidget(choices_);
    row->addWidget(problem_);
    choices_->hide();
    modeLabel_->setFont(textFont(modeLabel_->font(), 11, QFont::DemiBold));
    monospace(*modeLabel_);
    problem_->setVariant(Variant::Destructive);
    problem_->hide();
    refresh();
}

void VimIndicator::refresh() {
    QString name;
    switch (mode_) {
    case Mode::Normal: name = QStringLiteral("NORMAL"); break;
    case Mode::Insert: name = QStringLiteral("INSERT"); break;
    case Mode::Visual: name = QStringLiteral("VISUAL"); break;
    case Mode::Command: name = QStringLiteral("COMMAND"); break;
    }
    modeLabel_->setText(name);
    modeLabel_->setVariant(mode_ == Mode::Normal ? Variant::Secondary : Variant::Default);
    setAccessibleName(tr("Vim mode: %1").arg(name));
    setAccessibleDescription(problem().isEmpty() ? pending() : problem());
}

void VimIndicator::setMode(Mode mode) {
    if (mode_ == mode) return;
    mode_ = mode;
    setPending({});
    emit modeChanged(mode);
}

QString VimIndicator::pending() const { return prefix_->keys(); }
QString VimIndicator::problem() const { return problem_->text(); }

void VimIndicator::setProblem(const QString& message) {
    problem_->setText(message);
    problem_->setVisible(!message.isEmpty());
    refresh();
}

void VimIndicator::setPending(const QString& prefix, const QList<VimHint>& hints) {
    prefix_->setKeys(prefix);
    hints_ = prefix.isEmpty() ? QList<VimHint>() : hints;
    auto* grid = static_cast<QGridLayout*>(choices_->layout());
    while (auto* item = grid->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    choices_->setAccessibleName(tr("After %1").arg(prefix));
    const int columns = hints_.size() > 4 ? 2 : 4;
    for (const auto& hint : std::as_const(hints_)) {
        auto* button = smallButton(choices_, {}, hint.keys + QStringLiteral("  ") + hint.label);
        auto* contents = new QHBoxLayout(button);
        contents->setContentsMargins(5, 0, 5, 0);
        contents->setSpacing(4);
        contents->addWidget(new VimKeyHint(hint.keys, button));
        auto* label = new Label(hint.label, button);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setFont(textFont(label->font(), 12, QFont::Medium));
        contents->addWidget(label);
        button->setMinimumWidth(contents->sizeHint().width());
        const int i = grid->count();
        grid->addWidget(button, i / columns, i % columns);
        connect(button, &Button::clicked, this, [this, keys = hint.keys] {
            setPending({});
            emit hintActivated(keys);
        });
    }
    choices_->setVisible(!hints_.isEmpty());
    refresh();
}

void VimIndicator::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (!pending().isEmpty()) setPending({});
        else setMode(Mode::Normal);
        return;
    }
    const auto sequence = chord(*event);
    for (const auto& hint : std::as_const(hints_)) {
        if (hint.keys.isEmpty()) continue;
        if (hint.keys == event->text() || (!sequence.isEmpty() && hint.keys == sequence.toString())) {
            const auto keys = hint.keys;
            setPending({});
            emit hintActivated(keys);
            return;
        }
    }
    if (pending().isEmpty() && event->modifiers() == Qt::NoModifier && mode_ == Mode::Normal) {
        if (event->key() == Qt::Key_I) return setMode(Mode::Insert);
        if (event->key() == Qt::Key_V) return setMode(Mode::Visual);
    }
    QWidget::keyPressEvent(event);
}

namespace detail {

namespace {

class Segments final : public QWidget {
public:
    Segments(Select* chooser, QWidget* parent) : QWidget(parent) {
        setAccessibleName(chooser->accessibleName());
        auto* outside = new QVBoxLayout(this);
        outside->setContentsMargins(3, 3, 3, 3);
        auto* row = new ToolRow;
        row->setSpacing(0);
        outside->addLayout(row);
        auto* group = new QButtonGroup(this);
        for (int i = 0; i < chooser->count(); ++i) {
            auto* button = new Button(buttonLabel(chooser->itemText(i)), this);
            button->setCheckable(true);
            button->setButtonSize(ButtonSize::Xs);
            button->setFixedHeight(26);
            button->setVariant(Variant::Ghost);
            connect(button, &Button::toggled, button, [button](bool on) {
                button->setVariant(on ? Variant::Outline : Variant::Ghost);
            });
            group->addButton(button, i);
            row->addWidget(button);
        }
        connect(group, &QButtonGroup::idClicked, chooser, &Select::setCurrentIndex);
        auto select = [group](int i) { if (auto* button = group->button(i)) button->setChecked(true); };
        connect(chooser, &Select::currentIndexChanged, group, select);
        select(chooser->currentIndex());
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const auto& theme = ringTheme(*this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(ringColor(theme, Role::Muted));
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(rect(), theme.radius(), theme.radius());
    }
};

// Only the disclosed row needs an editor: it stays selectable plain text and
// moves with its summary instead of consuming a separate pane below the list.
class DirectoryDelegate final : public QStyledItemDelegate {
public:
    DirectoryDelegate(ListView* view, bool shortcuts)
        : QStyledItemDelegate(view), view_(view), shortcuts_(shortcuts),
          right_(werkIcon("chevron-right")), down_(werkIcon("chevron-down")) {}

    static constexpr int categoryRole = Qt::UserRole + 20;
    QPersistentModelIndex open;
    int detailsHeight = 0;

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        int h = rowData(index, RowRole::Heading).toBool() ? 22 : 31;
        if (index == open) h += detailsHeight;
        if (index.row() + 1 < index.model()->rowCount()) h += 2;
        return {1, h};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto& theme = ringTheme(*view_);
        const auto muted = ringColor(theme, Role::MutedForeground);
        const auto title = index.data().toString();
        const auto summary = option.rect.adjusted(0, 0, 0, 31 - option.rect.height());
        const auto font = textFont(view_->font(), 12);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (rowData(index, RowRole::Heading).toBool()) {
            painter->setPen(muted);
            painter->setFont(textFont(font, 11, QFont::DemiBold));
            painter->drawText(option.rect.adjusted(7, 3, -7, 0), Qt::AlignVCenter | Qt::AlignLeading, title);
            painter->restore();
            return;
        }
        const bool accent = index == open || option.state.testFlag(QStyle::State_MouseOver);
        const bool focus = option.state.testFlag(QStyle::State_HasFocus) && !quietFocus();
        if (accent || focus) {
            const auto radius = std::max(0., double(theme.radius()) - 3.);
            painter->setPen(focus ? ringColor(theme, Role::Ring) : QColor(Qt::transparent));
            painter->setBrush(accent ? ringColor(theme, Role::Accent) : QColor(Qt::transparent));
            painter->drawRoundedRect(QRectF(summary).adjusted(.5, .5, -.5, -.5), radius, radius);
        }
        auto line = summary.adjusted(7, 0, -7, 0);
        auto code = textFont(font, shortcuts_ ? 11 : 12, QFont::DemiBold);
        code.setFamily(inlineCodeFontFamily());
        const auto trailing = rowData(index, RowRole::TrailingText).toString();
        if (shortcuts_) {
            const QFontMetrics fm(code);
            const int width = std::min(fm.horizontalAdvance(trailing) + 12, line.width() / 2);
            const QRect key(line.right() - width + 1, line.top() + 5, width, 21);
            painter->setFont(code);
            paintBinding(*painter, theme, key, fm.elidedText(trailing, Qt::ElideRight, width - 8));
            line.setRight(key.left() - 9);
        } else {
            const QRect icon(line.right() - 13, line.top() + 8, 14, 14);
            painter->setOpacity(.65);
            (index == open ? down_ : right_).paint(painter, icon);
            painter->setOpacity(1);
            const auto width = std::min(QFontMetrics(font).horizontalAdvance(trailing), line.width() / 3);
            const QRect label(icon.left() - 8 - width, line.top(), width, line.height());
            painter->setPen(muted);
            painter->setFont(font);
            painter->drawText(label, Qt::AlignVCenter | Qt::AlignTrailing,
                              QFontMetrics(font).elidedText(trailing, Qt::ElideRight, width));
            line.setRight(label.left() - 9);
        }
        painter->setFont(shortcuts_ ? textFont(font, 12, QFont::Medium) : code);
        painter->setPen(ringColor(theme, accent ? Role::AccentForeground : Role::Foreground));
        const auto fm = painter->fontMetrics();
        painter->drawText(line, Qt::AlignVCenter | Qt::AlignLeading, fm.elidedText(title, Qt::ElideRight, line.width()));
        if (shortcuts_) {
            line.setLeft(line.left() + fm.horizontalAdvance(title) + 8);
            painter->setFont(font);
            painter->setPen(muted);
            if (line.width() > 0) painter->drawText(line, Qt::AlignVCenter | Qt::AlignLeading,
                QFontMetrics(font).elidedText(index.data(categoryRole).toString(), Qt::ElideRight, line.width()));
        }
        painter->restore();
    }
private:
    ListView* view_;
    bool shortcuts_;
    QIcon right_, down_;
};

class DirectoryView final : public ListView {
public:
    DirectoryView(QWidget* owner, bool shortcuts)
        : ListView(owner), rows_(new DirectoryDelegate(this, shortcuts)), details_(new Textarea(viewport())) {
        setCompact(true);
        setItemDelegate(rows_);
        setUniformItemSizes(false);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        details_->setProperty("shadcnEmbedded", true);
        details_->setReadOnly(true);
        details_->setFont(textFont(font(), 12));
        details_->setMinimumHeight(0);
        details_->setTabChangesFocus(true);
        details_->setFrameShape(QFrame::NoFrame);
        details_->document()->setDocumentMargin(0);
        details_->hide();
    }
    QSize sizeHint() const override {
        int height = 0;
        // Small snapshots show all rows. Large supplied directories stay scrollable.
        for (int i = 0; model() && i < std::min(12, model()->rowCount()); ++i)
            height += rows_->sizeHint({}, model()->index(i, 0)).height();
        return {320, height};
    }
    QSize minimumSizeHint() const override { return {0, std::min(31, sizeHint().height())}; }
    void disclose(const QModelIndex& index, const QString& text) {
        rows_->open = index;
        details_->setAccessibleName(index.data().toString());
        details_->setPlainText(text);
        updateDetails();
        viewport()->update();
        updateGeometry();
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        ListView::resizeEvent(event);
        if (rows_->open.isValid() && rows_->detailsHeight) updateDetails();
    }
    void scrollContentsBy(int dx, int dy) override {
        ListView::scrollContentsBy(dx, dy);
        positionDetails();
    }
private:
    void updateDetails() {
        int height = 0;
        if (rows_->open.isValid() && !details_->document()->isEmpty()) {
            const auto bounds = details_->fontMetrics().boundingRect(0, 0, std::max(1, viewport()->width() - 16), 0,
                Qt::TextWordWrap | Qt::TextWrapAnywhere, details_->toPlainText());
            height = std::clamp(bounds.height() + 12, 30, 100);
        }
        if (height || rows_->detailsHeight) {
            rows_->detailsHeight = height;
            doItemsLayout();
            updateGeometry();
        }
        details_->setVisible(height > 0);
        positionDetails();
    }
    void positionDetails() {
        if (!rows_->open.isValid() || !rows_->detailsHeight) return;
        const auto item = visualRect(rows_->open);
        details_->setGeometry(item.left() + 8, item.top() + 37, std::max(1, item.width() - 16), rows_->detailsHeight - 12);
    }
    DirectoryDelegate* rows_;
    Textarea* details_;
};

} // namespace

// Shared chrome and keyboard handling for the three directories. Model rows carry
// stable source indexes; headings never participate in activation or filtering.
class DeveloperList final : public QObject {
public:
    enum class Kind { Shortcuts, Ports, Tools };
    DeveloperList(QWidget* owner, const QString& title, const QString& placeholder, const QString& groupName, Kind kind)
        : QObject(owner), filter(new Input(owner)), chooser(new Select(owner)), row(new ToolRow),
          view(new DirectoryView(owner, kind == Kind::Shortcuts)), model(new QStandardItemModel(this)) {
        auto* layout = new QVBoxLayout(owner);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);
        if (kind != Kind::Shortcuts) {
            auto* header = new ToolRow;
            header->addWidget(new IconLabel(kind == Kind::Ports ? "globe" : "wrench", owner));
            auto* heading = new Label(title, owner);
            heading->setFont(textFont(heading->font(), 14, QFont::DemiBold));
            header->addWidget(heading);
            subtitle = new Label({}, owner);
            mutedText(*subtitle);
            subtitle->hide();
            header->addWidget(subtitle);
            header->addStretch();
            count = new Badge({}, owner);
            count->setVariant(Variant::Secondary);
            header->addWidget(count);
            layout->addLayout(header);
        }
        owner->setAccessibleName(title);
        owner->setFocusProxy(filter);
        filter->setAccessibleName(placeholder);
        filter->setPlaceholderText(placeholder);
        filter->setFont(textFont(filter->font(), 12));
        auto* clear = filter->addAction(werkIcon("x"), QLineEdit::TrailingPosition);
        clear->setText(tr("Clear search"));
        clear->setVisible(false);
        connect(clear, &QAction::triggered, filter, &Input::clear);
        connect(filter, &Input::textChanged, clear, [clear](const QString& text) { clear->setVisible(!text.isEmpty()); });
        chooser->setAccessibleName(groupName);
        chooser->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        chooser->setFont(textFont(chooser->font(), 12, QFont::Medium));
        chooser->setMaximumWidth(220);
        row->addWidget(filter, 1);
        row->addWidget(chooser);
        layout->addLayout(row);
        view->setAccessibleName(title);
        view->setModel(model);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        layout->addWidget(view, 1);
        filter->installEventFilter(this);
        view->installEventFilter(this);
        view->viewport()->installEventFilter(this);
        connect(view, &ListView::clicked, this, [this](const QModelIndex& index) {
            if (const int source = sourceIndex(index); source >= 0) activate(source);
        });
        connect(view, &ListView::entered, this, [this](const QModelIndex& index) {
            if (preview) preview(sourceIndex(index));
        });
        connect(view, &ListView::viewportEntered, this, [this] { if (preview) preview(-1); });
        connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
            if (preview && view->hasFocus() && index.isValid()) preview(sourceIndex(index));
        });
    }

    void setGroups(const QStringList& groups, const QString& all) {
        const auto previous = group();
        const QSignalBlocker blocker(chooser);
        chooser->clear();
        chooser->addItem(all, QString());
        for (const auto& name : groups) chooser->addItem(name, name);
        chooser->setCurrentIndex(std::max(0, chooser->findData(previous)));
        delete segments;
        segments = nullptr;
        // Keep a drop-down for shortcuts and for large externally supplied catalogs.
        const bool tabs = count && !groups.isEmpty() && groups.size() <= 6;
        chooser->setVisible(!groups.isEmpty() && !tabs);
        if (tabs) {
            segments = new Segments(chooser, chooser->parentWidget());
            row->addWidget(segments);
        }
    }

    QString group() const { return chooser->currentData().toString(); }

    void setGroup(const QString& name) {
        const int i = chooser->findData(name);
        if (i >= 0) chooser->setCurrentIndex(i);
    }

    void reset() {
        indexes.clear();
        model->clear();
    }

    void heading(const QString& title) {
        auto* item = new QStandardItem(title);
        item->setFlags(Qt::NoItemFlags);
        item->setData(true, static_cast<int>(RowRole::Heading));
        model->appendRow(item);
    }

    void add(int index, const QString& title, const QString& description, const QString& trailing,
             const QString& category = {}) {
        auto* item = new QStandardItem(title);
        item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        item->setData(index, Qt::UserRole);
        item->setData(description.simplified(), static_cast<int>(RowRole::Description));
        item->setData(trailing, static_cast<int>(RowRole::TrailingText));
        item->setData(category, DirectoryDelegate::categoryRole);
        item->setToolTip(Qt::convertFromPlainText(description));
        item->setAccessibleText(trailing.isEmpty() ? title : title + QStringLiteral(", ") + trailing);
        item->setAccessibleDescription(description);
        indexes.append(index);
        model->appendRow(item);
    }

    void select(int source, const QString& text = {}) {
        if (source < 0) {
            view->disclose({}, {});
            view->clearSelection();
            return;
        }
        for (int i = 0; i < model->rowCount(); ++i) {
            const auto index = model->index(i, 0);
            if (sourceIndex(index) == source) {
                view->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
                view->disclose(index, text);
                view->scrollTo(index);
                return;
            }
        }
    }

    Input* filter;
    Select* chooser;
    ToolRow* row;
    DirectoryView* view;
    QStandardItemModel* model;
    Segments* segments = nullptr;
    QLabel* subtitle = nullptr;
    Badge* count = nullptr;
    QList<int> indexes;
    std::function<void(int)> activate;
    std::function<void(int)> preview;

private:
    static int sourceIndex(const QModelIndex& index) {
        return index.flags().testFlag(Qt::ItemIsSelectable) ? index.data(Qt::UserRole).toInt() : -1;
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (preview && ((watched == view->viewport() && event->type() == QEvent::Leave) ||
                        (watched == view && event->type() == QEvent::FocusOut))) preview(-1);
        if (event->type() != QEvent::KeyPress) return false;
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool enter = key->key() == Qt::Key_Enter || key->key() == Qt::Key_Return;
        if (watched == filter) {
            if (key->key() == Qt::Key_Escape && !filter->text().isEmpty()) {
                filter->clear();
                return true;
            }
            if ((enter || key->key() == Qt::Key_Down) && !indexes.isEmpty()) {
                view->setFocus(Qt::TabFocusReason);
                const int first = indexes.first();
                select(first);
                if (enter) activate(first);
                return true;
            }
        } else if (watched == view) {
            if (enter || key->key() == Qt::Key_Space) {
                const int index = sourceIndex(view->currentIndex());
                if (index >= 0) activate(index);
                else if (!indexes.isEmpty()) activate(indexes.first());
                return true;
            }
            if (key->key() == Qt::Key_Escape) {
                activate(-1);
                filter->setFocus(Qt::ShortcutFocusReason);
                return true;
            }
        }
        return false;
    }
};

} // namespace detail

namespace {

QStringList words(const QString& query) {
    return query.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

bool includesAll(const QString& text, const QStringList& terms) {
    return std::all_of(terms.cbegin(), terms.cend(), [&text](const auto& word) {
        return text.contains(word, Qt::CaseInsensitive);
    });
}

QString portProcess(const PortEntry& port) {
    if (!port.processName.isEmpty()) return port.processName;
    return port.pid < 0 ? PortList::tr("Unknown process") : PortList::tr("PID %1").arg(port.pid);
}

QString portAddress(const PortEntry& port) {
    auto address = port.bindAddress;
    if (address.contains(QLatin1Char(':')) && !address.startsWith(QLatin1Char('[')))
        address = QLatin1Char('[') + address + QLatin1Char(']');
    return address + QLatin1Char(':') + QString::number(port.port);
}

QString portDetails(const PortEntry& port) {
    const auto pid = port.pid < 0 ? PortList::tr("Unknown") : QString::number(port.pid);
    const auto owner = port.ownedByPlace ? PortList::tr("This checkout") : PortList::tr("Other");
    return PortList::tr("%1 · %2 · %3\n%4 · PID %5\n%6")
        .arg(portAddress(port), port.protocol, owner, portProcess(port), pid, port.command).trimmed();
}

// Werk's tool-groups.ts groups verb_subject names by up to two subject words.
const QStringList& verbs() {
    static const auto names = words(QStringLiteral(
        "list search find query get read fetch describe create add save update edit set patch prepare "
        "upload download send start stop delete remove archive unarchive cancel"));
    return names;
}

QStringList toolWords(QString name) {
    static const QRegularExpression camel(QStringLiteral("([a-z0-9])([A-Z])"));
    static const QRegularExpression separators(QStringLiteral("[^A-Za-z0-9]+"));
    return name.replace(camel, QStringLiteral("\\1_\\2")).toLower().split(separators, Qt::SkipEmptyParts);
}

QString toolSubject(const QString& name) {
    const auto tokens = toolWords(name);
    const auto start = tokens.size() > 1 && verbs().contains(tokens.first()) ? 1 : 0;
    static const auto stops = words(QStringLiteral("from to for with by of in on via and or as upload download"));
    static const QRegularExpression plural(QStringLiteral("(ses|xes|zes|ches|shes)$"));
    static const QRegularExpression singular(QStringLiteral("(us|is|ous|ss)$"));
    QStringList kept;
    for (int i = start; i < tokens.size() && kept.size() < 2; ++i) {
        auto part = tokens.at(i);
        if (i > start && stops.contains(part)) break;
        if (part.size() > 4 && part.endsWith(u"ies")) part = part.chopped(3) + QLatin1Char('y');
        else if (part.size() > 4 && part.contains(plural)) part.chop(2);
        else if (part.size() > 3 && part.endsWith(QLatin1Char('s')) && !part.contains(singular)) part.chop(1);
        kept.append(part);
    }
    auto label = kept.join(QLatin1Char(' '));
    if (!label.isEmpty()) label[0] = label.at(0).toUpper();
    return label;
}

QString kindLabel(qsizetype rank) {
    if (rank < 0) return ToolList::tr("Tool");
    const auto& verb = verbs().at(rank);
    if (rank < 8 || verb == u"download") return ToolList::tr("Reads");
    if (verb == u"delete" || verb == u"remove" || verb == u"archive" || verb == u"cancel" || verb == u"stop")
        return ToolList::tr("Removes");
    return ToolList::tr("Writes");
}

} // namespace

ShortcutList::ShortcutList(QWidget* parent)
    : QWidget(parent), list_(new detail::DeveloperList(this, tr("Keyboard shortcuts"), tr("Filter shortcuts"),
                                                    tr("Shortcut category"), detail::DeveloperList::Kind::Shortcuts)) {
    clear_ = smallButton(this, tr("Clear"), tr("Clear shortcut filters"));
    list_->row->addWidget(clear_);
    list_->activate = [this](int index) {
        const auto id = index >= 0 ? shortcuts_.at(index).id : QString();
        setSelectedId(selected_ == id ? QString() : id);
    };
    list_->preview = [this](int index) { preview(index); };
    connect(clear_, &Button::clicked, this, &ShortcutList::clearFilters);
    connect(list_->filter, &Input::textChanged, this, &ShortcutList::refresh);
    connect(list_->chooser, &Select::currentIndexChanged, this, &ShortcutList::refresh);
    setShortcuts({});
}

ListView& ShortcutList::view() const { return *list_->view; }
Input& ShortcutList::filterInput() const { return *list_->filter; }
QString ShortcutList::filter() const { return filterInput().text(); }
void ShortcutList::setFilter(const QString& text) { filterInput().setText(text); }
QString ShortcutList::category() const { return list_->group(); }
void ShortcutList::setCategory(const QString& category) { list_->setGroup(category); }

void ShortcutList::setShortcuts(const QList<ShortcutEntry>& shortcuts) {
    shortcuts_ = shortcuts;
    QStringList categories;
    for (const auto& entry : shortcuts)
        if (!entry.category.isEmpty() && !categories.contains(entry.category)) categories.append(entry.category);
    list_->setGroups(categories, tr("All categories"));
    refresh();
}

void ShortcutList::setKeyFilter(Qt::Key key) {
    if (key == key_) return;
    key_ = key;
    if (!selected_.isEmpty()) setSelectedId({});
    refresh();
}

void ShortcutList::setClearButtonVisible(bool visible) { clear_->setVisible(visible); }

void ShortcutList::clearFilters() {
    {
        const QSignalBlocker text(list_->filter);
        const QSignalBlocker category(list_->chooser);
        list_->filter->clear();
        list_->chooser->setCurrentIndex(0);
    }
    key_ = Qt::Key_unknown;
    refresh();
    setSelectedId({});
    emit filtersCleared();
}

QStringList ShortcutList::visibleIds() const {
    QStringList ids;
    for (const auto index : std::as_const(list_->indexes)) ids.append(shortcuts_.at(index).id);
    return ids;
}

void ShortcutList::refresh() {
    list_->reset();
    const auto terms = words(filter());
    const auto active = category();
    QStringList groups;
    QHash<QString, QList<int>> sections;
    for (int i = 0; i < shortcuts_.size(); ++i) {
        const auto& entry = shortcuts_.at(i);
        if (!active.isEmpty() && entry.category != active) continue;
        if (key_ != Qt::Key_unknown && !containsKey(entry, key_)) continue;
        const auto text = QStringList{entry.label, entry.description, entry.category, shortcutLabel(entry),
                                      shortcutLabel(entry, QKeySequence::PortableText)}.join(QLatin1Char(' '));
        if (!includesAll(text, terms)) continue;
        if (!sections.contains(entry.category)) groups.append(entry.category);
        sections[entry.category].append(i);
    }
    for (const auto& group : std::as_const(groups)) {
        for (const auto index : std::as_const(sections[group])) {
            const auto& entry = shortcuts_.at(index);
            const auto keys = shortcutLabel(entry, QKeySequence::PortableText);
            list_->add(index, entry.label, entry.description, keys.isEmpty() ? tr("Unbound") : keys, group);
        }
    }
    if (list_->indexes.isEmpty()) list_->heading(tr("No matching shortcuts"));
    setSelectedId(selected_);
}

void ShortcutList::setSelectedId(const QString& id) {
    int found = -1;
    for (const auto index : std::as_const(list_->indexes))
        if (!id.isEmpty() && shortcuts_.at(index).id == id) { found = index; break; }
    const auto next = found < 0 ? QString() : id;
    const bool changed = selected_ != next;
    selected_ = next;
    list_->select(found);
    preview(found);
    if (changed) emit selectedIdChanged(next);
}

void ShortcutList::preview(int index) {
    if (index < 0 && !selected_.isEmpty()) {
        for (const auto i : std::as_const(list_->indexes))
            if (shortcuts_.at(i).id == selected_) { index = i; break; }
    }
    emit previewChanged(index < 0 ? QKeySequence() : shortcuts_.at(index).sequence);
}

PortList::PortList(QWidget* parent)
    : QWidget(parent), list_(new detail::DeveloperList(this, tr("Ports"), tr("Filter ports"), tr("Port owner"),
                                                    detail::DeveloperList::Kind::Ports)),
      group_(smallToggle(this, tr("Group"), tr("Group ports by process"))) {
    group_->setVariant(ToggleVariant::Outline);
    list_->row->insertWidget(1, group_);
    list_->setGroups({tr("This checkout"), tr("Other")}, tr("All"));
    list_->activate = [this](int index) { setSelectedIndex(selected_ == index ? -1 : index); };
    connect(list_->filter, &Input::textChanged, this, &PortList::refresh);
    connect(list_->chooser, &Select::currentIndexChanged, this, &PortList::refresh);
    connect(group_, &Toggle::toggled, this, &PortList::refresh);
    refresh();
}

ListView& PortList::view() const { return *list_->view; }
Input& PortList::filterInput() const { return *list_->filter; }
QString PortList::filter() const { return filterInput().text(); }
void PortList::setFilter(const QString& text) { filterInput().setText(text); }
PortList::Scope PortList::scope() const { return static_cast<Scope>(list_->chooser->currentIndex()); }
void PortList::setScope(Scope scope) { list_->chooser->setCurrentIndex(static_cast<int>(scope)); }
bool PortList::grouped() const { return group_->isChecked(); }
void PortList::setGrouped(bool grouped) { group_->setChecked(grouped); }
QList<int> PortList::visibleIndexes() const { return list_->indexes; }

void PortList::setSnapshotLabel(const QString& label) {
    list_->subtitle->setText(label);
    list_->subtitle->setVisible(!label.isEmpty());
}

void PortList::setPorts(const QList<PortEntry>& ports) {
    const bool hadSelection = selected_ >= 0;
    selected_ = -1;
    ports_ = ports;
    refresh();
    if (hadSelection) emit selectedIndexChanged(-1);
}

void PortList::refresh() {
    list_->reset();
    const auto terms = words(filter());
    const auto owner = scope();
    QList<int> shown;
    for (int i = 0; i < ports_.size(); ++i) {
        const auto& port = ports_.at(i);
        if ((owner == Scope::Checkout && !port.ownedByPlace) || (owner == Scope::Other && port.ownedByPlace)) continue;
        if (includesAll(portDetails(port), terms)) shown.append(i);
    }
    list_->count->setText(tr("%1 / %2").arg(shown.size()).arg(ports_.size()));
    std::stable_sort(shown.begin(), shown.end(), [this](int left, int right) {
        const auto& a = ports_.at(left);
        const auto& b = ports_.at(right);
        if (grouped() && portProcess(a) != portProcess(b)) return portProcess(a) < portProcess(b);
        return a.port < b.port;
    });
    QString last;
    for (const auto index : std::as_const(shown)) {
        const auto& port = ports_.at(index);
        const auto process = portProcess(port);
        if (grouped() && process != last) list_->heading(process);
        last = process;
        const auto summary = port.protocol + QStringLiteral(" · ") + (port.ownedByPlace ? tr("This checkout") : tr("Other"));
        list_->add(index, portAddress(port), summary, process);
    }
    if (shown.isEmpty()) list_->heading(ports_.isEmpty() ? tr("No ports supplied") : tr("No matching ports"));
    setSelectedIndex(selected_);
}

void PortList::setSelectedIndex(int index) {
    if (!list_->indexes.contains(index)) index = -1;
    const bool changed = selected_ != index;
    selected_ = index;
    list_->select(index, index < 0 ? QString() : portDetails(ports_.at(index)));
    if (changed) emit selectedIndexChanged(index);
}

ToolList::ToolList(QWidget* parent)
    : QWidget(parent), list_(new detail::DeveloperList(this, tr("Tool directory"), tr("Search tools"),
                                                    tr("Tool groups"), detail::DeveloperList::Kind::Tools)) {
    list_->activate = [this](int index) {
        const auto name = index >= 0 ? tools_.at(index).name : QString();
        setSelectedName(selected_ == name ? QString() : name);
    };
    connect(list_->filter, &Input::textChanged, this, &ToolList::refresh);
    connect(list_->chooser, &Select::currentIndexChanged, this, [this] {
        refresh();
        emit groupChanged(group());
    });
    setTools({});
}

ListView& ToolList::view() const { return *list_->view; }
Input& ToolList::filterInput() const { return *list_->filter; }
QString ToolList::filter() const { return filterInput().text(); }
void ToolList::setFilter(const QString& text) { filterInput().setText(text); }
QString ToolList::group() const { return list_->group(); }
void ToolList::setGroup(const QString& group) { list_->setGroup(group); }

void ToolList::setTools(const QList<ToolEntry>& tools) {
    const auto previous = group();
    tools_ = tools;
    subjects_.clear();
    groups_.clear();
    QHash<QString, int> counts;
    for (const auto& tool : tools) {
        const auto subject = tool.group.isEmpty() ? toolSubject(tool.name) : tool.group;
        subjects_.append(subject);
        ++counts[subject];
    }
    const auto other = tr("Other");
    for (int i = 0; i < tools.size(); ++i) {
        auto& subject = subjects_[i];
        if (subject.isEmpty() || (tools.at(i).group.isEmpty() && counts.value(subject) < 2)) subject = other;
        if (!groups_.contains(subject)) groups_.append(subject);
    }
    std::sort(groups_.begin(), groups_.end(), [&counts, &other](const QString& a, const QString& b) {
        if (a == other || b == other) return a != other;
        if (counts.value(a) == counts.value(b)) return a < b;
        return counts.value(a) > counts.value(b);
    });
    if (groups_.size() == 1 && groups_.first() == other) groups_.clear();
    list_->setGroups(groups_, tr("All"));
    refresh();
    if (previous != group()) emit groupChanged(group());
}

QStringList ToolList::visibleNames() const {
    QStringList names;
    for (const auto index : std::as_const(list_->indexes)) names.append(tools_.at(index).name);
    return names;
}

void ToolList::refresh() {
    list_->reset();
    const auto active = group();
    const auto terms = words(filter().replace(QLatin1Char('_'), QLatin1Char(' ')));
    const bool sectioned = active.isEmpty() && terms.isEmpty() && groups_.size() > 1;
    struct Match { int index; qsizetype verb; bool byName; };
    QList<Match> shown;
    QHash<QString, int> counts;
    int total = 0;
    for (int i = 0; i < tools_.size(); ++i) {
        const auto& tool = tools_.at(i);
        const auto tokens = toolWords(tool.name);
        const auto name = tool.name + QLatin1Char(' ') + tokens.join(QLatin1Char(' '));
        const bool nameMatch = includesAll(name, terms);
        if (!nameMatch && !includesAll(name + QLatin1Char(' ') + tool.description, terms)) continue;
        const auto& subject = subjects_.at(i);
        ++counts[subject];
        ++total;
        if (active.isEmpty() || active == subject) shown.append({i, verbs().indexOf(tokens.value(0)), nameMatch});
    }
    list_->count->setText(tr("%1 / %2").arg(shown.size()).arg(tools_.size()));
    list_->chooser->setItemText(0, tr("All (%1)").arg(total));
    for (int i = 1; i < list_->chooser->count(); ++i) {
        const auto& subject = groups_.at(i - 1);
        list_->chooser->setItemText(i, tr("%1 (%2)").arg(subject).arg(counts.value(subject)));
        list_->chooser->setItemEnabled(i, counts.value(subject) != 0 || subject == active);
    }
    std::sort(shown.begin(), shown.end(), [this, sectioned, &terms](const Match& a, const Match& b) {
        if (sectioned && subjects_.at(a.index) != subjects_.at(b.index))
            return groups_.indexOf(subjects_.at(a.index)) < groups_.indexOf(subjects_.at(b.index));
        if (a.byName != b.byName) return a.byName;
        if (terms.isEmpty() && a.verb != b.verb) return a.verb >= 0 && (b.verb < 0 || a.verb < b.verb);
        return tools_.at(a.index).name < tools_.at(b.index).name;
    });
    for (const auto& match : std::as_const(shown)) {
        const auto& tool = tools_.at(match.index);
        list_->add(match.index, tool.name, tool.description, kindLabel(match.verb));
    }
    if (shown.isEmpty()) list_->heading(tools_.isEmpty() ? tr("No tools supplied") : tr("No matching tools"));
    setSelectedName(selected_);
}

void ToolList::setSelectedName(const QString& name) {
    int found = -1;
    for (const auto index : std::as_const(list_->indexes))
        if (!name.isEmpty() && tools_.at(index).name == name) { found = index; break; }
    const auto next = found < 0 ? QString() : name;
    const bool changed = selected_ != next;
    selected_ = next;
    list_->select(found, found < 0 ? QString() : tools_.at(found).description);
    if (changed) emit selectedNameChanged(next);
}

} // namespace shadcn
