// SPDX-License-Identifier: MIT
#include "host.hpp"
#include <shadcn/widgets.hpp>

#include <QApplication>
#include <QButtonGroup>
#include <QElapsedTimer>
#include <QEvent>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>

namespace gallery {
namespace {
using namespace shadcn;

const Theme& activeTheme() {
    if (const auto* style = qobject_cast<const shadcn::Style*>(qApp->style())) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

QColor color(Role role, const Theme& theme = activeTheme()) {
    const auto c = theme.color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

QString presetName(ThemePreset preset) {
    const auto name = Theme::presetName(preset);
    return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
}

void fontSize(QWidget* widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget->font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    widget->setFont(font);
}

// A nonzero minimum column width gives an auto-fit grid. Otherwise keep each
// control at its natural width. Measure and place with exactly the same breaks.
class Rows final : public QHBoxLayout {
public:
    explicit Rows(int gap = 8, int minColumn = 0, bool separateLast = false)
        : minColumn_(minColumn), separateLast_(separateLast) {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(gap);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return arrange({0, 0, w, 0}, false); }
    int minimumHeightForWidth(int w) const override { return heightForWidth(w); }
    QSize minimumSize() const override { return {0, 0}; }
    QSize maximumSize() const override { return {QWIDGETSIZE_MAX, QWIDGETSIZE_MAX}; }
    Qt::Orientations expandingDirections() const override { return Qt::Horizontal; }
    void setGeometry(const QRect& bounds) override {
        QLayout::setGeometry(bounds);
        arrange(bounds, true);
    }

private:
    int arrange(const QRect& bounds, bool place) const {
        const int width = std::max(1, bounds.width());
        const int gap = spacing();
        const int columns = minColumn_ ? std::max(1, std::min(count(), (width + gap) / (minColumn_ + gap))) : 0;
        int y = 0;
        QList<QRect> row;
        for (int first = 0; first < count();) {
            row.clear();
            int x = 0, height = 0;
            for (int i = first; i < count(); ++i) {
                const auto* item = itemAt(i);
                const int col = i - first;
                if (columns && col == columns) break;
                const int w = columns ? (col + 1) * (width + gap) / columns - x - gap
                                      : std::min(width, item->sizeHint().width());
                if (x && x + w > width) break;
                if (separateLast_ && x && i == count() - 1) x = width - w;
                const int h = item->hasHeightForWidth() ? item->heightForWidth(w) : item->sizeHint().height();
                row.append({x, y, w, h});
                height = std::max(height, h);
                x += w + gap;
            }
            for (auto cell : row) {
                auto* item = itemAt(first++);
                if (!place) continue;
                if (columns) cell.setHeight(height);
                else cell.translate(0, (height - cell.height()) / 2);
                cell.translate(bounds.topLeft());
                item->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), bounds, cell));
            }
            y += height + gap;
        }
        return std::max(0, y - gap);
    }
    int minColumn_;
    bool separateLast_;
};

class ThemePill final : public Button {
public:
    ThemePill(ThemePreset preset, QWidget* parent)
        : Button(presetName(preset), parent), dot_(color(Role::Primary, Theme::preset(preset, ColorMode::Light))) {
        auto name = text();
        name[0] = name.at(0).toUpper();
        setText(name);
        setCheckable(true);
        setProperty("shadcnRadius", 14.0);
        fontSize(this, 12, QFont::Medium);
        connect(this, &Button::clicked, this, [preset] { gallery::chooseTheme(preset); });
    }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text()) + 38, 28}; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse()) p.setOpacity(.9);
        const double inset = isChecked() ? 1 : .5;
        p.setPen(QPen(color(isChecked() ? Role::Primary : Role::Border), 2 * inset));
        p.setBrush(color(Role::Card));
        p.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 14, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(dot_);
        p.drawEllipse(QStyle::visualRect(layoutDirection(), rect(), {11, 9, 10, 10}));
        p.setPen(color(Role::Foreground));
        p.drawText(QStyle::visualRect(layoutDirection(), rect(), rect().adjusted(27, 0, -11, 0)),
                   Qt::AlignCenter, text());
    }
private:
    QColor dot_;
};

class Swatch final : public QWidget {
public:
    Swatch(Role role, const QString& name, QWidget* parent) : QWidget(parent), role_(role) {
        setAccessibleName(name);
        fontSize(this, 11);
    }
    QSize sizeHint() const override { return {84, 58}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(color(Role::Border));
        p.setBrush(color(role_));
        p.drawRoundedRect(QRectF(.5, .5, width() - 1, 37), 6, 6);
        p.setPen(color(Role::MutedForeground));
        p.drawText(rect().adjusted(0, 42, 0, 0), Qt::AlignLeading | Qt::AlignVCenter, accessibleName());
    }
private:
    Role role_;
};

class SeriesBars final : public QWidget {
public:
    using QWidget::QWidget;
    QSize sizeHint() const override { return {286, 140}; }
protected:
    void paintEvent(QPaintEvent*) override {
        static constexpr int series[][3] = {{60, 42, 30}, {88, 62, 46}, {70, 76, 52}, {95, 68, 60}, {82, 84, 72}};
        constexpr Role roles[] = {Role::Chart1, Role::Chart2, Role::Chart3};
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const double group = (width() - 40) / 5.0;
        const double bar = (group - 6) / 3;
        for (int i = 0; i < 5; ++i) {
            for (int j = 0; j < 3; ++j) {
                const double x = i * (group + 10) + j * (bar + 3);
                const double h = (height() - 8) * series[i][j] / 100.0;
                p.setBrush(color(roles[j]));
                // Extend the bottom corners past the clip, leaving a flat baseline.
                p.drawRoundedRect(QRectF(x, height() - h, bar, h + 4), 4, 4);
            }
        }
    }
};

struct Curve { const char* name; double x1, y1, x2, y2; };
constexpr Curve curves[] = {{"Tailwind", .4, 0, .2, 1}, {"EaseOut", .22, 1, .36, 1}, {"Back", .68, -.55, .27, 1.55}};

class EasingPlot final : public QWidget {
public:
    using QWidget::QWidget;
    QSize sizeHint() const override { return {260, 120}; }
    double sample(const Curve& spec) {
        QElapsedTimer timer;
        timer.start();
        const auto curve = CubicBezier::make(spec.x1, spec.y1, spec.x2, spec.y2);
        points_.clear();
        for (int i = 0; i <= 40; ++i) {
            const double t = i / 40.0;
            points_.append(QPointF(16 + 228 * t, 104 - 84 * curve->sample(t)));
        }
        const double ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        setAccessibleName(QString("%1 easing curve").arg(spec.name));
        update();
        return ms;
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(color(Role::Background));
        p.setPen(color(Role::Border));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 8, 8);
        const auto scale = std::min((width() - 2) / 260.0, (height() - 2) / 120.0);
        p.translate((width() - scale * 260) / 2, (height() - scale * 120) / 2);
        p.scale(scale, scale);
        p.drawLine(16, 104, 244, 104);
        p.drawLine(16, 20, 16, 104);
        p.setPen(QPen(color(Role::Primary), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(points_);
    }
private:
    QPolygonF points_;
};

QLabel* label(QWidget* parent, const QString& text, int pixels = 13) {
    auto* result = new QLabel(text, parent);
    const bool title = pixels == 15;
    fontSize(result, pixels, title ? QFont::DemiBold : QFont::Normal);
    if (!title) result->setForegroundRole(QPalette::PlaceholderText);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(pixels >= 13);
    result->setMinimumHeight(qRound(pixels * 1.45));
    return result;
}

Card* panel(QWidget* parent, const QString& title) {
    auto* card = new Card(parent);
    card->setAccessibleName(title);
    card->layout()->setContentsMargins(0, 17, 0, 17);
    card->content().setContentsMargins(17, 0, 17, 0);
    if (!title.isEmpty()) card->content().addWidget(label(card, title, 15));
    return card;
}

Card* controlsPanel(QWidget* parent) {
    auto* card = panel(parent, "Buttons & Badges");
    auto* buttons = new Rows;
    auto* badges = new Rows;
    card->content().addLayout(buttons);
    card->content().addLayout(badges);
    static constexpr struct { const char* name; Variant variant; } examples[] = {
        {"Primary", Variant::Default}, {"Secondary", Variant::Secondary}, {"Outline", Variant::Outline},
        {"Destructive", Variant::Destructive}, {"Ghost", Variant::Ghost}
    };
    for (const auto& [name, variant] : examples) {
        auto* button = new Button(name, card);
        fontSize(button, 13);
        button->setVariant(variant);
        button->setProperty("shadcnRadius", 8);
        button->setMinimumWidth(button->sizeHint().width() + 4);
        buttons->addWidget(button);
        if (variant == Variant::Ghost) continue;
        auto* badge = new Badge(variant == Variant::Default ? "Default" : name, card);
        badge->setVariant(variant);
        badges->addWidget(badge);
    }
    auto* input = new Input(card);
    fontSize(input, 13);
    input->setProperty("shadcnRadius", 8);
    input->setPlaceholderText("Search components…");
    input->setAccessibleName("Search components");
    card->content().addWidget(input);
    auto* status = new Rows(8, 0, true);
    auto* synced = new Checkbox("Tokens synced", card);
    fontSize(synced, 13);
    synced->setChecked(true);
    status->addWidget(synced);
    status->addWidget(label(card, "68%", 12));
    card->content().addLayout(status);
    auto* progress = new Progress(card);
    progress->setAccessibleName("Token sync progress");
    progress->setValue(68);
    card->content().addWidget(progress);
    card->content().addStretch();
    return card;
}

Card* chartPanel(QWidget* parent) {
    auto* card = panel(parent, "Chart Series Palette");
    card->content().addWidget(label(card, "Roles Chart1 through Chart5."));
    auto* chart = new SeriesBars(card);
    chart->setAccessibleName("Five groups of bars in Chart1, Chart2 and Chart3");
    card->content().addWidget(chart);
    card->content().addStretch();
    return card;
}

#ifdef Q_OS_WASM
const QString runtime = "WASM";
#else
const QString runtime = "native C++";
#endif

Card* easingPanel(QWidget* parent) {
    auto* card = panel(parent, QString("CubicBezier Easing (%1)").arg(runtime));
    auto* description = label(card, {});
    auto* plot = new EasingPlot(card);
    auto* timing = label(card, {}, 11);
    auto* row = new Rows(8, 0, true);
    card->content().addWidget(description);
    card->content().addWidget(plot);
    card->content().addLayout(row);
    card->content().addStretch();
    const auto run = [=](const Curve& curve) {
        const auto ms = plot->sample(curve);
        description->setText(QString("Sampled from shadcn::CubicBezier::make(%1, %2, %3, %4) in the gallery.")
                                 .arg(curve.x1).arg(curve.y1).arg(curve.x2).arg(curve.y2));
        timing->setText(QString("%1 ms in %2").arg(ms < .001 ? QString("<0.001") : QString::number(ms, 'f', 3), runtime));
    };
    for (const auto& curve : curves) {
        auto* button = new Button(curve.name, card);
        fontSize(button, 13);
        button->setVariant(Variant::Outline);
        button->setButtonSize(ButtonSize::Xs);
        row->addWidget(button);
        QObject::connect(button, &Button::clicked, card, [run, curve] { run(curve); });
    }
    row->addWidget(timing);
    run(curves[0]);
    return card;
}

class ThemesPage final : public QWidget {
public:
    explicit ThemesPage(QWidget* parent) : QWidget(parent), pills_(new QButtonGroup(this)) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* body = new QVBoxLayout(this);
        body->setContentsMargins(0, 0, 0, 0);
        body->setSpacing(14);
        auto* choices = new Rows(6);
        body->addLayout(choices);
        for (int i = 0; i < static_cast<int>(ThemePreset::Count); ++i) {
            auto* pill = new ThemePill(static_cast<ThemePreset>(i), this);
            pills_->addButton(pill, i);
            choices->addWidget(pill);
        }

        auto* paletteCard = panel(this, {});
        paletteCard->setAccessibleName("Live OKLCH → sRGB Palette");
        auto* header = new Rows(8, 0, true);
        auto* copy = new QVBoxLayout;
        copy->setSpacing(0);
        copy->addWidget(label(paletteCard, QString("Live OKLCH → sRGB Palette (Computed in C++23%1)")
                                              .arg(runtime == "WASM" ? " WASM" : ""), 15));
        copy->addWidget(label(paletteCard, "Every swatch below comes directly from shadcn::Theme::preset(...) compiled into the gallery."));
        header->addLayout(copy);
        active_ = new Badge({}, paletteCard);
        active_->setVariant(Variant::Secondary);
        active_->setFixedHeight(25);
        header->addWidget(active_);
        paletteCard->content().addLayout(header);
        auto* swatches = new Rows(8, 84);
        static constexpr struct { Role role; const char* name; } roles[] = {
            {Role::Primary, "primary"}, {Role::Secondary, "secondary"}, {Role::Muted, "muted"},
            {Role::Accent, "accent"}, {Role::Destructive, "destructive"}, {Role::Chart1, "chart-1"},
            {Role::Chart2, "chart-2"}, {Role::Chart3, "chart-3"}, {Role::Chart4, "chart-4"}, {Role::Chart5, "chart-5"}
        };
        for (const auto& [role, name] : roles) swatches->addWidget(new Swatch(role, name, paletteCard));
        paletteCard->content().addLayout(swatches);
        body->addWidget(paletteCard);

        auto* examples = new Rows(14, 320);
        examples->addWidget(controlsPanel(this));
        examples->addWidget(chartPanel(this));
        examples->addWidget(easingPanel(this));
        body->addLayout(examples);
        body->addStretch();
        syncTheme();
    }
    QSize sizeHint() const override { return {1120, heightForWidth(1120)}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return layout()->heightForWidth(w); }

protected:
    void changeEvent(QEvent* event) override {
        QWidget::changeEvent(event);
        if (active_ && (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)) syncTheme();
    }
private:
    void syncTheme() {
        const auto preset = gallery::currentTheme();
        if (auto* pill = pills_->button(static_cast<int>(preset))) pill->setChecked(true);
        active_->setText(presetName(preset) + (activeTheme().mode() == ColorMode::Dark ? " · dark" : " · light"));
    }
    QButtonGroup* pills_;
    Badge* active_ = nullptr;
};

} // namespace

QWidget* themesPage(QWidget* parent) {
    return new ThemesPage(parent);
}

} // namespace gallery
