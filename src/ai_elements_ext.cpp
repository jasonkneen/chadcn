// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui @ 7d685c2 (scroll-fade, typography) and
// vercel/ai-elements @ 3f8282d (remaining 24 element source files).
#include <shadcn/ai_elements_ext.hpp>

#include "accessibility.hpp"
#include "animation_repaint.hpp"
#include "focus_ring.hpp"
#ifdef SHADCN_GPU_HOOKS
#include "gpu_layer.hpp"
#endif
#include "glyphs.hpp"
#include "joined.hpp"
#include "jsx.hpp"
#include "jsx_view.hpp"
#include "kept_colour.hpp"
#include "microphones.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QEvent>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QScrollBar>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace shadcn {

namespace {

const Style* installedStyle(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style;
    if (qApp) return qobject_cast<const Style*>(qApp->style());
    return nullptr;
}

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = installedStyle(widget)) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

bool reducedMotion(const QWidget& widget) {
    if (const auto* style = installedStyle(widget))
        return style->motion() == MotionPolicy::Reduced;
    return false;
}

QColor colour(const QWidget& widget, Role role) {
    const auto c = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

QColor withAlpha(QColor c, double factor) {
    c.setAlphaF(static_cast<float>(std::clamp(static_cast<double>(c.alphaF()) * factor, 0.0, 1.0)));
    return c;
}

double radius(const QWidget& widget) {
    return std::max(0.0, themeFor(widget).radius() - 2.0);
}

void rounded(QPainter& painter, const QRectF& rect, double cornerRadius,
             const QColor& fill, const QColor& border = QColor(Qt::transparent),
             double width = 1.0) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(border.alpha() == 0 ? Qt::NoPen : QPen(border, width));
    const auto clamped = std::min(cornerRadius, std::min(rect.width(), rect.height()) / 2.0);
    painter.drawRoundedRect(rect, clamped, clamped);
}

bool isThemeChange(QEvent* event) {
    return event && (event->type() == QEvent::StyleChange ||
                     event->type() == QEvent::PaletteChange ||
                     event->type() == QEvent::ApplicationPaletteChange);
}

void applyTextRole(QLabel& label, const QWidget& owner, Role role) {
    detail::keepColour(label, owner, QPalette::WindowText,
                       [role](const QWidget& w) { return colour(w, role); });
}

QString mmss(double seconds) {
    const int total = std::max(0, static_cast<int>(std::floor(seconds)));
    const int mins = total / 60;
    const int secs = total % 60;
    return QStringLiteral("%1:%2")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

} // namespace

// ============================================================================
// ScrollFade
// ============================================================================

ScrollFade::ScrollFade(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
}

void ScrollFade::attach(QAbstractScrollArea& area, Qt::Orientations orientations) {
    area_ = &area;
    orientations_ = orientations;
    setParent(&area);
    area.installEventFilter(this);
    if (auto* vp = area.viewport()) vp->installEventFilter(this);
    if (auto* vbar = area.verticalScrollBar()) {
        connect(vbar, &QScrollBar::valueChanged, this, [this] { update(); });
        connect(vbar, &QScrollBar::rangeChanged, this, [this] { update(); });
    }
    if (auto* hbar = area.horizontalScrollBar()) {
        connect(hbar, &QScrollBar::valueChanged, this, [this] { update(); });
        connect(hbar, &QScrollBar::rangeChanged, this, [this] { update(); });
    }
    syncGeometry();
    raise();
    show();
}

void ScrollFade::setFadeSize(int pixels) {
    fadeSize_ = std::max(4, pixels);
    update();
}

void ScrollFade::syncGeometry() {
    if (!area_ || !area_->viewport()) return;
    setGeometry(area_->viewport()->geometry());
}

bool ScrollFade::eventFilter(QObject* watched, QEvent* event) {
    if (area_ && (watched == area_ || watched == area_->viewport())) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Move ||
            event->type() == QEvent::Show || event->type() == QEvent::LayoutRequest) {
            syncGeometry();
            raise();
            update();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ScrollFade::paintEvent(QPaintEvent*) {
    if (!area_) return;
    QPainter painter(this);
    const auto bg = colour(*this, Role::Background);
    const auto clear = QColor(bg.red(), bg.green(), bg.blue(), 0);
    const int s = std::min(fadeSize_, std::min(width(), height()) / 2);

    if (orientations_ & Qt::Vertical) {
        if (auto* vb = area_->verticalScrollBar(); vb && vb->maximum() > vb->minimum()) {
            if (vb->value() > vb->minimum()) {
                QLinearGradient g(0, 0, 0, s);
                g.setColorAt(0.0, bg);
                g.setColorAt(1.0, clear);
                painter.fillRect(0, 0, width(), s, g);
            }
            if (vb->value() < vb->maximum()) {
                QLinearGradient g(0, height() - s, 0, height());
                g.setColorAt(0.0, clear);
                g.setColorAt(1.0, bg);
                painter.fillRect(0, height() - s, width(), s, g);
            }
        }
    }
    if (orientations_ & Qt::Horizontal) {
        if (auto* hb = area_->horizontalScrollBar(); hb && hb->maximum() > hb->minimum()) {
            if (hb->value() > hb->minimum()) {
                QLinearGradient g(0, 0, s, 0);
                g.setColorAt(0.0, bg);
                g.setColorAt(1.0, clear);
                painter.fillRect(0, 0, s, height(), g);
            }
            if (hb->value() < hb->maximum()) {
                QLinearGradient g(width() - s, 0, width(), 0);
                g.setColorAt(0.0, clear);
                g.setColorAt(1.0, bg);
                painter.fillRect(width() - s, 0, s, height(), g);
            }
        }
    }
}

// ============================================================================
// Typography
// ============================================================================

Typography::Typography(QWidget* parent)
    : QFrame(parent), layout_(new QVBoxLayout(this)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(10);
}

QLabel* Typography::makeLabel(const QString& text, int pixelSize, QFont::Weight weight,
                              Role role, bool wrap, int headingLevel) {
    auto* label = new QLabel(this);
    if (headingLevel) detail::setHeading(*label, headingLevel); // before there is a name to report
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(wrap);
    auto f = font();
    f.setPixelSize(pixelSize);
    f.setWeight(weight);
    label->setFont(f);
    applyTextRole(*label, *this, role);
    entries_.append({label, role, false, false});
    layout_->addWidget(label);
    return label;
}

QLabel& Typography::addH1(const QString& text) {
    return *makeLabel(text, 32, QFont::ExtraBold, Role::Foreground, true, 1);
}
QLabel& Typography::addH2(const QString& text) {
    return *makeLabel(text, 24, QFont::DemiBold, Role::Foreground, true, 2);
}
QLabel& Typography::addH3(const QString& text) {
    return *makeLabel(text, 20, QFont::DemiBold, Role::Foreground, true, 3);
}
QLabel& Typography::addH4(const QString& text) {
    return *makeLabel(text, 16, QFont::DemiBold, Role::Foreground, true, 4);
}
QLabel& Typography::addParagraph(const QString& text) {
    return *makeLabel(text, 14, QFont::Normal, Role::Foreground);
}
QLabel& Typography::addLead(const QString& text) {
    return *makeLabel(text, 18, QFont::Normal, Role::MutedForeground);
}
QLabel& Typography::addLarge(const QString& text) {
    return *makeLabel(text, 16, QFont::DemiBold, Role::Foreground);
}
QLabel& Typography::addSmall(const QString& text) {
    return *makeLabel(text, 13, QFont::Medium, Role::Foreground);
}
QLabel& Typography::addMuted(const QString& text) {
    return *makeLabel(text, 13, QFont::Normal, Role::MutedForeground);
}

QLabel& Typography::addBlockquote(const QString& text) {
    auto* label = makeLabel(text, 14, QFont::Normal, Role::MutedForeground);
    auto f = label->font();
    f.setItalic(true);
    label->setFont(f);
    entries_.last().blockquote = true;
    refreshStyles();
    return *label;
}

QLabel& Typography::addInlineCode(const QString& text) {
    auto* label = makeLabel(text, 13, QFont::Medium, Role::Foreground, false);
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(13);
    mono.setWeight(QFont::Medium);
    label->setFont(mono);
    label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    entries_.last().inlineCode = true;
    refreshStyles();
    return *label;
}

QWidget& Typography::addList(const QStringList& items) {
    auto* host = new QWidget(this);
    auto* list = new QVBoxLayout(host);
    list->setContentsMargins(16, 0, 0, 0);
    list->setSpacing(4);
    for (const auto& item : items) {
        auto* label = new QLabel(QStringLiteral("• %1").arg(item), host);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        applyTextRole(*label, *this, Role::Foreground);
        entries_.append({label, Role::Foreground, false, false});
        list->addWidget(label);
    }
    layout_->addWidget(host);
    return *host;
}

void Typography::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshStyles();
}

void Typography::refreshStyles() {
    const auto border = colour(*this, Role::Border).name(QColor::HexArgb);
    const auto muted = colour(*this, Role::Muted).name(QColor::HexArgb);
    for (const auto& e : entries_) {
        if (!e.label) continue;
        applyTextRole(*e.label, *this, e.role);
        if (e.blockquote) {
            e.label->setStyleSheet(
                QStringLiteral("border-left: 2px solid %1; padding-left: 12px;").arg(border));
        } else if (e.inlineCode) {
            e.label->setStyleSheet(
                QStringLiteral("background: %1; border-radius: 4px; padding: 2px 6px;").arg(muted));
        }
    }
}

// ============================================================================
// 1. Artifact
// ============================================================================

Artifact::Artifact(QWidget* parent)
    : QFrame(parent),
      outer_(new QVBoxLayout(this)),
      title_(new QLabel(QStringLiteral("Artifact"), this)),
      description_(new QLabel(this)),
      actions_(new QHBoxLayout),
      close_(new Button(QStringLiteral("×"), this)),
      content_(new QVBoxLayout) {
    setFrameStyle(QFrame::NoFrame);
    outer_->setContentsMargins(1, 1, 1, 1);
    outer_->setSpacing(0);

    auto* header = new QFrame(this);
    auto* hrow = new QHBoxLayout(header);
    hrow->setContentsMargins(14, 10, 10, 10);
    hrow->setSpacing(8);
    auto* titles = new QVBoxLayout;
    titles->setContentsMargins(0, 0, 0, 0);
    titles->setSpacing(2);
    auto tf = title_->font();
    tf.setWeight(QFont::Medium);
    title_->setFont(tf);
    title_->setTextFormat(Qt::PlainText);
    description_->setTextFormat(Qt::PlainText);
    description_->setVisible(false);
    applyTextRole(*description_, *this, Role::MutedForeground);
    titles->addWidget(title_);
    titles->addWidget(description_);
    hrow->addLayout(titles, 1);
    actions_->setSpacing(4);
    hrow->addLayout(actions_);
    close_->setVariant(Variant::Ghost);
    close_->setButtonSize(ButtonSize::IconXs);
    close_->setAccessibleName(QStringLiteral("Close artifact"));
    hrow->addWidget(close_);
    outer_->addWidget(header);
    outer_->addWidget(new Separator(Qt::Horizontal, this));

    auto* bodyHost = new QWidget(this);
    content_->setContentsMargins(14, 12, 14, 14);
    content_->setSpacing(10);
    bodyHost->setLayout(content_);
    outer_->addWidget(bodyHost, 1);

    connect(close_, &QPushButton::clicked, this, &Artifact::closed);
}

void Artifact::setTitle(const QString& title) { title_->setText(title); }
void Artifact::setDescription(const QString& description) {
    description_->setText(description);
    description_->setVisible(!description.isEmpty());
}
void Artifact::setCloseVisible(bool visible) { close_->setVisible(visible); }
void Artifact::addActionWidget(QWidget& widget) { actions_->addWidget(&widget); }

void Artifact::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        applyTextRole(*description_, *this, Role::MutedForeground);
        update();
    }
}

void Artifact::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

// ============================================================================
// 2. AudioPlayer
// ============================================================================

namespace {
/// A part of the player's row that is not a button.
class PlayerCell final : public QFrame {
public:
    PlayerCell(QWidget& content, QWidget* parent) : QFrame(parent) {
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(16, 0, 16, 0);
        row->addWidget(&content);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        detail::paintJoined(painter, *this, QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius(*this), Qt::NoBrush,
                            colour(*this, Role::Border));
    }
};
} // namespace

AudioPlayer::AudioPlayer(QWidget* parent)
    : ButtonGroup(Qt::Horizontal, parent),
      playButton_(new Button({}, this)),
      timeLabel_(new QLabel),
      timeRange_(new Slider(0.0, 1.0)),
      durationLabel_(new QLabel),
      muteButton_(new Button),
      volumeRange_(new Slider(0.0, 100.0)) {
    const auto addButton = [this](Button& button, TraceGlyph glyph, const QString& name) {
        button.setVariant(Variant::Outline);
        button.setButtonSize(ButtonSize::IconSm);
        button.setIcon(detail::traceGlyph(glyph));
        button.setAccessibleName(name);
        button.setToolTip(name);
        this->addButton(button);
    };
    addButton(*playButton_, TraceGlyph::Play, tr("Play"));
    for (const int offset : {-10, 10}) {
        auto* seek = new Button({}, this);
        addButton(*seek, offset < 0 ? TraceGlyph::SeekBackward : TraceGlyph::SeekForward,
                  offset < 0 ? tr("Back 10 seconds") : tr("Forward 10 seconds"));
        connect(seek, &QPushButton::clicked, this, [this, offset] {
            setCurrentTimeSeconds(currentTime_ + offset);
            emit seekRequested(currentTime_);
        });
    }
    for (auto* label : {timeLabel_, durationLabel_}) {
        auto font = label->font();
        font.setPixelSize(14);
        font.setWeight(QFont::Medium);
        font.setFeature("tnum", 1);
        label->setFont(font);
        applyTextRole(*label, *this, Role::Foreground);
    }
    timeRange_->setAccessibleName(tr("Seek"));
    timeRange_->setPageStep(10.0);
    volumeRange_->setAccessibleName(tr("Volume"));
    volumeRange_->setPageStep(10.0);
    volumeRange_->setFixedWidth(72);
    muteButton_->setVariant(Variant::Ghost);
    muteButton_->setButtonSize(ButtonSize::IconSm);
    for (QWidget* part : std::initializer_list<QWidget*>{timeLabel_, timeRange_, durationLabel_, muteButton_, volumeRange_})
        addWidget(*new PlayerCell(*part, this));
    detail::tabInLayoutOrder(*this);

    connect(playButton_, &QPushButton::clicked, this, [this] {
        setPlaying(!playing_);
        emit playToggled(playing_);
    });
    connect(muteButton_, &QPushButton::clicked, this, [this] {
        const bool silent = heardVolume() <= 0.0;
        // Dragged to nothing, there is no earlier volume to go back to.
        if (silent && volume_ <= 0.0) volume_ = 0.25;
        setMuted(!silent);
        emit volumeChanged(heardVolume());
    });
    connect(timeRange_, &Slider::valuesChanged, this, [this](const QVector<double>& values) {
        setCurrentTimeSeconds(values.first());
        emit seekRequested(currentTime_);
    });
    connect(volumeRange_, &Slider::valuesChanged, this, [this](const QVector<double>& values) {
        volume_ = values.first() / 100.0;
        muted_ = volume_ <= 0.0;
        refresh();
        emit volumeChanged(heardVolume());
    });
    refresh();
}

void AudioPlayer::setDurationSeconds(double seconds) {
    duration_ = std::max(0.0, seconds);
    currentTime_ = std::min(currentTime_, duration_);
    refresh();
}
void AudioPlayer::setCurrentTimeSeconds(double seconds) {
    currentTime_ = std::clamp(seconds, 0.0, duration_);
    refresh();
}
void AudioPlayer::setPlaying(bool playing) {
    playing_ = playing;
    refresh();
}
void AudioPlayer::setMuted(bool muted) {
    muted_ = muted;
    refresh();
}
void AudioPlayer::setVolume(double volume) {
    volume_ = std::clamp(volume, 0.0, 1.0);
    refresh();
}

QString AudioPlayer::formatTime(double seconds) {
    const int total = static_cast<int>(seconds);
    const auto padded = [](int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
    if (total < 3600) return QStringLiteral("%1:%2").arg(QString::number(total / 60), padded(total % 60));
    return QStringLiteral("%1:%2:%3").arg(QString::number(total / 3600), padded(total / 60 % 60), padded(total % 60));
}

void AudioPlayer::refresh() {
    const auto name = [](Button& button, TraceGlyph glyph, const QString& text) {
        button.setIcon(detail::traceGlyph(glyph));
        button.setAccessibleName(text);
        button.setToolTip(text);
    };
    name(*playButton_, playing_ ? TraceGlyph::Pause : TraceGlyph::Play, playing_ ? tr("Pause") : tr("Play"));
    const auto heard = heardVolume();
    name(*muteButton_, heard <= 0.0 ? TraceGlyph::VolumeOff : heard < 0.5 ? TraceGlyph::VolumeLow : TraceGlyph::Volume,
         heard <= 0.0 ? tr("Unmute") : tr("Mute"));
    timeLabel_->setText(formatTime(currentTime_));
    durationLabel_->setText(formatTime(duration_));
    const QSignalBlocker quietTime(timeRange_), quietVolume(volumeRange_);
    timeRange_->setEnabled(duration_ > 0.0);
    timeRange_->setRange(0.0, duration_ > 0.0 ? duration_ : 1.0);
    timeRange_->setSingleStep(duration_ > 0.0 ? std::min(1.0, duration_ / 100.0) : 1.0);
    timeRange_->setValues({currentTime_});
    volumeRange_->setValues({heard * 100.0});
}

// ============================================================================
// 4. Commit
// ============================================================================

Commit::Commit(QWidget* parent)
    : TraceCollapsible(QStringLiteral("Commit"), parent),
      metaLabel_(new QLabel(this)),
      copyHash_(new CodeBlockCopyButton(QString{}, this)),
      filesTrace_(new Trace(this)) {
    setGlyph(TraceGlyph::GitCommit);
    setSpread(true);
    auto* top = new QWidget(this);
    auto* row = new QHBoxLayout(top);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    metaLabel_->setTextFormat(Qt::PlainText);
    metaLabel_->setWordWrap(true);
    applyTextRole(*metaLabel_, *this, Role::MutedForeground);
    row->addWidget(metaLabel_, 1);
    row->addWidget(copyHash_);
    addContentWidget(*top);
    addContentWidget(*filesTrace_);
}

void Commit::setHash(const QString& hash) {
    hash_ = hash;
    copyHash_->setValue(hash);
    updateHeader();
}
void Commit::setMessage(const QString& message) {
    message_ = message;
    updateHeader();
}
void Commit::setAuthor(const QString& author) {
    author_ = author;
    updateHeader();
}
void Commit::setTimestamp(const QString& timestamp) {
    timestamp_ = timestamp;
    updateHeader();
}

void Commit::addFile(const QString& path, FileChangeStatus status, int additions, int deletions) {
    ++fileCount_;
    totalAdditions_ += additions;
    totalDeletions_ += deletions;
    const auto statusTag = status == FileChangeStatus::Added     ? QStringLiteral("A")
                           : status == FileChangeStatus::Deleted ? QStringLiteral("D")
                                                                 : QStringLiteral("M");
    auto* row = new QWidget(filesTrace_);
    auto* lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);
    auto* line = new TraceLine(path, row);
    line->setGlyph(TraceGlyph::FileCode);
    line->setDescription(QStringLiteral("+%1 −%2").arg(additions).arg(deletions));
    line->setSpread(true);
    lay->addWidget(line, 1);
    auto* tag = new Badge(statusTag, row);
    tag->setVariant(status == FileChangeStatus::Deleted ? Variant::Destructive : Variant::Secondary);
    lay->addWidget(tag);
    filesTrace_->addWidget(*row);
    updateHeader();
}

void Commit::updateHeader() {
    const auto shortHash = hash_.left(7);
    const auto title = message_.isEmpty() ? shortHash : QStringLiteral("%1 · %2").arg(shortHash, message_);
    setTitle(title);
    setDescription(QStringLiteral("+%1 −%2").arg(totalAdditions_).arg(totalDeletions_));
    QStringList meta;
    if (!author_.isEmpty()) meta.append(author_);
    if (!timestamp_.isEmpty()) meta.append(timestamp_);
    if (!hash_.isEmpty()) meta.append(shortHash);
    metaLabel_->setText(meta.join(QStringLiteral(" · ")));
}

void Commit::changeEvent(QEvent* event) {
    TraceCollapsible::changeEvent(event);
    if (isThemeChange(event)) applyTextRole(*metaLabel_, *this, Role::MutedForeground);
}

// ============================================================================
// 5. EnvironmentVariables
// ============================================================================

EnvironmentVariables::EnvironmentVariables(QWidget* parent)
    : QFrame(parent),
      rowsLayout_(new QVBoxLayout),
      revealAllBtn_(new Button(QStringLiteral("Show"), this)),
      copyAllBtn_(new CodeBlockCopyButton(QString{}, this)) {
    setFrameStyle(QFrame::NoFrame);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 10, 14, 12);
    outer->setSpacing(8);

    auto* head = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("Environment variables"), this);
    auto tf = title->font();
    tf.setWeight(QFont::Medium);
    title->setFont(tf);
    head->addWidget(title, 1);
    revealAllBtn_->setVariant(Variant::Outline);
    revealAllBtn_->setButtonSize(ButtonSize::Xs);
    head->addWidget(revealAllBtn_);
    head->addWidget(copyAllBtn_);
    outer->addLayout(head);

    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(6);
    outer->addLayout(rowsLayout_);

    connect(revealAllBtn_, &QPushButton::clicked, this, [this] {
        setRevealAll(!revealAll_);
    });
    // Mirrors upstream's EnvironmentVariableCopyButton onCopy callback: fire once
    // the header's "copy all" button actually completes a clipboard write.
    connect(copyAllBtn_, &CodeBlockCopyButton::copiedChanged, this, [this](bool isCopied) {
        if (isCopied) emit copied(copyAllBtn_->value());
    });
}

void EnvironmentVariables::addVariable(const QString& key, const QString& value,
                                       bool secret, bool required) {
    auto* row = new QWidget(this);
    auto* lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);
    auto* keyLabel = new QLabel(key, row);
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(12);
    keyLabel->setFont(mono);
    keyLabel->setTextFormat(Qt::PlainText);
    lay->addWidget(keyLabel, 0);
    if (required) {
        auto* badge = new Badge(QStringLiteral("Required"), row);
        badge->setVariant(Variant::Secondary);
        lay->addWidget(badge, 0);
    }
    auto* valLabel = new QLabel(row);
    valLabel->setFont(mono);
    valLabel->setTextFormat(Qt::PlainText);
    applyTextRole(*valLabel, *this, Role::MutedForeground);
    lay->addWidget(valLabel, 1);
    auto* toggle = new Button(QStringLiteral("Reveal"), row);
    toggle->setVariant(Variant::Ghost);
    toggle->setButtonSize(ButtonSize::Xs);
    toggle->setVisible(secret);
    lay->addWidget(toggle, 0);
    rowsLayout_->addWidget(row);

    const int index = static_cast<int>(vars_.size());
    vars_.append({key, value, secret, required, !secret, valLabel, toggle});
    connect(toggle, &QPushButton::clicked, this, [this, index] {
        if (index >= 0 && index < vars_.size()) {
            vars_[index].revealed = !vars_[index].revealed;
            updateRow(vars_[index]);
        }
    });
    updateRow(vars_[index]);
    copyAllBtn_->setValue(exportDotEnv());
}

void EnvironmentVariables::setRevealAll(bool reveal) {
    revealAll_ = reveal;
    revealAllBtn_->setText(reveal ? QStringLiteral("Hide") : QStringLiteral("Show"));
    for (auto& v : vars_) {
        v.revealed = reveal || !v.secret;
        updateRow(v);
    }
}

void EnvironmentVariables::updateRow(Var& v) {
    if (!v.valueLabel) return;
    const bool show = v.revealed || revealAll_ || !v.secret;
    v.valueLabel->setText(show ? v.value : QStringLiteral("••••••••"));
    if (v.toggleBtn) v.toggleBtn->setText(show ? QStringLiteral("Hide") : QStringLiteral("Reveal"));
}

QString EnvironmentVariables::exportDotEnv() const {
    QStringList lines;
    for (const auto& v : vars_) lines.append(QStringLiteral("%1=%2").arg(v.key, v.value));
    return lines.join(QLatin1Char('\n'));
}

void EnvironmentVariables::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

void EnvironmentVariables::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (isThemeChange(event)) {
        for (const auto& v : vars_) {
            if (v.valueLabel) applyTextRole(*v.valueLabel, *this, Role::MutedForeground);
        }
        update();
    }
}

// ============================================================================
// 6. GeneratedImage
// ============================================================================

GeneratedImage::GeneratedImage(QWidget* parent)
    : QFrame(parent),
      imageLabel_(new QLabel(this)),
      skeleton_(new Skeleton(this)),
      promptLabel_(new QLabel(this)),
      copyBtn_(new Button(QStringLiteral("Copy"), this)),
      saveBtn_(new Button(QStringLiteral("Save"), this)) {
    setFrameStyle(QFrame::NoFrame);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(8);
    imageLabel_->setAlignment(Qt::AlignCenter);
    imageLabel_->setMinimumSize(180, 120);
    skeleton_->setFixedHeight(140);
    skeleton_->setVisible(false);
    promptLabel_->setTextFormat(Qt::PlainText);
    promptLabel_->setWordWrap(true);
    promptLabel_->setVisible(false);
    applyTextRole(*promptLabel_, *this, Role::MutedForeground);
    auto* acts = new QHBoxLayout;
    acts->addStretch();
    copyBtn_->setVariant(Variant::Outline);
    copyBtn_->setButtonSize(ButtonSize::Xs);
    saveBtn_->setVariant(Variant::Outline);
    saveBtn_->setButtonSize(ButtonSize::Xs);
    acts->addWidget(copyBtn_);
    acts->addWidget(saveBtn_);
    lay->addWidget(imageLabel_);
    lay->addWidget(skeleton_);
    lay->addWidget(promptLabel_);
    lay->addLayout(acts);
    connect(copyBtn_, &QPushButton::clicked, this, &GeneratedImage::copyRequested);
    connect(saveBtn_, &QPushButton::clicked, this, &GeneratedImage::saveRequested);
}

void GeneratedImage::setPixmap(const QPixmap& pixmap) {
    setLoading(false);
    imageLabel_->setPixmap(pixmap.scaled(QSize(320, 200), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void GeneratedImage::setBase64(const QByteArray& base64) {
    QPixmap px;
    if (px.loadFromData(QByteArray::fromBase64(base64))) setPixmap(px);
}

void GeneratedImage::setLoading(bool loading) {
    loading_ = loading;
    skeleton_->setVisible(loading);
    imageLabel_->setVisible(!loading);
}

void GeneratedImage::setPrompt(const QString& prompt) {
    promptLabel_->setText(prompt);
    promptLabel_->setVisible(!prompt.isEmpty());
    imageLabel_->setAccessibleName(prompt);
}

void GeneratedImage::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

void GeneratedImage::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (isThemeChange(event)) {
        applyTextRole(*promptLabel_, *this, Role::MutedForeground);
        update();
    }
}

// ============================================================================
// 7. JsxPreview
// ============================================================================

namespace {

class JsxErrorBox final : public QFrame {
public:
    using QFrame::QFrame;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const auto red = colour(*this, Role::Destructive);
        rounded(painter, QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius(*this), withAlpha(red, .1), withAlpha(red, .5));
        const auto icon = detail::traceGlyph(TraceGlyph::Alert, [red] { return red; });
        icon.paint(&painter, QRect(13, (height() - 16) / 2, 16, 16));
    }
};

} // namespace

JsxPreview::JsxPreview(QWidget* parent) : QWidget(parent), errorBox_(new JsxErrorBox(this)), errorLabel_(new QLabel(errorBox_)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(errorBox_);
    layout->addStretch(1);

    auto* box = new QHBoxLayout(errorBox_);
    box->setContentsMargins(37, 13, 13, 13);
    errorLabel_->setTextFormat(Qt::PlainText);
    errorLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    errorLabel_->setWordWrap(true);
    auto small = errorLabel_->font();
    small.setPixelSize(14);
    errorLabel_->setFont(small);
    applyTextRole(*errorLabel_, *this, Role::Destructive);
    box->addWidget(errorLabel_);
    errorBox_->hide();
}

void JsxPreview::setJsx(const QString& jsx) {
    if (jsx_ == jsx) return;
    jsx_ = jsx;
    refresh();
}

void JsxPreview::setStreaming(bool streaming) {
    if (streaming_ == streaming) return;
    streaming_ = streaming;
    refresh();
}

void JsxPreview::setBindings(const QVariantMap& bindings) {
    bindings_ = bindings;
    shown_.clear();
    refresh();
}

void JsxPreview::setComponent(const QString& name, Component component) {
    components_.insert(name, std::move(component));
    shown_.clear();
    refresh();
}

void JsxPreview::refresh() {
    const auto source = streaming_ ? jsx::completeOpenTags(jsx_) : jsx_;
    // The same elements again: keep them, with whatever was typed into them.
    if (content_ && error_.isEmpty() && source == shown_) return;
    const auto result = jsx::parse(source, bindings_);
    if (streaming_ && !result.error.isEmpty()) {
        error_.clear();
        errorBox_->hide();
        return;
    }

    shown_ = source;
    error_ = result.error;
    setUpdatesEnabled(false);
    if (content_) {
        // Something inside may be handling the event that led here.
        content_->hide();
        layout()->removeWidget(content_);
        content_->deleteLater();
        content_ = nullptr;
    }
    if (error_.isEmpty()) {
        content_ = jsx::render(result.root, components_, [this](const QUrl& url) {
            emit linkActivated(url);
            QDesktopServices::openUrl(url);
        }, *this);
        static_cast<QVBoxLayout*>(layout())->insertWidget(0, content_);
        content_->show();
        detail::tabInLayoutOrder(*content_);
    }
    errorLabel_->setText(error_);
    errorBox_->setVisible(!error_.isEmpty());
    setUpdatesEnabled(true);
    if (!error_.isEmpty()) emit errorOccurred(error_);
}

// ============================================================================
// 8. MicSelector
// ============================================================================

MicSelector::MicSelector(QWidget* parent)
    : Button({}, parent), popup_(new Popover(this)), command_(new Command(popup_)) {
    setVariant(Variant::Outline);
    setIcon(detail::traceGlyph(TraceGlyph::ChevronsUpDown, [this] { return colour(*this, Role::MutedForeground); }));
    setTrailingIcon(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    popup_->content().setContentsMargins(0, 0, 0, 0);
    popup_->content().addWidget(command_);
    command_->search().setPlaceholderText(tr("Search microphones..."));
    command_->search().setAccessibleName(tr("Search microphones"));
    command_->list().setAccessibleName(tr("Microphones"));
    command_->setEmptyText(tr("No microphone found."));
    connect(this, &QPushButton::clicked, this, &MicSelector::open);
    connect(command_, &Command::triggered, this, [this](const QVariant& id) {
        popup_->hide();
        if (id.toString() == current_) return;
        setCurrentDevice(id.toString());
        emit deviceChanged(current_);
    });
    connect(&detail::Microphones::instance(), &detail::Microphones::changed, this, [this] {
        if (ownList_) applyDevices(detail::Microphones::list());
    });
    applyDevices(detail::Microphones::list());
}

void MicSelector::setDevices(const QList<Microphone>& devices) {
    ownList_ = false;
    applyDevices(devices);
}

void MicSelector::applyDevices(const QList<Microphone>& devices) {
    devices_ = devices;
    command_->clearItems();
    for (const auto& device : devices_) command_->addItem(device.label, device.id);
    updateLabel();
}

void MicSelector::setCurrentDevice(const QString& id) {
    current_ = id;
    updateLabel();
}

void MicSelector::open() {
    command_->search().clear();
    auto& list = command_->list();
    for (int row = 0; row < list.count(); ++row)
        if (list.item(row)->data(Qt::UserRole).toString() == current_) list.setCurrentRow(row);
    popup_->setContentWidth(width());
    popup_->showFor(*this);
}

void MicSelector::updateLabel() {
    const auto chosen = std::find_if(devices_.cbegin(), devices_.cend(), [this](const Microphone& device) { return device.id == current_; });
    const auto label = chosen == devices_.cend() ? tr("Select microphone...") : chosen->label;
    setAccessibleName(label);
    const auto metrics = button_metrics(buttonSize());
    const auto room = width() - static_cast<int>(metrics.padding * 2 + metrics.iconSize + metrics.gap);
    auto shown = QFontMetrics(font()).elidedText(label, Qt::ElideRight, room);
    setText(shown.replace(QLatin1Char('&'), QStringLiteral("&&")));
}

QSize MicSelector::sizeHint() const { return {200, Button::sizeHint().height()}; }
QSize MicSelector::minimumSizeHint() const { return {80, Button::sizeHint().height()}; }

void MicSelector::resizeEvent(QResizeEvent* event) {
    Button::resizeEvent(event);
    updateLabel();
}

void MicSelector::changeEvent(QEvent* event) {
    Button::changeEvent(event);
    if (event->type() == QEvent::FontChange) updateLabel();
}

// ============================================================================
// 9. VoiceSelector
// ============================================================================

VoiceSelector::VoiceSelector(QWidget* parent)
    : QFrame(parent),
      search_(new Input(this)),
      listLayout_(new QVBoxLayout) {
    setFrameStyle(QFrame::NoFrame);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);
    outer->setSpacing(8);
    search_->setPlaceholderText(QStringLiteral("Filter voices..."));
    outer->addWidget(search_);
    listLayout_->setContentsMargins(0, 0, 0, 0);
    listLayout_->setSpacing(4);
    outer->addLayout(listLayout_);
    connect(search_, &QLineEdit::textChanged, this, &VoiceSelector::setFilterText);
}

void VoiceSelector::setVoices(const QList<VoiceOption>& voices) {
    voices_ = voices;
    if (!voices_.isEmpty() && currentId_.isEmpty()) currentId_ = voices_.first().id;
    rebuild();
}

void VoiceSelector::setCurrentVoice(const QString& id) {
    if (currentId_ == id) return;
    currentId_ = id;
    rebuild();
    emit voiceChanged(id);
}

void VoiceSelector::setFilterText(const QString& filter) {
    filter_ = filter.trimmed().toLower();
    rebuild();
}

void VoiceSelector::rebuild() {
    while (auto* item = listLayout_->takeAt(0)) {
        if (auto* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    for (const auto& v : voices_) {
        if (!filter_.isEmpty() &&
            !v.name.toLower().contains(filter_) &&
            !v.accent.toLower().contains(filter_) &&
            !v.description.toLower().contains(filter_)) {
            continue;
        }
        auto* row = new QWidget(this);
        auto* lay = new QHBoxLayout(row);
        lay->setContentsMargins(4, 2, 4, 2);
        lay->setSpacing(6);
        auto* selectBtn = new Button(v.name, row);
        selectBtn->setVariant(v.id == currentId_ ? Variant::Secondary : Variant::Ghost);
        selectBtn->setButtonSize(ButtonSize::Sm);
        lay->addWidget(selectBtn, 1);
        if (!v.accent.isEmpty()) {
            auto* b = new Badge(v.accent, row);
            b->setVariant(Variant::Outline);
            lay->addWidget(b);
        }
        auto* preview = new Button(QStringLiteral("Preview"), row);
        preview->setVariant(Variant::Ghost);
        preview->setButtonSize(ButtonSize::Xs);
        lay->addWidget(preview);
        const auto id = v.id;
        connect(selectBtn, &QPushButton::clicked, this, [this, id] { setCurrentVoice(id); });
        connect(preview, &QPushButton::clicked, this, [this, id] { emit previewRequested(id); });
        listLayout_->addWidget(row);
    }
}

void VoiceSelector::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

// ============================================================================
// 10. OpenInChat
// ============================================================================

OpenInChat::OpenInChat(QWidget* parent)
    : QWidget(parent),
      trigger_(new Button(QStringLiteral("Open in chat"), this)),
      menu_(new DropdownMenu(trigger_)) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    trigger_->setVariant(Variant::Outline);
    trigger_->setButtonSize(ButtonSize::Sm);
    trigger_->setMenu(menu_);
    lay->addWidget(trigger_);

    providers_ = {
        {QStringLiteral("chatgpt"), QStringLiteral("Open in ChatGPT"), QStringLiteral("https://chatgpt.com/?q=%1")},
        {QStringLiteral("claude"), QStringLiteral("Open in Claude"), QStringLiteral("https://claude.ai/new?q=%1")},
        {QStringLiteral("v0"), QStringLiteral("Open in v0"), QStringLiteral("https://v0.dev/chat?q=%1")},
        {QStringLiteral("cursor"), QStringLiteral("Open in Cursor"), QStringLiteral("cursor://prompt?text=%1")},
        {QStringLiteral("t3"), QStringLiteral("Open in T3 Chat"), QStringLiteral("https://t3.chat/new?q=%1")},
    };
    rebuildMenu();
}

void OpenInChat::setPrompt(const QString& prompt) { prompt_ = prompt; }

void OpenInChat::addProvider(const QString& id, const QString& label, const QString& urlTemplate) {
    providers_.append({id, label, urlTemplate});
    rebuildMenu();
}

void OpenInChat::rebuildMenu() {
    menu_->clear();
    for (const auto& p : providers_) {
        auto* act = menu_->addAction(p.label);
        const auto id = p.id;
        const auto tmpl = p.urlTemplate;
        connect(act, &QAction::triggered, this, [this, id, tmpl] {
            const auto encoded = QString::fromUtf8(QUrl::toPercentEncoding(prompt_));
            emit providerSelected(id, QUrl(tmpl.arg(encoded)));
        });
    }
}

// ============================================================================
// 11. PackageInfo
// ============================================================================

PackageInfo::PackageInfo(QWidget* parent)
    : QFrame(parent),
      nameLabel_(new QLabel(this)),
      versionLabel_(new QLabel(this)),
      badge_(new Badge(QString{}, this)),
      descLabel_(new QLabel(this)),
      deps_(new TraceCollapsible(QStringLiteral("Dependencies"), this)) {
    setFrameStyle(QFrame::NoFrame);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(6);
    auto* head = new QHBoxLayout;
    auto nf = nameLabel_->font();
    nf.setWeight(QFont::Medium);
    nameLabel_->setFont(nf);
    nameLabel_->setTextFormat(Qt::PlainText);
    head->addWidget(nameLabel_, 1);
    head->addWidget(badge_);
    lay->addLayout(head);
    versionLabel_->setTextFormat(Qt::PlainText);
    applyTextRole(*versionLabel_, *this, Role::MutedForeground);
    lay->addWidget(versionLabel_);
    descLabel_->setTextFormat(Qt::PlainText);
    descLabel_->setWordWrap(true);
    descLabel_->setVisible(false);
    applyTextRole(*descLabel_, *this, Role::MutedForeground);
    lay->addWidget(descLabel_);
    deps_->setVisible(false);
    deps_->setSpread(true);
    lay->addWidget(deps_);
}

void PackageInfo::setPackage(const QString& name, const QString& currentVersion,
                             const QString& newVersion, PackageChangeType changeType) {
    nameLabel_->setText(name);
    versionLabel_->setText(currentVersion.isEmpty() ? newVersion
                                                    : QStringLiteral("%1 → %2").arg(currentVersion, newVersion));
    switch (changeType) {
    case PackageChangeType::Major:
        badge_->setText(QStringLiteral("Major"));
        badge_->setVariant(Variant::Destructive);
        break;
    case PackageChangeType::Minor:
        badge_->setText(QStringLiteral("Minor"));
        badge_->setVariant(Variant::Default);
        break;
    case PackageChangeType::Patch:
        badge_->setText(QStringLiteral("Patch"));
        badge_->setVariant(Variant::Secondary);
        break;
    case PackageChangeType::Added:
        badge_->setText(QStringLiteral("Added"));
        badge_->setVariant(Variant::Default);
        break;
    case PackageChangeType::Removed:
        badge_->setText(QStringLiteral("Removed"));
        badge_->setVariant(Variant::Destructive);
        break;
    }
}

void PackageInfo::setDescription(const QString& description) {
    descLabel_->setText(description);
    descLabel_->setVisible(!description.isEmpty());
}

void PackageInfo::addDependency(const QString& name, const QString& depVersion) {
    auto* line = new TraceLine(name, deps_);
    line->setGlyph(TraceGlyph::Layers);
    line->setDescription(depVersion);
    line->setSpread(true);
    deps_->addContentWidget(*line);
    ++depCount_;
    deps_->setDescription(QString::number(depCount_));
    deps_->setVisible(true);
}

void PackageInfo::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

void PackageInfo::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (isThemeChange(event)) {
        applyTextRole(*versionLabel_, *this, Role::MutedForeground);
        applyTextRole(*descLabel_, *this, Role::MutedForeground);
        update();
    }
}

// ============================================================================
// 12. Persona
// ============================================================================

Persona::Persona(QWidget* parent) : QWidget(parent) {
    setMinimumSize(64, 64);
    timer_.setInterval(16);
    connect(&timer_, &QTimer::timeout, this, &Persona::advance);
#ifdef SHADCN_GPU_HOOKS
    detail::gpu::add(*this, detail::gpu::Kind::Persona, [this](cpp3::ui::Frame& frame) {
        frame.setSeconds(float(time_));
        frame.orb(float(breath_), float(look_.breathe), float(look_.glow), float(look_.glowRadius),
                  float(look_.ripple), float(look_.sweep), float(look_.voice), float(look_.light),
                  detail::gpu::rgba(colour(*this, Role::Foreground)));
    }, {}, [this] {
        if (detail::gpu::nextFrame(timer_, clock_)) advance();
    });
#endif
}

Persona::Look Persona::lookFor(PersonaState state) noexcept {
    switch (state) {
    case PersonaState::Listening:
        return {.breathe = 0.03, .breathRate = 0.45, .glow = 0.30, .glowRadius = 0.55, .ripple = 1.0, .light = 0.9};
    case PersonaState::Thinking:
        return {.breathe = 0.015, .breathRate = 0.3, .glow = 0.28, .glowRadius = 0.55, .sweep = 1.0, .light = 0.9};
    case PersonaState::Speaking:
        return {.breathe = 0.012, .breathRate = 0.5, .glow = 1.0, .glowRadius = 0.62, .voice = 1.0, .light = 1.0};
    case PersonaState::Asleep:
        return {.glow = 0.06, .glowRadius = 0.5, .light = 0.3};
    case PersonaState::Idle:
        break;
    }
    return {.breathe = 0.025, .breathRate = 0.22, .glow = 0.36, .glowRadius = 0.58, .light = 0.75};
}

void Persona::setState(PersonaState state) {
    if (state_ == state) return;
    state_ = state;
    // Cross-fade only when someone is watching.
    if (!isVisible() || reducedMotion(*this)) look_ = lookFor(state_);
    updateTimer();
    update();
}

void Persona::advance() {
    // A late frame after a stall must not make the orb jump.
    const double dt = std::min(.05, double(clock_.nsecsElapsed()) * 1.e-9);
    clock_.restart();
    const auto target = lookFor(state_);
    const double k = 1.0 - std::exp(-dt * 7.0);
    double remaining = 0.0;
    for (const auto field : {&Look::breathe, &Look::breathRate, &Look::glow, &Look::glowRadius,
                             &Look::ripple, &Look::sweep, &Look::voice, &Look::light}) {
        look_.*field += (target.*field - look_.*field) * k;
        remaining = std::max(remaining, std::abs(target.*field - look_.*field));
    }
    time_ += dt;
    breath_ = std::fmod(breath_ + dt * look_.breathRate, 1.0);
    if (state_ == PersonaState::Asleep && remaining < 0.004) {
        look_ = target;
        timer_.stop();
    }
#ifdef SHADCN_GPU_HOOKS
    if (detail::gpu::tick(*this)) return;
#endif
    update();
}

void Persona::updateTimer() {
    const bool settled = state_ == PersonaState::Asleep && look_.light == lookFor(state_).light;
    if (isVisible() && !reducedMotion(*this) && !settled) {
        if (!timer_.isActive()) {
            clock_.start();
            timer_.start();
        }
    } else {
        timer_.stop();
    }
}

void Persona::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateTimer();
}

void Persona::hideEvent(QHideEvent* event) {
    timer_.stop();
    look_ = lookFor(state_);
    QWidget::hideEvent(event);
}

void Persona::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (isThemeChange(event)) {
        if (reducedMotion(*this)) look_ = lookFor(state_);
        updateTimer();
        update();
    }
}

void Persona::paintEvent(QPaintEvent*) {
    constexpr double tau = 6.283185307179586;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const auto white = [](double alpha) {
        return QColor::fromRgbF(1.0F, 1.0F, 1.0F, static_cast<float>(std::clamp(alpha, 0.0, 1.0)));
    };
    const double breath = std::sin(breath_ * tau);
    // Layered sines give an uneven, speech-like level without needing audio.
    const double level = std::clamp(0.55 + 0.26 * std::sin(time_ * tau * 1.9) +
                                        0.2 * std::sin(time_ * tau * 3.1 + 1.0) +
                                        0.12 * std::sin(time_ * tau * 5.3 + 2.0),
                                    0.0, 1.0);
    const double voice = look_.voice * level;
    const double r = std::min(width(), height()) * 0.42 * (1.0 + look_.breathe * breath + 0.05 * voice);
    painter.translate(QRectF(rect()).center());

    // Two loose rims drift around the glass.
    painter.setBrush(Qt::NoBrush);
    for (const double offset : {0.0, 0.5}) {
        const double a = (time_ * 0.12 + offset) * tau;
        painter.setPen(QPen(withAlpha(colour(*this, Role::Foreground), 0.22 * look_.light), 1.0));
        painter.drawEllipse(QPointF(std::cos(a), std::sin(a)) * r * 0.03, r * 1.07, r * 1.07);
    }
    painter.setPen(Qt::NoPen);

    QRadialGradient glass({}, r);
    glass.setColorAt(0.0, QColor(6, 6, 9));
    glass.setColorAt(0.68, QColor(12, 12, 16));
    glass.setColorAt(0.9, QColor(34, 34, 41));
    const int edge = 44 + static_cast<int>(60.0 * look_.light);
    glass.setColorAt(1.0, QColor(edge, edge, edge + 8));
    painter.setBrush(glass);
    painter.drawEllipse(QPointF{}, r, r);

    QPainterPath sphere;
    sphere.addEllipse(QPointF{}, r, r);
    painter.setClipPath(sphere);

    // Inner light: low and to the right at rest, centred and bright while speaking.
    const QPointF rest(0.24 + 0.04 * breath, 0.22);
    const auto lightAt = (rest + (QPointF(0.05, 0.08) - rest) * look_.voice) * r;
    const double glowRadius = r * look_.glowRadius * (1.0 + 0.35 * voice);
    const double glow = look_.glow * (1.0 - look_.voice * 0.45 * (1.0 - level));
    QRadialGradient core(lightAt, glowRadius);
    core.setColorAt(0.0, white(glow));
    core.setColorAt(0.35, white(glow * 0.72));
    core.setColorAt(1.0, white(0.0));
    painter.setBrush(core);
    painter.drawEllipse(lightAt, glowRadius, glowRadius);

    // Listening: soft rings fall inward.
    if (look_.ripple > 0.01) {
        for (int i = 0; i < 2; ++i) {
            const double f = std::fmod(time_ * 0.45 + i / 2.0, 1.0);
            const double at = 1.02 - 0.82 * f;
            const double outer = at + 0.18;
            QRadialGradient ripple({}, r * outer);
            ripple.setColorAt(0.0, white(0.0));
            ripple.setColorAt(std::max(0.0, at - 0.18) / outer, white(0.0));
            ripple.setColorAt(at / outer, white(0.36 * look_.ripple * std::sin(f * tau / 2.0)));
            ripple.setColorAt(1.0, white(0.0));
            painter.setBrush(ripple);
            painter.drawEllipse(QPointF{}, r * outer, r * outer);
        }
    }

    // Thinking: a band of light orbits the sphere.
    if (look_.sweep > 0.01) {
        painter.save();
        painter.rotate(std::fmod(time_ * 0.55, 1.0) * 360.0 + 35.0);
        QLinearGradient band(r * 0.2, 0.0, r * 0.98, 0.0);
        band.setColorAt(0.0, white(0.0));
        band.setColorAt(0.55, white(0.68 * look_.sweep));
        band.setColorAt(0.8, white(0.3 * look_.sweep));
        band.setColorAt(1.0, white(0.0));
        painter.fillRect(QRectF(r * 0.2, -r, r * 0.8, r * 2.0), band);
        painter.restore();
    }

    // Reflections at the top and bottom of the glass.
    const auto reflection = [&](double y, double rx, double ry, double alpha) {
        painter.save();
        painter.translate(0.0, y * r);
        painter.scale(1.0, ry / rx);
        QRadialGradient shine({}, rx * r);
        shine.setColorAt(0.0, white(alpha * look_.light));
        shine.setColorAt(1.0, white(0.0));
        painter.setBrush(shine);
        painter.drawEllipse(QPointF{}, rx * r, rx * r);
        painter.restore();
    };
    reflection(-0.86, 0.72, 0.26, 0.5);
    reflection(0.94, 0.6, 0.16, 0.36);
}

// ============================================================================
// 13. Sandbox
// ============================================================================

/// The tool's state as a coloured icon and a word (tool.tsx, getStatusBadge). Running pulses.
class Sandbox::StatusBadge final : public Badge {
public:
    explicit StatusBadge(QWidget* parent) : Badge({}, parent), pulse_(new QVariantAnimation(this)) {
        setVariant(Variant::Secondary);
        pulse_->setStartValue(1.0);
        pulse_->setKeyValueAt(0.5, 0.5);
        pulse_->setEndValue(1.0);
        pulse_->setDuration(2000);
        pulse_->setLoopCount(-1);
        connect(pulse_, &QVariantAnimation::valueChanged, this, [this] { detail::gpu::repaint(*this); });
    }

    void setState(ai::ToolUIPartState state) {
        using enum ai::ToolUIPartState;
        running_ = state == InputAvailable;
        const auto show = [this](const QString& text, TraceGlyph glyph, const char* tint = nullptr) {
            setText(text);
            icon_ = tint ? detail::traceGlyph(glyph, [c = QColor(QLatin1String(tint))] { return c; }) : detail::traceGlyph(glyph);
        };
        switch (state) {
        case ApprovalRequested: show(tr("Awaiting Approval"), TraceGlyph::Clock, "#d08700"); break;
        case ApprovalResponded: show(tr("Responded"), TraceGlyph::CircleCheck, "#155dfc"); break;
        case InputAvailable: show(tr("Running"), TraceGlyph::Clock); break;
        case InputStreaming: show(tr("Pending"), TraceGlyph::Circle); break;
        case OutputAvailable: show(tr("Completed"), TraceGlyph::CircleCheck, "#00a63e"); break;
        case OutputDenied: show(tr("Denied"), TraceGlyph::CircleX, "#f54900"); break;
        case OutputError: show(tr("Error"), TraceGlyph::CircleX, "#e7000b"); break;
        }
        updateGeometry();
        updatePulse();
        update();
    }

    QSize sizeHint() const override { return Badge::sizeHint() + QSize(iconSide + iconGap, 0); }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        rounded(painter, QRectF(rect()), height() / 2.0, colour(*this, Role::Secondary));
        painter.setPen(colour(*this, Role::SecondaryForeground));
        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const QRect icon(rtl ? width() - 9 - iconSide : 9, (height() - iconSide) / 2, iconSide, iconSide);
        painter.setOpacity(pulse_->state() == QAbstractAnimation::Running ? pulse_->currentValue().toDouble() : 1.0);
        icon_.paint(&painter, icon);
        painter.setOpacity(1.0);
        painter.setFont(font());
        const auto inset = 9 + iconSide + iconGap;
        painter.drawText(rect().adjusted(rtl ? 9 : inset, 0, rtl ? -inset : -9, 0), Qt::AlignCenter, text());
    }
    bool event(QEvent* event) override {
        const auto handled = Badge::event(event);
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::StyleChange) updatePulse();
        return handled;
    }

private:
    static constexpr int iconSide = 12;
    static constexpr int iconGap = 6;
    void updatePulse() {
        if (running_ && isVisible() && !reducedMotion(*this)) {
            if (pulse_->state() != QAbstractAnimation::Running) pulse_->start();
        } else {
            pulse_->stop();
        }
    }

    QIcon icon_;
    bool running_ = false;
    QVariantAnimation* pulse_;
};

Sandbox::Sandbox(const QString& title, QWidget* parent)
    : Collapsible({}, parent),
      title_(new QLabel(title, &trigger())),
      status_(new StatusBadge(&trigger())),
      tabs_(new Tabs(Qt::Horizontal, this)),
      codeBlock_(new CodeBlock(this)),
      outputBlock_(new CodeBlock(this)) {
    layout()->setContentsMargins(1, 1, 1, 1);
    trigger().setProperty("shadcnBare", true);
    trigger().setStyleSheet(QStringLiteral("QPushButton { border:none; background:transparent; }"));
    trigger().setCursor(Qt::PointingHandCursor);
    auto* row = new QHBoxLayout(&trigger());
    row->setContentsMargins(12, 12, 12, 12);
    row->setSpacing(8);
    title_->setTextFormat(Qt::PlainText);
    title_->setMinimumWidth(1);
    auto font = title_->font();
    font.setPixelSize(14);
    font.setWeight(QFont::Medium);
    title_->setFont(font);
    applyTextRole(*title_, *this, Role::Foreground);
    auto* arrow = new TraceIcon(TraceGlyph::ChevronDown, &trigger());
    row->addWidget(new TraceIcon(TraceGlyph::Code, &trigger()));
    row->addWidget(title_);
    row->addWidget(status_);
    row->addStretch(1);
    row->addWidget(arrow);
    trigger().setFixedHeight(row->sizeHint().height());
    for (auto* part : trigger().findChildren<QWidget*>()) part->setAttribute(Qt::WA_TransparentForMouseEvents);

    auto* turn = new QVariantAnimation(this);
    turn->setEasingCurve(QEasingCurve::InOutCubic);
    connect(turn, &QVariantAnimation::valueChanged, arrow, [arrow](const QVariant& value) { arrow->setRotationDegrees(value.toDouble()); });
    connect(this, &Collapsible::openChanged, turn, [this, arrow, turn](bool open) {
        turn->stop();
        turn->setStartValue(arrow->rotationDegrees());
        turn->setEndValue(open ? 180.0 : 0.0);
        turn->setDuration(isVisible() && !reducedMotion(*this) ? 150 : 0);
        turn->start();
    });

    content().setContentsMargins(0, 0, 0, 0);
    tabs_->setProperty("shadcnTabBar", true);
    tabs_->setListVariant(TabsListVariant::Line);
    const std::pair<const char*, CodeBlock*> pages[] = {{"Code", codeBlock_}, {"Output", outputBlock_}};
    for (const auto& [label, block] : pages) {
        block->setBordered(false);
        const auto text = QString::fromLatin1(label);
        (void)tabs_->addTab(text.toLower(), text);
        tabs_->addContent(text.toLower(), *block);
    }
    // The box is as tall as the page that shows, not as the tallest one.
    const auto fit = [this] {
        const bool code = tabs_->currentValue() == QLatin1String("code");
        codeBlock_->setSizePolicy(QSizePolicy::Expanding, code ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        outputBlock_->setSizePolicy(QSizePolicy::Expanding, code ? QSizePolicy::Ignored : QSizePolicy::Preferred);
    };
    connect(tabs_, &Tabs::currentChanged, this, fit);
    fit();
    setContentWidget(*tabs_);
    setToolState(state_);
    setOpen(true);
}

void Sandbox::setTitle(const QString& title) {
    title_->setText(title);
    nameTrigger();
}

void Sandbox::setToolState(ai::ToolUIPartState state) {
    state_ = state;
    status_->setState(state);
    nameTrigger();
}

void Sandbox::nameTrigger() {
    trigger().setAccessibleName(QStringLiteral("%1, %2").arg(title_->text(), status_->text()));
}

void Sandbox::setCode(const QString& code, const QString& language) { codeBlock_->setCode(code, language); }

void Sandbox::setOutput(const QString& output, bool isError) {
    outputBlock_->setVariant(isError ? CodeBlockVariant::Destructive : CodeBlockVariant::Default);
    outputBlock_->setCode(output, QStringLiteral("text"));
}

void Sandbox::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this), Qt::transparent, colour(*this, Role::Border));
}

// ============================================================================
// 14. SchemaDisplay
// ============================================================================

SchemaDisplay::SchemaDisplay(QWidget* parent)
    : QFrame(parent),
      methodBadge_(new Badge(QStringLiteral("GET"), this)),
      pathLabel_(new QLabel(this)),
      descLabel_(new QLabel(this)),
      paramsSection_(new TraceCollapsible(QStringLiteral("Parameters"), this)),
      propsSection_(new TraceCollapsible(QStringLiteral("Response properties"), this)),
      exampleBlock_(new CodeBlock(this)) {
    setFrameStyle(QFrame::NoFrame);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(8);
    auto* head = new QHBoxLayout;
    methodBadge_->setVariant(Variant::Default);
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(13);
    pathLabel_->setFont(mono);
    pathLabel_->setTextFormat(Qt::PlainText);
    head->addWidget(methodBadge_);
    head->addWidget(pathLabel_, 1);
    lay->addLayout(head);
    descLabel_->setTextFormat(Qt::PlainText);
    descLabel_->setWordWrap(true);
    descLabel_->setVisible(false);
    applyTextRole(*descLabel_, *this, Role::MutedForeground);
    lay->addWidget(descLabel_);
    paramsSection_->setVisible(false);
    propsSection_->setVisible(false);
    paramsSection_->setSpread(true);
    propsSection_->setSpread(true);
    lay->addWidget(paramsSection_);
    lay->addWidget(propsSection_);
    exampleBlock_->setBlockSize(CodeBlockSize::Sm);
    exampleBlock_->setLanguage(QStringLiteral("json"));
    exampleBlock_->setVisible(false);
    lay->addWidget(exampleBlock_);
}

void SchemaDisplay::setEndpoint(const QString& method, const QString& path,
                                const QString& description) {
    methodBadge_->setText(method.toUpper());
    methodBadge_->setVariant(method.toUpper() == QStringLiteral("DELETE") ? Variant::Destructive
                                                                          : Variant::Default);
    pathLabel_->setText(path);
    descLabel_->setText(description);
    descLabel_->setVisible(!description.isEmpty());
}

void SchemaDisplay::addRow(TraceCollapsible& section, const SchemaProperty& item) {
    auto* row = new QWidget(&section);
    auto* lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);
    auto* name = new QLabel(item.name, row);
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(12);
    name->setFont(mono);
    name->setTextFormat(Qt::PlainText);
    lay->addWidget(name);
    auto* type = new Badge(item.type, row);
    type->setVariant(Variant::Secondary);
    lay->addWidget(type);
    if (item.required) {
        auto* req = new Badge(QStringLiteral("required"), row);
        req->setVariant(Variant::Outline);
        lay->addWidget(req);
    }
    lay->addStretch();
    section.addContentWidget(*row);
    section.setVisible(true);
}

void SchemaDisplay::addParameter(const SchemaProperty& param) { addRow(*paramsSection_, param); }
void SchemaDisplay::addProperty(const SchemaProperty& prop) { addRow(*propsSection_, prop); }
void SchemaDisplay::setExampleJson(const QString& json) {
    exampleBlock_->setCode(json, QStringLiteral("json"));
    exampleBlock_->setVisible(!json.isEmpty());
}

void SchemaDisplay::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

void SchemaDisplay::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (isThemeChange(event)) {
        applyTextRole(*descLabel_, *this, Role::MutedForeground);
        update();
    }
}

// ============================================================================
// 15. Snippet
// ============================================================================

Snippet::Snippet(const QString& code, QWidget* parent)
    : QFrame(parent),
      prefix_(new QLabel(QStringLiteral("$"), this)),
      code_(new QLabel(code, this)),
      copy_(new CodeBlockCopyButton(code, this)) {
    setFrameStyle(QFrame::NoFrame);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 6, 6, 6);
    row->setSpacing(6);
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(13);
    prefix_->setFont(mono);
    code_->setFont(mono);
    code_->setTextFormat(Qt::PlainText);
    code_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    applyTextRole(*prefix_, *this, Role::MutedForeground);
    row->addWidget(prefix_);
    row->addWidget(code_, 1);
    row->addWidget(copy_);
}

void Snippet::setPrefix(const QString& prefix) {
    prefix_->setText(prefix);
    prefix_->setVisible(!prefix.isEmpty());
}

void Snippet::setCode(const QString& code) {
    code_->setText(code);
    copy_->setValue(code);
}

void Snippet::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        applyTextRole(*prefix_, *this, Role::MutedForeground);
        update();
    }
}

void Snippet::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Muted), colour(*this, Role::Border));
}

// ============================================================================
// 16. SpeechInput
// ============================================================================

SpeechInput::SpeechInput(QWidget* parent)
    : QWidget(parent),
      button_(new Button(QStringLiteral("Dictate"), this)),
      timerLabel_(new QLabel(QStringLiteral("00:00"), this)) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    button_->setVariant(Variant::Outline);
    button_->setButtonSize(ButtonSize::Sm);
    timerLabel_->setVisible(false);
    applyTextRole(*timerLabel_, *this, Role::MutedForeground);
    row->addWidget(button_);
    row->addWidget(timerLabel_);

    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, [this] {
        ++elapsedSeconds_;
        timerLabel_->setText(mmss(elapsedSeconds_));
    });
    connect(button_, &QPushButton::clicked, this, [this] { setListening(!listening_); });
}

void SpeechInput::setListening(bool listening) {
    if (listening_ == listening) return;
    listening_ = listening;
    elapsedSeconds_ = 0;
    timerLabel_->setText(QStringLiteral("00:00"));
    timerLabel_->setVisible(listening_);
    if (listening_) timer_.start();
    else timer_.stop();
    updateLabel();
    emit listeningChanged(listening_);
}

void SpeechInput::emitTranscript(const QString& text) {
    setListening(false);
    emit transcriptReady(text);
}

void SpeechInput::updateLabel() {
    button_->setText(listening_ ? QStringLiteral("Listening…") : QStringLiteral("Dictate"));
    button_->setVariant(listening_ ? Variant::Destructive : Variant::Outline);
}

void SpeechInput::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (isThemeChange(event)) applyTextRole(*timerLabel_, *this, Role::MutedForeground);
}

// ============================================================================
// 17. Transcription
// ============================================================================

Transcription::Transcription(QWidget* parent)
    : QFrame(parent), layout_(new QVBoxLayout(this)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(10, 10, 10, 10);
    layout_->setSpacing(4);
}

void Transcription::setSegments(const QList<TranscriptSegment>& segments) {
    segments_ = segments;
    for (auto& b : buttons_) {
        if (b) {
            b->hide();
            b->deleteLater();
        }
    }
    buttons_.clear();
    for (const auto& seg : segments_) {
        auto* btn = new Button(QStringLiteral("[%1] %2").arg(mmss(seg.startSeconds), seg.text), this);
        btn->setVariant(Variant::Ghost);
        btn->setButtonSize(ButtonSize::Sm);
        const double start = seg.startSeconds;
        connect(btn, &QPushButton::clicked, this, [this, start] {
            setCurrentTime(start);
            emit seekRequested(start);
        });
        layout_->addWidget(btn);
        buttons_.append(btn);
    }
    updateHighlight();
}

void Transcription::setCurrentTime(double seconds) {
    activeIndex_ = -1;
    for (int i = 0; i < segments_.size(); ++i) {
        if (seconds >= segments_[i].startSeconds &&
            (segments_[i].endSeconds <= segments_[i].startSeconds || seconds <= segments_[i].endSeconds)) {
            activeIndex_ = i;
            break;
        }
    }
    updateHighlight();
}

void Transcription::updateHighlight() {
    for (int i = 0; i < buttons_.size(); ++i) {
        if (buttons_[i])
            buttons_[i]->setVariant(i == activeIndex_ ? Variant::Secondary : Variant::Ghost);
    }
}

void Transcription::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

// ============================================================================
// 18. WebPreview
// ============================================================================

WebPreview::WebPreview(QWidget* parent)
    : QFrame(parent),
      urlInput_(new Input(this)),
      browser_(new QTextBrowser(this)),
      console_(new TraceCollapsible(QStringLiteral("Console"), this)) {
    console_->setSpread(true);
    setFrameStyle(QFrame::NoFrame);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(1, 1, 1, 1);
    lay->setSpacing(0);

    auto* bar = new QWidget(this);
    auto* brow = new QHBoxLayout(bar);
    brow->setContentsMargins(8, 8, 8, 8);
    brow->setSpacing(6);
    auto* reload = new Button(QStringLiteral("Reload"), bar);
    reload->setVariant(Variant::Outline);
    reload->setButtonSize(ButtonSize::Xs);
    urlInput_->setPlaceholderText(QStringLiteral("https://..."));
    urlInput_->setAccessibleName(tr("Address"));
    browser_->setAccessibleName(tr("Preview"));
    auto* desk = new Button(QStringLiteral("Desktop"), bar);
    desk->setVariant(Variant::Ghost);
    desk->setButtonSize(ButtonSize::Xs);
    auto* mob = new Button(QStringLiteral("Mobile"), bar);
    mob->setVariant(Variant::Ghost);
    mob->setButtonSize(ButtonSize::Xs);
    brow->addWidget(reload);
    brow->addWidget(urlInput_, 1);
    brow->addWidget(desk);
    brow->addWidget(mob);
    lay->addWidget(bar);
    lay->addWidget(new Separator(Qt::Horizontal, this));

    browser_->setFrameStyle(QFrame::NoFrame);
    new detail::FocusRing(*browser_);
    browser_->setMinimumHeight(140);
    lay->addWidget(browser_, 1);
    lay->addWidget(new Separator(Qt::Horizontal, this));

    auto* consoleHost = new QWidget(this);
    auto* cLay = new QVBoxLayout(consoleHost);
    cLay->setContentsMargins(10, 6, 10, 6);
    cLay->addWidget(console_);
    lay->addWidget(consoleHost);

    connect(reload, &QPushButton::clicked, this, &WebPreview::reloadRequested);
    connect(urlInput_, &QLineEdit::returnPressed, this, [this] {
        currentUrl_ = QUrl::fromUserInput(urlInput_->text());
        emit urlSubmitted(currentUrl_);
    });
    connect(desk, &QPushButton::clicked, this, [this] { setViewportMode(QStringLiteral("desktop")); });
    connect(mob, &QPushButton::clicked, this, [this] { setViewportMode(QStringLiteral("mobile")); });
}

void WebPreview::setUrl(const QUrl& url) {
    currentUrl_ = url;
    urlInput_->setText(url.toString());
    urlInput_->setCursorPosition(0);
}

void WebPreview::setHtml(const QString& html) { browser_->setHtml(html); }

void WebPreview::addConsoleLog(const QString& level, const QString& message) {
    auto* line = new TraceLine(QStringLiteral("[%1] %2").arg(level, message), console_);
    line->setGlyph(level == QStringLiteral("error") ? TraceGlyph::Alert : TraceGlyph::Terminal);
    line->setStatus(level == QStringLiteral("error") ? TraceStatus::Error : TraceStatus::Idle);
    console_->addContentWidget(*line);
    ++logCount_;
    console_->setDescription(QString::number(logCount_));
}

void WebPreview::setViewportMode(const QString& mode) {
    if (mode == QStringLiteral("mobile")) browser_->setMaximumWidth(375);
    else if (mode == QStringLiteral("tablet")) browser_->setMaximumWidth(768);
    else browser_->setMaximumWidth(QWIDGETSIZE_MAX);
}

void WebPreview::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

// ============================================================================
// 19. Agent
// ============================================================================

namespace {
// Same hasFamily()-filtered resolution as ai_elements.cpp's
// inlineCodeFontFamily() and ai_primitives.cpp's resolvedMonospaceFamily():
// QFontDatabase::systemFont(FixedFont).family() can be the literal unresolved
// token "monospace" under the offscreen QPA platform.
QString agentMonospaceFamily() {
    static const QStringList candidates = {
        QStringLiteral("ui-monospace"), QStringLiteral("SF Mono"), QStringLiteral("Menlo"),
        QStringLiteral("Monaco"), QStringLiteral("Consolas"), QStringLiteral("Liberation Mono")};
    for (const auto& candidate : candidates)
        if (QFontDatabase::hasFamily(candidate)) return candidate;
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

QLabel* agentSectionLabel(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    auto f = label->font();
    f.setWeight(QFont::Medium);
    f.setPixelSize(std::max(11, f.pixelSize() > 0 ? f.pixelSize() - 1 : 11));
    label->setFont(f);
    applyTextRole(*label, *parent, Role::MutedForeground);
    return label;
}
} // namespace

Agent::Agent(const QString& name, QWidget* parent)
    : QFrame(parent),
      botIcon_(new TraceIcon(TraceGlyph::Bot, this)),
      nameLabel_(new QLabel(name, this)),
      modelBadge_(new Badge(QString{}, this)),
      instructionsPanel_(new QFrame(this)),
      instructionsLabel_(new QLabel(this)),
      toolsSection_(new QWidget(this)),
      toolsPanel_(new QFrame(this)),
      toolsAccordion_(new Accordion(toolsPanel_)),
      outputSection_(new QWidget(this)),
      outputPanel_(new QFrame(this)),
      outputBlock_(new CodeBlock(outputPanel_)) {
    setFrameStyle(QFrame::NoFrame);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(1, 1, 1, 1);
    outer->setSpacing(0);

    // agent.tsx's AgentHeader is "flex w-full items-center justify-between
    // gap-4 p-3": a single icon+name+badge group, left-packed -- there is no
    // second right-hand group to justify against, and no divider beneath it
    // (that was this port's own addition, not upstream's).
    auto* header = new QFrame(this);
    auto* hrow = new QHBoxLayout(header);
    hrow->setContentsMargins(12, 12, 12, 12);
    hrow->setSpacing(8);
    botIcon_->setColorRole(Role::MutedForeground);
    hrow->addWidget(botIcon_);
    nameLabel_->setTextFormat(Qt::PlainText);
    auto nf = nameLabel_->font();
    nf.setWeight(QFont::Medium);
    nameLabel_->setFont(nf);
    hrow->addWidget(nameLabel_);
    modelBadge_->setVariant(Variant::Secondary);
    auto mf = modelBadge_->font();
    mf.setFamily(agentMonospaceFamily());
    modelBadge_->setFont(mf);
    modelBadge_->setVisible(false);
    hrow->addWidget(modelBadge_);
    hrow->addStretch(1);
    outer->addWidget(header);

    auto* bodyHost = new QWidget(this);
    auto* body = new QVBoxLayout(bodyHost);
    body->setContentsMargins(16, 0, 16, 16);  // agent.tsx AgentContent: "space-y-4 p-4 pt-0"
    body->setSpacing(16);

    auto* instructionsCol = new QVBoxLayout;
    instructionsCol->setContentsMargins(0, 0, 0, 0);
    instructionsCol->setSpacing(8);  // agent.tsx AgentInstructions wrapper: "space-y-2"
    instructionsCol->addWidget(agentSectionLabel(QStringLiteral("Instructions"), bodyHost));
    auto* panelLay = new QVBoxLayout(instructionsPanel_);
    panelLay->setContentsMargins(12, 12, 12, 12);  // agent.tsx: "rounded-md bg-muted/50 p-3 ..."
    instructionsPanel_->setFrameStyle(QFrame::NoFrame);
    instructionsLabel_->setTextFormat(Qt::PlainText);
    instructionsLabel_->setWordWrap(true);
    applyTextRole(*instructionsLabel_, *this, Role::MutedForeground);
    panelLay->addWidget(instructionsLabel_);
    instructionsCol->addWidget(instructionsPanel_);
    body->addLayout(instructionsCol);
    instructionsPanel_->setVisible(false);
    instructionsCol->setEnabled(true);

    auto* toolsLay = new QVBoxLayout(toolsSection_);
    toolsLay->setContentsMargins(0, 0, 0, 0);
    toolsLay->setSpacing(8);  // agent.tsx AgentTools wrapper: "space-y-2"
    toolsLay->addWidget(agentSectionLabel(QStringLiteral("Tools"), toolsSection_));
    toolsPanel_->setFrameStyle(QFrame::NoFrame);
    auto* toolsPanelLay = new QVBoxLayout(toolsPanel_);
    // The items carry the side padding, so the divider between them runs edge to edge.
    toolsPanelLay->setContentsMargins(0, 0, 0, 0);
    toolsPanelLay->addWidget(toolsAccordion_);
    toolsLay->addWidget(toolsPanel_);
    body->addWidget(toolsSection_);
    toolsSection_->setVisible(false);

    auto* outputLay = new QVBoxLayout(outputSection_);
    outputLay->setContentsMargins(0, 0, 0, 0);
    outputLay->setSpacing(8);  // agent.tsx AgentOutput wrapper: "space-y-2"
    outputLay->addWidget(agentSectionLabel(QStringLiteral("Output Schema"), outputSection_));
    outputPanel_->setFrameStyle(QFrame::NoFrame);
    auto* outputPanelLay = new QVBoxLayout(outputPanel_);
    outputPanelLay->setContentsMargins(0, 0, 0, 0);
    outputBlock_->setBlockSize(CodeBlockSize::Sm);
    outputBlock_->setLanguage(QStringLiteral("typescript"));
    outputPanelLay->addWidget(outputBlock_);
    outputLay->addWidget(outputPanel_);
    body->addWidget(outputSection_);
    outputSection_->setVisible(false);

    outer->addWidget(bodyHost, 1);
}

void Agent::setName(const QString& name) { nameLabel_->setText(name); }
QString Agent::name() const { return nameLabel_->text(); }

void Agent::setModel(const QString& model) {
    model_ = model;
    modelBadge_->setText(model);
    modelBadge_->setVisible(!model.isEmpty());
}

// A wrapped label's height follows its width, and that is only settled after the first layout,
// too late for a host that has already sized the card. Pin it from the card's own width, less
// the margins around the label (1px border, 16px body, 12px panel).
static void fitWrappedLabel(QLabel& label, int agentWidth) {
    const int width = agentWidth - 2 * (1 + 16 + 12);
    if (width <= 0) return;
    label.setMinimumHeight(0);  // heightForWidth() counts the minimum, so it would never shrink
    label.setMinimumHeight(std::max(0, label.heightForWidth(width)));
}

void Agent::setInstructions(const QString& instructions) {
    instructionsLabel_->setText(instructions);
    instructionsPanel_->setVisible(!instructions.isEmpty());
    fitWrappedLabel(*instructionsLabel_, width());
    updateGeometry();
}
QString Agent::instructions() const { return instructionsLabel_->text(); }

int Agent::addTool(const QString& name, const QString& description, const QString& schemaJson) {
    auto& item = toolsAccordion_->addItem(description.isEmpty() ? QStringLiteral("No description")
                                                                  : description);
    item.setAccessibleName(name);
    item.layout()->setContentsMargins(12, 0, 12, 0);  // agent.tsx: trigger "px-3", content "px-3 pb-3"
    item.content().setContentsMargins(0, 0, 0, 12);
    auto* block = new CodeBlock(&item);
    block->setBlockSize(CodeBlockSize::Sm);
    block->setCode(schemaJson, QStringLiteral("json"));
    item.setContentWidget(*block);
    detail::tabInLayoutOrder(*this);
    toolsSection_->setVisible(true);
    return toolCount_++;
}

void Agent::clearTools() {
    // Accordion::removeItem() only unparents an item (a caller may want to
    // move it elsewhere); Agent owns every item it adds exclusively, so
    // clearing must also delete them, or they leak and keep reacting (e.g.
    // their trigger's FocusRing) to events from outside the widget tree.
    for (auto* item : toolsAccordion_->items()) {
        toolsAccordion_->removeItem(*item);
        delete item;
    }
    toolCount_ = 0;
    toolsSection_->setVisible(false);
}

void Agent::setOutputSchema(const QString& typescriptSchema) {
    outputBlock_->setCode(typescriptSchema, QStringLiteral("typescript"));
    outputSection_->setVisible(!typescriptSchema.isEmpty());
}
QString Agent::outputSchema() const { return outputBlock_->code(); }

void Agent::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) update();
}

void Agent::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    fitWrappedLabel(*instructionsLabel_, width());
}

namespace {
// geometry() is relative to a child's own parent (an intermediate host
// inside the card), not to Agent itself -- painting a panel's rect directly
// against Agent's own QPainter without remapping draws it offset, usually
// overlapping whatever sits above it.
QRectF panelRectIn(const QWidget& paintTarget, const QWidget& panel) {
    const QPoint topLeft = panel.parentWidget()->mapTo(const_cast<QWidget*>(&paintTarget), panel.pos());
    return {topLeft, panel.size()};
}
} // namespace

void Agent::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
    if (instructionsPanel_->isVisible()) {
        // Upstream: "rounded-md bg-muted/50 p-3" -- half-strength muted
        // fill, no border.
        const auto panelRect = panelRectIn(*this, *instructionsPanel_);
        if (!panelRect.isEmpty())
            rounded(painter, panelRect.adjusted(0.5, 0.5, -0.5, -0.5), radius(*this) / 2.0,
                    withAlpha(colour(*this, Role::Muted), 0.5));
    }
    if (toolsSection_->isVisible()) {
        // Upstream: "rounded-md border" around the Tools Accordion.
        const auto panelRect = panelRectIn(*this, *toolsPanel_);
        if (!panelRect.isEmpty())
            rounded(painter, panelRect.adjusted(0.5, 0.5, -0.5, -0.5), radius(*this) / 2.0,
                    Qt::transparent, colour(*this, Role::Border));
    }
    if (outputSection_->isVisible()) {
        // Upstream: "rounded-md bg-muted/50" around the output CodeBlock.
        const auto panelRect = panelRectIn(*this, *outputPanel_);
        if (!panelRect.isEmpty())
            rounded(painter, panelRect.adjusted(0.5, 0.5, -0.5, -0.5), radius(*this) / 2.0,
                    withAlpha(colour(*this, Role::Muted), 0.5));
    }
}

} // namespace shadcn
