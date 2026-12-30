// SPDX-License-Identifier: MIT
#include <shadcn/effects.hpp>
#ifdef SHADCN_GPU_HOOKS
#include "gpu_layer.hpp"
#endif

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <numbers>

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

QColor ink(const Theme& theme, Role role, double opacity = 1) {
    const auto c = theme.color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a * opacity));
}

bool motionAllowed(const QWidget& widget) {
    const auto* style = installedStyle(widget);
    return widget.isVisible() && !widget.window()->isMinimized() &&
           (!style || style->motion() != MotionPolicy::Reduced);
}

bool motionEvent(QEvent::Type type) {
    return type == QEvent::Show || type == QEvent::Hide || type == QEvent::StyleChange ||
           type == QEvent::PaletteChange;
}

struct GlassPanel {
    QRectF lens;
    QColor from, to, tint, rim, grid;
    double radius, shadow;
};

GlassPanel glassPanel(QSize size, const Theme& theme, const AnimatedBackdrop::GlassSettings& glass) {
    const double width = size.width(), height = size.height();
    const auto w = std::min(348., width * .78);
    const auto h = std::min(132., height * .57);
    auto from = ink(theme, Role::Chart1);
    auto to = ink(theme, Role::Chart2);
    if (from.saturationF() < .12 && to.saturationF() < .12) {
        from = QColor(73, 117, 241);
        to = QColor(20, 190, 163);
    }
    return {{(width - w) / 2, height * .41 - h / 2, w, h}, from, to,
            ink(theme, Role::Card, glass.tint), QColor::fromRgbF(1, 1, 1, float(glass.rim)),
            ink(theme, Role::Foreground, glass.grid ? .29 : 0), std::min({glass.radius, w/2, h/2}), glass.shadow};
}

void paintGlass(QPainter& p, const GlassPanel& panel, QSize size, double phase) {
    // Approximate the light field with stroked paths for software-only
    // surfaces. No full-size images or per-frame CPU blur.
    const double w = size.width(), h = size.height();
    if (w <= 0 || h <= 0) return;
    for (int n = 0; n < 5; ++n) {
        QPainterPath path;
        for (int i = 0; i <= 120; ++i) {
            const auto x = double(i) / 120;
            const auto y = .26 + .12*n + .22*std::sin(x*5 + phase + n*.68)
                         + .085*std::cos(x*8 - phase + n*.56);
            if (!i) path.moveTo(x*w, y*h);
            else path.lineTo(x*w, y*h);
        }
        const auto mix = [n](int a, int b) { return a + (b - a)*n/4; };
        QColor color(mix(panel.from.red(), panel.to.red()), mix(panel.from.green(), panel.to.green()),
                     mix(panel.from.blue(), panel.to.blue()));
        for (int j = 5; j >= 0; --j) {
            color.setAlphaF(j == 0 ? .59f : .032f * float(6-j));
            p.strokePath(path, QPen(color, j == 0 ? 1.4 : .078*h*j, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        }
    }
    if (panel.grid.alpha()) {
        p.setPen(QPen(panel.grid, 1));
        for (double x = 12; x < w; x += 24) p.drawLine(QLineF(x, 0, x, h));
        for (double y = 12; y < h; y += 24) p.drawLine(QLineF(0, y, w, y));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(QColor::fromRgbF(0, 0, 0, float(panel.shadow * .55)));
    p.drawRoundedRect(panel.lens.translated(0, 4), panel.radius, panel.radius);
    p.setPen(QPen(panel.rim, 1));
    p.setBrush(panel.tint);
    p.drawRoundedRect(panel.lens, panel.radius, panel.radius);
}

void ripple(QPainter& p, const Theme& theme, int width, int height, double phase) {
    // Sample a travelling wave on a lattice fixed to the centre, even during resize.
    constexpr int pitch = 16;
    p.setPen(Qt::NoPen);
    for (int y = -(height / 2 / pitch); y <= height / 2 / pitch; ++y) {
        for (int x = -(width / 2 / pitch); x <= width / 2 / pitch; ++x) {
            const double wave = .5 + .5 * std::cos(std::hypot(x, y) * .82 - phase * 2);
            const double crest = wave * wave * wave;
            const double radius = 1.05 + 1.55 * crest;
            p.setBrush(ink(theme, Role::Primary, .14 + .40 * crest));
            p.drawEllipse(QPointF(x * pitch, y * pitch), radius, radius);
        }
    }
}

void beams(QPainter& p, const Theme& theme, double span, double phase) {
    p.save();
    p.rotate(24 + 5 * std::sin(phase));
    for (int i = -4; i <= 4; ++i) {
        const double x = span * (.126 * i + .046 * std::sin(phase + i * 1.7));
        const double r = span * (.062 + .032 * std::cos(phase - i));
        const auto role = i % 2 == 0 ? Role::Chart2 : Role::Chart1;
        QLinearGradient ray(x - r, 0, x + r, 0);
        ray.setColorAt(0, ink(theme, role, 0));
        ray.setColorAt(.37, ink(theme, role, .12));
        ray.setColorAt(.44, ink(theme, role, .32));
        ray.setColorAt(1, ink(theme, role, 0));
        p.fillRect(QRectF(x - r, -span / 2, 2 * r, span), ray);
    }
    p.restore();
}
} // namespace

AnimatedBackdrop::AnimatedBackdrop(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    cycle_.setEasingCurve(QEasingCurve::Linear);
    cycle_.setLoopCount(0);
    cycle_.setUpdateInterval(33);
    connect(&cycle_, &QTimeLine::valueChanged, this, [this] {
#ifdef SHADCN_GPU_HOOKS
        if (isWallpaper()) {
            if (!detail::gpu::tick(*this, float(36 * cycle_.currentValue())) &&
                !detail::gpu::available(*this) && isAnimating()) cycle_.setPaused(true);
            return;
        }
        if (detail::gpu::tick(*this)) return;
#endif
        update();
    });
#ifdef SHADCN_GPU_HOOKS
    detail::gpu::add(*this, detail::gpu::Kind::Backdrop, [this](cpp3::ui::Frame& frame) {
        const auto& theme = themeFor(*this);
        const auto color = [&](Role role) { return detail::gpu::rgba(ink(theme, role)); };
        if (isWallpaper()) {
            using namespace detail::gpu;
            const auto& settings = wallpaper_;
            const auto pick = [&](const QColor& value, Role fallback) {
                return value.isValid() ? rgba(value) : color(fallback);
            };
            const auto paper = pick(settings.background, Role::Background);
#ifdef CPP3_UI_WALLPAPER
            using Wallpaper = cpp3::ui::Wallpaper;
            const auto pattern = pattern_ == Pattern::LiquidGlass ? Wallpaper::LiquidGlass :
                pattern_ == Pattern::Contour ? Wallpaper::Contour :
                pattern_ == Pattern::Halftone ? Wallpaper::Halftone : Wallpaper::Aurora;
            frame.setSeconds(float(36 * cycle_.currentValue()));
            frame.wallpaper(box(rect()),float(settings.radius),pattern,paper,
                            pick(settings.first,Role::Chart1),pick(settings.second,Role::Chart2),
                            pick(settings.third,Role::Primary),float(settings.intensity),
                            float(settings.scale),float(settings.quietCenter),float(settings.grain));
#else
            frame.rectangle(box(rect()),float(settings.radius),paper);
#endif
            return;
        }
        if (pattern_ == Pattern::Glass) {
            using namespace detail::gpu;
            const auto panel = glassPanel(size(), theme, glass_);
            const auto area = box(QRectF(rect()).adjusted(.5, .5, -.5, -.5));
            frame.setSeconds(float(cycle_.currentValue() * 9));
            frame.mask(area, float(theme.radius()));
            frame.shader({0,0,float(width()),float(height())}, 0, 0,
                         rgba(panel.from), rgba(panel.to), color(Role::Card));
            if (glass_.grid) frame.grid(24, 12, 12, false, rgba(panel.grid));
            frame.shadow(box(panel.lens.translated(0,4)), float(panel.radius), {0,0,0,float(panel.shadow)}, 14);
            frame.glass(box(panel.lens), float(panel.radius), rgba(panel.tint), rgba(panel.rim),
                        float(glass_.blur), float(glass_.refraction));
            frame.rectangle(area, float(theme.radius()), {}, color(Role::Border), 1);
            return;
        }
        frame.backdrop(pattern_ == Pattern::Beams, float(2 * std::numbers::pi * cycle_.currentValue()),
                       float(theme.radius()), color(Role::Card), color(Role::Border),
                       color(Role::Primary), color(Role::Chart1), color(Role::Chart2));
    });
#endif
}

QSize AnimatedBackdrop::sizeHint() const {
    return QWidget::sizeHint().expandedTo({480, 240});
}

void AnimatedBackdrop::setPattern(Pattern pattern) {
    if (pattern_ == pattern) return;
    pattern_ = pattern;
    syncMotion();
}

void AnimatedBackdrop::setProgress(double fraction) {
    if (!std::isfinite(fraction)) return;
    cycle_.setCurrentTime(qRound(std::clamp(fraction,0.,1.) * cycle_.duration()));
}

void AnimatedBackdrop::setWallpaperSettings(WallpaperSettings settings) {
    const auto limit = [&](double WallpaperSettings::*field, double low, double high) {
        auto& value = settings.*field;
        value = std::isfinite(value) ? std::clamp(value, low, high) : wallpaper_.*field;
    };
    limit(&WallpaperSettings::intensity, 0, 1);
    limit(&WallpaperSettings::rate, 0, 3);
    limit(&WallpaperSettings::scale, .35, 2.5);
    limit(&WallpaperSettings::quietCenter, 0, 1);
    limit(&WallpaperSettings::grain, 0, 12);
    limit(&WallpaperSettings::radius, 0, 64);
    if (wallpaper_ == settings) return;
    wallpaper_ = settings;
    if (isWallpaper()) syncMotion();
}

void AnimatedBackdrop::setGlassSettings(GlassSettings settings) {
    const auto limit = [&](double GlassSettings::*field, double maximum) {
        auto& value = settings.*field;
        value = std::isfinite(value) ? std::clamp(value, 0., maximum) : glass_.*field;
    };
    limit(&GlassSettings::blur, 12);
    limit(&GlassSettings::refraction, 40);
    limit(&GlassSettings::tint, 1);
    limit(&GlassSettings::radius, 64);
    limit(&GlassSettings::rim, 1);
    limit(&GlassSettings::shadow, 1);
    if (glass_ == settings) return;
    glass_ = settings;
    if (pattern_ != Pattern::Glass) return;
#ifdef SHADCN_GPU_HOOKS
    if (detail::gpu::tick(*this)) return;
#endif
    update();
}

void AnimatedBackdrop::setPaused(bool paused) {
    paused_ = paused;
    syncMotion();
}

void AnimatedBackdrop::syncMotion() {
    bool run = !paused_ && motionAllowed(*this);
    int duration = 9000;
    if (isWallpaper()) {
        duration = qRound(36000 / std::max(.01,wallpaper_.rate));
#ifdef CPP3_UI_WALLPAPER
        run = run && wallpaper_.rate > 0 && wallpaper_.intensity > 0 &&
              detail::gpu::available(*this);
#else
        run = false;
#endif
    }
    if (cycle_.duration() != duration) {
        const auto phase = cycle_.currentValue();
        cycle_.setDuration(duration);
        cycle_.setCurrentTime(qRound(phase * duration));
    }
    if (run && cycle_.state() == QTimeLine::NotRunning) cycle_.start();
    else if (run != isAnimating()) cycle_.setPaused(!run);
    if (isWallpaper()) {
#ifdef SHADCN_GPU_HOOKS
        if (detail::gpu::tick(*this)) return;
#endif
    }
    update();
}

bool AnimatedBackdrop::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    if (motionEvent(event->type())) syncMotion();
    return handled;
}

void AnimatedBackdrop::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto& theme = themeFor(*this);
    if (isWallpaper()) {
        // Retain an intentional static palette if graphics acceleration is unavailable.
        const auto& s = wallpaper_;
        const auto paper = s.background.isValid() ? s.background : ink(theme,Role::Background);
        const auto tinted = [&](const QColor& tone, Role role) {
            const auto color = tone.isValid() ? tone : ink(theme,role);
            const float k = float(s.intensity * .24);
            return QColor::fromRgbF(std::lerp(paper.redF(),color.redF(),k),
                                    std::lerp(paper.greenF(),color.greenF(),k),
                                    std::lerp(paper.blueF(),color.blueF(),k),paper.alphaF());
        };
        QLinearGradient wash(0,0,width(),height());
        wash.setColorAt(0,tinted(s.first,Role::Chart1));
        wash.setColorAt(.46,paper);
        wash.setColorAt(.64,paper);
        wash.setColorAt(1,tinted(s.second,Role::Chart2));
        p.setPen(Qt::NoPen);
        p.setBrush(wash);
        p.drawRoundedRect(QRectF(rect()),s.radius,s.radius);
        return;
    }
    const auto box = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
    QPainterPath frame;
    frame.addRoundedRect(box, theme.radius(), theme.radius());
    p.fillPath(frame, ink(theme, Role::Card));
    p.save();
    p.setClipPath(frame);
    const auto phase = 2 * std::numbers::pi * cycle_.currentValue();
    if (pattern_ == Pattern::Glass) {
        paintGlass(p, glassPanel(size(), theme, glass_), size(), phase);
        p.restore();
        p.strokePath(frame, QPen(ink(theme, Role::Border), 1));
        return;
    }
    p.translate(box.center());
    const auto span = std::hypot(width(), height());
    if (pattern_ == Pattern::Ripple) ripple(p, theme, width(), height(), phase);
    else beams(p, theme, span, phase);
    // Keep a quiet patch for foreground content without needing an opaque label.
    QRadialGradient veil(0, 0, span * .43);
    veil.setColorAt(0, ink(theme, Role::Card));
    veil.setColorAt(.45, ink(theme, Role::Card, .72));
    veil.setColorAt(1, ink(theme, Role::Card, 0));
    p.fillRect(box.translated(-box.center()), veil);
    p.restore();
    p.strokePath(frame, QPen(ink(theme, Role::Border), 1));
}

MorphingText::MorphingText(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    hold_.setSingleShot(true);
    hold_.setInterval(2000);
    connect(&hold_, &QTimer::timeout, this, &MorphingText::next);
    fade_.setDuration(420);
    fade_.setStartValue(0.0);
    fade_.setEndValue(1.0);
    connect(&fade_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&fade_, &QVariantAnimation::finished, this, &MorphingText::syncMotion);
}

void MorphingText::setWords(const QStringList& words) {
    if (words_ == words) return;
    const auto before = text();
    fade_.stop();
    hold_.stop();
    words_ = words;
    index_ = words.isEmpty() ? -1 : 0;
    setAccessibleName(text());
    updateGeometry();
    syncMotion();
    if (before != text()) emit textChanged(text());
}

void MorphingText::setCurrentIndex(int index) {
    if (index < 0 || index >= words_.size() || index == index_) return;
    hold_.stop();
    fade_.stop();
    previous_ = index_;
    index_ = index;
    const bool changed = words_.at(previous_) != text();
    setAccessibleName(text());
    if (changed && !paused_ && motionAllowed(*this)) fade_.start();
    syncMotion();
    if (changed) emit textChanged(text());
}

void MorphingText::next() {
    if (!words_.isEmpty()) setCurrentIndex(index_ + 1 < words_.size() ? index_ + 1 : 0);
}

void MorphingText::setInterval(int milliseconds) {
    hold_.setInterval(std::max(0, milliseconds));
    syncMotion();
}

void MorphingText::setPaused(bool paused) {
    paused_ = paused;
    syncMotion();
}

void MorphingText::syncMotion() {
    if (paused_ || !motionAllowed(*this) || words_.size() < 2) {
        fade_.stop();
        hold_.stop();
    } else if (interval() == 0) {
        hold_.stop();
    } else if (!isAnimating()) {
        hold_.start();
    }
    update();
}

bool MorphingText::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    if (motionEvent(event->type())) syncMotion();
    if (event->type() == QEvent::FontChange) updateGeometry();
    return handled;
}

QSize MorphingText::minimumSizeHint() const {
    return {1, qRound(fontMetrics().height() * 1.5)};
}

QSize MorphingText::sizeHint() const {
    auto size = minimumSizeHint();
    const auto fm = fontMetrics();
    for (const auto& word : words_) size.setWidth(std::max(size.width(), fm.horizontalAdvance(word) + 4));
    return size;
}

void MorphingText::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setPen(ink(themeFor(*this), Role::Foreground));
    const auto draw = [&](const QString& word, double opacity, double offset) {
        p.setOpacity(opacity);
        p.drawText(QRectF(rect()).translated(0, offset), Qt::AlignCenter | Qt::TextSingleLine,
                   fontMetrics().elidedText(word, Qt::ElideRight, std::max(0, width() - 4)));
    };
    if (fade_.state() != QAbstractAnimation::Running) return draw(text(), 1, 0);
    const double t = fade_.currentValue().toDouble();
    const double mix = t * t * (3 - 2 * t);
    const double spring = QEasingCurve(QEasingCurve::OutBack).valueForProgress(t);
    draw(words_.at(previous_), 1 - mix, -height() * .22 * t);
    draw(text(), mix, height() * .32 * (1 - spring));
}

namespace {
constexpr int branchRole = Qt::UserRole + 4;
}

CommandMenu::CommandMenu(QWidget* parent) : Command(parent), back_(new Button(tr("Back"), this)) {
    back_->setVariant(Variant::Ghost);
    back_->setButtonSize(ButtonSize::Sm);
    back_->installEventFilter(this);
    auto* stack = static_cast<QVBoxLayout*>(layout());
    stack->removeWidget(&search());
    auto* bar = new QHBoxLayout;
    bar->addWidget(back_);
    bar->addWidget(&search(), 1);
    stack->insertLayout(0, bar);
    connect(back_, &Button::clicked, this, &CommandMenu::goBack);
    connect(this, &Command::triggered, this, [this](const QVariant& value) {
        const auto* current = list().currentItem();
        if (!current) return;
        const auto branch = current->data(branchRole);
        if (branch.isValid()) openPage(branch.toInt());
        else emit actionTriggered(value);
    });
    setActions({});
}

void CommandMenu::setActions(const QList<Action>& actions) {
    pages_ = {{actions, {}}};
    showPage();
}

void CommandMenu::openPage(int index) {
    auto& page = pages_.last();
    page.query = search().text();
    page.row = list().currentRow();
    const auto& action = page.actions.at(index);
    pages_.append(Page{action.children, action.entry.label});
    showPage();
    search().setFocus();
}

void CommandMenu::goBack() {
    if (!canGoBack()) return;
    pages_.removeLast();
    showPage();
    search().setFocus();
}

void CommandMenu::showPage() {
    // A shortcut may be the sender that opened this page.
    for (auto* shortcut : shortcuts_) {
        shortcut->setEnabled(false);
        shortcut->deleteLater();
    }
    shortcuts_.clear();
    const auto& page = pages_.constLast();
    back_->setVisible(canGoBack());
    const auto prompt = canGoBack() ? tr("Search %1…").arg(page.title) : tr("Search commands…");
    search().setPlaceholderText(prompt);
    search().setAccessibleName(prompt);
    search().setText(page.query);
    QList<CommandEntry> entries;
    for (const auto& action : page.actions) {
        auto entry = action.entry;
        entry.keywords << entry.group << entry.metadata << entry.shortcut;
        if (!entry.shortcut.isEmpty()) entry.shortcut = QKeySequence(entry.shortcut).toString(QKeySequence::NativeText);
        if (!action.children.isEmpty()) entry.metadata += isRightToLeft() ? tr(" ‹") : tr(" ›");
        entries.append(entry);
    }
    setItems(entries);
    int index = 0;
    for (int row = 0; row < list().count(); ++row) {
        auto* item = list().item(row);
        if (!item->flags().testFlag(Qt::ItemIsEnabled)) continue; // group heading
        const auto& action = page.actions.at(index);
        if (!action.children.isEmpty()) item->setData(branchRole, index);
        ++index;
        if (action.entry.shortcut.isEmpty()) continue;
        auto* shortcut = new QShortcut(QKeySequence(action.entry.shortcut), this);
        shortcuts_.append(shortcut);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        shortcut->setAutoRepeat(false);
        const QPersistentModelIndex target(list().indexFromItem(item));
        connect(shortcut, &QShortcut::activated, this, [this, target] {
            if (!target.isValid() || list().isRowHidden(target.row())) return;
            list().setCurrentIndex(target);
            emit triggered(target.data(Qt::UserRole));
        });
    }
    if (page.row >= 0) list().setCurrentRow(page.row);
}

bool CommandMenu::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::KeyPress && (object == &search() || object == &list() || object == back_)) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->modifiers() == Qt::NoModifier) {
            const bool escape = key->key() == Qt::Key_Escape;
            if (escape && !search().text().isEmpty()) {
                search().clear();
                search().setFocus();
                return true;
            }
            if (canGoBack() && (escape || (key->key() == Qt::Key_Backspace && search().text().isEmpty()))) {
                goBack();
                return true;
            }
        }
    }
    return Command::eventFilter(object, event);
}

} // namespace shadcn
