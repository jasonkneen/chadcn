// SPDX-License-Identifier: MIT
// Design source: Werk desktop's document editor, comments, checks and review notes.
#include <shadcn/werk_editor.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/navigation.hpp>

#include "accessibility.hpp"
#include "code_font.hpp"
#include "focus_ring.hpp"
#include "kept_colour.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QFormLayout>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSet>
#include <QStandardItemModel>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cmath>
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
    const auto c = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

// QPushButton and QMenu interpret ampersands as mnemonic prefixes even when no
// shortcut is intended. Don't give user-supplied labels application shortcuts.
QString literal(QString text) { return text.replace('&', "&&"); }

QString tip(const QString& text) {
    // Qt tooltips autodetect rich text. Escape the entire value, including paths.
    return QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped());
}

void type(QWidget* widget, int px, QFont::Weight weight = QFont::Normal) {
    auto font = widget->font();
    font.setPixelSize(px);
    font.setWeight(weight);
    widget->setFont(font);
}

QLabel* plain(QWidget* parent, const QString& text, bool quiet = false) {
    auto* label = new QLabel(parent);
    type(label, quiet ? 12 : 13);
    label->setTextFormat(Qt::PlainText);
    label->setMinimumHeight(quiet ? 17 : 19);
    label->setText(text);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    label->setMinimumWidth(0);
    label->setWordWrap(true);
    if (quiet) {
        detail::keepColour(*label, *label, QPalette::WindowText, [](const QWidget& w) {
            return colour(w, Role::MutedForeground);
        });
    }
    return label;
}

Button* action(QWidget* parent, const QString& text, Variant variant = Variant::Ghost) {
    auto* button = new Button(literal(text), parent);
    type(button, 13);
    button->setButtonSize(ButtonSize::Xs);
    button->setVariant(variant);
    button->setAccessibleName(text);
    return button;
}

Button* iconAction(QWidget* parent, const char* icon, const QString& name) {
    auto* button = action(parent, {});
    button->setButtonSize(ButtonSize::Sm);
    button->setFixedSize(24, 24);
    button->setIcon(werkIcon(icon));
    button->setIconSize({14, 14});
    button->setToolTip(name);
    button->setAccessibleName(name);
    return button;
}

// Sm paints a 14px icon. Keep the compact 24px height of the editor controls.
class ChevronButton final : public Button {
public:
    ChevronButton(QWidget* parent, const QString& label, const QString& iconName) : Button(label, parent) {
        type(this, 12);
        setButtonSize(ButtonSize::Sm);
        setFixedHeight(24);
        setVariant(Variant::Ghost);
        setIcon(werkIcon(iconName));
        setIconSize({14, 14});
        setTrailingIcon(true);
    }
    QSize sizeHint() const override { return Button::sizeHint() + QSize(6, 0); }
};

class MarkToggle final : public Toggle {
public:
    MarkToggle(const QString& label, QWidget* parent) : Toggle(label, parent) {}
    QSize sizeHint() const override { return {18 + (icon().isNull() ? fontMetrics().horizontalAdvance(text()) : 14), 24}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        if (isChecked() || underMouse()) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour(*this, Role::Accent));
            const auto r = themeFor(*this).radius() * .8;
            painter.drawRoundedRect(rect(), r, r);
        }
        painter.setPen(colour(*this, Role::Foreground));
        if (icon().isNull()) painter.drawText(rect(), Qt::AlignCenter, text());
        else icon().paint(&painter, (width() - 14) / 2, (height() - 14) / 2, 14, 14);
    }
};

QHBoxLayout* row(QWidget* parent = nullptr, int spacing = 4) {
    auto* layout = new QHBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(spacing);
    return layout;
}

QVBoxLayout* column(QWidget* parent, int inset = 0, int spacing = 6) {
    auto* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(spacing);
    return layout;
}

struct Command {
    const char* id;
    const char* label;
    const char* description;
    const char* shortcut;
    const char* aliases;
};
constexpr Command commands[] = {
    {"paragraph", "Paragraph", "Plain body paragraph", "", "p text"},
    {"h1", "Heading 1", "Large section title", "#", "title"},
    {"h2", "Heading 2", "Medium section heading", "##", "subtitle"},
    {"h3", "Heading 3", "Small subsection heading", "###", ""},
    {"h4", "Heading 4", "Fourth level heading", "####", ""},
    {"h5", "Heading 5", "Fifth level heading", "#####", ""},
    {"h6", "Heading 6", "Sixth level heading", "######", ""},
    {"bullet", "Bullet list", "Simple unordered list", "-", "ul"},
    {"ordered", "Numbered list", "Ordered steps", "1.", "ol"},
    {"todo", "To-do list", "Track tasks with checkboxes", "[]", "check"},
    {"quote", "Quote / Callout", "Highlight a note or quote", ">", "blockquote"},
    {"code", "Code block", "Fenced monospace snippet", "```", "pre"},
    {"image", "Image", "Insert a supplied image", "", "img picture photo screenshot"},
    {"table", "Table", "Insert a 3×3 Markdown table", "", "grid columns"},
    {"divider", "Divider", "Horizontal section break", "---", "hr line rule"},
    {"comment", "HTML comment", "Note in Markdown source", "<!--", "note"},
};

bool inCodeBlock(const QTextBlockFormat& block) {
    return block.hasProperty(QTextFormat::BlockCodeFence) || block.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool inlineCode(const QTextCharFormat& format) {
    return format.fontFixedPitch() || format.font().fixedPitch();
}

} // namespace

BlockGutter::BlockGutter(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Block controls"));
    auto* actions = row(this, 0);
    auto* add = iconAction(this, "plus", tr("Insert block below"));
    options_ = iconAction(this, "chevron-down", tr("Block options"));
    actions->addWidget(add);
    actions->addWidget(options_);
    connect(add, &Button::clicked, this, [this] { emit commandRequested(number_, "add"); });
    auto* menu = new DropdownMenu(this);
    menu_ = menu;
    menu->addLabel(tr("Turn into"));
    const auto item = [this, menu](const QString& id, const QString& name) {
        return &menu->addItem(name, [this, id] { emit commandRequested(number_, id); });
    };
    for (const auto& command : commands) {
        if (QStringView(u"image") == QLatin1StringView(command.id)) break;
        item(command.id, tr(command.label));
    }
    menu->addSeparatorLine();
    up_ = item("up", tr("Move up"));
    down_ = item("down", tr("Move down"));
    item("duplicate", tr("Duplicate"));
    item("delete", tr("Delete"));
    connect(options_, &Button::clicked, this, &BlockGutter::openMenu);
    setBlock(-1, 0);
}

void BlockGutter::setBlock(int number, int count) {
    number_ = number;
    setEnabled(number >= 0 && number < count);
    up_->setEnabled(number > 0);
    down_->setEnabled(number >= 0 && number < count - 1);
    setAccessibleDescription(tr("Block %1 of %2").arg(number + 1).arg(count));
}

bool BlockGutter::menuOpen() const { return menu_->isVisible(); }
void BlockGutter::openMenu() {
    if (isEnabled()) menu_->popup(options_->mapToGlobal(QPoint(0, options_->height())));
}

FloatingFormattingToolbar::FloatingFormattingToolbar(QWidget* parent) : QFrame(parent) {
    setAccessibleName(tr("Format selection"));
    auto* outer = row(this, 0);
    outer->setContentsMargins(4, 4, 4, 4);
    actions_ = new QWidget(this);
    linkEditor_ = new QWidget(this);
    outer->addWidget(actions_);
    outer->addWidget(linkEditor_);
    auto* tools = row(actions_, 2);
    auto toggle = [this, tools](const QString& text, const QString& label) {
        auto* control = new MarkToggle(text, actions_);
        control->setFocusPolicy(Qt::TabFocus);
        type(control, 12, QFont::Medium);
        control->setAccessibleName(label);
        control->setToolTip(label);
        control->installEventFilter(this);
        tools->addWidget(control);
        return control;
    };
    const auto addMark = [this, &toggle](Mark mark, const QString& glyph, const QString& name) {
        auto* tool = toggle(glyph, name);
        auto f = tool->font();
        f.setPixelSize(14);
        f.setBold(mark == Mark::Bold);
        f.setItalic(mark == Mark::Italic);
        f.setStrikeOut(mark == Mark::Strike);
        if (mark == Mark::Code) {
            tool->setIcon(werkIcon("code"));
            tool->setIconSize({14, 14});
        }
        tool->setFont(f);
        tool->setMinimumWidth(24);
        marks_.append(tool);
        connect(tool, &Toggle::clicked, this, [this, mark] { emit markRequested(mark); });
    };
    addMark(Mark::Bold, "B", tr("Bold"));
    addMark(Mark::Italic, "I", tr("Italic"));
    addMark(Mark::Code, {}, tr("Inline code"));
    addMark(Mark::Strike, "S", tr("Strikethrough"));
    link_ = toggle(tr("Link"), tr("Edit link"));
    connect(link_, &Toggle::clicked, this, &FloatingFormattingToolbar::editLink);
    comment_ = action(actions_, tr("Comment"));
    comment_->installEventFilter(this);
    tools->addWidget(comment_);
    connect(comment_, &Button::clicked, this, &FloatingFormattingToolbar::commentRequested);
    blocks_ = new ChevronButton(actions_, tr("/ Blocks"), "chevron-down");
    blocks_->setFocusPolicy(Qt::TabFocus);
    blocks_->hide();
    tools->addWidget(blocks_);
    connect(blocks_, &Button::clicked, this, &FloatingFormattingToolbar::blocksRequested);
    auto* linkTools = row(linkEditor_);
    url_ = new Input(linkEditor_);
    url_->setAccessibleName(tr("Link URL or path"));
    url_->setPlaceholderText(tr("URL or path"));
    url_->setMinimumWidth(96);
    auto* apply = action(linkEditor_, tr("Apply"), Variant::Secondary);
    auto* remove = action(linkEditor_, tr("Unlink"));
    linkTools->addWidget(url_, 1);
    linkTools->addWidget(apply);
    linkTools->addWidget(remove);
    url_->installEventFilter(this);
    apply->installEventFilter(this);
    remove->installEventFilter(this);
    const auto save = [this] {
        const auto href = url_->text().trimmed();
        closeLinkEditor();
        emit linkRequested(href);
    };
    connect(url_, &Input::returnPressed, this, save);
    connect(apply, &Button::clicked, this, save);
    connect(remove, &Button::clicked, this, [this] {
        closeLinkEditor();
        emit linkRequested({});
    });
    linkEditor_->hide();
}

void FloatingFormattingToolbar::setBlockTools(bool enabled) {
    blocks_->setVisible(enabled);
    marks_.last()->setVisible(!enabled);
    link_->setVisible(!enabled);
    comment_->setVisible(!enabled);
    setAccessibleName(enabled ? tr("Formatting") : tr("Format selection"));
    updateGeometry();
}

void FloatingFormattingToolbar::setFormat(const QTextCharFormat& format) {
    marks_[0]->setChecked(format.fontWeight() >= QFont::DemiBold);
    marks_[1]->setChecked(format.fontItalic());
    marks_[2]->setChecked(inlineCode(format));
    marks_[3]->setChecked(format.fontStrikeOut());
    href_ = format.anchorHref();
    link_->setChecked(!href_.isEmpty());
}

void FloatingFormattingToolbar::editLink() {
    url_->setText(href_);
    actions_->hide();
    linkEditor_->show();
    adjustSize();
    url_->setFocus();
    url_->selectAll();
}

void FloatingFormattingToolbar::closeLinkEditor() {
    linkEditor_->hide();
    actions_->show();
    link_->setChecked(!href_.isEmpty());
    adjustSize();
}

bool FloatingFormattingToolbar::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        closeLinkEditor();
        emit dismissed();
        return true;
    }
    return QFrame::eventFilter(object, event);
}

void FloatingFormattingToolbar::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(colour(*this, Role::Popover));
    painter.setPen(colour(*this, Role::Border));
    const auto radius = themeFor(*this).radius();
    painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    if (blocks_->isVisible()) {
        const int x = blocks_->mapTo(this, QPoint(isRightToLeft() ? blocks_->width() : 0, 0)).x();
        painter.drawLine(x, 4, x, height() - 5);
    }
}

SlashMenu::SlashMenu(QWidget* parent) : ListView(parent), commands_(new QStandardItemModel(this)) {
    setAccessibleName(tr("Insert block"));
    type(this, 12);
    setCompact(true);
    setFocusPolicy(Qt::NoFocus);
    setEditTriggers(NoEditTriggers);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);
    setModel(commands_);
    detail::announceCurrent(*this);
    setAutoFillBackground(true);
    viewport()->setAutoFillBackground(true);
    detail::keepColour(*viewport(), *this, QPalette::Base, [](const QWidget& w) {
        return colour(w, Role::Popover);
    });
    connect(this, &ListView::entered, this, &ListView::setCurrentIndex);
    connect(this, &ListView::clicked, this, [this](const QModelIndex& index) {
        const auto id = index.data(Qt::UserRole).toString();
        if (!id.isEmpty()) emit commandChosen(id);
    });
    setQuery({});
}

void SlashMenu::setQuery(const QString& query) {
    if (query == query_ && commands_->rowCount()) return;
    query_ = query;
    commands_->clear();
    for (const auto& command : commands) {
        const QString id(command.id);
        const QString name = tr(command.label);
        const QString description = tr(command.description);
        if (!query.isEmpty() && !name.contains(query, Qt::CaseInsensitive)
            && !id.contains(query, Qt::CaseInsensitive) && !description.contains(query, Qt::CaseInsensitive)
            && !QString(command.aliases).contains(query, Qt::CaseInsensitive) && query != command.shortcut) continue;
        auto* item = new QStandardItem(name);
        item->setData(id, Qt::UserRole);
        item->setData(description, static_cast<int>(RowRole::Description));
        item->setData(QString(command.shortcut), static_cast<int>(RowRole::TrailingText));
        commands_->appendRow(item);
    }
    if (commands_->rowCount() == 0) {
        auto* empty = new QStandardItem(tr("No matching blocks"));
        empty->setEnabled(false);
        commands_->appendRow(empty);
    } else {
        setCurrentIndex(commands_->index(0, 0));
    }
    scrollToTop();
}

int SlashMenu::matchCount() const {
    return commands_->index(0, 0).data(Qt::UserRole).isValid() ? commands_->rowCount() : 0;
}
QString SlashMenu::currentCommand() const { return currentIndex().data(Qt::UserRole).toString(); }

bool SlashMenu::handleKey(int key) {
    if (key == Qt::Key_Escape) {
        emit dismissed();
        return true;
    }
    const int count = matchCount();
    if (!count) return false;
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Tab) {
        emit commandChosen(currentCommand());
        return true;
    }
    if (key != Qt::Key_Up && key != Qt::Key_Down) return false;
    const int delta = key == Qt::Key_Up ? -1 : 1;
    setCurrentIndex(commands_->index((currentIndex().row() + count + delta) % count, 0));
    scrollTo(currentIndex());
    return true;
}

OutlineMinimap::OutlineMinimap(QWidget* parent) : Button({}, parent), menu_(new DropdownMenu(this)) {
    setAccessibleName(tr("Document outline"));
    setToolTip(tr("On this page"));
    setVariant(Variant::Ghost);
    connect(this, &Button::clicked, this, [this] {
        const int x = isRightToLeft() ? width() : -menu_->sizeHint().width();
        menu_->popup(mapToGlobal(QPoint(x, 0)));
    });
}

void OutlineMinimap::setHeadings(const QList<Heading>& headings) {
    if (headings_ == headings) return;
    headings_ = headings;
    active_ = -1;
    menu_->clear();
    setEnabled(!headings_.isEmpty());
    for (int i = 0; i < headings_.size(); ++i) {
        const auto& heading = headings_.at(i);
        const QString title = heading.title.trimmed().isEmpty() ? tr("Untitled") : heading.title.trimmed();
        const auto inset = QString(2 * std::clamp(heading.level - 1, 0, 5), ' ');
        auto* item = menu_->addAction(inset + literal(fontMetrics().elidedText(title, Qt::ElideRight, 260)));
        item->setCheckable(true);
        connect(item, &QAction::triggered, this, [this, i] { jumpTo(i); });
    }
    updateGeometry();
    update();
}

void OutlineMinimap::setCurrentBlock(int number) {
    const auto after = std::upper_bound(headings_.cbegin(), headings_.cend(), number,
                                       [](int n, const Heading& h) { return n < h.blockNumber; });
    const int next = static_cast<int>(after - headings_.cbegin()) - 1;
    if (next == active_) return;
    const auto items = menu_->actions();
    if (active_ >= 0) items[active_]->setChecked(false);
    active_ = next;
    if (active_ >= 0) items[active_]->setChecked(true);
    setAccessibleDescription(active_ >= 0 ? headings_[active_].title : QString{});
    update();
}

void OutlineMinimap::jumpTo(int index) {
    if (index < 0 || index >= headings_.size()) return;
    const int number = headings_[index].blockNumber;
    setCurrentBlock(number);
    menu_->actions()[index]->setChecked(true);
    emit blockRequested(number);
}

QSize OutlineMinimap::sizeHint() const {
    return {32, 12 + 8 * std::clamp(static_cast<int>(headings_.size()), 2, 20)};
}

void OutlineMinimap::paintEvent(QPaintEvent* event) {
    Button::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int rows = std::min(static_cast<int>(headings_.size()), std::max(1, (height() - 8) / 8));
    const int first = std::clamp(active_ - rows / 2, 0, static_cast<int>(headings_.size()) - rows);
    for (int i = 0; i < rows; ++i) {
        const bool active = i + first == active_;
        const int extent = std::clamp(25 - 5 * headings_[first + i].level, 6, 20);
        const int x = isRightToLeft() ? 6 : width() - 6 - extent;
        painter.setPen(QPen(colour(*this, active ? Role::Foreground : Role::MutedForeground),
                            active ? 3 : 1.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(x, 9 + i * 8, x + extent, 9 + i * 8);
    }
}

MentionChip::MentionChip(QWidget* parent) : Button({}, parent) {
    setButtonSize(ButtonSize::Xs);
    setVariant(Variant::Secondary);
    setLayoutDirection(Qt::LeftToRight);
    connect(this, &Button::clicked, this, &MentionChip::copy);
}

void MentionChip::setMention(Kind kind, const QString& target, const QString& label, const QIcon& icon) {
    kind_ = kind;
    target_ = target;
    label_ = label;
    const QStringList kinds{tr("File"), tr("Folder"), tr("Thread"), tr("App"), tr("Project"), tr("Bot")};
    const auto category = kinds.value(static_cast<int>(kind));
    auto shown = label;
    if (kind == Kind::Folder && !shown.endsWith('/')) shown.append('/');
    if (icon.isNull()) shown.prepend('@');
    setIcon(icon);
    setText(literal(shown));
    const auto title = kind == Kind::File || kind == Kind::Folder ? target : label + " · " + category;
    setToolTip(tip(title));
    setAccessibleName(tr("Copy mention: %1").arg(title));
    setEnabled(!target.isEmpty());
}

QString MentionChip::mentionText() const {
    auto label = label_;
    label.replace(QRegularExpression(QStringLiteral(R"([\[\]\r\n])")), " ");
    label = label.trimmed();
    if (label.isEmpty()) label = "untitled";
    QString href;
    for (const auto c : target_) {
        if (c.isSpace() || c == '(' || c == ')') href += QUrl::toPercentEncoding(QString(c));
        else href += c;
    }
    return "[@" + label + "](" + href + ')';
}

void MentionChip::copy() {
    if (target_.isEmpty()) return;
    const auto text = mentionText();
    QApplication::clipboard()->setText(text);
    emit copied(text);
}

MarkdownImage::MarkdownImage(QWidget* parent) : Button({}, parent) {
    auto policy = QSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setVariant(Variant::Outline);
    connect(this, &Button::clicked, this, [this] {
        if (state_ == State::Ready) emit openRequested(source_);
        else if (state_ == State::Error) setSource(source_, alt_);
    });
    refresh();
}

void MarkdownImage::setSource(const QString& source, const QString& alt) {
    source_ = source;
    alt_ = alt;
    state_ = State::Pending;
    image_ = {};
    error_.clear();
    refresh();
    if (!source_.isEmpty()) emit imageRequested(source_);
}

void MarkdownImage::setImage(const QImage& image) {
    if (image.isNull()) return setError(tr("Image unavailable"));
    image_ = image;
    state_ = State::Ready;
    error_.clear();
    refresh();
}

void MarkdownImage::setError(const QString& reason) {
    error_ = reason;
    image_ = {};
    state_ = State::Error;
    refresh();
}

void MarkdownImage::refresh() {
    const auto label = alt_.isEmpty() ? source_ : alt_;
    const auto message = state_ == State::Error ? tr("%1 · Retry").arg(label) : label;
    setText(state_ == State::Ready ? QString{} : literal(fontMetrics().elidedText(message, Qt::ElideRight, 240)));
    setAccessibleName(state_ == State::Ready ? tr("Open image: %1").arg(label) : message);
    setAccessibleDescription(error_);
    setToolTip(tip(error_.isEmpty() ? source_ : error_));
    setEnabled(state_ != State::Pending);
    updateGeometry();
    update();
}

QSize MarkdownImage::sizeHint() const {
    if (image_.isNull()) return Button::sizeHint().expandedTo({80, 40});
    return image_.deviceIndependentSize().toSize().boundedTo({640, 420}) + QSize(8, 8);
}
QSize MarkdownImage::minimumSizeHint() const { return {40, 32}; }
int MarkdownImage::heightForWidth(int width) const {
    if (image_.isNull()) return sizeHint().height();
    const auto logical = image_.deviceIndependentSize();
    return qRound(std::min(logical.height(), std::max(1, width - 8) * logical.height() / logical.width())) + 8;
}

void MarkdownImage::paintEvent(QPaintEvent* event) {
    Button::paintEvent(event);
    if (image_.isNull()) return;
    const auto original = image_.deviceIndependentSize();
    const auto bounds = QSizeF(std::max(1, width() - 8), std::max(1, height() - 8));
    const auto scaled = original.scaled(bounds, Qt::KeepAspectRatio).boundedTo(original);
    QRectF target(QPointF(), scaled);
    target.moveCenter(QRectF(rect()).center());
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, image_);
}

namespace {

QHBoxLayout* messageRow(QWidget* parent, const QString& author, const QString& text, const QString& time,
                       const QPixmap& image = {}, Button* edit = nullptr) {
    auto* line = row(nullptr, 9);
    const auto name = author.isEmpty() ? CommentThread::tr("You") : author;
    auto* avatar = new Avatar(name.left(1).toUpper(), parent);
    avatar->setAvatarSize(AvatarSize::Sm);
    type(avatar, 11, QFont::DemiBold);
    if (!image.isNull()) avatar->setImage(image);
    avatar->setAccessibleName(name);
    line->addWidget(avatar, 0, Qt::AlignTop);
    auto* body = new QVBoxLayout;
    body->setSpacing(0);
    auto* byline = row(nullptr, 8);
    auto* who = plain(parent, name);
    type(who, 12, QFont::DemiBold);
    who->setMinimumHeight(17);
    byline->addWidget(who);
    if (!time.isEmpty()) byline->addWidget(plain(parent, time, true));
    byline->addStretch();
    if (edit) byline->addWidget(edit);
    body->addLayout(byline);
    auto* content = plain(parent, text);
    content->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    body->addWidget(content);
    line->addLayout(body, 1);
    return line;
}

bool editable(const CommentMessage& message) {
    return message.author.isEmpty() && !message.sent;
}

QString stateLabel(const CommentData& comment) {
    if (comment.resolved) return CommentThread::tr("Resolved");
    if (comment.hasDrafts()) return CommentThread::tr("Unsent");
    if (comment.progress == CommentData::Progress::Working) return CommentThread::tr("Working");
    if (comment.progress == CommentData::Progress::Waiting) return CommentThread::tr("Waiting");
    if (!comment.messages.isEmpty() && !comment.messages.constLast().author.isEmpty())
        return CommentThread::tr("Replied");
    return CommentThread::tr("Sent");
}

void replaceContent(QScrollArea* area, QWidget* next) {
    // The old content can include the button or input currently emitting a signal.
    if (auto* old = area->takeWidget()) {
        old->hide();
        old->deleteLater();
    }
    area->setWidget(next);
}

ScrollArea* scroller(QWidget* parent) {
    auto* area = new ScrollArea(parent);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFrameShape(QFrame::NoFrame);
    return area;
}

} // namespace

bool CommentData::hasDrafts() const { return std::ranges::any_of(messages, editable); }
bool CommentData::canDelete() const { return std::ranges::all_of(messages, editable); }

CommentPin::CommentPin(QWidget* parent) : Button({}, parent) {
    setVariant(Variant::Ghost);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setComment({});
}

void CommentPin::setComment(const CommentData& comment, bool active) {
    id_ = comment.id;
    number_ = comment.number;
    resolved_ = comment.resolved;
    active_ = active;
    type(this, 12, QFont::DemiBold);
    setText(number_ > 0 ? QString::number(number_) : QString{});
    setIcon(number_ > 0 ? QIcon{} : werkIcon("plus"));
    setIconSize({14, 14});
    setAccessibleName(number_ > 0 ? tr("Comment #%1").arg(number_) : tr("New comment"));
    setAccessibleDescription(number_ > 0 ? stateLabel(comment) : QString{});
    setToolTip(accessibleName() + (number_ > 0 ? " · " + accessibleDescription() : QString{}));
    updateGeometry();
    update();
}

QSize CommentPin::sizeHint() const {
    const int size = std::max(24, fontMetrics().height() + 4);
    return {std::max(size, fontMetrics().horizontalAdvance(text()) + 12), size};
}

void CommentPin::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto box = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
    const bool hot = active_ || isDown();
    const auto fill = hot ? Role::Primary : underMouse() ? Role::Accent : resolved_ ? Role::Background : Role::Secondary;
    p.setPen(Qt::NoPen);
    const bool ring = hasFocus() && !detail::quietFocus();
    if (ring || (resolved_ && !hot)) p.setPen(colour(*this, ring ? Role::Ring : Role::Border));
    p.setBrush(colour(*this, fill));
    p.drawRoundedRect(box, box.height() / 2, box.height() / 2);
    p.setPen(colour(*this, hot ? Role::PrimaryForeground : Role::SecondaryForeground));
    if (number_ > 0) p.drawText(box, Qt::AlignCenter, text());
    else icon().paint(&p, (width() - 14) / 2, (height() - 14) / 2, 14, 14);
}

QuoteExcerpt::QuoteExcerpt(QWidget* parent) : QFrame(parent) {
    auto* layout = row(this);
    label_ = plain(this, {});
    layout->setContentsMargins(12, 4, 10, 4);
    layout->addWidget(label_);
    setAccessibleName(tr("Quoted text"));
}

void QuoteExcerpt::setQuote(const QString& quote, bool code, const QString& source) {
    quote_ = quote;
    auto f = font();
    if (code) f.setFamily(detail::inlineCodeFontFamily());
    f.setPixelSize(code ? 12 : 13);
    f.setItalic(!code);
    label_->setFont(f);
    label_->setLayoutDirection(code ? Qt::LeftToRight : Qt::LayoutDirectionAuto);
    const auto full = source.isEmpty() ? quote : source + (quote.isEmpty() ? QString{} : " · " + quote);
    label_->setText(full);
    label_->setMaximumHeight(2 * label_->fontMetrics().lineSpacing() + 2);
    label_->setAlignment(Qt::AlignLeading | Qt::AlignTop);
    label_->setToolTip(tip(full));
    setAccessibleDescription(full);
    setVisible(!full.isEmpty());
}

void QuoteExcerpt::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), colour(*this, Role::Muted));
    painter.fillRect(isRightToLeft() ? width() - 2 : 0, 0, 2, height(), colour(*this, Role::Ring));
}

CommentEditor::CommentEditor(QWidget* parent) : QFrame(parent) {
    setAccessibleName(tr("Write a comment"));
    auto* layout = column(this, 0, 8);
    quote_ = new QuoteExcerpt(this);
    quote_->hide();
    input_ = new Textarea(this);
    input_->setAccessibleName(tr("Comment"));
    input_->setAccessibleDescription(tr("Enter to add, Shift+Enter for a new line, Escape to cancel"));
    input_->setPlaceholderText(tr("Write a comment…"));
    type(input_, 13);
    input_->setFixedHeight(std::max(54, 2 * input_->fontMetrics().lineSpacing() + 12));
    input_->setTabChangesFocus(true);
    input_->installEventFilter(this);
    setFocusProxy(input_);
    layout->addWidget(quote_);
    layout->addWidget(input_);
    auto* footer = row(nullptr, 8);
    auto* cancelButton = action(this, tr("Cancel"));
    submit_ = action(this, tr("Add comment"), Variant::Default);
    send_ = action(this, tr("Send to agent"), Variant::Default);
    send_->setToolTip(tr("Send now"));
    send_->hide();
    footer->addStretch();
    footer->addWidget(cancelButton);
    footer->addWidget(submit_);
    footer->addWidget(send_);
    layout->addLayout(footer);
    submit_->setEnabled(false);
    send_->setEnabled(false);
    connect(input_, &Textarea::textChanged, this, [this] {
        const bool canSubmit = !text().trimmed().isEmpty();
        submit_->setEnabled(canSubmit);
        send_->setEnabled(canSubmit);
    });
    connect(submit_, &Button::clicked, this, [this] { submit(); });
    connect(send_, &Button::clicked, this, [this] { submit(true); });
    connect(cancelButton, &Button::clicked, this, &CommentEditor::cancel);
}

void CommentEditor::setQuote(const CommentAnchor& anchor) {
    quote_->setQuote(anchor.quote, anchor.code, anchor.source);
}

void CommentEditor::setText(const QString& text) {
    input_->setPlainText(text);
    input_->moveCursor(QTextCursor::End);
}
QString CommentEditor::text() const { return input_->toPlainText(); }
void CommentEditor::setSubmitLabel(const QString& label) {
    submit_->setText(literal(label));
    submit_->setAccessibleName(label);
}
void CommentEditor::setSendEnabled(bool enabled) {
    send_->setVisible(enabled);
    submit_->setVariant(enabled ? Variant::Secondary : Variant::Default);
}

bool CommentEditor::submit(bool sendNow) {
    const auto value = text().trimmed();
    if (value.isEmpty() || (sendNow && send_->isHidden())) return false;
    input_->clear();
    emit submitted(value, sendNow);
    return true;
}

void CommentEditor::cancel() {
    input_->clear();
    emit cancelled();
}

bool CommentEditor::eventFilter(QObject* object, QEvent* event) {
    if (object == input_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            cancel();
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (key->modifiers().testFlag(Qt::ShiftModifier)) input_->insertPlainText("\n");
            else if (!key->isAutoRepeat()) submit(!send_->isHidden() && key->modifiers().testFlag(Qt::ControlModifier));
            return true;
        }
    }
    return QFrame::eventFilter(object, event);
}

CommentThread::CommentThread(QWidget* parent) : QFrame(parent) {
    auto* layout = column(this, 0, 8);
    auto* header = row(nullptr, 8);
    pin_ = new CommentPin(this);
    state_ = new Badge({}, this);
    state_->setTextFormat(Qt::PlainText);
    resolve_ = action(this, tr("Resolve"), Variant::Outline);
    remove_ = action(this, tr("Delete"));
    auto* close = iconAction(this, "x", tr("Close thread"));
    header->addWidget(pin_);
    header->addWidget(state_);
    header->addStretch();
    header->addWidget(resolve_);
    header->addWidget(remove_);
    header->addWidget(close);
    layout->addLayout(header);
    quote_ = new QuoteExcerpt(this);
    layout->addWidget(quote_);
    history_ = scroller(this);
    history_->setAccessibleName(tr("Comment history"));
    layout->addWidget(history_);
    editor_ = new CommentEditor(this);
    layout->addWidget(editor_);
    resetEditor();
    setFocusProxy(editor_);
    connect(pin_, &Button::clicked, editor_, [this] { editor_->setFocus(); });
    connect(resolve_, &Button::clicked, this, [this] { emit resolveRequested(!thread_.resolved); });
    connect(remove_, &Button::clicked, this, &CommentThread::deleteRequested);
    connect(close, &Button::clicked, this, &CommentThread::closeRequested);
    connect(editor_, &CommentEditor::cancelled, this, [this] {
        if (editing_.isEmpty()) emit closeRequested();
        else resetEditor();
    });
    connect(editor_, &CommentEditor::submitted, this, [this](const QString& text, bool sendNow) {
        if (editing_.isEmpty()) {
            emit replyRequested(text, sendNow);
        } else {
            const auto id = editing_;
            resetEditor();
            emit editRequested(id, text);
        }
    });
}

void CommentThread::setThread(const CommentData& thread) {
    const bool editingStillValid = editing_.isEmpty() || std::ranges::any_of(thread.messages,
        [this](const CommentMessage& m) { return m.id == editing_ && editable(m); });
    if (thread_.id != thread.id || !editingStillValid) resetEditor();
    thread_ = thread;
    setAccessibleName(tr("Comment #%1").arg(thread.number));
    pin_->setComment(thread, true);
    state_->setText(inline_ ? QStringLiteral("#%1").arg(thread.number) : stateLabel(thread));
    state_->setVariant(thread.resolved && !inline_ ? Variant::Outline : Variant::Secondary);
    editor_->setVisible(!inline_ || !thread.resolved);
    resolve_->setText(thread.resolved ? tr("Reopen") : tr("Resolve"));
    resolve_->setAccessibleName(resolve_->text());
    remove_->setVisible(!inline_ && thread.canDelete());
    const auto& anchor = thread.anchor;
    quote_->setQuote(anchor.quote, anchor.code, anchor.source);
    auto* messages = new QWidget;
    auto* contents = column(messages, 0, 8);
    for (const auto& message : thread.messages) {
        Button* edit = nullptr;
        if (editable(message) && !thread.resolved) {
            edit = action(messages, tr("Edit"));
            connect(edit, &Button::clicked, this, [this, id = message.id] { editMessage(id); });
        }
        contents->addLayout(messageRow(messages, message.author, message.text, editable(message) ? tr("Draft") : tr("Sent"), {}, edit));
    }
    contents->addStretch();
    replaceContent(history_, messages);
    history_->setFixedHeight(std::clamp(messages->heightForWidth(292) + 8, 54, 148));
    history_->verticalScrollBar()->setValue(history_->verticalScrollBar()->maximum());
}

void CommentThread::resetEditor() {
    editing_.clear();
    editor_->setText({});
    editor_->setSubmitLabel(tr("Reply"));
    editor_->setSendEnabled(!inline_);
    editor_->input()->setPlaceholderText(tr("Write a reply…"));
    editor_->input()->setAccessibleName(tr("Reply"));
}

bool CommentThread::editMessage(const QString& messageId) {
    if (messageId.isEmpty()) return false;
    for (const auto& message : std::as_const(thread_.messages)) {
        if (message.id != messageId || !editable(message)) continue;
        editing_ = messageId;
        editor_->setText(message.text);
        editor_->setSubmitLabel(tr("Save edit"));
        editor_->setSendEnabled(false);
        editor_->input()->setAccessibleName(tr("Edit comment"));
        editor_->setFocus();
        return true;
    }
    return false;
}

namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QString quotedText(const QTextCursor& cursor) {
    return cursor.selectedText().replace(QChar::ParagraphSeparator, '\n').replace(QChar::LineSeparator, '\n');
}

// Extra selections are presentation, not document formatting. Leave syntax
// highlights and search results installed by the host alone.
constexpr int commentHighlight = QTextFormat::UserProperty + 814;

void markSent(CommentData& thread) {
    for (auto& message : thread.messages) {
        if (editable(message)) message.sent = true;
    }
}
} // namespace

CommentLayer::CommentLayer(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Comments"));
    setFocusPolicy(Qt::NoFocus);
    draftPin_ = new CommentPin(this);
    draftPin_->setComment({}, true);
    draftPin_->setAccessibleName(tr("Cancel new comment"));
    panel_ = scroller(this);
    auto* surface = new Item(panel_);
    surface->setVariant(ItemVariant::Outline);
    surface->setItemSize(ItemSize::Xs);
    surface->setAutoFillBackground(true);
    detail::keepColour(*surface, *surface, QPalette::Window, [](const QWidget& w) {
        return colour(w, Role::Popover);
    });
    thread_ = new CommentThread(surface);
    composer_ = new CommentEditor(surface);
    composer_->setSendEnabled(true);
    surface->content().addWidget(thread_);
    surface->content().addWidget(composer_);
    panel_->setWidget(surface);
    connect(draftPin_, &Button::clicked, this, &CommentLayer::closePanel);
    connect(composer_, &CommentEditor::cancelled, this, &CommentLayer::closePanel);
    connect(composer_, &CommentEditor::submitted, this, &CommentLayer::post);
    connect(thread_, &CommentThread::closeRequested, this, &CommentLayer::closePanel);
    connect(thread_, &CommentThread::replyRequested, this, &CommentLayer::post);
    connect(thread_, &CommentThread::resolveRequested, this, [this](bool value) { setResolved(active_, value); });
    connect(thread_, &CommentThread::deleteRequested, this, [this] { removeThread(active_); });
    connect(thread_, &CommentThread::editRequested, this, [this](const QString& message, const QString& text) {
        editMessage(active_, message, text);
    });
    refresh();
}

CommentLayer::CommentLayer(Prose& prose) : CommentLayer(&prose) {
    prose_ = &prose;
    // A sibling of the viewport is not moved by QAbstractScrollArea::scrollContentsBy.
    setGeometry(prose.viewport()->geometry());
    prose.viewport()->installEventFilter(this);
    connect(&prose, &Prose::textChanged, this, &CommentLayer::trackEdits);
    connect(prose.verticalScrollBar(), &QScrollBar::valueChanged, this, &CommentLayer::refresh);
    connect(prose.horizontalScrollBar(), &QScrollBar::valueChanged, this, &CommentLayer::refresh);
    connect(prose.document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
            this, &CommentLayer::refresh);
    raise();
}

CommentData* CommentLayer::find(const QString& id) {
    for (auto& thread : threads_) if (thread.id == id) return &thread;
    return nullptr;
}

CommentPin* CommentLayer::pin(const QString& id) const { return pins_.value(id, nullptr); }

void CommentLayer::setThreads(const QList<CommentData>& threads) {
    // Take a copy first: a caller may pass threads() back after a server refresh.
    auto next = threads;
    QSet<QString> ids;
    nextNumber_ = 1;
    threads_.clear();
    ranges_.clear();
    for (auto& thread : next) {
        if (thread.id.isEmpty()) thread.id = newId();
        if (ids.contains(thread.id)) continue;
        ids.insert(thread.id);
        if (thread.number <= 0) thread.number = nextNumber_;
        nextNumber_ = std::max(nextNumber_, thread.number + 1);
        for (auto& message : thread.messages) if (message.id.isEmpty()) message.id = newId();
        trackAnchor(thread.id, thread.anchor);
        threads_.append(std::move(thread));
    }
    if (draft_) trackAnchor({}, *draft_);
    if (!active_.isEmpty() && !ids.contains(active_)) closePanel();
    syncPins();
    emit threadsChanged();
}

void CommentLayer::dockPanel(QVBoxLayout& layout) {
    auto* host = layout.parentWidget();
    if (!host || !host->isAncestorOf(this) || inlinePanel_) return;
    inlinePanel_ = panel_->takeWidget();
    panel_->hide();
    layout.addWidget(inlinePanel_);
    connect(this, &QObject::destroyed, inlinePanel_, &QObject::deleteLater);
    thread_->inline_ = true;
    thread_->pin_->hide();
    thread_->resetEditor();
    composer_->setSendEnabled(false);
    syncPins();
}

void CommentLayer::setCommenting(bool enabled) {
    if (commenting_ == enabled) return;
    commenting_ = enabled;
    setFocusPolicy(enabled ? Qt::StrongFocus : Qt::NoFocus);
    if (enabled) setCursor(Qt::CrossCursor);
    else unsetCursor();
    if (!enabled && draft_ && !inlinePanel_) closePanel();
    else refresh();
}

void CommentLayer::setShowResolved(bool show) {
    if (showResolved_ == show) return;
    showResolved_ = show;
    if (auto* current = find(active_); !show && current && current->resolved) closePanel();
    refresh();
    updateHighlights();
    emit threadsChanged();
}

void CommentLayer::trackAnchor(const QString& id, CommentAnchor& anchor) {
    if (!prose_ || anchor.start < 0) return;
    QTextCursor range(prose_->document());
    const int end = prose_->document()->characterCount() - 1;
    anchor.start = std::min(anchor.start, end);
    anchor.length = std::clamp(anchor.length, 0, end - anchor.start);
    range.setPosition(anchor.start);
    range.setPosition(anchor.start + anchor.length, QTextCursor::KeepAnchor);
    if (anchor.quote.isEmpty() && range.hasSelection()) anchor.quote = quotedText(range);
    ranges_.insert(id, range);
}

void CommentLayer::trackEdits() {
    if (ranges_.isEmpty()) return;
    const auto updateRange = [this](const QString& id, CommentAnchor& anchor) {
        const auto cursor = ranges_.value(id);
        if (cursor.isNull()) return;
        anchor.start = cursor.selectionStart();
        anchor.length = cursor.selectionEnd() - anchor.start;
    };
    for (auto& thread : threads_) updateRange(thread.id, thread.anchor);
    if (draft_) updateRange({}, *draft_);
    updateHighlights();
    refresh();
}

void CommentLayer::updateHighlights() {
    if (!prose_) return;
    auto selections = prose_->extraSelections();
    selections.removeIf([](const QTextEdit::ExtraSelection& selection) {
        return selection.format.hasProperty(commentHighlight);
    });
    const auto add = [&](const QString& id, bool active) {
        const auto cursor = ranges_.value(id);
        if (!cursor.hasSelection()) return;
        auto fill = colour(*this, Role::Primary);
        fill.setAlphaF(active ? .16F : .10F);
        QTextCharFormat format;
        format.setBackground(fill);
        format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        format.setUnderlineColor(colour(*this, Role::Ring));
        format.setProperty(commentHighlight, id);
        selections.append({cursor, format});
    };
    for (const auto& thread : std::as_const(threads_)) {
        if (!thread.resolved || showResolved_ || active_ == thread.id) add(thread.id, active_ == thread.id);
    }
    if (draft_) add({}, true);
    prose_->setExtraSelections(selections);
}

void CommentLayer::beginDraft(const CommentAnchor& anchor) {
    const bool hadActive = !active_.isEmpty();
    active_.clear();
    thread_->resetEditor();
    draft_ = anchor;
    ranges_.remove({});
    trackAnchor({}, *draft_);
    composer_->setText({});
    composer_->setQuote(*draft_);
    syncPins();
    composer_->setFocus(Qt::OtherFocusReason);
    if (hadActive || inlinePanel_) emit activeChanged({});
}

bool CommentLayer::quoteSelection() {
    if (!prose_) return false;
    const auto selection = prose_->textCursor();
    if (!selection.hasSelection() || quotedText(selection).trimmed().isEmpty()) return false;
    CommentAnchor anchor;
    anchor.start = selection.selectionStart();
    anchor.length = selection.selectionEnd() - anchor.start;
    anchor.code = inCodeBlock(selection.blockFormat()) || inlineCode(selection.charFormat());
    anchor.quote = quotedText(selection);
    auto caret = selection;
    caret.clearSelection();
    prose_->setTextCursor(caret);
    beginDraft(anchor);
    return true;
}

bool CommentLayer::reveal(const QString& id) {
    const auto* selected = find(id);
    if (!selected) return false;
    if (draft_) {
        draft_.reset();
        ranges_.remove({});
        composer_->setText({});
    }
    if (active_ != id) thread_->resetEditor();
    active_ = selected->id;
    if (prose_ && ranges_.contains(active_)) {
        auto cursor = ranges_.value(active_);
        cursor.setPosition(cursor.selectionStart());
        prose_->setTextCursor(cursor);
        prose_->ensureCursorVisible();
    }
    syncPins();
    if (inlinePanel_ && selected->resolved) {
        thread_->resolve_->setFocus(Qt::OtherFocusReason);
    } else {
        thread_->editor()->setFocus(Qt::OtherFocusReason);
    }
    emit activeChanged(active_);
    return true;
}

void CommentLayer::closePanel() {
    const auto previous = std::exchange(active_, {});
    draft_.reset();
    ranges_.remove({});
    const bool restore = (inlinePanel_ ? inlinePanel_.data() : panel_)->isAncestorOf(QApplication::focusWidget());
    thread_->resetEditor();
    composer_->setText({});
    if (auto* old = pin(previous)) {
        if (auto* current = find(previous)) old->setComment(*current);
    }
    refresh();
    updateHighlights();
    if (restore) {
        if (prose_) prose_->setFocus();
        else if (auto* old = pin(previous); old && old->isVisible()) old->setFocus();
        else if (commenting_) setFocus();
    }
    if (!previous.isEmpty()) emit activeChanged({});
}

void CommentLayer::post(const QString& text, bool sendNow) {
    const bool isNew = draft_.has_value();
    if (isNew) {
        CommentData thread;
        thread.id = newId();
        thread.number = nextNumber_++;
        thread.anchor = *draft_;
        if (ranges_.contains({})) ranges_.insert(thread.id, ranges_.take({}));
        threads_.append(thread);
    }
    auto* target = isNew ? &threads_.last() : find(active_);
    if (!target) return;
    const auto id = target->id;
    const bool reopen = target->resolved;
    target->resolved = false;
    target->messages.append({newId(), text, {}, sendNow});
    if (sendNow) markSent(*target);
    closePanel();
    syncPins();
    emit threadsChanged();
    if (reopen) emit resolvedChanged(id, false);
    if (isNew) emit commentAdded(id, text, sendNow);
    else emit replyAdded(id, text, sendNow);
    if (sendNow) emit sendRequested({id});
}

bool CommentLayer::setResolved(const QString& id, bool resolved) {
    auto* target = find(id);
    if (!target || target->resolved == resolved) return false;
    target->resolved = resolved;
    const auto key = target->id;
    if (resolved && !showResolved_ && active_ == key) closePanel();
    syncPins();
    emit threadsChanged();
    emit resolvedChanged(key, resolved);
    return true;
}

bool CommentLayer::editMessage(const QString& id, const QString& messageId, const QString& text) {
    auto* target = find(id);
    const auto value = text.trimmed();
    if (!target || value.isEmpty()) return false;
    for (auto& message : target->messages) {
        if (message.id != messageId || !editable(message)) continue;
        const auto key = target->id;
        const auto edited = message.id;
        message.text = value;
        syncPins();
        emit threadsChanged();
        emit messageEdited(key, edited, value);
        return true;
    }
    return false;
}

bool CommentLayer::removeMessage(const QString& id, const QString& messageId) {
    auto* target = find(id);
    if (!target) return false;
    const auto key = target->id;
    const auto removed = messageId;
    const auto count = target->messages.removeIf([&](const CommentMessage& m) {
        return m.id == removed && editable(m);
    });
    if (!count) return false;
    if (target->messages.isEmpty()) removeThread(key);
    else {
        syncPins();
        emit threadsChanged();
    }
    emit messageRemoved(key, removed);
    return true;
}

bool CommentLayer::removeThread(const QString& id) {
    const auto* target = find(id);
    if (!target || !target->canDelete()) return false;
    const auto key = target->id;
    threads_.removeIf([&](const CommentData& thread) { return thread.id == key; });
    ranges_.remove(key);
    if (active_ == key) closePanel();
    syncPins();
    emit threadsChanged();
    emit threadRemoved(key);
    return true;
}

void CommentLayer::sendDrafts() {
    QStringList ids;
    for (auto& thread : threads_) {
        if (!thread.hasDrafts()) continue;
        ids.append(thread.id);
        markSent(thread);
    }
    if (ids.isEmpty()) return;
    syncPins();
    emit threadsChanged();
    emit sendRequested(ids);
}

void CommentLayer::syncPins() {
    QSet<QString> keep;
    for (const auto& thread : std::as_const(threads_)) {
        const auto id = thread.id;
        keep.insert(id);
        auto*& button = pins_[id];
        if (!button) {
            button = new CommentPin(this);
            connect(button, &Button::clicked, this, [this, id] {
                if (active_ == id) closePanel();
                else reveal(id);
            });
        }
        button->setComment(thread, active_ == id);
        if (active_ == id) thread_->setThread(thread);
    }
    for (auto it = pins_.begin(); it != pins_.end();) {
        if (keep.contains(it.key())) { ++it; continue; }
        it.value()->hide();
        it.value()->deleteLater();
        it = pins_.erase(it);
    }
    refresh();
    updateHighlights();
}

QPoint CommentLayer::location(const QString& id, const CommentAnchor& anchor) const {
    if (prose_ && ranges_.contains(id)) {
        auto cursor = ranges_.value(id);
        cursor.setPosition(cursor.selectionStart());
        const auto caret = prose_->cursorRect(cursor);
        // Prose hides the caret in reader mode by giving it zero width.
        if (caret.bottom() < 0 || caret.top() >= height()) return {-1, -1};
        return {isRightToLeft() ? 0 : std::max(0, width() - 24), caret.center().y() + 12};
    }
    if (!std::isfinite(anchor.point.x()) || !std::isfinite(anchor.point.y())) return {-1, -1};
    return {qRound(std::clamp(anchor.point.x(), 0., 1.) * width()),
            qRound(std::clamp(anchor.point.y(), 0., 1.) * height())};
}

void CommentLayer::refresh() {
    QRegion hit;
    const auto place = [this, &hit](CommentPin* button, const QPoint& point) {
        if (point.x() < 0 || point.y() < 0) {
            button->hide();
            return;
        }
        const auto size = button->sizeHint();
        const int x = std::clamp(point.x(), 0, std::max(0, width() - size.width()));
        const int y = std::clamp(point.y() - size.height(), 0, std::max(0, height() - size.height()));
        QRect box(QPoint(x, y), size);
        // Two selections on the same line must still be independently clickable.
        for (int dir : {1, -1}) {
            for (auto candidate = box; rect().contains(candidate); candidate.translate(0, dir * size.height())) {
                if (!hit.intersects(candidate)) { box = candidate; break; }
            }
            if (!hit.intersects(box)) break;
        }
        button->setGeometry(box);
        button->show();
        hit += box;
    };
    for (const auto& thread : std::as_const(threads_)) {
        auto* button = pin(thread.id);
        if (!button) continue;
        if (thread.resolved && !showResolved_ && active_ != thread.id) button->hide();
        else place(button, location(thread.id, thread.anchor));
    }
    if (draft_ && !inlinePanel_) place(draftPin_, location({}, *draft_));
    else draftPin_->hide();
    auto* current = draft_ ? draftPin_ : pin(active_);
    const bool show = !inlinePanel_ && current && !current->isHidden();
    if (inlinePanel_) {
        composer_->setVisible(draft_.has_value());
        thread_->setVisible(!draft_);
        inlinePanel_->setVisible(current != nullptr);
    } else if (show) {
        composer_->setVisible(draft_.has_value());
        thread_->setVisible(!draft_);
        panel_->setAccessibleName(draft_ ? tr("New comment") : thread_->accessibleName());
        const int pad = 6;
        const int w = std::clamp(width() - 2 * pad, 1, 364);
        auto* body = panel_->widget();
        body->layout()->activate();
        const int desired = std::max(body->sizeHint().height(), body->heightForWidth(w));
        const int h = std::min(desired + 4, std::max(1, height() - 2 * pad));
        const auto box = current->geometry();
        int x = box.right() + pad + w <= width() ? box.right() + pad : box.left() - w - pad;
        int y = box.center().y() > height() / 2 ? box.bottom() - h + pad : box.top() - pad;
        x = std::clamp(x, pad, std::max(pad, width() - w - pad));
        y = std::clamp(y, pad, std::max(pad, height() - h - pad));
        panel_->setGeometry(x, y, w, h);
        panel_->raise();
        hit += panel_->geometry();
    }
    panel_->setVisible(show);
    if (commenting_ || hit.isEmpty()) clearMask();
    else setMask(hit);
    setAttribute(Qt::WA_TransparentForMouseEvents, !commenting_ && hit.isEmpty());
}

void CommentLayer::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    refresh();
}

bool CommentLayer::eventFilter(QObject* object, QEvent* event) {
    if (prose_ && object == prose_->viewport()) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Move)
            setGeometry(prose_->viewport()->geometry());
        if (event->type() == QEvent::StyleChange) updateHighlights();
        if (event->type() == QEvent::MouseButtonPress && (draft_ || !active_.isEmpty())) closePanel();
    }
    return QWidget::eventFilter(object, event);
}

void CommentLayer::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !commenting_) return QWidget::mousePressEvent(event);
    if (draft_ || !active_.isEmpty()) {
        closePanel();
        return;
    }
    CommentAnchor anchor;
    if (prose_) {
        const auto cursor = prose_->cursorForPosition(event->position().toPoint());
        if (prose_->readerMode()) {
            anchor.start = cursor.block().position();
            anchor.length = cursor.block().length() - 1;
        } else {
            anchor.start = cursor.position();
        }
    }
    anchor.point = {event->position().x() / std::max(1, width()), event->position().y() / std::max(1, height())};
    beginDraft(anchor);
}

void CommentLayer::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (draft_ || !active_.isEmpty()) closePanel();
        else setCommenting(false);
        return;
    }
    if (commenting_ && (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return)) {
        if (!quoteSelection()) {
            CommentAnchor anchor;
            anchor.point = {.5, .5};
            if (prose_) anchor.start = prose_->textCursor().position();
            beginDraft(anchor);
        }
        return;
    }
    QWidget::keyPressEvent(event);
}

CommentTray::CommentTray(CommentLayer& layer, QWidget* parent) : QFrame(parent), layer_(&layer) {
    setAccessibleName(tr("Staged comments"));
    auto* layout = column(this, 0, 8);
    auto* header = row(nullptr, 8);
    expand_ = action(this, tr("Comments"));
    type(expand_, 14);
    expand_->setCheckable(true);
    detail::setAccess(*expand_, detail::Access::Disclosure);
    next_ = new ChevronButton(this, tr("Next"), "chevron-right");
    next_->setAccessibleName(tr("Next thread"));
    next_->setToolTip(next_->accessibleName());
    send_ = action(this, tr("Send"), Variant::Default);
    header->addWidget(expand_);
    header->addStretch();
    header->addWidget(next_);
    header->addWidget(send_);
    layout->addLayout(header);
    list_ = scroller(this);
    list_->setAccessibleName(tr("Unsent messages"));
    layout->addWidget(list_);
    connect(expand_, &Button::toggled, this, &CommentTray::setExpanded);
    connect(next_, &Button::clicked, &layer, [&layer] {
        QStringList visible;
        for (const auto& thread : layer.threads())
            if (!thread.resolved || layer.showResolved()) visible.append(thread.id);
        if (!visible.isEmpty()) layer.reveal(visible[(visible.indexOf(layer.activeId()) + 1) % visible.size()]);
    });
    connect(send_, &Button::clicked, &layer, &CommentLayer::sendDrafts);
    connect(&layer, &CommentLayer::threadsChanged, this, &CommentTray::refresh);
    connect(&layer, &QObject::destroyed, this, [this] { setEnabled(false); });
    expand_->setChecked(true);
    refresh();
}

bool CommentTray::isExpanded() const { return expand_->isChecked(); }
void CommentTray::setExpanded(bool expanded) {
    expand_->setChecked(expanded);
    list_->setVisible(expanded && count_ > 0);
    if (!layer_) return;
    const auto open = std::ranges::count_if(layer_->threads(), [](const CommentData& t) { return !t.resolved; });
    const auto unsent = std::ranges::count_if(layer_->threads(), &CommentData::hasDrafts);
    expand_->setText(tr("%1 open · %2 unsent").arg(open).arg(unsent));
    expand_->setAccessibleName(expand_->text());
    next_->setEnabled(open > 0 || (layer_->showResolved() && !layer_->threads().isEmpty()));
    expand_->setToolTip(expanded ? tr("Collapse comments") : tr("Expand comments"));
}

void CommentTray::refresh() {
    if (!layer_) return;
    count_ = 0;
    auto* list = new QWidget;
    auto* items = column(list, 2, 5);
    for (const auto& thread : layer_->threads()) {
        for (const auto& message : thread.messages) {
            if (!editable(message)) continue;
            if (count_++) items->addWidget(new Separator(Qt::Horizontal, list));
            auto* entry = new QWidget(list);
            auto* line = row(entry);
            auto* button = new CommentPin(entry);
            button->setComment(thread, thread.id == layer_->activeId());
            line->addWidget(button, 0, Qt::AlignTop);
            auto* body = new QVBoxLayout;
            body->setSpacing(1);
            auto* label = plain(entry, message.text);
            label->setMaximumHeight(label->fontMetrics().lineSpacing() * 2 + 3);
            label->setToolTip(tip(message.text));
            body->addWidget(label);
            auto* excerpt = new QuoteExcerpt(entry);
            excerpt->setQuote(thread.anchor.quote, thread.anchor.code, thread.anchor.source);
            body->addWidget(excerpt);
            line->addLayout(body, 1);
            auto* edit = action(entry, tr("Edit"));
            auto* remove = iconAction(entry, "x", tr("Remove comment"));
            line->addWidget(edit);
            line->addWidget(remove);
            items->addWidget(entry);
            const auto id = thread.id;
            const auto messageId = message.id;
            connect(button, &Button::clicked, layer_, [layer = layer_, id] { if (layer) layer->reveal(id); });
            connect(edit, &Button::clicked, layer_, [layer = layer_, id, messageId] {
                if (layer && layer->reveal(id)) layer->threadView()->editMessage(messageId);
            });
            connect(remove, &Button::clicked, layer_, [layer = layer_, id, messageId] {
                if (layer) layer->removeMessage(id, messageId);
            });
        }
    }
    items->addStretch();
    replaceContent(list_, list);
    list_->setFixedHeight(std::clamp(count_ * 56, 56, 180));
    send_->setEnabled(count_ > 0);
    expand_->setEnabled(count_ > 0);
    setExpanded(isExpanded());
}

namespace {

// Never let a Markdown image path fall through to Qt's file or application
// resource loader. Returning a *valid* image also stops the image handler's
// fallback lookup. The host can replace it later through setImageResource().
class EditorDocument final : public QTextDocument {
public:
    explicit EditorDocument(QObject* parent) : QTextDocument(parent) {}
protected:
    QVariant loadResource(int type, const QUrl&) override {
        if (type != ImageResource) return {};
        QImage missing(28, 20, QImage::Format_ARGB32_Premultiplied);
        missing.fill(Qt::transparent);
        QPainter p(&missing);
        p.setPen(QApplication::palette().color(QPalette::PlaceholderText));
        p.drawRoundedRect(1, 1, 25, 17, 3, 3);
        p.drawLine(2, 17, 10, 8);
        p.drawLine(10, 8, 19, 17);
        p.drawEllipse(18, 4, 4, 4);
        p.end();
        return missing;
    }
};

class EditingProse final : public Prose {
public:
    explicit EditingProse(DocumentEditor* editor) : Prose(editor), editor_(editor) {
        setDocument(new EditorDocument(this));
        document()->setDocumentMargin(6);
        applyTypography();
        setReaderMode(false);
        setTabChangesFocus(true);
        setAcceptRichText(false);
        setMouseTracking(true);
        viewport()->setMouseTracking(true);
    }
protected:
    void paintEvent(QPaintEvent* event) override {
        Prose::paintEvent(event);
        if (!editor_->pageMode() || isReadOnly()) return;
        auto cursor = textCursor();
        cursor.movePosition(QTextCursor::StartOfBlock);
        const int top = cursorRect(cursor).top();
        cursor.movePosition(QTextCursor::EndOfBlock);
        const int bottom = cursorRect(cursor).bottom();
        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(colour(*this, hasFocus() && !detail::quietFocus() ? Role::Ring : Role::Border));
        const auto r = std::max(0., themeFor(*this).radius() - 2.);
        p.drawRoundedRect(QRectF(.5, top - 5.5, viewport()->width() - 1, bottom - top + 12), r, r);
    }
    bool canInsertFromMimeData(const QMimeData* source) const override {
        return source && (source->hasImage() || source->hasText());
    }
    void insertFromMimeData(const QMimeData* source) override {
        if (isReadOnly() || !source) return;
        if (source->hasImage()) emit editor_->imagePasted(qvariant_cast<QImage>(source->imageData()));
        else if (source->hasText()) insertPlainText(source->text());
    }
private:
    DocumentEditor* editor_;
};

int headingLevel(const QString& id) {
    if (id.size() != 2 || id.front() != 'h') return 0;
    const int level = id.back().digitValue();
    return level >= 1 && level <= 6 ? level : 0;
}

bool validCommand(const QString& id) {
    if (id == "add" || id == "duplicate" || id == "delete" || id == "up" || id == "down") return true;
    return std::ranges::any_of(commands, [&id](const Command& c) { return id == c.id; });
}

void formatBlock(QTextCursor& cursor, const QString& id) {
    const auto before = cursor.blockFormat();
    const int heading = headingLevel(id);
    QTextBlockFormat format;
    QTextCharFormat style;
    if (heading || before.headingLevel() != 0) {
        format.setHeadingLevel(heading);
        if (heading) {
            format.setTopMargin(10);
            format.setBottomMargin(5);
        }
        style.setProperty(QTextFormat::FontSizeAdjustment, heading ? 4 - heading : 0);
        style.setFontWeight(heading ? QFont::Bold : QFont::Normal);
    }
    if (id == "code" || inCodeBlock(before)) {
        const bool code = id == "code";
        if (code) {
            format.setProperty(QTextFormat::BlockCodeFence, QStringLiteral("```"));
            format.setProperty(QTextFormat::BlockCodeLanguage, QString{});
            format.setLeftMargin(12);
            format.setTopMargin(4);
        }
        style.setFontFixedPitch(code);
        style.setFontFamilies(code ? QStringList{detail::inlineCodeFontFamily()}
                                   : cursor.document()->defaultFont().families());
    }
    if (id == "quote") {
        format.setProperty(QTextFormat::BlockQuoteLevel, 1);
        format.setLeftMargin(18);
        format.setRightMargin(8);
        format.setTopMargin(3);
    }
    if (id == "todo") format.setMarker(QTextBlockFormat::MarkerType::Unchecked);
    QTextCursor block(cursor.block());
    block.setBlockFormat(format);
    if (id == "bullet" || id == "ordered" || id == "todo") {
        QTextListFormat list;
        list.setStyle(id == "ordered" ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
        list.setIndent(1);
        block.createList(list);
    }
    if (!style.properties().isEmpty()) {
        block.mergeBlockCharFormat(style);
        block.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        if (block.hasSelection()) block.mergeCharFormat(style);
        if (!cursor.hasSelection()) cursor.mergeCharFormat(style);
    }
}

// Use fragments, not block.text(): moving a heading must also move its marks,
// links, images and list membership. Keep the edit in the document's undo stack.
struct BlockContents {
    QTextBlockFormat block;
    QTextCharFormat initial;
    QTextDocumentFragment body;

    explicit BlockContents(const QTextBlock& source) : block(source.blockFormat()), initial(source.charFormat()) {
        QTextCursor text(source);
        text.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        body = text.selection();
    }
    void replace(const QTextBlock& target) const {
        QTextCursor text(target);
        text.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        text.removeSelectedText();
        text.setBlockFormat(block);
        text.setBlockCharFormat(initial);
        if (!body.isEmpty()) text.insertFragment(body);
    }
};

bool changeStructure(const QString& id, QTextCursor& cursor) {
    const auto block = cursor.block();
    const auto prev = block.previous();
    const auto next = block.next();
    if (cursor.currentTable()) return false;
    if (id == "duplicate" || id == "add") {
        cursor.movePosition(QTextCursor::EndOfBlock);
        if (id == "add") cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
        else {
            const BlockContents copy(block);
            cursor.insertBlock(copy.block, copy.initial);
            if (!copy.body.isEmpty()) cursor.insertFragment(copy.body);
        }
        return true;
    }
    if (id == "delete") {
        if (prev.isValid() && !QTextCursor(prev).currentTable()) {
            cursor.setPosition(prev.position() + prev.length() - 1);
            cursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        } else if (next.isValid() && !QTextCursor(next).currentTable()) {
            const auto format = next.blockFormat();
            const auto initial = next.charFormat();
            cursor.setPosition(block.position());
            cursor.setPosition(next.position(), QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
            cursor.setBlockFormat(format);
            cursor.setBlockCharFormat(initial);
        } else {
            cursor.setPosition(block.position());
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
            cursor.setBlockFormat({});
            cursor.setBlockCharFormat({});
            cursor.setCharFormat({});
        }
        return true;
    }
    const auto neighbor = id == "up" ? prev : next;
    if (!neighbor.isValid() || QTextCursor(neighbor).currentTable()) return false;
    const BlockContents selected(block), other(neighbor);
    other.replace(block);
    selected.replace(neighbor);
    cursor.setPosition(neighbor.position());
    return true;
}

void positionBubble(QWidget& bubble, QRect anchor, QRect bounds, bool preferAbove) {
    const int w = std::min(bubble.width(), bounds.width());
    const int h = std::min(bubble.height(), bounds.height());
    if (w < 1 || h < 1) return;
    const int below = anchor.bottom() + 5;
    const int above = anchor.top() - 5 - h;
    const bool fitsAbove = above >= bounds.top();
    const int y = fitsAbove && (preferAbove || below + h > bounds.bottom()) ? above : below;
    bubble.setGeometry(std::clamp(anchor.center().x() - w / 2, bounds.left(), bounds.right() + 1 - w),
                       std::clamp(y, bounds.top(), bounds.bottom() + 1 - h), w, h);
    bubble.raise();
}

} // namespace

DocumentEditor::DocumentEditor(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Document editor"));
    auto* canvas = row(this, 0);
    prose_ = new EditingProse(this);
    prose_->setAccessibleName(tr("Markdown document"));
    prose_->setAccessibleDescription(tr("Type / for commands. Select text to format or comment."));
    prose_->setPlaceholderText(tr("Type '/' for commands…"));
    setFocusProxy(prose_);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    gutter_ = new BlockGutter(this);
    outline_ = new OutlineMinimap(this);
    canvas->addWidget(prose_, 1);
    updateInsets();
    comments_ = new CommentLayer(*prose_);
    toolbar_ = new FloatingFormattingToolbar(this);
    slash_ = new SlashMenu(this);
    toolbar_->hide();
    slash_->hide();
    outline_->hide();
    canonical_ = prose_->toMarkdown();
    connect(prose_, &Prose::textChanged, this, &DocumentEditor::updateMarkdown);
    connect(prose_, &Prose::cursorPositionChanged, this, &DocumentEditor::updateSelection);
    connect(prose_, &Prose::selectionChanged, this, &DocumentEditor::updateSelection);
    connect(prose_, &Prose::currentCharFormatChanged, toolbar_, &FloatingFormattingToolbar::setFormat);
    connect(prose_->verticalScrollBar(), &QScrollBar::valueChanged, this, &DocumentEditor::positionControls);
    connect(prose_->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this, [this] {
        if (pageMode_) updateGeometry();
        positionControls();
    });
    connect(gutter_, &BlockGutter::commandRequested, this, [this](int number, const QString& command) {
        dismissSlash();
        if (goToBlock(number)) runCommand(command);
    });
    connect(outline_, &OutlineMinimap::blockRequested, this, &DocumentEditor::goToBlock);
    connect(toolbar_, &FloatingFormattingToolbar::markRequested, this, &DocumentEditor::toggleMark);
    connect(toolbar_, &FloatingFormattingToolbar::linkRequested, this, &DocumentEditor::setLink);
    connect(toolbar_, &FloatingFormattingToolbar::commentRequested, comments_, &CommentLayer::quoteSelection);
    connect(toolbar_, &FloatingFormattingToolbar::blocksRequested, this, &DocumentEditor::showBlockMenu);
    connect(toolbar_, &FloatingFormattingToolbar::dismissed, this, [this] {
        prose_->setFocus();
        toolbar_->hide();
    });
    connect(slash_, &SlashMenu::commandChosen, this, &DocumentEditor::runCommand);
    connect(slash_, &SlashMenu::dismissed, this, &DocumentEditor::dismissSlash);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* focus) {
        if (focus == prose_) return;
        if (!focus || !toolbar_->isAncestorOf(focus)) {
            toolbar_->hide();
            toolbar_->closeLinkEditor();
        }
        if (!focus || !slash_->isAncestorOf(focus)) dismissSlash();
    });
    prose_->installEventFilter(this);
    prose_->viewport()->installEventFilter(this);
    updateSelection();
}

QSize DocumentEditor::sizeHint() const {
    if (!pageMode_) return {640, 380};
    const auto margins = layout()->contentsMargins();
    const int height = static_cast<int>(std::ceil(prose_->document()->size().height())) + margins.top() + margins.bottom();
    return {420, isReadOnly() ? height : std::clamp(height, 160, 298)};
}

void DocumentEditor::updateInsets() {
    if (property("shadcnFillDocument").toBool()) {
        const int gutter=isReadOnly() ? 0 : gutter_->sizeHint().width();
        layout()->setContentsMargins(isRightToLeft()?0:gutter,0,isRightToLeft()?gutter:0,0);
        return;
    }
    const bool brief = pageMode_ && isReadOnly();
    const bool compact = width() <= 460;
    const int inset = brief ? (compact ? 8 : 16) : (compact ? 5 : 8);
    const int top = brief ? (compact ? 8 : 12) : pageMode_ ? 10 : 8;
    const int start = pageMode_ ? inset + (brief ? 0 : 26) : gutter_->sizeHint().width();
    const int end = pageMode_ ? inset : showOutline_ ? outline_->sizeHint().width() : 0;
    const QMargins margins(isRightToLeft() ? end : start, top, isRightToLeft() ? start : end, top);
    if (layout()->contentsMargins() != margins) {
        layout()->setContentsMargins(margins);
        updateGeometry();
    }
}

void DocumentEditor::setPageMode(bool enabled) {
    if (pageMode_ == enabled) return;
    pageMode_ = enabled;
    setSizePolicy(QSizePolicy::Expanding, enabled ? QSizePolicy::Fixed : QSizePolicy::Expanding);
    if (enabled) type(prose_, 13);
    else prose_->setFont(font());
    prose_->document()->setDefaultFont(prose_->font());
    prose_->document()->setDocumentMargin(enabled && isReadOnly() ? 0 : 6);
    prose_->document()->setIndentWidth(enabled ? 16 : 40);
    prose_->setPlaceholderText(enabled ? tr("Type / for blocks") : tr("Type '/' for commands…"));
    updateInsets();
    updateGeometry();
    positionControls();
}

void DocumentEditor::showBlockMenu() {
    if (isReadOnly()) return;
    if (!slash_->isHidden()) return dismissSlash();
    prose_->setFocus();
    toolbar_->hide();
    slashStart_ = -1;
    insertBelow_ = true;
    slash_->setQuery({});
    slash_->show();
    positionControls();
}
bool DocumentEditor::isReadOnly() const { return prose_->readerMode(); }
void DocumentEditor::setReadOnly(bool readOnly) {
    prose_->setReaderMode(readOnly);
    if (property("shadcnFillDocument").toBool()) {
        prose_->document()->setDocumentMargin(16);
        prose_->document()->setIndentWidth(22);
        updateInsets();
    }
    if (pageMode_) {
        prose_->document()->setDocumentMargin(readOnly ? 0 : 6);
        updateInsets();
    }
    if (readOnly) {
        dismissSlash();
        toolbar_->hide();
        toolbar_->closeLinkEditor();
    }
    positionControls();
}

namespace {

// QTextDocument's Markdown importer uses its own heading scale and margins,
// independent of the HTML stylesheet. Apply these metrics only on import and
// inside a block command, never as a separate edit in the user's undo history.
void flowBlock(QTextCursor cursor) {
    auto block=cursor.blockFormat();
    if (cursor.currentTable() || inCodeBlock(block)) return;
    const bool heading=block.headingLevel()>0;
    block.setLineHeight(heading ? 120 : 145,QTextBlockFormat::ProportionalHeight);
    block.setTopMargin(heading && cursor.blockNumber() ? 12 : 0);
    block.setBottomMargin(cursor.currentList() ? 2 : heading ? 10 : 8);
    cursor.setBlockFormat(block);
}

void pageBlock(QTextCursor cursor, bool brief) {
    auto block = cursor.blockFormat();
    const int level = block.headingLevel();
    if (cursor.currentTable() || inCodeBlock(block)) return;
    const int height = brief ? (level == 1 ? 29 : 28) : (level == 1 ? 39 : level ? 32 : 29);
    block.setLineHeight(height, QTextBlockFormat::MinimumHeight);
    block.setTopMargin(level && cursor.blockNumber() ? 8 : 0);
    block.setBottomMargin(0);
    if (brief) block.setRightMargin(28);
    cursor.setBlockFormat(block);
    if (!level) return;
    QTextCharFormat heading;
    heading.setProperty(QTextFormat::FontSizeAdjustment, 0);
    heading.setProperty(QTextFormat::FontPixelSize, level == 1 ? 20 : 15);
    heading.setFontWeight(QFont::DemiBold);
    heading.setFontLetterSpacingType(QFont::AbsoluteSpacing);
    heading.setFontLetterSpacing(level == 1 ? -.5 : -.225);
    cursor.mergeBlockCharFormat(heading);
    cursor.movePosition(QTextCursor::StartOfBlock);
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(heading);
}

} // namespace

void DocumentEditor::setMarkdown(const QString& markdown) {
    const bool flow=property("shadcnFillDocument").toBool();
    if (markdown_ == markdown && !(flow && markdown.isEmpty() && prose_->textCursor().blockFormat().lineHeight()==0)) return;
    const auto threads = comments_->threads();
    loading_ = true;
    dismissSlash();
    toolbar_->hide();
    comments_->closePanel();
    const QTextDocument::MarkdownFeatures dialect(QTextDocument::MarkdownDialectGitHub);
    auto* document = prose_->document();
    document->setMarkdown(markdown, dialect | QTextDocument::MarkdownNoHTML);
    if (pageMode_ || flow) {
        const bool undo = document->isUndoRedoEnabled();
        document->setUndoRedoEnabled(false);
        for (auto block = document->begin(); block.isValid(); block = block.next())
            if (pageMode_) pageBlock(QTextCursor(block), isReadOnly());
            else flowBlock(QTextCursor(block));
        document->setUndoRedoEnabled(undo);
        updateGeometry();
    }
    prose_->moveCursor(QTextCursor::Start);
    prose_->document()->setModified(false);
    markdown_ = markdown;
    canonical_ = prose_->toMarkdown();
    if (!threads.isEmpty()) comments_->setThreads(threads);
    loading_ = false;
    updateOutline();
    updateSelection();
}

void DocumentEditor::updateMarkdown() {
    if (loading_ || executing_) return;
    updateOutline();
    updateSelection();
    const auto next = prose_->toMarkdown();
    if (next == canonical_) return;
    canonical_ = next;
    markdown_ = next;
    emit markdownChanged(markdown_);
}

void DocumentEditor::setOutlineVisible(bool visible) {
    showOutline_ = visible;
    updateInsets();
    positionControls();
}

void DocumentEditor::updateOutline() {
    QList<OutlineMinimap::Heading> headings;
    for (auto block = prose_->document()->begin(); block.isValid(); block = block.next()) {
        if (const int level = block.blockFormat().headingLevel(); level > 0)
            headings.append({block.blockNumber(), level, block.text()});
    }
    outline_->setHeadings(headings);
}

bool DocumentEditor::goToBlock(int number) {
    if (number < 0 || number >= prose_->document()->blockCount()) return false;
    auto block = prose_->document()->findBlockByNumber(number);
    if (!block.isValid()) return false;
    prose_->setTextCursor(QTextCursor(block));
    prose_->ensureCursorVisible();
    prose_->setFocus();
    updateSelection();
    return true;
}

void DocumentEditor::toggleMark(FloatingFormattingToolbar::Mark mark) {
    if (isReadOnly() || inCodeBlock(prose_->textCursor().blockFormat())) return;
    const auto previous = prose_->currentCharFormat();
    QTextCharFormat delta;
    using Mark = FloatingFormattingToolbar::Mark;
    switch (mark) {
    case Mark::Bold:
        delta.setFontWeight(previous.fontWeight() >= QFont::DemiBold ? QFont::Normal : QFont::Bold);
        break;
    case Mark::Italic: delta.setFontItalic(!previous.fontItalic()); break;
    case Mark::Strike: delta.setFontStrikeOut(!previous.fontStrikeOut()); break;
    case Mark::Code: {
        const bool on = !inlineCode(previous);
        delta.setFontFixedPitch(on);
        delta.setFontFamilies(on ? QStringList{detail::inlineCodeFontFamily()} : prose_->font().families());
        break;
    }
    }
    prose_->mergeCurrentCharFormat(delta);
    prose_->setFocus();
    toolbar_->setFormat(prose_->currentCharFormat());
}

void DocumentEditor::setLink(const QString& href) {
    if (isReadOnly() || !prose_->textCursor().hasSelection()) return;
    auto url = href.trimmed();
    if (!url.isEmpty()) {
        const auto scheme = QUrl(url).scheme();
        if (!scheme.isEmpty() && scheme != "http" && scheme != "https" && scheme != "mailto"
            && scheme != "werk" && scheme != "loop") return;
        url.replace(' ', "%20");
    }
    QTextCharFormat format;
    format.setAnchor(!url.isEmpty());
    format.setAnchorHref(url);
    format.setFontUnderline(!url.isEmpty());
    format.setForeground(colour(*this, url.isEmpty() ? Role::Foreground : Role::Primary));
    prose_->mergeCurrentCharFormat(format);
    prose_->setFocus();
}

void DocumentEditor::setHeadingLevel(int level) {
    if (level < 0 || level > 6) return;
    runCommand(level == 0 ? QStringLiteral("paragraph") : QStringLiteral("h%1").arg(level));
}

bool DocumentEditor::changeBlock(const QString& id, QTextCursor& cursor) {
    if (id == "duplicate" || id == "delete" || id == "add" || id == "up" || id == "down")
        return changeStructure(id, cursor);
    if (id == "table") {
        if (cursor.currentTable()) return false;
        QTextTableFormat table;
        table.setHeaderRowCount(1);
        table.setCellPadding(5);
        table.setCellSpacing(0);
        table.setBorder(.8);
        table.setBorderBrush(colour(*this, Role::Border));
        table.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        auto* inserted = cursor.insertTable(3, 3, table);
        cursor = inserted->cellAt(0, 0).firstCursorPosition();
    } else if (id == "divider") {
        if (!cursor.block().text().isEmpty()) cursor.insertBlock({}, {});
        QTextBlockFormat divider;
        divider.setProperty(QTextFormat::BlockTrailingHorizontalRulerWidth,
                            QVariant::fromValue(QTextLength(QTextLength::PercentageLength, 100)));
        cursor.setBlockFormat(divider);
        cursor.insertBlock({}, {});
    } else if (id == "comment") {
        cursor.insertText("<!--  -->", QTextCharFormat{});
        cursor.movePosition(QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor, 4);
    } else if (id != "image") {
        formatBlock(cursor, id);
    }
    return true;
}

bool DocumentEditor::runCommand(const QString& id) {
    if (isReadOnly() || executing_ || !validCommand(id)) return false;
    auto cursor = prose_->textCursor();
    if (id == "table" && cursor.currentTable()) return false;
    executing_ = true;
    cursor.beginEditBlock();
    if (slashStart_ >= cursor.block().position() && slashStart_ <= cursor.position() && !cursor.hasSelection()) {
        cursor.setPosition(slashStart_, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    }
    if (insertBelow_ && !cursor.currentTable()) changeStructure("add", cursor);
    dismissSlash();
    const bool changed = changeBlock(id, cursor);
    if (changed && pageMode_) pageBlock(cursor, false);
    else if (changed && property("shadcnFillDocument").toBool()) flowBlock(cursor);
    cursor.endEditBlock();
    if (changed) {
        prose_->setTextCursor(cursor);
        prose_->ensureCursorVisible();
        prose_->setFocus();
    }
    executing_ = false;
    if (!changed) return false;
    if (id == "add") {
        slashFromGutter_ = true;
        slashStart_ = cursor.position();
    }
    updateMarkdown();
    if (id == "image") emit imageRequested();
    emit commandExecuted(id);
    return true;
}

void DocumentEditor::setImageResource(const QString& source, const QImage& image) {
    if (source.isEmpty() || image.isNull()) return;
    auto* document = prose_->document();
    document->addResource(QTextDocument::ImageResource, QUrl(source), image);
    document->markContentsDirty(0, document->characterCount());
    prose_->viewport()->update();
}

void DocumentEditor::insertImage(const QString& source, const QString& alt, const QImage& image) {
    if (isReadOnly() || source.trimmed().isEmpty()) return;
    setImageResource(source, image);
    QTextImageFormat format;
    format.setName(source);
    format.setProperty(QTextFormat::ImageAltText, alt);
    format.setMaximumWidth(QTextLength(QTextLength::PercentageLength, 100));
    auto cursor = prose_->textCursor();
    cursor.insertImage(format);
    prose_->setTextCursor(cursor);
    prose_->setFocus();
}

void DocumentEditor::insertMention(const MentionChip& chip) {
    if (isReadOnly() || chip.target().isEmpty()) return;
    const auto markdown = chip.mentionText();
    const auto close = markdown.indexOf("](");
    QTextCharFormat mention;
    mention.setAnchor(true);
    mention.setAnchorHref(markdown.mid(close + 2).chopped(1));
    mention.setFontWeight(QFont::Medium);
    mention.setBackground(colour(*this, Role::Muted));
    mention.setForeground(colour(*this, Role::Foreground));
    auto cursor = prose_->textCursor();
    const auto previous = cursor.charFormat();
    cursor.insertText(markdown.mid(1, close - 1), mention);
    cursor.setCharFormat(previous);
    prose_->setTextCursor(cursor);
    prose_->setFocus();
}

void DocumentEditor::dismissSlash() {
    insertBelow_ = false;
    slashStart_ = -1;
    slashFromGutter_ = false;
    slash_->hide();
}

void DocumentEditor::detectSlash() {
    const auto cursor = prose_->textCursor();
    if (isReadOnly() || cursor.hasSelection() || inCodeBlock(cursor.blockFormat())) return dismissSlash();
    const auto prefix = cursor.block().text().left(cursor.positionInBlock());
    static const QRegularExpression trigger(QStringLiteral(R"((?:^|\s)/([^\s/]*)$)"));
    const auto match = trigger.match(prefix);
    QString query;
    if (match.hasMatch()) {
        query = match.captured(1);
        slashStart_ = cursor.position() - static_cast<int>(query.size()) - 1;
        slashFromGutter_ = false;
    } else if (slashFromGutter_ && cursor.block().position() == slashStart_
               && cursor.atBlockEnd() && !prefix.contains(' ')) {
        query = prefix;
    } else {
        return dismissSlash();
    }
    slash_->setQuery(query);
    slash_->show();
}

void DocumentEditor::updateSelection() {
    if (loading_ || executing_) return;
    const auto cursor = prose_->textCursor();
    outline_->setCurrentBlock(cursor.blockNumber());
    if (!gutter_->menuOpen()) gutter_->setBlock(cursor.blockNumber(), prose_->document()->blockCount());
    if (pageMode_) prose_->viewport()->update();
    detectSlash();
    const bool showBar = !isReadOnly() && cursor.hasSelection() && !inCodeBlock(cursor.blockFormat())
                         && !cursor.selectedText().trimmed().isEmpty();
    if (showBar) toolbar_->setFormat(prose_->currentCharFormat());
    else toolbar_->closeLinkEditor();
    toolbar_->setVisible(showBar);
    positionControls();
}

void DocumentEditor::positionControls() {
    if (loading_ || executing_) return;
    const auto* view = prose_->viewport();
    const auto offset = view->mapTo(this, QPoint{});
    const auto bounds = rect().adjusted(2, 2, -2, -2);
    const auto block = prose_->document()->findBlockByNumber(gutter_->blockNumber());
    const QRect start = block.isValid() ? prose_->cursorRect(QTextCursor(block)) : QRect{};
    gutter_->setVisible(!pageMode_ && !isReadOnly() && start.intersects(view->rect()));
    if (!gutter_->isHidden()) {
        const auto size = gutter_->sizeHint();
        const int x = isRightToLeft() ? width() - size.width() : 0;
        gutter_->setGeometry(QRect({x, offset.y() + start.center().y() - size.height() / 2}, size));
    }
    // Recycle a button per *visible* block, including when the page scrolls.
    int used = 0;
    if (pageMode_ && !isReadOnly()) {
        for (auto line = prose_->cursorForPosition({0, 0}).block(); line.isValid(); line = line.next()) {
            const auto caret = prose_->cursorRect(QTextCursor(line));
            if (caret.top() >= view->height()) break;
            if (caret.bottom() < 0) continue;
            if (used == addButtons_.size()) {
                auto* add = iconAction(this, "plus", tr("Insert block below"));
                add->setFocusPolicy(Qt::TabFocus);
                add->setContextMenuPolicy(Qt::CustomContextMenu);
                connect(add, &Button::clicked, this, [this, add] {
                    if (goToBlock(add->property("block").toInt())) showBlockMenu();
                });
                connect(add, &QWidget::customContextMenuRequested, this, [this, add] {
                    gutter_->setBlock(add->property("block").toInt(), prose_->document()->blockCount());
                    gutter_->move(add->pos());
                    gutter_->openMenu();
                });
                addButtons_.append(add);
            }
            auto* add = addButtons_[used++];
            const int number = line.blockNumber();
            add->setProperty("block", number);
            add->setAccessibleName(tr("Add block after line %1").arg(number + 1));
            auto ink = colour(*this, Role::MutedForeground);
            if (number != prose_->textCursor().blockNumber() && number != gutter_->blockNumber()) ink.setAlphaF(.55F);
            add->setIcon(werkIcon("plus", ink));
            const int x = isRightToLeft() ? offset.x() + view->width() + 2 : offset.x() - 26;
            add->move(x, offset.y() + caret.center().y() - 12);
            add->show();
        }
    }
    for (qsizetype i = used; i < addButtons_.size(); ++i) addButtons_[i]->hide();
    outline_->setVisible(showOutline_ && outline_->headings().size() > 1);
    if (!outline_->isHidden()) {
        const auto size = outline_->sizeHint().boundedTo({width(), std::max(1, height() - 24)});
        outline_->setGeometry(QRect({isRightToLeft() ? 0 : width() - size.width(), 12}, size));
    }
    if (!slash_->isHidden()) {
        const auto anchor = prose_->cursorRect().translated(offset);
        const int count = std::clamp(slash_->matchCount(), 1, 5);
        slash_->resize(260, std::min(slash_->rowHeight() * count + 2, std::max(1, height() * 2 / 3)));
        positionBubble(*slash_, anchor, bounds, false);
    }
    if (!toolbar_->isHidden()) {
        auto cursor = prose_->textCursor();
        const int end = cursor.selectionEnd();
        cursor.setPosition(cursor.selectionStart());
        auto anchor = prose_->cursorRect(cursor);
        cursor.setPosition(end);
        anchor = anchor.united(prose_->cursorRect(cursor)).intersected(view->rect());
        toolbar_->resize(toolbar_->sizeHint());
        positionBubble(*toolbar_, anchor.translated(offset), bounds, true);
    }
}

void DocumentEditor::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (pageMode_) updateInsets();
    positionControls();
}

bool DocumentEditor::handleKey(QKeyEvent* event) {
    const auto key = event->key();
    const auto mods = event->modifiers();
    if (event->matches(QKeySequence::Save)) { emit saveRequested(markdown_); return true; }
    if (mods == (Qt::ControlModifier | Qt::AltModifier) && key == Qt::Key_M)
        return comments_->quoteSelection();
    if (key == Qt::Key_Escape && (comments_->drafting() || !comments_->activeId().isEmpty())) {
        comments_->closePanel();
        return true;
    }
    if (isReadOnly()) return false;
    if (!slash_->isHidden() && slash_->handleKey(key)) return true;
    if (key == Qt::Key_Escape && !toolbar_->isHidden()) {
        toolbar_->hide();
        return true;
    }
    if (mods == (Qt::ControlModifier | Qt::AltModifier) && key >= Qt::Key_0 && key <= Qt::Key_6) {
        setHeadingLevel(key - Qt::Key_0);
        return true;
    }
    if (mods == (Qt::AltModifier | Qt::ShiftModifier) && (key == Qt::Key_Up || key == Qt::Key_Down))
        return runCommand(key == Qt::Key_Up ? "up" : "down");
    using Mark = FloatingFormattingToolbar::Mark;
    if (mods == Qt::ControlModifier && key == Qt::Key_B) { toggleMark(Mark::Bold); return true; }
    if (mods == Qt::ControlModifier && key == Qt::Key_I) { toggleMark(Mark::Italic); return true; }
    if (mods == Qt::ControlModifier && key == Qt::Key_E) { toggleMark(Mark::Code); return true; }
    if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && key == Qt::Key_X) {
        toggleMark(Mark::Strike);
        return true;
    }
    auto cursor = prose_->textCursor();
    if (mods == Qt::ControlModifier && key == Qt::Key_K && cursor.hasSelection()) {
        toolbar_->setFormat(cursor.charFormat());
        toolbar_->show();
        toolbar_->editLink();
        positionControls();
        return true;
    }
    if (cursor.hasSelection()) return false;
    const auto format = cursor.blockFormat();
    const bool code = inCodeBlock(format);
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (code && key == Qt::Key_Tab && mods == Qt::NoModifier) { cursor.insertText("  "); return true; }
    if (key == Qt::Key_Backspace && cursor.atBlockStart()
        && (format.headingLevel() || code || format.hasProperty(QTextFormat::BlockQuoteLevel) || cursor.currentList()))
        return runCommand("paragraph");
    if (key == Qt::Key_Space && mods == Qt::NoModifier && !code && cursor.atBlockEnd()) {
        const auto prefix = cursor.block().text();
        for (const auto& command : commands) {
            if (*command.shortcut && prefix == command.shortcut && prefix != "<!--") {
                slashStart_ = cursor.block().position();
                return runCommand(command.id);
            }
        }
    }
    if (!enter || mods.testFlag(Qt::ShiftModifier)) return false;
    if (format.marker() != QTextBlockFormat::MarkerType::NoMarker && mods == Qt::ControlModifier) {
        auto changed = format;
        using Marker = QTextBlockFormat::MarkerType;
        changed.setMarker(format.marker() == Marker::Checked ? Marker::Unchecked : Marker::Checked);
        cursor.setBlockFormat(changed);
        return true;
    }
    if (cursor.block().text().isEmpty() && (code || cursor.currentList() || format.headingLevel()
                                           || format.hasProperty(QTextFormat::BlockQuoteLevel)))
        return runCommand("paragraph");
    if (format.headingLevel() != 0) {
        cursor.beginEditBlock();
        if (cursor.atBlockStart()) {
            cursor.insertBlock();
            QTextCursor before(cursor.block().previous());
            before.setBlockFormat({});
            before.setBlockCharFormat({});
            if (property("shadcnFillDocument").toBool()) flowBlock(before);
        } else {
            cursor.insertBlock({}, {});
            formatBlock(cursor, "paragraph");
            if (property("shadcnFillDocument").toBool()) flowBlock(cursor);
        }
        cursor.endEditBlock();
        prose_->setTextCursor(cursor);
        return true;
    }
    if (code) {
        cursor.beginEditBlock();
        if (mods == Qt::ControlModifier) {
            cursor.movePosition(QTextCursor::EndOfBlock);
            cursor.insertBlock({}, {});
        } else {
            const auto text = cursor.block().text().left(cursor.positionInBlock());
            qsizetype spaces = 0;
            while (spaces < text.size() && text[spaces].isSpace()) ++spaces;
            cursor.insertBlock();
            cursor.insertText(text.left(spaces));
        }
        cursor.endEditBlock();
        prose_->setTextCursor(cursor);
        return true;
    }
    return false;
}

bool DocumentEditor::eventFilter(QObject* object, QEvent* event) {
    if (object == prose_) {
        if (event->type() == QEvent::KeyPress && handleKey(static_cast<QKeyEvent*>(event))) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::FocusIn) updateSelection();
    } else if (object == prose_->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) dismissSlash();
        if (event->type() == QEvent::MouseMove && !gutter_->menuOpen() && !isReadOnly()) {
            const auto point = static_cast<QMouseEvent*>(event)->position().toPoint();
            const int block = prose_->cursorForPosition(point).blockNumber();
            if (block != gutter_->blockNumber()) {
                gutter_->setBlock(block, prose_->document()->blockCount());
                positionControls();
            }
        }
        if (event->type() == QEvent::Resize) positionControls();
    }
    return QWidget::eventFilter(object, event);
}

EditorTabs::EditorTabs(QWidget* parent) : QTabBar(parent) {
    setDrawBase(false);
    setExpanding(false);
    setUsesScrollButtons(false);
    setElideMode(Qt::ElideNone);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    type(this, 12, QFont::Medium);
    if (parent) parent->installEventFilter(this);
}

bool EditorTabs::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        const int px = static_cast<QResizeEvent*>(event)->size().width() <= 460 ? 11 : 12;
        if (font().pixelSize() != px) type(this, px, QFont::Medium);
    }
    return QTabBar::eventFilter(watched, event);
}

QSize EditorTabs::tabSizeHint(int index) const {
    const int padding = font().pixelSize() == 11 ? 14 : 18;
    return {fontMetrics().horizontalAdvance(tabText(index)) + padding + (index == 0 ? 3 : 0)
            + (index == count() - 1 ? 3 : 0), 32};
}

void EditorTabs::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto radius = themeFor(*this).radius();
    p.setPen(Qt::NoPen);
    p.setBrush(colour(*this, Role::Muted));
    p.drawRoundedRect(rect(), radius, radius);
    for (int i = 0; i < count(); ++i) {
        const bool active = currentIndex() == i;
        const auto box = tabRect(i).intersected(rect().adjusted(3, 3, -3, -3));
        if (active) {
            const bool dark = themeFor(*this).mode() == ColorMode::Dark;
            p.setPen(Qt::NoPen);
            const bool ring = hasFocus() && !detail::quietFocus();
            if (dark || ring) p.setPen(colour(*this, ring ? Role::Ring : Role::Input));
            p.setBrush(colour(*this, dark ? Role::Input : Role::Background));
            p.drawRoundedRect(QRectF(box).adjusted(.5, .5, -.5, -.5), radius * .8, radius * .8);
        }
        p.setPen(colour(*this, active ? Role::Foreground : Role::MutedForeground));
        p.drawText(box, Qt::AlignCenter, tabText(i));
    }
}

namespace {

// Dynamic rows are widgets, never naked layouts. A button can synchronously
// change the filter or decide a note while its old row is handling clicked().
void clearRows(QVBoxLayout* layout) {
    while (auto* item = layout->takeAt(0)) {
        auto* widget = item->widget();
        widget->hide();
        widget->deleteLater();
        delete item;
    }
}

class ThreadCard final : public QFrame {
public:
    explicit ThreadCard(QWidget* parent) : QFrame(parent), contents(column(this, 0, 8)) {
        contents->setContentsMargins(13, 11, 13, 11);
    }
    QVBoxLayout* contents;
protected:
    void resizeEvent(QResizeEvent* event) override {
        QFrame::resizeEvent(event);
        contents->setContentsMargins(width() <= 460 ? QMargins(9, 9, 9, 9) : QMargins(13, 11, 13, 11));
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(colour(*this, Role::Background));
        painter.setPen(colour(*this, Role::Border));
        const auto radius = themeFor(*this).radius();
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    }
};

// Let the trailing controls move below the label rather than stretching the preview.
QFormLayout* wrapRow(QHBoxLayout* leading, QHBoxLayout* trailing) {
    auto* layout = new QFormLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->setLayout(0, QFormLayout::LabelRole, leading);
    layout->setLayout(0, QFormLayout::FieldRole, trailing);
    return layout;
}

bool matches(const ReviewThread::Thread& thread, ReviewThread::Filter filter) {
    return filter == ReviewThread::Filter::All || thread.resolved == (filter == ReviewThread::Filter::Resolved);
}

Button* locationButton(QWidget* parent, const QString& path, int line, int endLine = 0) {
    auto label = path;
    if (line > 0) label += ":" + QString::number(line);
    if (endLine > line) label += "–" + QString::number(endLine);
    auto* link = action(parent, {});
    auto font = link->font();
    font.setFamily(detail::inlineCodeFontFamily());
    font.setPixelSize(11);
    link->setFont(font);
    link->setButtonSize(ButtonSize::Sm);
    link->setFixedHeight(24);
    link->setText(literal(link->fontMetrics().elidedText(label, Qt::ElideMiddle, 192)));
    link->setIcon(werkIcon("file"));
    link->setIconSize({14, 14});
    link->setToolTip(tip(label));
    link->setAccessibleName(ReviewThread::tr("Open %1 at line %2").arg(path).arg(line));
    return link;
}

constexpr std::array filters{ReviewThread::Filter::All, ReviewThread::Filter::Open, ReviewThread::Filter::Resolved};

Badge* tag(QWidget* parent, const QString& text, Variant variant = Variant::Secondary) {
    auto* badge = new Badge({}, parent);
    type(badge, 12, QFont::Medium);
    badge->setFixedHeight(21);
    badge->setTextFormat(Qt::PlainText);
    badge->setText(text);
    badge->setVariant(variant);
    return badge;
}

} // namespace

ReviewThread::ReviewThread(QWidget* parent) : QFrame(parent) {
    setAccessibleName(tr("Review threads"));
    auto* layout = column(this, 0, 12);
    filters_ = new EditorTabs(this);
    filters_->setAccessibleName(tr("Filter discussion"));
    for (const auto filter : filters) {
        const int index = filters_->addTab(QString{});
        if (filter == filter_) filters_->setCurrentIndex(index);
    }
    layout->addWidget(filters_, 0, Qt::AlignLeading);
    cards_ = new QVBoxLayout;
    cards_->setSpacing(12);
    layout->addLayout(cards_);
    connect(filters_, &QTabBar::currentChanged, this, [this](int index) {
        if (index >= 0) setFilter(filters[static_cast<size_t>(index)]);
    });
    refresh();
}

void ReviewThread::setExpanded(bool expanded) {
    if (expanded_ == expanded) return;
    expanded_ = expanded;
    refresh();
}
void ReviewThread::setThreads(const QList<Thread>& threads) {
    threads_ = threads;
    refresh();
}

void ReviewThread::setFilter(Filter filter) {
    if (filter == filter_) return;
    filter_ = filter;
    refresh();
    emit filterChanged(filter);
}

int ReviewThread::count(Filter filter) const {
    return static_cast<int>(std::ranges::count_if(threads_, [filter](const auto& t) { return matches(t, filter); }));
}

bool ReviewThread::setResolved(const QString& id, bool resolved) {
    for (auto& thread : threads_) {
        if (thread.id != id || thread.resolved == resolved) continue;
        thread.resolved = resolved;
        const auto key = thread.id;
        refresh();
        emit resolvedChanged(key, resolved);
        return true;
    }
    return false;
}

void ReviewThread::refresh() {
    clearRows(cards_);
    const QStringList labels{tr("All"), tr("Open"), tr("Resolved")};
    for (int i = 0; i < filters_->count(); ++i) {
        const auto filter = filters[static_cast<size_t>(i)];
        filters_->setTabText(i, labels[i] + " " + QString::number(count(filter)));
        if (filter == filter_) filters_->setCurrentIndex(i);
    }
    if (!expanded_) return;
    for (const auto& thread : std::as_const(threads_)) {
        if (!matches(thread, filter_)) continue;
        auto* card = new ThreadCard(this);
        cards_->addWidget(card);
        auto* heading = row();
        if (thread.path.isEmpty()) {
            heading->addWidget(plain(card, tr("Review comment"), true));
        } else {
            auto* link = locationButton(card, thread.path, thread.line);
            heading->addWidget(link);
            connect(link, &Button::clicked, this, [this, path = thread.path, line = thread.line] {
                emit fileRequested(path, line);
            });
        }
        auto* controls = row(nullptr, 8);
        controls->addStretch();
        if (!thread.url.isEmpty()) {
            auto* external = action(card, tr("Link"));
            controls->addWidget(external);
            connect(external, &Button::clicked, this, [this, url = thread.url] { emit linkRequested(url); });
        }
        auto* resolve = action(card, thread.resolved ? tr("Reopen") : tr("Resolve"), Variant::Outline);
        connect(resolve, &Button::clicked, this, [this, id = thread.id, done = thread.resolved] {
            setResolved(id, !done);
        });
        controls->addWidget(resolve);
        card->contents->addLayout(wrapRow(heading, controls));
        for (const auto& comment : thread.comments)
            card->contents->addLayout(messageRow(card, comment.author, comment.text, comment.time, comment.avatar));
        if (thread.resolved) {
            auto* state = row(nullptr, 8);
            auto* check = new QLabel(card);
            check->setPixmap(werkIcon("circle-check").pixmap(14, 14));
            state->addWidget(check);
            state->addWidget(plain(card, tr("Resolved"), true), 1);
            card->contents->addLayout(state);
        } else {
            auto* reply = action(card, tr("Reply"));
            auto* form = new CommentEditor(card);
            form->setSubmitLabel(tr("Reply"));
            form->input()->setPlaceholderText(tr("Write a reply…"));
            form->input()->setAccessibleName(tr("Reply"));
            form->hide();
            card->contents->addWidget(reply, 0, Qt::AlignLeading);
            card->contents->addWidget(form);
            connect(reply, &Button::clicked, form, [reply, form] {
                reply->hide();
                form->show();
                form->setFocus();
            });
            connect(form, &CommentEditor::cancelled, reply, [reply, form] {
                form->hide();
                reply->show();
                reply->setFocus();
            });
            connect(form, &CommentEditor::submitted, this, [this, id = thread.id](const QString& text) {
                for (auto& target : threads_) {
                    if (target.id != id) continue;
                    target.comments.append({tr("You"), text, tr("Just now"), {}});
                    refresh();
                    emit replyAdded(id, text);
                    break;
                }
            });
        }
    }
    if (cards_->count()) return;
    const auto empty = filter_ == Filter::Open ? tr("No open threads.") :
                       filter_ == Filter::Resolved ? tr("No resolved threads.") : tr("No threads.");
    cards_->addWidget(plain(this, empty, true));
}

FindingNotes::FindingNotes(QWidget* parent) : QFrame(parent), notes_(column(this)) {
    setAccessibleName(tr("Review findings"));
}

void FindingNotes::setFindings(const QList<Finding>& findings) {
    findings_ = findings;
    refresh();
}

void FindingNotes::setPath(const QString& path) {
    if (path == path_) return;
    path_ = path;
    refresh();
}

QList<FindingNotes::Finding> FindingNotes::notes() const {
    QList<Finding> result;
    for (const auto& finding : findings_) {
        if (path_.isEmpty() || finding.path == path_) result.append(finding);
    }
    std::stable_sort(result.begin(), result.end(), [](const Finding& a, const Finding& b) {
        return a.endLine < b.endLine;
    });
    return result;
}

bool FindingNotes::decide(const QString& id, Decision decision) {
    for (auto& finding : findings_) {
        if (finding.id != id || finding.decision == decision) continue;
        const auto key = finding.id;
        finding.decision = decision;
        refresh();
        emit decisionChanged(key, decision);
        return true;
    }
    return false;
}

void FindingNotes::refresh() {
    clearRows(notes_);
    const auto visible = notes();
    for (const auto& note : visible) {
        auto* card = new QWidget(this);
        notes_->addWidget(card);
        auto* content = column(card, 0, 8);
        auto* header = row(nullptr, 8);
        auto* title = plain(card, note.title);
        type(title, 13, QFont::Bold);
        header->addWidget(title);
        if (!note.severity.isEmpty()) header->addWidget(tag(card, note.severity));
        const int line = note.startLine > 0 ? note.startLine : note.endLine;
        auto* link = locationButton(card, note.path, line, note.endLine);
        connect(link, &Button::clicked, this, [this, path = note.path, line] { emit lineRequested(path, line); });
        auto* location = row();
        location->addStretch();
        location->addWidget(link);
        content->addLayout(wrapRow(header, location));
        content->addWidget(plain(card, note.detail));
        if (!note.suggestion.isEmpty()) {
            auto* code = plain(card, note.suggestion);
            code->setAccessibleName(tr("Suggested change"));
            code->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            auto font = code->font();
            font.setFamily(detail::inlineCodeFontFamily());
            font.setPixelSize(12);
            code->setFont(font);
            code->setContentsMargins(10, 7, 10, 7);
            code->setMinimumHeight(31);
            code->setAutoFillBackground(true);
            detail::keepColour(*code, *code, QPalette::Window, [](const QWidget& w) { return colour(w, Role::Muted); });
            content->addWidget(code);
        }
        auto* actions = row(nullptr, 8);
        const auto choice = [this, card, id = note.id](const QString& text, Decision decision, Variant variant) {
            auto* button = action(card, text, variant);
            connect(button, &Button::clicked, this, [this, id, decision] { decide(id, decision); });
            return button;
        };
        if (note.decision == Decision::Pending) {
            actions->addWidget(choice(tr("Add to review"), Decision::Added, Variant::Default));
            actions->addWidget(choice(tr("Dismiss"), Decision::Dismissed, Variant::Ghost));
        } else {
            actions->addWidget(tag(card, note.decision == Decision::Added ? tr("Added") : tr("Dismissed")));
            actions->addWidget(choice(tr("Undo"), Decision::Pending, Variant::Outline));
        }
        actions->addStretch();
        content->addLayout(actions);
    }
}

} // namespace shadcn
