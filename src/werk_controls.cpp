// SPDX-License-Identifier: MIT
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/overlays.hpp>

#include "button_surface.hpp"
#include "code_font.hpp"
#include "scrollbar_style.hpp"

#include <QAccessible>
#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QListWidget>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QTextLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace shadcn {
namespace {

const Style* installedStyle(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style;
    return qobject_cast<const Style*>(QApplication::style());
}

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = installedStyle(widget)) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

bool reduced(const QWidget& widget) {
    const auto* style = installedStyle(widget);
    return style && style->motion() == MotionPolicy::Reduced;
}

QColor colour(const Theme& theme, Role role) {
    const auto c = theme.color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

QColor colour(const QWidget& widget, Role role) { return colour(themeFor(widget), role); }

QColor alpha(QColor value, float opacity) {
    value.setAlphaF(value.alphaF() * opacity);
    return value;
}

// Neutral themes have no success/warning/info roles. Use the matching shadcn preset
// for just that ink, retaining the current light/dark mode and surrounding surface.
QColor statusInk(const QWidget& widget, StatusTone tone) {
    const auto& theme = themeFor(widget);
    if (tone == StatusTone::Idle) return colour(theme, Role::Foreground);
    if (tone == StatusTone::Bad) return colour(theme, Role::Destructive);
    const auto preset = tone == StatusTone::Good ? ThemePreset::Emerald
                      : tone == StatusTone::Warn ? ThemePreset::Amber : ThemePreset::Blue;
    return colour(Theme::preset(preset, theme.mode()), Role::Primary);
}

void textInk(QWidget& widget, Role role) {
    auto palette = widget.palette();
    palette.setColor(QPalette::WindowText, colour(widget, role));
    widget.setPalette(palette);
}

QFont smallFont(const QWidget& widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget.font();
    if (widget.property("shadcnChoiceList").toBool() && font.pixelSize()>0)
        pixels = pixels==13 ? font.pixelSize() : qRound(pixels*font.pixelSize()/14.0);
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

QFont triggerFont(const SettingsSelect& button, qreal size) {
    int pixels = button.buttonSize()==ButtonSize::Default ? 13 : qRound(size);
    if (button.property("shadcnUseWidgetFont").toBool() && button.font().pixelSize()>0)
        pixels = button.font().pixelSize();
    return smallFont(button, pixels, QFont::Medium);
}

// QPushButton interprets '&' even when the label originates in user data.
QString buttonText(QString label) { return label.replace(u'&', QStringLiteral("&&")); }

void announceText(QWidget* widget, const QString& text, bool urgent = false) {
    if (!widget->isVisible() || text.isEmpty()) return;
    QAccessibleAnnouncementEvent event(widget, text);
    event.setPoliteness(urgent ? QAccessible::AnnouncementPoliteness::Assertive
                               : QAccessible::AnnouncementPoliteness::Polite);
    QAccessible::updateAccessibility(&event);
}

QIcon chevron(bool open) { return open ? werkIcon("chevron-up") : werkIcon("chevron-down"); }

} // namespace

StatusDot::StatusDot(QWidget* parent) : StatusDot(StatusTone::Idle, parent) {}

StatusDot::StatusDot(StatusTone tone, QWidget* parent)
    : QWidget(parent), animation_(new QVariantAnimation(this)) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setTone(tone);
    animation_->setDuration(2000);
    animation_->setLoopCount(-1);
    animation_->setStartValue(0.0);
    animation_->setEndValue(2.0);
    connect(animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

QSize StatusDot::sizeHint() const { return {12, 12}; }

void StatusDot::setTone(StatusTone tone) {
    tone_ = tone;
    switch (tone) {
    case StatusTone::Idle: setAccessibleName(tr("Idle")); break;
    case StatusTone::Good: setAccessibleName(tr("Connected")); break;
    case StatusTone::Warn: setAccessibleName(tr("Warning")); break;
    case StatusTone::Bad: setAccessibleName(tr("Error")); break;
    case StatusTone::Info: setAccessibleName(tr("Information")); break;
    }
    update();
}

void StatusDot::setPulse(bool enabled) {
    pulse_ = enabled;
    updatePulse();
}

void StatusDot::updatePulse() {
    if (pulse_ && isVisible() && isEnabled() && !reduced(*this)) animation_->start();
    else animation_->stop();
    update();
}

bool StatusDot::event(QEvent* event) {
    const auto handled = QWidget::event(event);
    switch (event->type()) {
    case QEvent::Hide: case QEvent::Show: case QEvent::EnabledChange:
    case QEvent::StyleChange: case QEvent::PaletteChange: updatePulse(); break;
    default: break;
    }
    return handled;
}

void StatusDot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (animation_->state() == QAbstractAnimation::Running)
        p.setOpacity(pulse_opacity(animation_->currentValue().toDouble()));
    const auto ink = statusInk(*this, tone_);
    const auto radius = std::min(width(), height()) / 2.;
    const QPointF center(width() / 2., height() / 2.);
    p.setPen(Qt::NoPen);
    p.setBrush(alpha(ink, tone_ == StatusTone::Idle ? .10f : .20f));
    p.drawEllipse(center, radius, radius);
    p.setBrush(alpha(ink, tone_ == StatusTone::Idle ? .30f : .70f));
    p.drawEllipse(center, radius / 2, radius / 2);
}

CopyButton::CopyButton(QWidget* parent) : CopyButton({}, parent) {}

CopyButton::CopyButton(const QString& text, QWidget* parent)
    : Button({}, parent), text_(text), tip_(new Tooltip({}, this)) {
    setVariant(Variant::Ghost);
    setButtonSize(ButtonSize::IconXs);
    setIcon(werkIcon("copy"));
    tip_->attach(*this);
    setLabel(tr("Copy"));
    reset_.setSingleShot(true);
    reset_.setInterval(1600);
    connect(&reset_, &QTimer::timeout, this, &CopyButton::resetFeedback);
    connect(this, &Button::clicked, this, &CopyButton::copy);
}

void CopyButton::setLabel(const QString& label) {
    label_ = label.isEmpty() ? tr("Copy") : label;
    setAccessibleName(label_);
    if (!isCopied()) tip_->setText(label_);
}

void CopyButton::setCopyText(const QString& text) {
    if (text_ == text) return;
    text_ = text;
    if (isCopied()) resetFeedback();
}

void CopyButton::copy() {
    auto* clipboard = QGuiApplication::clipboard();
    if (!isEnabled() || !clipboard || text_.isEmpty()) return;
    QPointer<CopyButton> guard(this);
    const auto payload = text_;
    clipboard->setText(payload);
    if (!guard || text_ != payload) return;
    const bool alreadyCopied = isCopied();
    reset_.start();
    setIcon(werkIcon("check"));
    tip_->setText(tr("Copied"));
    announceText(this, tr("Copied"));
    if (!alreadyCopied) emit copiedChanged(true);
    if (guard) emit copied();
}

void CopyButton::resetFeedback() {
    reset_.stop();
    setIcon(werkIcon("copy"));
    tip_->setText(label_);
    emit copiedChanged(false);
}

QColor CopyButton::labelColour(const QColor& base) const {
    return isCopied() ? statusInk(*this, StatusTone::Good) : base;
}

InfoHint::InfoHint(QWidget* parent) : InfoHint({}, parent) {}

InfoHint::InfoHint(const QString& hint, QWidget* parent)
    : Button({}, parent), tip_(new Tooltip(hint, this)) {
    setLabel(tr("More info"));
    setButtonSize(ButtonSize::IconXs);
    setVariant(Variant::Ghost);
    setText(QStringLiteral("?"));
    setCursor(Qt::WhatsThisCursor);
    tip_->attach(*this);
    connect(this, &Button::clicked, this, [this] {
        if (isVisible() && !this->hint().isEmpty()) tip_->showFor(*this, Side::Top);
    });
}

void InfoHint::setLabel(const QString& label) { setAccessibleName(label.isEmpty() ? tr("More info") : label); }
void InfoHint::setHint(const QString& hint) { tip_->setText(hint); }

LinkChip::LinkChip(QWidget* parent) : LinkChip({}, {}, parent) {}
LinkChip::LinkChip(const QUrl& url, QWidget* parent) : LinkChip(url, {}, parent) {}

LinkChip::LinkChip(const QUrl& url, const QString& title, QWidget* parent)
    : Button({}, parent), url_(url), title_(title), tip_(new Tooltip({}, this)) {
    setButtonSize(ButtonSize::Xs);
    setVariant(Variant::Secondary);
    setIcon(werkIcon("globe"));
    setCursor(Qt::PointingHandCursor);
    setLayoutDirection(Qt::LeftToRight);
    tip_->attach(*this);
    refresh();
    connect(this, &Button::clicked, this, [this] {
        if (url_.isValid() && !url_.isEmpty()) emit activated(url_);
    });
}

QString LinkChip::linkLabel(const QUrl& url, const QString& title) {
    if (const auto trimmed = title.trimmed(); !trimmed.isEmpty()) return trimmed;
    QString host = url.host();
    if (!url.isValid() || host.isEmpty()) return url.toString();
    if (host.startsWith(QStringLiteral("www."), Qt::CaseInsensitive)) host.remove(0, 4);
    const auto parts = url.path(QUrl::FullyEncoded).split(u'/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return host;
    auto last = QUrl::fromPercentEncoding(parts.constLast().toLatin1());
    if (last.size() > 28) {
        last.truncate(last.at(26).isHighSurrogate() ? 26 : 27);
        last += u'…';
    }
    return host + (parts.size() == 1 ? QStringLiteral("/") : QStringLiteral("/…/")) + last;
}

void LinkChip::setUrl(const QUrl& url) { url_ = url; refresh(); }
void LinkChip::setTitle(const QString& title) { title_ = title; refresh(); }

void LinkChip::refresh() {
    const auto label = linkLabel(url_, title_);
    setText(buttonText(label));
    setAccessibleName(label.isEmpty() ? tr("Link") : label);
    tip_->setText(url_.toString());
}

void LinkChip::keyPressEvent(QKeyEvent* event) {
    if (event->matches(QKeySequence::Copy) && url_.isValid() && !url_.isEmpty()) {
        if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(url_.toString(QUrl::FullyEncoded));
        event->accept();
        return;
    }
    Button::keyPressEvent(event);
}

CostTag::CostTag(QWidget* parent) : CostTag(0., parent) {}

CostTag::CostTag(double usd, QWidget* parent)
    : Button({}, parent), usd_(usd), tip_(new Tooltip({}, this)) {
    setVariant(Variant::Ghost);
    setButtonSize(ButtonSize::Xs);
    setTrailingIcon(true);
    tip_->attach(*this);
    refresh();
}

QString CostTag::formatUsd(double usd) {
    if (!std::isfinite(usd)) return QStringLiteral("—");
    if (usd > 0 && usd < .005) return QStringLiteral("<$0.01");
    const QLocale us(QLocale::English, QLocale::UnitedStates);
    return u'$' + us.toString(usd, 'f', 2);
}

void CostTag::setUsd(double usd) { usd_ = usd; refresh(); }
void CostTag::setSubscription(bool subscription) { subscription_ = subscription; refresh(); }
void CostTag::setHint(const QString& hint) { hint_ = hint; refresh(); }

void CostTag::refresh() {
    const auto amount = formatUsd(usd_);
    setText(amount);
    setIcon(subscription_ ? werkIcon("circle-dot") : QIcon());
    setAccessibleName(subscription_ ? tr("%1, subscription estimate").arg(amount) : amount);
    const auto fallback = subscription_ ? tr("Includes an estimate for work covered by your subscription.")
                                        : tr("Cost in US dollars");
    tip_->setText(hint_.isEmpty() ? fallback : hint_);
}

KeyHint::KeyHint(QWidget* parent) : KeyHint({}, {}, parent) {}

KeyHint::KeyHint(const QString& key, const QString& label, QWidget* parent)
    : QWidget(parent), key_(new Kbd(key, this)), label_(new QLabel(this)) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    row->addWidget(key_);
    row->addWidget(label_);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    key_->setFont(smallFont(*this, 11, QFont::Medium));
    label_->setFont(smallFont(*this, 12));
    label_->setTextFormat(Qt::PlainText);
    setLabel(label);
}

void KeyHint::setKey(const QString& key) { key_->setText(key); refresh(); }
void KeyHint::setLabel(const QString& label) { label_->setText(label); refresh(); }

void KeyHint::refresh() {
    key_->setVisible(!key().isEmpty());
    key_->setAccessibleName(key());
    label_->setVisible(!label().isEmpty());
    textInk(*label_, Role::MutedForeground);
    setAccessibleName((key() + u' ' + label()).trimmed());
}

void KeyHint::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) refresh();
}

namespace detail {
namespace {

using Option = SettingsSelect::Option;

// Keep real text, accessible descriptions and enabled flags on the list items. Only
// the rendering is custom, so navigation and type-ahead still have a native model.
class ChoiceDelegate final : public QStyledItemDelegate {
public:
    ChoiceDelegate(QListWidget& list, bool checks) : QStyledItemDelegate(&list), list_(list), checks_(checks) {}

    QList<Option> options;
    int selected = -1;
    int rowWidth = 260;

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        const auto id = index.data(Qt::UserRole);
        if (!id.isValid()) return {0, 26};
        const auto& entry = options.at(id.toInt());
        if (entry.description.isEmpty()) return {0, 34};
        const auto w = columns(entry, rowWidth).body.width();
        const int h = entry.singleLineDescription ? QFontMetrics(smallFont(list_, 12)).height()
            : descriptionHeight(entry.description, w);
        return {0, 36 + h};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& opt, const QModelIndex& index) const override {
        const auto id = index.data(Qt::UserRole);
        const auto text = colour(list_, Role::PopoverForeground);
        const auto muted = colour(list_, Role::MutedForeground);
        const auto row = opt.rect;
        auto visual = [&](QRect logical) {
            return QStyle::visualRect(opt.direction, row, logical.translated(row.topLeft()));
        };
        painter->save();
        painter->setClipRect(row, Qt::IntersectClip);
        painter->setRenderHint(QPainter::Antialiasing);
        auto line = [&](const QRect& rect, const QString& label, const QFont& font, const QColor& ink,
                        Qt::Alignment align = Qt::AlignLeading) {
            if (rect.width() < 1) return;
            painter->setFont(font);
            painter->setPen(ink);
            const auto elided = QFontMetrics(font).elidedText(label, Qt::ElideRight, rect.width());
            painter->drawText(visual(rect), static_cast<int>(align | Qt::AlignVCenter) | Qt::TextSingleLine, elided);
        };
        if (!id.isValid()) {
            line({10, 0, row.width() - 20, row.height()}, index.data().toString(),
                 smallFont(list_, 12, QFont::DemiBold), muted);
            painter->restore();
            return;
        }
        const auto& entry = options.at(id.toInt());
        const bool active = opt.state.testFlag(QStyle::State_Selected);
        const auto ink = entry.danger ? colour(list_, Role::Destructive)
                      : active ? colour(list_, Role::AccentForeground) : text;
        if (!entry.enabled) painter->setOpacity(.45);
        if (active) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(entry.danger ? alpha(ink, .12f) : colour(list_, Role::Accent));
            const double radius = std::max(0., themeFor(list_).radius() - 4.);
            painter->drawRoundedRect(row, radius, radius);
        }
        const auto parts = columns(entry, row.width());
        if (!entry.icon.isNull()) {
            painter->setPen(muted);
            entry.icon.paint(painter, visual(parts.icon));
        }
        line(parts.body, entry.label, smallFont(list_, 13), ink);
        if (!entry.description.isEmpty()) {
            const QRect detail(parts.body.x(), 24, parts.body.width(), row.height() - 28);
            const auto font = smallFont(list_, 12);
            if (entry.singleLineDescription) line(detail, entry.description, font, muted);
            else {
                painter->setPen(muted);
                painter->setFont(font);
                const auto area = visual(detail);
                descriptionHeight(entry.description, area.width(), painter, area.topLeft());
            }
        }
        if (!entry.meta.isEmpty()) line(parts.meta, entry.meta, smallFont(list_, 11), muted, Qt::AlignTrailing);
        if (!entry.badge.isEmpty()) {
            painter->setBrush(colour(list_, Role::Muted));
            painter->setPen(QPen(colour(list_, Role::Border), 1));
            painter->drawRoundedRect(visual(parts.badge), 4, 4);
            line(parts.badge.adjusted(3, 0, -3, 0), entry.badge, smallFont(list_, 10, QFont::Medium),
                 muted, Qt::AlignHCenter);
        }
        if (!entry.hint.isEmpty()) {
            painter->setPen(muted);
            werkIcon("circle-dot").paint(painter, visual(parts.hint));
        }
        if (checks_ && selected == id.toInt()) {
            painter->setPen(colour(list_, Role::Primary));
            werkIcon("check").paint(painter, visual(parts.check));
        }
        painter->restore();
    }

private:
    // Use the same line breaks for measurement and paint. TextWrapAnywhere
    // splits ordinary words even when they fit on the following line.
    int descriptionHeight(const QString& text, int width, QPainter* painter = nullptr, QPoint origin = {}) const {
        QTextLayout layout(text, smallFont(list_, 12));
        QTextOption format;
        format.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        format.setTextDirection(list_.layoutDirection());
        layout.setTextOption(format);
        layout.beginLayout();
        qreal height = 0;
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            line.setPosition({0, height});
            height += line.height();
        }
        layout.endLayout();
        if (painter) layout.draw(painter, origin);
        return qCeil(height);
    }
    struct Parts { QRect icon, body, meta, badge, hint, check; };
    Parts columns(const Option& entry, int width) const {
        Parts parts;
        int left = 10;
        int right = width - 10;
        if (!entry.icon.isNull()) {
            parts.icon = {left, 7, 16, 16};
            left += 23;
        }
        auto trailing = [&](int w, int h) {
            right -= w;
            const QRect rect(right, (30 - h) / 2, w, h);
            right -= 6;
            return rect;
        };
        if (checks_) parts.check = trailing(16, 16);
        if (!entry.hint.isEmpty()) parts.hint = trailing(14, 14);
        if (!entry.meta.isEmpty()) {
            const auto w = QFontMetrics(smallFont(list_, 11)).horizontalAdvance(entry.meta);
            parts.meta = trailing(std::min(w, std::max(0, (right - left) / 3)), 18);
        }
        if (!entry.badge.isEmpty()) {
            const auto w = QFontMetrics(smallFont(list_, 10, QFont::Medium)).horizontalAdvance(entry.badge) + 10;
            parts.badge = trailing(std::min(w, std::max(0, (right - left) / 2)), 18);
        }
        parts.body = {left, 0, std::max(1, right - left), 30};
        return parts;
    }
    QListWidget& list_;
    bool checks_;
};

} // namespace

/// Shared popup, not a second public Command implementation. The trigger retains the
/// committed value; selection in the list is only the provisional keyboard highlight.
class ChoicePopup final : public Popover {
public:
    ChoicePopup(QWidget& owner, bool checks, bool searchable)
        : Popover(&owner), owner_(owner), list_(new QListWidget(this)),
          rows_(new ChoiceDelegate(*list_, checks)), empty_(new QLabel(this)) {
        content().setContentsMargins(5, 5, 5, 5);
        content().setSpacing(4);
        if (owner.property("shadcnUseWidgetFont").toBool()) {
            list_->setFont(QApplication::font());
            list_->setProperty("shadcnChoiceList",true);
        }
        setAccessibleName(tr("Options"));
        if (searchable) {
            input = new Input(this);
            input->setPlaceholderText(tr("Search…"));
            input->setAccessibleName(input->placeholderText());
            input->installEventFilter(this);
            content().addWidget(input);
            connect(input, &QLineEdit::textChanged, this, [this] { filter(); });
        }
        list_->setAccessibleName(tr("Options"));
        list_->setFrameShape(QFrame::NoFrame);
        // Let the popover paint the surface behind unselected rows. A hidden
        // popup can otherwise keep the viewport's previous theme background.
        list_->viewport()->setAutoFillBackground(false);
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list_->setSelectionMode(QAbstractItemView::SingleSelection);
        list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        list_->setMouseTracking(true);
        list_->setItemDelegate(rows_);
        list_->installEventFilter(this);
        content().addWidget(list_);
        empty_->setTextFormat(Qt::PlainText);
        empty_->setText(tr("No matches."));
        empty_->setAlignment(Qt::AlignCenter);
        empty_->setWordWrap(true);
        empty_->setMinimumHeight(54);
        content().addWidget(empty_);
        refreshTheme();
        connect(list_, &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
            if (selectable(item)) list_->setCurrentItem(item);
        });
        connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { choose(item); });
    }

    Input* input = nullptr;
    PopupAlign align = PopupAlign::End;
    bool commandWidth = false;
    std::function<void(bool)> openChanged;
    std::function<void(int, const QString&)> picked;

    void setEmptyText(const QString& text) { empty_->setText(text); }

    void setRows(const QList<Option>& options, const QList<SettingsSelect::Group>& groups = {},
                 const QString& heading = {}) {
        list_->clear();
        rows_->options.clear();
        rows_->selected = -1;
        auto add = [this](const QString& label, const QList<Option>& choices) {
            int header = -1;
            if (!label.isEmpty() && !choices.isEmpty()) {
                header = list_->count();
                auto* title = new QListWidgetItem(label, list_);
                title->setFlags(Qt::NoItemFlags);
            }
            for (const auto& option : choices) {
                auto* item = new QListWidgetItem(option.label);
                item->setData(Qt::UserRole, static_cast<int>(rows_->options.size()));
                item->setData(Qt::UserRole + 1, header);
                item->setFlags(option.enabled ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::NoItemFlags);
                QStringList info;
                for (const auto& part : {option.description, option.meta, option.badge, option.hint})
                    if (!part.isEmpty()) info.append(part);
                item->setData(Qt::AccessibleDescriptionRole, info.join(QStringLiteral(". ")));
                if (!info.isEmpty()) item->setToolTip(Qt::convertFromPlainText(info.join(u'\n')));
                rows_->options.append(option);
                list_->addItem(item);
            }
        };
        add(heading, options);
        for (const auto& group : groups) add(group.label, group.options);
        filter();
    }

    const Option* selectedOption() const {
        return rows_->selected < 0 ? nullptr : &rows_->options.at(rows_->selected);
    }

    void setValue(const QString& value) {
        rows_->selected = -1;
        if (!value.isNull()) {
            for (int i = 0; i < rows_->options.size(); ++i) {
                if (rows_->options.at(i).value == value) {
                    rows_->selected = i;
                    break;
                }
            }
        }
        list_->viewport()->update();
        if (isVisible()) filter();
    }

    void open() {
        if (isVisible() || !owner_.isEnabled() || !owner_.isVisible()) return;
        refreshTheme();
        if (input) input->clear();
        const auto available = owner_.screen()->availableGeometry().width() - 8;
        int wanted = input ? (commandWidth ? 340 : std::max(272, owner_.width())) : 272;
        if (!input) {
            for (const auto& option : std::as_const(rows_->options)) {
                const auto width = list_->fontMetrics().horizontalAdvance(option.label) + 88;
                wanted = std::max(wanted, std::min(320, width));
                if (!option.description.isEmpty() && !option.singleLineDescription) {
                    const QFontMetrics metrics(smallFont(*list_, 12));
                    const auto detail = metrics.horizontalAdvance(option.description) + (option.icon.isNull() ? 68 : 91);
                    wanted = std::max(wanted, std::min(360, detail));
                }
            }
        }
        wanted = std::max(1, std::min(wanted, available));
        rows_->rowWidth = std::max(1, wanted - 10 - list_->verticalScrollBar()->sizeHint().width());
        setContentWidth(wanted);
        filter();
        showFor(owner_, Side::Bottom, input ? 4 : 6);
        alignToOwner();
        if (input) input->setFocus(Qt::PopupFocusReason);
        else if (list_->isVisible()) list_->setFocus(Qt::PopupFocusReason);
        if (auto* item = list_->currentItem()) list_->scrollToItem(item);
        if (openChanged) openChanged(true);
    }

protected:
    void hideEvent(QHideEvent* event) override {
        Popover::hideEvent(event);
        if (openChanged) openChanged(false);
    }

    void changeEvent(QEvent* event) override {
        Popover::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) refreshTheme();
    }

    bool eventFilter(QObject* object, QEvent* event) override {
        if ((object == input || object == list_) && event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            switch (key->key()) {
            case Qt::Key_Escape: hide(); return true;
            case Qt::Key_Return: case Qt::Key_Enter: choose(list_->currentItem()); return true;
            case Qt::Key_Space:
                if (object == list_) { choose(list_->currentItem()); return true; }
                break;
            case Qt::Key_Up: case Qt::Key_Down:
                if (key->modifiers().testFlag(Qt::AltModifier) && key->key() == Qt::Key_Up) hide();
                else step(key->key() == Qt::Key_Up ? -1 : 1);
                return true;
            case Qt::Key_Home: case Qt::Key_End:
                if (object == list_) {
                    list_->setCurrentRow(-1);
                    step(key->key() == Qt::Key_Home ? 1 : -1);
                    return true;
                }
                break;
            case Qt::Key_Tab: case Qt::Key_Backtab:
                hide();
                return true;
            default: break;
            }
        }
        const auto result = Popover::eventFilter(object, event);
        if (isVisible() && (object == &owner_ || object == owner_.window())) {
            if (event->type() == QEvent::Move || event->type() == QEvent::Resize) alignToOwner();
            if (event->type() == QEvent::EnabledChange && !owner_.isEnabled()) hide();
        }
        return result;
    }

private:
    void refreshTheme() {
        auto palette = list_->palette();
        palette.setColor(QPalette::Base, colour(*this, Role::Popover));
        palette.setColor(QPalette::Text, colour(*this, Role::PopoverForeground));
        list_->setPalette(palette);
        refreshScrollBars(*list_->verticalScrollBar());
        textInk(*empty_, Role::MutedForeground);
    }

    void alignToOwner() {
        const auto area = owner_.screen()->availableGeometry().adjusted(4, 4, -4, -4);
        const bool end = (align == PopupAlign::End) != owner_.isRightToLeft();
        const int left = owner_.mapToGlobal(QPoint{}).x() + (end ? owner_.width() - width() : 0);
        move(std::clamp(left, area.left(), std::max(area.left(), area.right() + 1 - width())), y());
    }

    static bool selectable(const QListWidgetItem* item) {
        return item && !item->isHidden() && item->flags().testFlag(Qt::ItemIsEnabled)
            && item->flags().testFlag(Qt::ItemIsSelectable);
    }

    void choose(QListWidgetItem* item) {
        if (!isVisible() || !selectable(item) || !owner_.isEnabled()) return;
        const int id = item->data(Qt::UserRole).toInt();
        const auto value = rows_->options.at(id).value;
        const auto callback = picked;
        QPointer<ChoicePopup> guard(this);
        hide();
        if (guard && callback) callback(id, value);
    }

    void step(int delta) {
        const auto count = list_->count();
        auto row = list_->currentRow();
        if (row < 0 && delta < 0) row = count;
        for (int n = 0; n < count; ++n) {
            row = (row + delta + count) % count;
            if (!selectable(list_->item(row))) continue;
            list_->setCurrentRow(row);
            list_->scrollToItem(list_->currentItem());
            break;
        }
    }

    void filter() {
        const auto query = input ? input->text().trimmed() : QString();
        QListWidgetItem* current = nullptr;
        const int maximum = input ? 288 : 342;
        int height = 0;
        int matches = 0;
        for (int row = 0; row < list_->count(); ++row) {
            auto* item = list_->item(row);
            const auto id = item->data(Qt::UserRole);
            if (!id.isValid()) {
                item->setHidden(true);
                continue;
            }
            const auto& choice = rows_->options.at(id.toInt());
            bool match = query.isEmpty() || choice.alwaysShown ||
                choice.label.contains(query, Qt::CaseInsensitive) || choice.description.contains(query, Qt::CaseInsensitive);
            if (!match && parentWidget() && parentWidget()->property("shadcnFuzzySearch").toBool()) {
                // Optional ordered-subsequence search for long, multiword names.
                const auto label=choice.label.toCaseFolded();
                qsizetype at=0;
                match=true;
                for (const auto c : query.toCaseFolded()) {
                    if (c.isSpace()) continue;
                    at=label.indexOf(c,at);
                    if (at<0) {match=false; break;}
                    ++at;
                }
            }
            item->setHidden(!match);
            if (!match) continue;
            auto* heading = list_->item(item->data(Qt::UserRole + 1).toInt());
            if (heading && heading->isHidden()) {
                heading->setHidden(false);
                height += 26;
            }
            ++matches;
            if (height < maximum) height += rows_->sizeHint({}, list_->indexFromItem(item)).height();
            if (choice.enabled && (!current || (query.isEmpty() && rows_->selected == id.toInt()))) current = item;
        }
        list_->setFixedHeight(std::min(maximum, height));
        list_->setVisible(matches > 0);
        empty_->setVisible(matches == 0);
        list_->setCurrentItem(current, QItemSelectionModel::ClearAndSelect);
        if (isVisible()) {
            positionPopup();
            alignToOwner();
            if (current) list_->scrollToItem(current);
        }
    }

    QWidget& owner_;
    QListWidget* list_;
    ChoiceDelegate* rows_;
    QLabel* empty_;
};

} // namespace detail

SplitMenu::SplitMenu(QWidget* parent) : SplitMenu({}, parent) {}

SplitMenu::SplitMenu(const QString& text, QWidget* parent)
    : ButtonGroup(Qt::Horizontal, parent), primary_(new Button(buttonText(text), this)),
      more_(new Button({}, this)), popup_(new detail::ChoicePopup(*this, false, false)) {
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    setFocusProxy(primary_);
    primary_->setAccessibleName(text);
    more_->setAccessibleName(text.isEmpty() ? tr("More options") : tr("%1 options").arg(text));
    more_->setAccessibleDescription(text);
    more_->setButtonSize(ButtonSize::Icon);
    more_->setMinimumWidth(34);
    more_->setIcon(chevron(false));
    more_->setEnabled(false);
    addButton(*primary_);
    addButton(*more_);
    primary_->installEventFilter(this);
    more_->installEventFilter(this);
    connect(primary_, &Button::clicked, this, &SplitMenu::primaryTriggered);
    connect(more_, &Button::clicked, this, [this] { isOpen() ? hideMenu() : showMenu(); });
    popup_->picked = [this](int index, const QString&) { emit itemTriggered(index); };
    popup_->openChanged = [this](bool open) {
        more_->setIcon(chevron(open));
        emit openChanged(open);
    };
}

SplitMenu::~SplitMenu() {
    popup_->openChanged = {};
    popup_->picked = {};
}

void SplitMenu::setItems(const QList<SplitMenuItem>& items) {
    items_ = items;
    QList<SettingsSelect::Option> options;
    options.reserve(items.size());
    for (const auto& item : items) {
        options.append({.value = {}, .label = item.label, .icon = item.icon, .description = item.detail,
                        .enabled = item.enabled});
    }
    popup_->setRows(options);
    more_->setEnabled(!items.isEmpty());
    if (items.isEmpty()) hideMenu();
}

void SplitMenu::setVariant(Variant variant) { primary_->setVariant(variant); more_->setVariant(variant); }

void SplitMenu::setButtonSize(ButtonSize size) {
    const int height = static_cast<int>(button_metrics(size).height);
    primary_->setButtonSize(size);
    more_->setButtonSize(height == 24 ? ButtonSize::IconXs : height == 28 ? ButtonSize::IconSm
                         : height == 36 ? ButtonSize::IconLg : ButtonSize::Icon);
}

void SplitMenu::setPopupAlign(PopupAlign align) { popup_->align = align; }
bool SplitMenu::isOpen() const { return popup_->isVisible(); }
void SplitMenu::showMenu() { if (more_->isEnabled() && !items_.isEmpty()) popup_->open(); }
void SplitMenu::hideMenu() { popup_->hide(); }

bool SplitMenu::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::KeyPress && (object == primary_ || object == more_)) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Down || key->key() == Qt::Key_F4) {
            showMenu();
            return true;
        }
        if (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right) {
            const bool forward = (key->key() == Qt::Key_Right) != isRightToLeft();
            auto* other = forward ? more_ : primary_;
            if (other->isEnabled()) other->setFocus(Qt::TabFocusReason);
            return true;
        }
    }
    return ButtonGroup::eventFilter(object, event);
}

SettingsSelect::SettingsSelect(QWidget* parent) : SettingsSelect(false, parent) {}

SettingsSelect::SettingsSelect(bool searchable, QWidget* parent)
    : Button({}, parent), popup_(new detail::ChoicePopup(*this, true, searchable)), placeholder_(tr("Select…")) {
    setVariant(searchable ? Variant::Outline : Variant::Secondary);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setTrailingIcon(true);
    setIcon(chevron(false));
    popup_->align = searchable ? PopupAlign::Start : PopupAlign::End;
    popup_->picked = [this](int, const QString& value) {
        QPointer<SettingsSelect> guard(this);
        setValue(value);
        if (guard) emit activated(value);
    };
    popup_->openChanged = [this](bool open) {
        setIcon(chevron(open));
        emit openChanged(open);
    };
    connect(this, &Button::clicked, this, [this] { isOpen() ? hidePopup() : showPopup(); });
    rebuild();
}

SettingsSelect::~SettingsSelect() {
    popup_->openChanged = {};
    popup_->picked = {};
}

void SettingsSelect::setOptions(const QList<Option>& options) { options_ = options; rebuild(); }
void SettingsSelect::setGroups(const QList<Group>& groups) { groups_ = groups; rebuild(); }
void SettingsSelect::setHeading(const QString& heading) { heading_ = heading; rebuild(); }
void SettingsSelect::setPlaceholderText(const QString& text) { placeholder_ = text; refreshTrigger(); }
void SettingsSelect::setTriggerLabel(const QString& label) { triggerLabel_ = label; refreshTrigger(); }
void SettingsSelect::setTriggerIcon(const QIcon& icon) { triggerIcon_ = icon; refreshTrigger(); }
void SettingsSelect::setIconOnly(bool enabled) { iconOnly_ = enabled; refreshTrigger(); }
void SettingsSelect::setPopupAlign(PopupAlign align) { popup_->align = align; }
PopupAlign SettingsSelect::popupAlign() const { return popup_->align; }

void SettingsSelect::setValue(const QString& value) {
    if (value_ == value && value_.isNull() == value.isNull()) return;
    value_ = value;
    popup_->setValue(value_);
    refreshTrigger();
    emit valueChanged(value);
}

QString SettingsSelect::currentLabel() const {
    const auto* chosen = popup_->selectedOption();
    return chosen ? chosen->label : QString{};
}

void SettingsSelect::rebuild() {
    popup_->setRows(options_, groups_, heading_);
    popup_->setValue(value_);
    refreshTrigger();
}

void SettingsSelect::refreshTrigger() {
    const auto* chosen = popup_->selectedOption();
    displayIcon_ = chosen && !chosen->icon.isNull() ? chosen->icon : triggerIcon_;
    displayLabel_ = !triggerLabel_.isEmpty() ? triggerLabel_ : chosen ? chosen->label : placeholder_;
    if (accessibleName().isEmpty() || accessibleName() == defaultName_) setAccessibleName(displayLabel_);
    defaultName_ = displayLabel_;
    setAccessibleDescription(chosen ? chosen->label : placeholder_);
    updateGeometry();
    update();
}

QSize SettingsSelect::sizeHint() const {
    const auto metrics = button_metrics(buttonSize());
    const auto font = triggerFont(*this, metrics.fontSize);
    const int textWidth = iconOnly_ ? 0 : QFontMetrics(font).horizontalAdvance(displayLabel_);
    const int icons = displayIcon_.isNull() ? 0 : 24;
    const int preferred = !iconOnly_ && variant() == Variant::Outline ? 152 : 0;
    // The label lives inside buttonFace(). Reserve its shadow before
    // measuring the trigger so a focus change cannot elide a short value.
    const auto& surfaces = themeFor(*this).surfaces();
    const auto shadow = detail::buttonShadow(*this, surfaces);
    const int extra = shadow.specified ? std::max({detail::shadowSpace(shadow).width(),
        detail::shadowSpace(surfaces.focus).width(), detail::shadowSpace(surfaces.pressed).width()}) : 0;
    return {std::clamp(textWidth + icons + 2 * static_cast<int>(metrics.padding) + 23 + extra, preferred, 240),
            Button::sizeHint().height()};
}

QSize SettingsSelect::minimumSizeHint() const {
    const auto hint = sizeHint();
    return {std::min(76, hint.width()), hint.height()};
}

void SettingsSelect::paintEvent(QPaintEvent* event) {
    // The inherited button paints the surface, focus treatment and trailing chevron.
    // Reserve a separate leading tile and elide only the user label between them.
    Button::paintEvent(event);
    QPainter painter(this);
    if (!isEnabled()) painter.setOpacity(.5);
    const auto metrics = button_metrics(buttonSize());
    const int padding = static_cast<int>(metrics.padding);
    const auto face = buttonFace();
    painter.translate(face.topLeft());
    const int press = isDown() && face == rect() ? 1 : 0;
    const bool placeholder = triggerLabel_.isEmpty() && !popup_->selectedOption();
    const auto role = placeholder ? Role::MutedForeground
                    : variant() == Variant::Secondary ? Role::SecondaryForeground : Role::Foreground;
    painter.setPen(colour(*this, role));
    int left = padding;
    if (!displayIcon_.isNull()) {
        const QRect iconRect(left, (face.height() - 16) / 2 + press, 16, 16);
        displayIcon_.paint(&painter, QStyle::visualRect(layoutDirection(), QRect({}, face.size()), iconRect),
                           Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
        left += 24;
    }
    if (iconOnly_) return;
    const QRect labelRect(left, press, face.width() - left - padding - 21, face.height() - press);
    painter.setFont(triggerFont(*this, metrics.fontSize));
    const auto text = painter.fontMetrics().elidedText(displayLabel_, Qt::ElideRight, labelRect.width());
    painter.drawText(QStyle::visualRect(layoutDirection(), QRect({}, face.size()), labelRect),
                     Qt::AlignLeading | Qt::AlignVCenter | Qt::TextSingleLine, text);
}

bool SettingsSelect::isOpen() const { return popup_->isVisible(); }
void SettingsSelect::showPopup() { popup_->open(); }
void SettingsSelect::hidePopup() { popup_->hide(); }

void SettingsSelect::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up || event->key() == Qt::Key_F4) {
        showPopup();
        event->accept();
        return;
    }
    Button::keyPressEvent(event);
}

ChipSelect::ChipSelect(QWidget* parent) : SettingsSelect(parent) {
    setButtonSize(ButtonSize::Sm);
    setVariant(Variant::Ghost);
    setPopupAlign(PopupAlign::Start);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
}

SearchSelect::SearchSelect(QWidget* parent) : SettingsSelect(true, parent) {}
Input& SearchSelect::search() { return *popup_->input; }
void SearchSelect::setSearchPlaceholder(const QString& text) {
    search().setPlaceholderText(text);
    search().setAccessibleName(text);
}
void SearchSelect::setEmptyText(const QString& text) { popup_->setEmptyText(text); }
void SearchSelect::setLook(Look look) {
    look_ = look;
    popup_->commandWidth = look == Look::Command;
}

namespace {

class NoticeWell final : public QFrame {
public:
    using QFrame::QFrame;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(colour(*this, Role::Border), 1));
        p.setBrush(colour(*this, Role::Muted));
        const double r = std::max(0., themeFor(*this).radius() - 3.);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), r, r);
    }
};

class PreviewLine final : public QLabel {
public:
    PreviewLine(Qt::TextElideMode mode, QWidget* parent) : QLabel(parent), mode_(mode) {
        setTextFormat(Qt::PlainText);
        auto codeFont = smallFont(*this, 12);
        codeFont.setFamily(detail::inlineCodeFontFamily());
        setFont(codeFont);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return {190, fontMetrics().height() + 2}; }
    QSize minimumSizeHint() const override { return {24, sizeHint().height()}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setPen(colour(*this, Role::MutedForeground));
        p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeading, fontMetrics().elidedText(text(), mode_, width()));
    }
private:
    Qt::TextElideMode mode_;
};

// Allow actions to reflow without breaking a joined primary/dropdown pair.
class ActionRows final : public QLayout {
public:
    ~ActionRows() override { while (auto* item = takeAt(0)) delete item; }
    void addItem(QLayoutItem* item) override { items_.append(item); invalidate(); }
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem* itemAt(int index) const override { return items_.value(index); }
    QLayoutItem* takeAt(int index) override {
        if (index < 0 || index >= count()) return nullptr;
        auto* item = items_.takeAt(index);
        invalidate();
        return item;
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange({0, 0, width, 0}, false); }
    QSize minimumSize() const override {
        QSize min(0, 0);
        for (const auto* item : items_) min = min.expandedTo(item->minimumSize());
        return min;
    }
    QSize sizeHint() const override {
        int width = 0;
        for (const auto* item : items_) width += item->sizeHint().width() + (width ? gap : 0);
        width = std::min(width, 370);
        return {width, heightForWidth(width)};
    }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        arrange(rect, true);
    }
private:
    int arrange(QRect area, bool apply) const {
        int x = 0;
        int y = 0;
        int height = 0;
        for (auto* item : items_) {
            const auto hint = item->sizeHint();
            if (x && x + hint.width() > area.width()) {
                y += height + gap;
                x = height = 0;
            }
            if (apply) {
                const QRect box(area.topLeft() + QPoint(x, y), hint);
                item->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), area, box));
            }
            x += hint.width() + gap;
            height = std::max(height, hint.height());
        }
        return y + height;
    }
    static constexpr int gap = 8;
    QList<QLayoutItem*> items_;
};

// Reuse Spinner's visibility- and motion-aware repaint timer for the Lucide loader.
class NoticeIndicator final : public Spinner {
public:
    explicit NoticeIndicator(QWidget* parent) : Spinner(parent) { elapsed_.start(); }
    void setTone(NoticeTone tone) {
        setSpinning(tone == NoticeTone::Busy);
        ink_ = colour(*this, Role::CardForeground);
        switch (tone) {
        case NoticeTone::Done:
            icon_ = werkIcon("circle-check");
            ink_ = QColor("#16a34a");
            setAccessibleName(tr("Done"));
            break;
        case NoticeTone::Warning:
        case NoticeTone::Error:
            icon_ = werkIcon("circle-x");
            ink_ = colour(*this, Role::Destructive);
            setAccessibleName(tone == NoticeTone::Warning ? tr("Warning") : tr("Error"));
            break;
        case NoticeTone::Busy:
            icon_ = werkIcon("loader");
            setAccessibleName(tr("Busy"));
            break;
        case NoticeTone::Info:
            icon_ = werkIcon("circle-dot");
            setAccessibleName(tr("Information"));
            break;
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setPen(ink_);
        if (isSpinning() && !reduced(*this)) {
            p.translate(width() / 2., height() / 2.);
            p.rotate((elapsed_.elapsed() % 1000) * .36);
            p.translate(-width() / 2., -height() / 2.);
        }
        icon_.paint(&p, rect());
    }
private:
    QElapsedTimer elapsed_;
    QIcon icon_;
    QColor ink_;
};

} // namespace

struct Notice::State : QObject {
    NoticeTone tone = NoticeTone::Info;
    int count = 1;
    QStringList lines;
    QStringList conflicts;
    QString code;
    QList<NoticeAction> actions;
    bool expanded = false;
    QVBoxLayout* root;
    QHBoxLayout* header;
    NoticeIndicator* indicator;
    Button* close;
    Button* disclosure;
    QLabel* title;
    Badge* badge;
    QLabel* body;
    NoticeWell* paths;
    QVBoxLayout* pathRows;
    NoticeWell* codeWell;
    PreviewLine* preview;
    QPlainTextEdit* editor;
    CopyButton* copy;
    Button* details;
    ActionRows* actionRows;
    int duration = 0;
    int remaining = 0;
    QElapsedTimer elapsed;
    QTimer expiry;
    QTimer repaint;
    bool shown = false;
    bool dismissed = false;
    bool paused = false;
    bool hovered = false;
    bool focused = false;
    bool menuOpen = false;
};

Notice::Notice(QWidget* parent) : Notice({}, parent) {}

Notice::Notice(const QString& title, QWidget* parent) : QFrame(parent), d(std::make_unique<State>()) {
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    setFrameShape(QFrame::NoFrame);
    d->root = new QVBoxLayout(this);
    d->root->setContentsMargins(15, 15, 15, 15);
    d->root->setSpacing(12);
    d->header = new QHBoxLayout;
    d->header->setSpacing(8);
    d->indicator = new NoticeIndicator(this);
    d->title = new QLabel(this);
    d->title->setTextFormat(Qt::PlainText);
    d->title->setFont(smallFont(*this, 14, QFont::DemiBold));
    d->title->setWordWrap(true);
    d->title->setText(title);
    d->badge = new Badge({}, this);
    d->badge->setTextFormat(Qt::PlainText);
    d->badge->setVariant(Variant::Secondary);
    d->close = new Button({}, this);
    d->close->setButtonSize(ButtonSize::IconSm);
    d->close->setFixedHeight(24);
    d->close->setMinimumWidth(34);
    d->close->setVariant(Variant::Ghost);
    d->close->setIcon(werkIcon("x"));
    connect(d->close, &Button::clicked, this, &Notice::dismiss);
    d->header->addWidget(d->indicator);
    d->header->addWidget(d->title, 1);
    d->header->addWidget(d->badge);
    d->header->addWidget(d->close);
    d->root->addLayout(d->header);

    d->body = new QLabel(this);
    d->body->setTextFormat(Qt::PlainText);
    d->body->setFont(smallFont(*this, 12));
    d->body->setWordWrap(true);
    d->body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    d->disclosure = new Button(tr("Conflict details"), this);
    d->disclosure->setCheckable(true);
    d->disclosure->setVariant(Variant::Ghost);
    d->disclosure->setButtonSize(ButtonSize::Sm);
    d->disclosure->setFixedHeight(20);
    connect(d->disclosure, &Button::clicked, this, &Notice::setDetailsExpanded);
    d->root->addWidget(d->disclosure, 0, Qt::AlignLeading);
    d->paths = new NoticeWell(this);
    d->paths->setAccessibleName(tr("Conflicting files"));
    d->pathRows = new QVBoxLayout(d->paths);
    d->pathRows->setContentsMargins(10, 7, 10, 7);
    d->pathRows->setSpacing(4);
    d->root->addWidget(d->paths);
    d->root->addWidget(d->body);

    d->codeWell = new NoticeWell(this);
    auto* codeRow = new QHBoxLayout(d->codeWell);
    codeRow->setContentsMargins(8, 6, 5, 6);
    codeRow->setSpacing(4);
    d->preview = new PreviewLine(Qt::ElideRight, d->codeWell);
    d->editor = new QPlainTextEdit(d->codeWell);
    d->editor->setFont(d->preview->font());
    d->editor->setAccessibleName(tr("Details"));
    d->editor->setFrameShape(QFrame::NoFrame);
    d->editor->setReadOnly(true);
    d->editor->setTabChangesFocus(true);
    d->editor->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    d->editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    d->details = new Button(tr("Details"), d->codeWell);
    d->details->setCheckable(true);
    d->details->setVariant(Variant::Ghost);
    d->details->setButtonSize(ButtonSize::Xs);
    connect(d->details, &Button::clicked, this, &Notice::setDetailsExpanded);
    d->copy = new CopyButton(d->codeWell);
    d->copy->setLabel(tr("Copy details"));
    codeRow->addWidget(d->preview, 1);
    codeRow->addWidget(d->editor, 1);
    codeRow->addWidget(d->details, 0, Qt::AlignTop);
    codeRow->addWidget(d->copy, 0, Qt::AlignTop);
    d->root->addWidget(d->codeWell);
    d->actionRows = new ActionRows;
    d->root->addLayout(d->actionRows);

    d->expiry.setSingleShot(true);
    d->expiry.setTimerType(Qt::PreciseTimer);
    d->repaint.setInterval(33);
    connect(&d->expiry, &QTimer::timeout, this, &Notice::dismiss);
    connect(&d->repaint, &QTimer::timeout, this, [this] { update(); });
    connect(qApp, &QApplication::focusChanged, d.get(), [this](QWidget*, QWidget* next) {
        const bool inside = next && (next == this || isAncestorOf(next));
        if (inside == d->focused) return;
        d->focused = inside;
        updateCountdown();
    });
    refresh();
}

Notice::~Notice() = default;

NoticeTone Notice::tone() const { return d->tone; }
QString Notice::title() const { return d->title->text(); }
QStringList Notice::lines() const { return d->lines; }
QStringList Notice::conflicts() const { return d->conflicts; }
QString Notice::code() const { return d->code; }
bool Notice::detailsExpanded() const { return d->expanded; }
QList<NoticeAction> Notice::actions() const { return d->actions; }
int Notice::count() const { return d->count; }
int Notice::duration() const { return d->duration; }

void Notice::setTone(NoticeTone tone) {
    if (d->tone == tone) return;
    d->tone = tone;
    refresh();
    announce();
}

void Notice::setTitle(const QString& title) {
    if (d->title->text() == title) return;
    d->title->setText(title);
    refresh();
    announce();
}

void Notice::setLines(const QStringList& lines) {
    if (d->lines == lines) return;
    d->lines = lines;
    d->body->setText(lines.join(u'\n'));
    refresh();
    announce();
}

void Notice::setConflicts(const QStringList& paths) {
    d->conflicts = paths;
    while (auto* item = d->pathRows->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    for (const auto& path : paths) {
        auto* preview = new PreviewLine(Qt::ElideLeft, d->paths);
        preview->setText(path);
        preview->setAccessibleName(path);
        preview->setToolTip(Qt::convertFromPlainText(path));
        d->pathRows->addWidget(preview);
    }
    if (paths.isEmpty() && d->code.isEmpty() && d->expanded) setDetailsExpanded(false);
    else refresh();
}

void Notice::setCode(const QString& code) {
    if (d->code == code) return;
    d->code = code;
    d->copy->setCopyText(code);
    d->preview->setText(code.section(u'\n', 0, 0) + (code.contains(u'\n') ? QStringLiteral("…") : QString()));
    d->editor->setPlainText(code);
    const int rows = std::clamp(d->editor->blockCount(), 3, 10);
    d->editor->setFixedHeight(std::min(192, 12 + rows * d->editor->fontMetrics().lineSpacing()));
    if (code.isEmpty() && d->expanded) setDetailsExpanded(false);
    else refresh();
}

void Notice::setDetailsExpanded(bool expanded) {
    expanded = expanded && (!d->code.isEmpty() || !d->conflicts.isEmpty());
    if (d->expanded == expanded) return;
    d->expanded = expanded;
    refresh();
    emit detailsExpandedChanged(expanded);
}

void Notice::setActions(const QList<NoticeAction>& actions) {
    // May run from a click handler. Retire obsolete controls after that handler returns.
    while (auto* item = d->actionRows->takeAt(0)) {
        auto* widget = item->widget();
        widget->disconnect(this);
        widget->hide();
        widget->deleteLater();
        delete item;
    }
    d->menuOpen = false;
    d->actions = actions;
    for (int i = 0; i < actions.size(); ++i) {
        const auto& action = actions.at(i);
        Button* button;
        QWidget* control;
        if (action.menu.isEmpty()) {
            button = new Button(buttonText(action.label), this);
            control = button;
            button->setVariant(action.variant);
            connect(button, &Button::clicked, this, [this, i] { emit actionTriggered(i); });
        } else {
            auto* split = new SplitMenu(action.label, this);
            control = split;
            button = &split->primaryButton();
            split->setVariant(action.variant);
            split->setPopupAlign(PopupAlign::Start);
            split->setItems(action.menu);
            connect(split, &SplitMenu::primaryTriggered, this, [this, i] { emit actionTriggered(i); });
            connect(split, &SplitMenu::itemTriggered, this, [this, i](int item) { emit menuItemTriggered(i, item); });
            connect(split, &SplitMenu::openChanged, this, [this](bool open) {
                d->menuOpen = open;
                updateCountdown();
            });
        }
        button->setAccessibleName(action.label);
        if (!action.shortcut.isEmpty()) {
            button->setShortcut(action.shortcut);
            const auto keys = action.shortcut.toString(QKeySequence::NativeText);
            button->setAccessibleDescription(keys);
            button->setToolTip(Qt::convertFromPlainText(keys));
        }
        control->setEnabled(action.enabled);
        d->actionRows->addWidget(control);
    }
    refresh();
    updateCountdown();
}

void Notice::setCount(int count) {
    d->count = std::max(1, count);
    refresh();
    announce();
}

void Notice::refresh() {
    d->indicator->setTone(d->tone);
    d->close->setAccessibleName(title().isEmpty() ? tr("Dismiss") : tr("Dismiss %1").arg(title()));
    d->badge->setText(QString::number(d->count));
    d->badge->setVisible(d->count > 1);
    textInk(*d->title, Role::CardForeground);
    textInk(*d->body, Role::MutedForeground);
    const bool conflictsOnly = !d->conflicts.isEmpty() && d->code.isEmpty();
    d->disclosure->setVisible(conflictsOnly);
    d->disclosure->setChecked(d->expanded);
    d->disclosure->setIcon(d->expanded ? werkIcon("chevron-down") : werkIcon("chevron-right"));
    d->body->setVisible(!d->lines.isEmpty() && (!conflictsOnly || d->expanded));
    d->paths->setVisible(!d->conflicts.isEmpty() && (!conflictsOnly || d->expanded));
    d->codeWell->setVisible(!d->code.isEmpty());
    d->preview->setVisible(!d->expanded);
    d->editor->setVisible(d->expanded);
    d->details->setChecked(d->expanded);
    d->details->setIcon(chevron(d->expanded));
    d->details->setAccessibleName(d->expanded ? tr("Hide details") : tr("Show details"));
    auto palette = d->editor->palette();
    palette.setColor(QPalette::Base, colour(*this, Role::Muted));
    palette.setColor(QPalette::Text, colour(*this, Role::CardForeground));
    d->editor->setPalette(palette);
    const auto actionSize = ButtonSize::Sm;
    for (int i = 0; i < d->actionRows->count(); ++i) {
        auto* action = d->actionRows->itemAt(i)->widget();
        if (auto* split = qobject_cast<SplitMenu*>(action)) split->setButtonSize(actionSize);
        else if (auto* button = qobject_cast<Button*>(action)) button->setButtonSize(actionSize);
    }
    setAccessibleName(title());
    QStringList description;
    description.append(d->indicator->accessibleName());
    if (d->count > 1) description.append(tr("Repeated %1 times").arg(d->count));
    description.append(d->lines);
    setAccessibleDescription(description.join(QStringLiteral(". ")));
    updateGeometry();
    update();
}

void Notice::announce() {
    const bool urgent = d->tone == NoticeTone::Error || d->tone == NoticeTone::Warning;
    announceText(this, title() + QStringLiteral(". ") + accessibleDescription(), urgent);
}

void Notice::setDuration(int milliseconds) {
    d->duration = std::max(0, milliseconds);
    restartCountdown();
}

int Notice::remainingTime() const {
    if (!d->elapsed.isValid()) return d->remaining;
    return static_cast<int>(std::max<qint64>(0, d->remaining - d->elapsed.elapsed()));
}

bool Notice::isPaused() const { return d->paused || d->hovered || d->focused || d->menuOpen; }

void Notice::setPaused(bool paused) {
    d->paused = paused;
    updateCountdown();
}

void Notice::restartCountdown() {
    d->expiry.stop();
    d->elapsed.invalidate();
    d->remaining = d->duration;
    updateCountdown();
}

void Notice::updateCountdown() {
    // Timeout is independent of paint frequency. Reduced motion stops repainting,
    // not the deadline, and an explicit pause survives mouse and focus changes.
    const bool run = d->duration > 0 && d->shown && !d->dismissed && !isPaused();
    if (run && !d->elapsed.isValid()) {
        d->elapsed.start();
        d->expiry.start(std::max(1, d->remaining));
    } else if (!run && d->elapsed.isValid()) {
        d->remaining = remainingTime();
        d->elapsed.invalidate();
        d->expiry.stop();
    }
    if (run && !reduced(*this)) d->repaint.start();
    else d->repaint.stop();
    update();
}

void Notice::dismiss() {
    if (d->dismissed) return;
    d->dismissed = true;
    updateCountdown();
    hide();
    emit dismissed();
}

void Notice::showEvent(QShowEvent* event) {
    QFrame::showEvent(event);
    d->shown = true;
    if (d->dismissed) d->remaining = d->duration;
    d->dismissed = false;
    updateCountdown();
    announce();
}

void Notice::hideEvent(QHideEvent* event) {
    d->shown = false;
    d->hovered = false;
    updateCountdown();
    QFrame::hideEvent(event);
}

void Notice::enterEvent(QEnterEvent* event) {
    QFrame::enterEvent(event);
    d->hovered = true;
    updateCountdown();
}

void Notice::leaveEvent(QEvent* event) {
    QFrame::leaveEvent(event);
    d->hovered = false;
    updateCountdown();
}

void Notice::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        refresh();
        updateCountdown();
    }
}

void Notice::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        event->accept();
        dismiss();
        return;
    }
    QFrame::keyPressEvent(event);
}

void Notice::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto radius = themeFor(*this).radius();
    QPainterPath outline;
    outline.addRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    painter.fillPath(outline, colour(*this, Role::Card));
    painter.setPen(colour(*this, Role::Border));
    painter.drawPath(outline);
    if (d->duration > 0) {
        const double fraction = reduced(*this) ? 1. : static_cast<double>(remainingTime()) / d->duration;
        painter.setClipPath(outline);
        const QRect bar(1, height() - 3, qRound((width() - 2) * fraction), 2);
        painter.fillRect(QStyle::visualRect(layoutDirection(), rect(), bar), colour(*this, Role::Primary));
    }
}

} // namespace shadcn
