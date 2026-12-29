// SPDX-License-Identifier: MIT
#include "werk_page.hpp"
#include "demos.hpp"
#include "host.hpp"
#include "../wasm/werk/catalog.hpp"

#include <shadcn/navigation.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>
#include <QApplication>
#include <QFontDatabase>
#include <QHash>
#include <QKeyEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QTimer>
#include <algorithm>

namespace gallery {
namespace {
using namespace shadcn;

constexpr int directoryWidth = 222;
constexpr int columnGap = 28;
constexpr int mobileWidth = 760;

QString textOf(std::string_view value) {
    return QString::fromLatin1(value.data(), static_cast<qsizetype>(value.size()));
}

QString groupName(const QString& module) {
    static const QHash<QString, QString> names{
        {"controls", "Controls"}, {"layout", "Layout"}, {"search", "Search"},
        {"files", "Files & panes"}, {"editor", "Writing & review"}, {"changes", "Code & Git"},
        {"composer", "Composer"}, {"conversation", "Conversation & usage"},
        {"tools", "Developer tools"}, {"tasks", "Productivity"},
    };
    return names.value(module, module);
}

QColor ink(Role role) {
    const auto* style = qobject_cast<const Style*>(QApplication::style());
    const auto c = (style ? style->theme() : Theme::neutral()).color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}

void typeface(QWidget* widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget->font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    widget->setFont(font);
}

QLabel* label(QWidget* parent, const QString& text, int pixels, bool muted = false) {
    auto* item = new QLabel(text, parent);
    item->setTextFormat(Qt::PlainText);
    if (muted) item->setForegroundRole(QPalette::PlaceholderText);
    typeface(item, pixels);
    return item;
}

QHBoxLayout* row(QWidget* parent) {
    auto* layout = new QHBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    return layout;
}

int contentHeight(QWidget* widget, int width) {
    const int height = widget->hasHeightForWidth() ? widget->heightForWidth(width) : widget->sizeHint().height();
    return std::max(height, widget->minimumHeight());
}

class PreviewFrame final : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(ink(Role::Border));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 10, 10);
    }
};
} // namespace

// A real focusable button per preview. Filtering changes the caption, not the
// identity of the button or the lifetime of its editable canvas.
struct WerkPage::Entry final : public QAbstractButton {
    Entry(const werk::Preview& preview, QLabel* group, QWidget* parent)
        : QAbstractButton(parent), page(preview), heading(group), slug(textOf(page.id)),
          controls(textOf(page.controls).split(' ')) {
        setObjectName("werkNav-" + slug);
        setText(textOf(page.title));
        setAccessibleName(text());
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        line = new QHBoxLayout(this);
        line->setContentsMargins(10, 7, 10, 7);
        line->setSpacing(4);
        auto* name = label(this, text(), 13);
        caption = label(this, {}, 11, true);
        name->setAttribute(Qt::WA_TransparentForMouseEvents);
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        line->addWidget(name, 1);
        line->addWidget(caption);
        connect(this, &QAbstractButton::toggled, name, [name](bool active) {
            typeface(name, 13, active ? QFont::DemiBold : QFont::Normal);
        });
        connect(this, &QAbstractButton::clicked, this, [this] { navigate(slug); });
    }

    void describe(const QStringList& names, bool searching) {
        line->setDirection(searching ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        caption->setWordWrap(searching);
        caption->setText(searching ? names.join(", ") : QString::number(names.size()));
        setAccessibleDescription(names.join(", "));
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(isChecked() || underMouse() ? QBrush(ink(Role::Accent)) : Qt::NoBrush);
        p.setPen(hasFocus() ? QPen(ink(Role::Ring), 2) : Qt::NoPen);
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 8, 8);
    }

    const werk::Preview& page;
    QLabel *heading, *caption;
    QBoxLayout* line;
    QString slug;
    QStringList controls;
    QWidget* canvas = nullptr;
};

WerkPage::WerkPage(QWidget* parent) : QWidget(parent) {
    setObjectName("werkPage");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    overview_ = new QWidget(this);
    auto* overview = row(overview_);
    auto* heading = label(overview_, "Werk", 24);
    typeface(heading, 24, QFont::DemiBold);
    overview->addWidget(heading);
    auto* count = new shadcn::Badge({}, overview_);
    count->setVariant(shadcn::Variant::Secondary);
    overview->addWidget(count);
    overview->addStretch();
    status_ = label(overview_, {}, 12, true);
    status_->setObjectName("werkStatus");
    overview->addWidget(status_);

    search_ = new shadcn::Input(this);
    search_->setObjectName("werkSearch");
    search_->setAccessibleName(tr("Search Werk controls"));
    search_->setMaxLength(100);
    search_->setClearButtonEnabled(true);
    search_->addAction(shadcn::werkIcon("search"), QLineEdit::LeadingPosition);
    search_->installEventFilter(this);
    picker_ = new shadcn::SettingsSelect(this);
    picker_->setObjectName("werkPicker");
    picker_->setAccessibleName(tr("Werk preview"));
    picker_->setVariant(shadcn::Variant::Outline);
    picker_->setPopupAlign(shadcn::PopupAlign::Start);
    connect(picker_, &shadcn::SettingsSelect::activated, this, [](const QString& slug) { navigate(slug); });

    directory_ = new shadcn::ScrollArea(this);
    directory_->setObjectName("werkDirectory");
    directory_->setAccessibleName(tr("Werk previews"));
    directory_->setWidgetResizable(true);
    directory_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* list = new QWidget;
    auto* links = new QVBoxLayout(list);
    links->setContentsMargins(0, 0, 6, 8);
    links->setSpacing(2);
    int total = 0;
    QLabel* group = nullptr;
    std::string_view module;
    for (const auto& page : werk::previews) {
        if (page.module != module) {
            module = page.module;
            group = label(list, groupName(textOf(module)), 12, true);
            typeface(group, 12, QFont::DemiBold);
            group->setContentsMargins(10, 12, 0, 4);
            links->addWidget(group);
        }
        auto* entry = new Entry(page, group, list);
        entry->installEventFilter(this);
        entries_.append(entry);
        links->addWidget(entry);
        total += static_cast<int>(entry->controls.size());
    }
    links->addStretch();
    directory_->setWidget(list);
    list->installEventFilter(this);
    count->setText(tr("%1 controls").arg(total));
    search_->setPlaceholderText(tr("Search %1 controls").arg(total));
    hint_ = label(this, tr("Try a component name, such as DiffViewer."), 12, true);
    hint_->setWordWrap(true);

    result_ = new QWidget(this);
    header_ = new QWidget(result_);
    auto* header = row(header_);
    title_ = label(header_, {}, 18);
    title_->setObjectName("werkTitle");
    title_->setWordWrap(true);
    title_->setFocusPolicy(Qt::ClickFocus);
    header->addWidget(title_, 1);
    reset_ = new shadcn::Button({}, header_);
    reset_->setObjectName("werkReset");
    reset_->setVariant(shadcn::Variant::Ghost);
    reset_->setButtonSize(shadcn::ButtonSize::IconSm);
    reset_->setIcon(shadcn::werkIcon("retry"));
    reset_->setIconSize({16, 16});
    reset_->setAccessibleName(tr("Reset preview"));
    reset_->setToolTip(reset_->accessibleName());
    header->addWidget(reset_);
    view_ = new shadcn::Tabs(Qt::Horizontal, header_);
    view_->setAccessibleName(tr("Werk view"));
    view_->addTab("preview", tr("Preview")).setObjectName("werkViewPreview");
    view_->addTab("code", "C++").setObjectName("werkViewCode");
    view_->layout()->setSpacing(0);
    header->addWidget(view_);
    stage_ = new PreviewFrame(result_);
    stage_->setObjectName("werkPreview");
    types_ = new QWidget(result_);
    types_->setObjectName("werkTypes");
    types_->setAccessibleName(tr("Components in this preview"));

    connect(reset_, &QAbstractButton::clicked, this, [this] { select(current_, true); });
    connect(view_, &shadcn::Tabs::currentChanged, this, [this](const QString& value) {
        setCodeVisible(value == "code");
    });
    // Only explicit activation commits a URL. Clearing a transient search
    // restores the last URL, not the last first-match preview.
    connect(search_, &QLineEdit::textChanged, this, [this] {
        const bool editing = search_->hasFocus();
        filter();
        select(search_->text().trimmed().isEmpty() ? route_ : matches_.value(0));
        if (editing) search_->setFocus(Qt::OtherFocusReason);
    });
    connect(search_, &QLineEdit::returnPressed, this, [this] {
        if (matches_.isEmpty()) return;
        navigate(matches_.first()->slug);
        title_->setFocus(Qt::OtherFocusReason);
    });
    filter();
    open("werk");
}

void WerkPage::filter() {
    const auto term = search_->text().trimmed();
    const auto needle = werk::key(term.toStdString());
    const auto matches = [&needle](std::string_view field) {
        return werk::key(field).find(needle) != std::string::npos;
    };
    matches_.clear();
    QList<shadcn::SettingsSelect::Group> choices;
    QLabel* heading = nullptr;
    for (auto* entry : entries_) {
        if (heading != entry->heading) {
            heading = entry->heading;
            heading->hide();
        }
        const auto& page = entry->page;
        const bool all = needle.empty() || matches(page.id) || matches(page.title) || matches(page.module);
        QStringList names;
        for (const auto& type : entry->controls)
            if (all || matches(type.toStdString())) names.append(type);
        entry->setVisible(!names.isEmpty());
        if (names.isEmpty()) continue;
        if (heading->isHidden()) {
            heading->show();
            choices.append({heading->text(), {}});
        }
        choices.last().options.append({entry->slug, entry->text()});
        entry->describe(names, !term.isEmpty());
        matches_.append(entry);
    }
    picker_->setGroups(choices);
    const auto n = matches_.size();
    status_->setText(!n ? tr("No matching controls") : n == 1 ? tr("1 preview") : tr("%1 previews").arg(n));
}

void WerkPage::open(const QString& slug) {
    route_ = entries_.first(); // werk-controls is the landing page for #werk.
    for (auto* entry : entries_)
        if (entry->slug == slug) route_ = entry;
    if (!matches_.contains(route_)) {
        const QSignalBlocker block(search_);
        search_->clear();
        filter();
    }
    select(route_);
}

void WerkPage::select(Entry* entry, bool reset) {
    if (current_ != entry) {
        if (current_) {
            current_->setChecked(false);
            current_->canvas->hide();
        }
        delete source_;
        source_ = nullptr;
        current_ = entry;
        qDeleteAll(tags_);
        tags_.clear();
        if (entry) {
            title_->setText(entry->text());
            auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
            font.setPixelSize(11);
            for (const auto& type : entry->controls) {
                auto* tag = new shadcn::Badge(type, types_);
                tag->setVariant(shadcn::Variant::Outline);
                tag->setFont(font);
                tag->show();
                tags_.append(tag);
            }
        }
    }
    result_->setVisible(entry != nullptr);
    if (!entry) {
        arrange();
        return;
    }
    entry->setChecked(true);
    picker_->setValue(entry->slug);
    reveal_ = true;
    if (!entry->canvas || reset) {
        auto* previous = entry->canvas;
        entry->canvas = gallery::demo(entry->slug, stage_);
        delete previous;
        entry->canvas->installEventFilter(this);
    }
    entry->canvas->show();
    if (view_->currentValue() != "preview") {
        const QSignalBlocker block(view_);
        view_->setCurrentValue("preview");
    }
    setCodeVisible(false);
}

void WerkPage::setCodeVisible(bool visible) {
    if (visible && current_ && !source_) {
        source_ = sourceView("werk-" + textOf(current_->page.module), result_);
        source_->installEventFilter(this);
    }
    if (source_) source_->setVisible(visible);
    stage_->setVisible(!visible);
    reset_->setVisible(!visible);
    arrange();
}

// Measure and place with the same column rules. Hidden canvases never contribute
// a minimum width or height, and only the directory scrolls inside the page.
int WerkPage::layoutPage(int width, bool apply) const {
    const bool mobile = width <= mobileWidth;
    const int side = mobile ? width : directoryWidth;
    const int top = overview_->sizeHint().height() + 16;
    const int belowSearch = top + search_->sizeHint().height() + 10;
    if (apply) {
        overview_->setGeometry(0, 0, width, top - 16);
        search_->setGeometry(0, top, side, search_->sizeHint().height());
        picker_->setVisible(mobile && current_);
        directory_->setVisible(!mobile && current_);
        hint_->setVisible(!current_);
    }
    if (!current_) {
        const int h = contentHeight(hint_, side);
        if (apply) hint_->setGeometry(0, belowSearch, side, h);
        return belowSearch + h;
    }
    const int x = mobile ? 0 : directoryWidth + columnGap;
    const int y = mobile ? belowSearch + picker_->sizeHint().height() + 16 : top;
    const int w = std::max(1, width - x);
    int sideBottom = 0;
    if (mobile) {
        if (apply) picker_->setGeometry(0, belowSearch, side, picker_->sizeHint().height());
    } else {
        const int limit = std::max(240, window()->height() - 264);
        const int h = std::min(limit, contentHeight(directory_->widget(), side - 10));
        if (apply) directory_->setGeometry(0, belowSearch, side, h);
        sideBottom = belowSearch + h;
    }
    if (apply) typeface(title_, mobile ? 16 : 18, QFont::DemiBold);
    const int headerHeight = contentHeight(header_, w);
    int offset = headerHeight + 12;
    if (apply) header_->setGeometry(0, 0, w, headerHeight);
    if (source_ && !source_->isHidden()) {
        const int h = contentHeight(source_, w);
        if (apply) source_->setGeometry(0, offset, w, h);
        offset += h;
    } else {
        const int inner = std::max(1, w - 2);
        const int h = std::max(318, contentHeight(current_->canvas, inner));
        if (apply) {
            stage_->setGeometry(0, offset, w, h + 2);
            current_->canvas->setGeometry(1, 1, inner, h);
        }
        offset += h + 2;
    }
    offset += 14;
    int left = 0, line = 0, lineHeight = 0;
    for (auto* tag : tags_) {
        const auto size = tag->sizeHint();
        if (left && left + size.width() > w) {
            left = 0;
            line += lineHeight + 6;
            lineHeight = 0;
        }
        lineHeight = std::max(lineHeight, size.height());
        if (apply) tag->setGeometry(left, line, std::min(w, size.width()), size.height());
        left += size.width() + 6;
    }
    if (apply) types_->setGeometry(0, offset, w, line + lineHeight);
    offset += line + lineHeight;
    if (apply) result_->setGeometry(x, y, w, offset);
    return std::max(sideBottom, y + offset);
}

int WerkPage::heightForWidth(int width) const { return layoutPage(std::max(1, width), false); }
QSize WerkPage::sizeHint() const { return {1120, heightForWidth(1120)}; }

void WerkPage::arrange() {
    if (!isVisible()) return;
    const int oldHeight = directory_->height();
    if (directory_->isHidden()) reveal_ = true;
    const int height = layoutPage(width(), true);
    if (minimumHeight() != height) {
        setMinimumHeight(height);
        updateGeometry();
    }
    if ((reveal_ || oldHeight != directory_->height()) && directory_->isVisible() && current_) {
        directory_->widget()->layout()->activate();
        directory_->ensureWidgetVisible(current_, 0, 4);
        reveal_ = false;
    }
}

bool WerkPage::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    if (event->type() == QEvent::Show && window() != this) window()->installEventFilter(this);
    if (event->type() == QEvent::Show || event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)
        arrange();
    return handled;
}

bool WerkPage::eventFilter(QObject* target, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (target == search_) {
            if (key == Qt::Key_Escape) {
                search_->clear();
                return true;
            }
            if (key == Qt::Key_Down && !matches_.isEmpty()) {
                if (picker_->isVisible()) {
                    picker_->setFocus();
                    picker_->showPopup();
                } else matches_.first()->setFocus(Qt::TabFocusReason);
                return true;
            }
        } else if (target->parent() == directory_->widget()) {
            for (qsizetype i = 0; i < matches_.size(); ++i) {
                if (target != matches_[i]) continue;
                if (key == Qt::Key_Return || key == Qt::Key_Enter) matches_[i]->click();
                else if (key == Qt::Key_Escape || (key == Qt::Key_Up && !i)) search_->setFocus();
                else if (key == Qt::Key_Up) matches_[i - 1]->setFocus(Qt::BacktabFocusReason);
                else if (key == Qt::Key_Down) matches_[(i + 1) % matches_.size()]->setFocus(Qt::TabFocusReason);
                else break;
                return true;
            }
        }
    }
    // WerkCanvas relays its content's LayoutRequest. Measure after it has
    // arranged the content, coalescing related show/resize events into one pass.
    const auto type = event->type();
    const bool content = (current_ && target == current_->canvas) || target == source_ || target == directory_->widget();
    if (!pending_ && ((content && (type == QEvent::Show || type == QEvent::LayoutRequest || type == QEvent::Resize)) ||
                      (target == window() && type == QEvent::Resize))) {
        pending_ = true;
        QTimer::singleShot(0, this, [this] {
            pending_ = false;
            arrange();
        });
    }
    return QWidget::eventFilter(target, event);
}
} // namespace gallery
