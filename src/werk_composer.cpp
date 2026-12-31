// SPDX-License-Identifier: MIT
// Adapted from n8n Werk's composer footer, access pickers and voice HUD.
#include "animation_repaint.hpp"
#include <shadcn/werk_composer.hpp>
#include <shadcn/werk_icons.hpp>

#include <QHBoxLayout>
#include <QPainter>
#include <QSignalBlocker>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace shadcn {
namespace {
void typography(QWidget& widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget.font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    widget.setFont(font);
}

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

QColor colour(const QWidget& widget, Role role) {
    const auto c = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

// Wrap whole fields, not their icons or labels, when a row no longer fits.
class ComposerRow final : public QHBoxLayout {
public:
    explicit ComposerRow(QWidget* parent = nullptr) : QHBoxLayout(parent) {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(8);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return place({0, 0, width, 0}, false); }
    int minimumHeightForWidth(int width) const override { return heightForWidth(width); }
    QSize minimumSize() const override {
        QSize result(0, 0);
        for (int i = 0; i < count(); ++i) result = result.expandedTo(itemAt(i)->minimumSize());
        return result;
    }
    void setGeometry(const QRect& area) override {
        QLayout::setGeometry(area);
        place(area, true);
    }
private:
    int place(const QRect& area, bool apply) const {
        int x = 0, y = 0, line = 0;
        for (int i = 0; i < count(); ++i) {
            auto* item = itemAt(i);
            if (item->isEmpty()) continue;
            const auto hint = item->sizeHint();
            const int width = std::min(area.width(), hint.width());
            if (x && (direction() == TopToBottom || x + width > area.width())) {
                y += line + spacing();
                x = line = 0;
            }
            const int height = item->hasHeightForWidth() ? item->heightForWidth(width) : hint.height();
            if (apply) {
                const QRect box(area.x() + x, area.y() + y, width, height);
                item->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), area, box));
            }
            x += width + spacing();
            line = std::max(height, line);
        }
        return y + line;
    }
};

class FieldIcon final : public QWidget {
public:
    FieldIcon(const QString& name, QWidget* parent) : QWidget(parent), icon_(werkIcon(name)) {
        setFixedSize(14, 14);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::PlaceholderText));
        icon_.paint(&painter, rect());
    }
private:
    QIcon icon_;
};

QLabel* fieldLabel(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    typography(*label, 12);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

class PinButton final : public Toggle {
public:
    explicit PinButton(QWidget* parent) : Toggle({}, parent) {
        setFixedSize(25, 26);
        typography(*this, 18, QFont::Medium);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        if (!isEnabled()) painter.setOpacity(.5);
        if (underMouse()) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour(*this, Role::Accent));
            painter.drawRoundedRect(rect(), 8, 8);
        }
        painter.setPen(palette().windowText().color());
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
};

Button* smallButton(QWidget* parent, const QString& label, Variant variant = Variant::Ghost) {
    auto* button = new Button(label, parent);
    button->setVariant(variant);
    button->setButtonSize(ButtonSize::Xs);
    return button;
}

Button* workspaceButton(QWidget* parent, const char* glyph) {
    // Inherit the UI font at its regular size, including at larger text scales.
    auto* button = new Button({}, parent);
    button->setVariant(Variant::Ghost);
    button->setIcon(werkIcon(glyph));
    button->setIconSize({14, 14});
    return button;
}

// Keep the user's explicit choice when the application changes its default.
// A separate, empty-valued row follows that default instead of copying it.
void configurePolicy(ChipSelect& picker, QList<SettingsSelect::Option> choices,
                     QString& inherited, const QString& next, const QString& source, const QString& fallback) {
    const auto it = std::find_if(choices.cbegin(), choices.cend(), [&next](const auto& opt) { return opt.value == next; });
    const bool follows = it != choices.cend();
    const bool first = picker.options().isEmpty();
    inherited = follows ? next : QString{};
    if (follows) {
        const auto label = QObject::tr("%1 (%2)").arg(source.isEmpty() ? QObject::tr("Default") : source, it->label);
        choices.prepend({{}, label, {}, QObject::tr("Follow the inherited setting")});
    }
    picker.setOptions(choices);
    if (first || (!follows && picker.value().isEmpty())) picker.setValue(fallback);
}
} // namespace

ComposerTab::ComposerTab(QWidget* parent)
    : QFrame(parent), title_(new Label({}, this)), count_(new Badge({}, this)),
      actions_(new QHBoxLayout), content_(new QVBoxLayout(this)) {
    content_->setContentsMargins(9, 7, 9, 6);
    typography(*title_, 14, QFont::DemiBold);
    count_->setFixedHeight(21);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(title_);
    count_->setVariant(Variant::Secondary);
    count_->hide();
    row->addWidget(count_);
    row->addStretch();
    actions_->setSpacing(8);
    row->addLayout(actions_);
    content_->addLayout(row);
}
void ComposerTab::setTitle(const QString& text) {
    title_->setText(text);
    setAccessibleName(text);
}
void ComposerTab::setCount(int count) {
    count_->setText(QString::number(count));
    count_->setVisible(count >= 0);
}
Button& ComposerTab::addAction(const QString& label, Variant variant) {
    auto* button = smallButton(this, label, variant);
    actions_->addWidget(button);
    connect(button, &Button::clicked, this, [this, label] { emit actionTriggered(label); });
    return *button;
}
void ComposerTab::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(colour(*this, Role::Border));
    painter.setBrush(palette().alternateBase());
    const auto radius = themeFor(*this).radius();
    // Only the two top corners are rounded: the prompt is directly below.
    painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, radius), radius, radius);
}

ApprovalsPicker::ApprovalsPicker(QWidget* parent) : ChipSelect(parent) {
    setHeading(tr("Approve agent actions"));
    setInheritedPolicy({});
    setAccessibleName(tr("Approval policy"));
}
QList<SettingsSelect::Option> ApprovalsPicker::standardOptions() {
    return {
        {"plan", tr("Plan"), {}, tr("Plan before changing files.")},
        {"accept-writes", tr("Accept writes"), {}, tr("Allow edits. Commands may still ask.")},
        {.value = "yolo", .label = tr("YOLO"), .description = tr("Skip approval prompts where allowed."), .danger = true},
        {"ask", tr("Ask first"), {}, tr("Ask before edits and commands.")},
        {"read-only", tr("Read only"), {}, tr("Inspect files without changing them.")},
        {"auto", tr("Auto"), {}, tr("Let the provider review risky actions.")},
    };
}
void ApprovalsPicker::setInheritedPolicy(const QString& policy, const QString& source) {
    configurePolicy(*this, standardOptions(), inherited_, policy, source, QStringLiteral("ask"));
}
QString ApprovalsPicker::effectivePolicy() const { return value().isEmpty() ? inherited_ : value(); }

NetworkPicker::NetworkPicker(QWidget* parent) : ChipSelect(parent) {
    setHeading(tr("Network access"));
    setInheritedAccess({});
    setAccessibleName(tr("Network access"));
}
void NetworkPicker::setInheritedAccess(const QString& access, const QString& source) {
    configurePolicy(*this, {{"off", tr("Blocked"), {}, tr("No network access.")},
                            {"git", tr("Git and web only"), {}, tr("Restricted access where supported.")},
                            {"full", tr("Allowed"), {}, tr("Allow unrestricted internet access.")}},
                    inherited_, access, source, QStringLiteral("off"));
}
QString NetworkPicker::effectiveAccess() const { return value().isEmpty() ? inherited_ : value(); }

ModelCapabilityBadges::ModelCapabilityBadges(QWidget* parent)
    : QWidget(parent), tools_(new Badge({}, this)), vision_(new Badge(tr("Vision"), this)),
      reasoning_(new Badge(tr("Reasoning"), this)), json_(new Badge(tr("JSON"), this)) {
    auto* row = new ComposerRow(this);
    for (auto* badge : {tools_, vision_, reasoning_, json_}) {
        typography(*badge, 11, QFont::Medium);
        badge->setVariant(Variant::Outline);
        badge->setFixedHeight(22);
        row->addWidget(badge);
    }
    vision_->setToolTip(tr("Accepts image input"));
    reasoning_->setToolTip(tr("Supports reasoning"));
    json_->setToolTip(tr("Supports structured output"));
    refresh();
}
void ModelCapabilityBadges::setCapabilities(const ModelCapabilities& capabilities) {
    capabilities_ = capabilities;
    refresh();
}
void ModelCapabilityBadges::setCompact(bool compact) {
    compact_ = compact;
    refresh();
}
void ModelCapabilityBadges::refresh() {
    const bool unsupported = capabilities_.tools == false;
    tools_->setText(unsupported ? (compact_ ? tr("No tools") : tr("No tool calling")) : tr("Tools"));
    tools_->setToolTip(unsupported ? tr("This model cannot call tools.") : tr("Supports tool calls"));
    tools_->setVisible(unsupported || (!compact_ && capabilities_.tools == true));
    vision_->setVisible(capabilities_.vision);
    reasoning_->setVisible(!compact_ && capabilities_.reasoning);
    json_->setVisible(!compact_ && capabilities_.structuredOutput);
    QStringList visible;
    for (auto* badge : {tools_, vision_, reasoning_, json_})
        if (!badge->isHidden()) visible << badge->text();
    setAccessibleName(visible.join(QStringLiteral(", ")));
}

ModelAuthBadge::ModelAuthBadge(QWidget* parent) : Badge({}, parent) {
    setVariant(Variant::Secondary);
    setFixedHeight(21);
}
void ModelAuthBadge::setAuthLabel(const QString& label) {
    label_ = label;
    refresh();
}
void ModelAuthBadge::setCompact(bool compact) {
    compact_ = compact;
    refresh();
}
void ModelAuthBadge::refresh() {
    setAccessibleName(label_);
    setToolTip(tr("Model authentication"));
    setText(compact_ ? fontMetrics().elidedText(label_, Qt::ElideRight, 68)
                     : label_.isEmpty() ? QString{} : tr("Auth · %1").arg(label_));
}

ComposerControls::ComposerControls(QWidget* parent)
    : QWidget(parent), models_(new ModelSelector(this)), favorite_(new PinButton(models_)),
      approvals_(new ApprovalsPicker(this)), network_(new NetworkPicker(this)),
      modelLabel_(fieldLabel(tr("Model"), models_)), effortLabel_(fieldLabel(tr("Effort"), models_)),
      approvalsLabel_(fieldLabel(tr("Approvals"), this)), networkLabel_(fieldLabel(tr("Network"), this)),
      capabilities_(new ModelCapabilityBadges(this)), auth_(new ModelAuthBadge(capabilities_)) {
    setAccessibleName(tr("Composer controls"));
    auto* rows = new ComposerRow(this);
    models_->setSearchEnabled(true);
    models_->setEffortLabelVisible(false);
    for (auto* button : {&models_->modelButton(), &models_->effortButton()}) {
        typography(*button, 13);
        button->setIcon(werkIcon("chevron-down"));
        button->setIconSize({14, 14});
        button->setFixedHeight(29);
        button->setLayoutDirection(isRightToLeft() ? Qt::LeftToRight : Qt::RightToLeft);
    }
    models_->effortButton().setToolTip(tr("Reasoning effort"));
    auto* modelRow = static_cast<QHBoxLayout*>(models_->layout());
    modelRow->insertWidget(0, new FieldIcon("sparkles", models_));
    modelRow->insertWidget(1, modelLabel_);
    modelRow->insertWidget(3, favorite_);
    modelRow->insertWidget(4, effortLabel_);
    setTabOrder(&models_->modelButton(), favorite_);
    setTabOrder(favorite_, &models_->effortButton());
    rows->addWidget(models_);
    static_cast<QHBoxLayout*>(capabilities_->layout())->insertWidget(0, auth_);
    rows->addWidget(capabilities_);
    auto* policies = new ComposerRow;
    const auto policy = [this, policies](const QString& glyph, QLabel* label, ChipSelect* select) {
        auto* field = new QHBoxLayout;
        field->setSpacing(6);
        field->addWidget(new FieldIcon(glyph, this));
        field->addWidget(label);
        select->setToolTip(label->text());
        select->setPopupAlign(PopupAlign::End);
        select->setIcon(werkIcon("chevron-down"));
        select->setIconSize({14, 14});
        select->setVariant(Variant::Secondary);
        connect(select, &SettingsSelect::openChanged, select, [select](bool open) {
            if (!open) select->setIcon(werkIcon("chevron-down"));
        });
        field->addWidget(select);
        policies->addLayout(field);
    };
    policy("shield", approvalsLabel_, approvals_);
    policy("globe", networkLabel_, network_);
    rows->addLayout(policies);
    connect(models_, &ModelSelector::modelChanged, this, &ComposerControls::refresh);
    connect(models_, &ModelSelector::modelsChanged, this, &ComposerControls::refresh);
    connect(models_, &ModelSelector::favoriteModelsChanged, this, &ComposerControls::refresh);
    connect(favorite_, &Toggle::toggled, this, [this](bool on) {
        auto favorites = models_->favoriteModels();
        const auto id = models_->currentModel();
        favorites.removeAll(id);
        if (on && !id.isEmpty()) favorites.prepend(id);
        models_->setFavoriteModels(favorites);
    });
    setDetailsVisible(true);
}
void ComposerControls::setDetailsVisible(bool visible) {
    showDetails_ = visible;
    for (auto* label : {modelLabel_, effortLabel_, approvalsLabel_, networkLabel_}) label->setVisible(visible);
    auto* rows = static_cast<ComposerRow*>(layout());
    rows->setDirection(visible ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    rows->setSpacing(visible ? 12 : 8);
    refresh();
}
void ComposerControls::refresh() {
    const auto opt = models_->currentOption();
    const QSignalBlocker blocked(favorite_);
    favorite_->setEnabled(!opt.id.isEmpty());
    favorite_->setChecked(models_->favoriteModels().contains(opt.id));
    favorite_->setText(favorite_->isChecked() ? tr("★") : tr("☆"));
    const auto pin = favorite_->isChecked() ? tr("Unpin %1").arg(opt.name) : tr("Pin %1").arg(opt.name);
    favorite_->setToolTip(pin);
    favorite_->setAccessibleName(pin);
    auth_->setAuthLabel(opt.authLabel);
    auth_->setVisible(!opt.authLabel.isEmpty());
    capabilities_->setCapabilities(opt.capabilities);
    capabilities_->setVisible(showDetails_ && (!opt.authLabel.isEmpty() || !capabilities_->accessibleName().isEmpty()));
}

WorkspaceLine::WorkspaceLine(QWidget* parent)
    : QWidget(parent), location_(new Label({}, this)), workspace_(workspaceButton(this, "chevron-down")),
      branch_(workspaceButton(this, "code")), changes_(workspaceButton(this, "file")) {
    setAccessibleName(tr("Workspace"));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(3);
    row->addWidget(location_);
    row->addWidget(workspace_);
    row->addWidget(branch_);
    row->addWidget(changes_);
    row->addStretch();
    auto* terminal = workspaceButton(this, "terminal");
    terminal->setFixedWidth(28);
    terminal->setAccessibleName(tr("Terminal"));
    terminal->setToolTip(terminal->accessibleName());
    row->addWidget(terminal);
    setCloud(false);
    setWorkspace({});
    setChangeCount(-1);
    connect(workspace_, &Button::clicked, this, &WorkspaceLine::workspaceRequested);
    connect(branch_, &Button::clicked, this, &WorkspaceLine::branchRequested);
    connect(changes_, &Button::clicked, this, &WorkspaceLine::changesRequested);
    connect(terminal, &Button::clicked, this, &WorkspaceLine::terminalRequested);
}
void WorkspaceLine::setWorkspace(const QString& name, const QString& branch) {
    workspace_->setText(name.isEmpty() ? tr("Choose workspace") : name);
    branch_->setText(branch);
    branch_->setAccessibleName(tr("Branch: %1").arg(branch));
    branch_->setVisible(!branch.isEmpty());
}
void WorkspaceLine::setCloud(bool cloud) {
    cloud_ = cloud;
    location_->setText(tr("Cloud sandbox"));
    location_->setVisible(cloud);
}
void WorkspaceLine::setChangeCount(int count) {
    changes_->setText(count == 1 ? tr("1 change") : tr("%1 changes").arg(count));
    changes_->setVisible(count >= 0);
}

namespace {
void drawWave(QPainter& painter, const QRect& area, const QColor& ink, int level) {
    constexpr int count = 55;
    const double bar = std::clamp((area.width() - (count - 1) * 3) / double(count), 1., 5.);
    const auto center = QRectF(area).center();
    double x = center.x() - (count * bar + (count - 1) * 3) / 2;
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < count; ++i, x += bar + 3) {
        const double peak = std::abs(std::sin(i * .78) * std::cos(i * .23));
        const double height = 3 + level * .44 * peak;
        painter.drawRoundedRect(QRectF(x, center.y() - height / 2, bar, height), bar / 2, bar / 2);
    }
}

class VoiceWave final : public Progress {
public:
    using Progress::Progress;
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        drawWave(painter, rect(), palette().highlight().color(), value());
    }
};
} // namespace

VoiceHUD::VoiceHUD(QWidget* parent)
    : QFrame(parent), spin_(new QVariantAnimation(this)), status_(new Label({}, this)),
      muted_(new Badge(tr("Muted"), this)), detail_(new Label({}, this)), meter_(new VoiceWave(this)),
      mic_(new Button({}, this)), action_(new Button({}, this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(15, 15, 15, 15);
    layout->setSpacing(12);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    layout->addLayout(row);
    typography(*status_, 14, QFont::DemiBold);
    status_->setContentsMargins(22, 0, 0, 0);
    muted_->setVariant(Variant::Secondary);
    muted_->setFixedHeight(21);
    row->addWidget(status_);
    row->addWidget(muted_);
    row->addStretch();
    mic_->setVariant(Variant::Outline);
    mic_->setCheckable(true);
    action_->setIconSize({14, 14});
    for (auto* button : {mic_, action_}) {
        typography(*button, 13);
        button->setButtonSize(ButtonSize::Sm);
        row->addWidget(button);
    }
    meter_->setAccessibleName(tr("Audio level"));
    meter_->setRange(0, 100);
    meter_->setValue(0);
    meter_->setFixedHeight(48);
    layout->addWidget(meter_);
    typography(*detail_, 12);
    detail_->setForegroundRole(QPalette::PlaceholderText);
    detail_->setWordWrap(true);
    layout->addWidget(detail_);
    spin_->setStartValue(0.);
    spin_->setEndValue(360.);
    spin_->setDuration(1000);
    spin_->setLoopCount(-1);
    connect(spin_, &QVariantAnimation::valueChanged, this, [this] {
        // Without the compositor only the status icon needs to repaint.
        if (!detail::gpu::repaintControl || !detail::gpu::repaintControl(*this)) update(status_->geometry());
    });
    connect(action_, &Button::clicked, this, [this] {
        if (state_ == State::Error) emit retryRequested();
        else if (state_ == State::Idle) emit startRequested();
        else emit stopRequested();
    });
    connect(mic_, &Button::toggled, this, [this](bool on) { refresh(); emit mutedChanged(on); });
    setState(State::Idle);
}
void VoiceHUD::setState(State state, const QString& detail) {
    state_ = state;
    if (state_ == State::Idle) setMuted(false);
    detail_->setText(detail);
    detail_->setVisible(!detail.isEmpty());
    refresh();
}
void VoiceHUD::setLevel(double level) {
    level = std::isfinite(level) ? std::clamp(level, 0.0, 1.0) : 0;
    meter_->setValue(static_cast<int>(std::lround(level * 100)));
}
void VoiceHUD::setMuted(bool muted) { mic_->setChecked(muted); }
bool VoiceHUD::isMuted() const { return mic_->isChecked(); }
void VoiceHUD::setSpeakerMuted(bool muted) {
    if (muted == speakerMuted_) return;
    speakerMuted_ = muted;
    refresh();
    emit speakerMutedChanged(muted);
}
bool VoiceHUD::isSpeakerMuted() const { return speakerMuted_; }
void VoiceHUD::refresh() {
    const bool ready = state_ == State::Idle, lost = state_ == State::Error;
    mic_->setVisible(!ready && !lost);
    mic_->setText(isMuted() ? tr("Unmute") : tr("Mute"));
    muted_->setVisible(isMuted() && !lost);
    action_->setText(lost ? tr("Retry") : ready ? tr("Start") : tr("Stop"));
    action_->setIcon(werkIcon(lost ? "retry" : ready ? "play" : "square"));
    const bool live = !isMuted() && (state_ == State::Listening || (state_ == State::Speaking && !speakerMuted_));
    auto policy = meter_->sizePolicy();
    policy.setRetainSizeWhenHidden(!lost);
    meter_->setSizePolicy(policy);
    meter_->setVisible(live);
    switch (state_) {
    case State::Idle: status_->setText(tr("Ready")); glyph_ = werkIcon("circle"); break;
    case State::Listening: status_->setText(tr("Listening")); glyph_ = werkIcon("circle-dot"); break;
    case State::Working: status_->setText(tr("Working")); glyph_ = werkIcon("loader"); break;
    case State::Speaking: status_->setText(tr("Speaking")); glyph_ = werkIcon("sparkles"); break;
    case State::Error: status_->setText(tr("Connection lost")); glyph_ = werkIcon("circle-x"); break;
    }
    const auto* style = Style::resolve(*this);
    if (state_ == State::Working && (!style || style->motion() != MotionPolicy::Reduced)) spin_->start();
    else spin_->stop();
    setAccessibleName(isMuted() && !lost ? tr("Muted") : status_->text());
    update();
}
void VoiceHUD::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(colour(*this, Role::Border));
    painter.setBrush(colour(*this, Role::Card));
    const auto radius = themeFor(*this).radius();
    painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    // Keep a flat baseline when muted, but expose a live progress value only while active.
    if (meter_->isHidden() && state_ != State::Error)
        drawWave(painter, meter_->geometry(), palette().highlight().color(), 0);
    painter.setPen(colour(*this, Role::CardForeground));
    painter.translate(status_->x() + 7, status_->y() + status_->height() / 2);
    if (state_ == State::Working) painter.rotate(spin_->currentValue().toDouble());
    glyph_.paint(&painter, QRect(-7, -7, 14, 14));
}

} // namespace shadcn
