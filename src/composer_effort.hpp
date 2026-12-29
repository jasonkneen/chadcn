// SPDX-License-Identifier: MIT
#pragma once

#include <QEasingCurve>
#include <QImage>
#include <QPainter>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace shadcn::detail {

class ComposerEffort {
public:
    QString value() const { return label().toLower(); }
    QString label() const { return QString::fromLatin1(levels[level_].name); }

    void setValue(const QString& id) {
        for (int i = 0; i <= ultra; ++i) {
            if (id.compare(QLatin1String(levels[i].name), Qt::CaseInsensitive) == 0) {
                select(i);
                return;
            }
        }
    }

    // Pointer fraction across the inner track: (x - left - 6) / (98 - 12).
    void setPosition(double fraction) {
        if (!std::isfinite(fraction)) return;
        fraction = unit(fraction);
        if (fraction == fraction_) return;
        fraction_ = fraction;
        dirty_ = true;
        int next = 0;
        while (next < ultra && fraction >= levels[next + 1].at) ++next;
        if (level_ == ultra && fraction >= .92) next = ultra;
        if (next == level_) return;
        outgoing_ = level_;
        level_ = next;
        swap_ = reduced_ ? 1. : 0.;
    }

    // A label click cycles one level. Arrow keys pass signed percentage points (5 or 10).
    void step(int delta) {
        if (delta == 1 || delta == -1) select((level_ + delta + count) % count);
        else if (delta != 0) setPosition(level_ == ultra && delta < 0 ? .9 : fraction_ + delta / 100.);
    }

    // hovered is the label's :hover; pressed is a captured track drag.
    bool tick(double nowMs, bool hovered, bool pressed, bool busy, bool reduced) {
        const double elapsed = std::max(0., nowMs - lastMs_);
        lastMs_ = nowMs;
        const bool moving = !reduced && (busy || pressed || level_ == ultra || u_ > 0 || spread_ >= .01);
        if (!dirty_ && !moving && swap_ == 1 && colorTime_ == 1 && hovered == hovered_ &&
            pressed == pressed_ && busy == busy_ && reduced == reduced_) return false;

        const double dt = std::min(.05, elapsed / 1000.);
        if (!reduced && (moving || dirty_ || pressed_ || busy_)) time_ = nowMs / 1000.;
        dirty_ = false;
        busy_ = busy;
        pressed_ = pressed;
        reduced_ = reduced;
        if (reduced) {
            u_ = level_ == ultra ? 1. : 0.;
            spread_ = busy ? 1. : 0.;
        } else {
            u_ = unit(u_ + (level_ == ultra ? dt / 1.8 : -dt / .6));
            const double want = busy ? .5 - .5 * std::cos(time_ * 2 * std::numbers::pi / 3.6) : 0.;
            spread_ += (want - spread_) * (1 - std::exp(-dt / (busy ? .05 : .25)));
            if (!busy && spread_ < .01) spread_ = 0;
        }
        swap_ = reduced ? 1. : unit(swap_ + elapsed / 240.);
        const bool tint = level_ == ultra || u_ > 0;
        if (tint != tinted_ || (!tint && hovered != hovered_)) {
            colorFrom_ = ink_;
            colorTime_ = 0;
        }
        tinted_ = tint;
        hovered_ = hovered;
        colorTime_ = reduced ? 1. : unit(colorTime_ + elapsed / 200.);
        const QColor target = tint ? hsl(hue() + 250, .70, .78).toRgb()
                                   : (hovered ? QColor(224, 224, 224) : QColor(178, 178, 178));
        const double t = cssEase(colorTime_);
        ink_.setRgb(qRound(std::lerp(colorFrom_.red(), target.red(), t)),
                    qRound(std::lerp(colorFrom_.green(), target.green(), t)),
                    qRound(std::lerp(colorFrom_.blue(), target.blue(), t)));
        return true;
    }

    // sparkBox is the 46 x 26 canvas, offset (-12, -1) from the 22 x 26 host.
    void paint(QPainter& p, const QRectF& sparkBox, const QRectF& labelBox, const QRectF& trackBox) const {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(46, 46, 46));
        p.drawRoundedRect(trackBox, 6, 6);

        // Isolate additive spark blending from the card and keep the dither pixelated under zoom.
        const double d = std::min(2., p.device()->devicePixelRatioF());
        const auto canvas = [&](const QRectF& box, int w, int h, bool smooth, auto draw) {
            QImage image(qRound(w * d), qRound(h * d), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter g(&image);
            g.scale(d, d);
            g.setRenderHint(QPainter::Antialiasing);
            (this->*draw)(g);
            g.end();
            p.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
            p.drawImage(box, image);
        };
        canvas(trackBox, 98, 24, false, &ComposerEffort::drawBar);
        canvas(sparkBox, 46, 26, true, &ComposerEffort::drawSpark);
        drawLabel(p, labelBox);
        p.restore();
    }

private:
    struct Level { const char* name; double at; };
    static constexpr int count = 6, ultra = count - 1;
    static constexpr Level levels[count] = {
        {"Low", 0}, {"Medium", .2}, {"High", .5}, {"Extra", .64}, {"Max", .8}, {"Ultracode", .97}
    };
    int level_ = 1, outgoing_ = 1;
    double fraction_ = .4, u_ = 0, spread_ = 0, lastMs_ = 0, time_ = 0;
    double swap_ = 1, colorTime_ = 1;
    QColor ink_{178, 178, 178}, colorFrom_ = ink_;
    bool dirty_ = true, hovered_ = false, pressed_ = false, busy_ = false, reduced_ = false, tinted_ = false;

    void select(int i) { setPosition(i == ultra ? 1. : levels[i].at + .03); }
    static double unit(double x) { return std::clamp(x, 0., 1.); }
    static double ease(double t) { return t < .5 ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t); }
    static double cssEase(double t) {
        static const auto curve = [] {
            QEasingCurve c(QEasingCurve::BezierSpline);
            c.addCubicBezierSegment({.25, .1}, {.25, 1}, {1, 1});
            return c;
        }();
        return curve.valueForProgress(t);
    }
    double hue() const { return std::fmod(time_ * 38, 360.); }
    static QColor hsl(double h, double s, double l, double a = 1) {
        return QColor::fromHslF(float(std::fmod(h + 360., 360.) / 360.), float(s), float(l), float(a));
    }

    void drawLabel(QPainter& p, const QRectF& box) const {
        auto font = p.font();
        font.setPixelSize(11);
        font.setWeight(QFont::Normal);
        p.setFont(font);
        p.setPen(ink_);
        const double opacity = p.opacity();
        const auto text = [&](int index, double offset) {
            const double blur = 3 * std::abs(offset), alpha = opacity * (1 - std::abs(offset));
            if (alpha <= 0) return;
            const auto r = box.translated(3 * offset, 2 * offset);
            const auto name = QString::fromLatin1(levels[index].name);
            constexpr int align = Qt::AlignRight | Qt::AlignVCenter;
            if (blur < .35) {
                p.setOpacity(alpha);
                p.drawText(r, align, name);
                return;
            }
            // Small binomial blur for the two moving text layers, without a widget effect.
            constexpr int weights[] = {1, 4, 6, 4, 1};
            for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
                p.setOpacity(alpha * weights[x + 2] * weights[y + 2] / 256.);
                p.drawText(r.translated(x * blur, y * blur), align, name);
            }
        };
        const double t = cssEase(swap_);
        if (swap_ < 1) text(outgoing_, -t);
        text(level_, 1 - t);
    }

    void drawBar(QPainter& g) const {
        static constexpr int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        const double desat = unit(u_ / .2), left = 6 + 78 * ease(unit((u_ - .15) / .35));
        const double fade = 1 - unit((u_ - .4) / .2), edge = 6 + 86 * fraction_;
        const int m = qRound(210 - 98 * desat);
        const int shift = busy_ ? int(std::fmod(time_ * 7, 4.)) : 0;
        for (int col = 0; col < 43; ++col) {
            const int x = 6 + 2 * col;
            const double coverage = unit((edge - x) / 14.);
            const double alpha = unit((x - left) / std::max(8., 92 - left)) * .85 * fade;
            for (int row = 0; row < 6; ++row) {
                const int y = 6 + 2 * row;
                bool drawn = false;
                if (u_ == 0 && coverage > (bayer[row % 4][(col + shift) % 4] + .5) / 16.) {
                    g.fillRect(x, y, 2, 2, QColor(210, 210, 210));
                    drawn = true;
                } else if (u_ > 0 && alpha > 0) {
                    g.fillRect(x, y, 2, 2, QColor(m, m + qRound(5 * desat), m + qRound(9 * desat), qRound(255 * alpha)));
                    drawn = alpha > .3;
                }
                if (!drawn && (col + row) % 2 == 0 && u_ < .9)
                    g.fillRect(QRectF(x + .5, y + .5, 1, 1), QColor(180, 180, 180, 41));
            }
        }
        if (u_ > .25) drawBand(g);
    }

    void drawBand(QPainter& g) const {
        const double grow = 1 - std::pow(1 - unit((u_ - .3) / .7), 3);
        const double width = 8 + 78 * grow, t = time_ * .9;
        const auto frame = static_cast<std::uint32_t>(time_ * 12);
        for (int y = 0; y < 12; ++y) {
            const int row = y / 2, run = 1 + 2 * (row % 3);
            const double wave = std::sin(t * 1.7 + row * 2.3) * std::sin(t * .8 + row * .9);
            const double rowFactor = .45 + .55 * (.5 + .5 * wave);
            for (int x = 91; x >= 6; --x) {
                const double xr = (92 - x) / width;
                if (xr > 1) break;
                const double density = (.2 + .5 * (1 - xr)) * (.55 + .45 * rowFactor) * (.4 + .6 * grow)
                                     * (xr < .5 ? 1 : 1 - (xr - .5) * .8);
                // The canvas hash uses wrapping 32-bit products and an unsigned XOR result.
                const auto hash = (std::uint32_t(x / run) * 73856093u) ^ (std::uint32_t(y) * 19349663u)
                                ^ (frame * 83492791u);
                if (hash / 4294967296. > density) continue;
                g.fillRect(x, 6 + y, 1, 1, hsl(hue() - 75 * xr + 6 * y + (1 - xr) * 35,
                                                .72 + .18 * (1 - xr), xr < .1 ? .66 : .72));
            }
        }
    }

    void drawSpark(QPainter& g) const {
        for (int y = 2; y < 24; y += 3) {
            for (double x = 4 + (y / 3 % 2) * 1.5; x < 43; x += 3) {
                const double dx = (x - 26) / 20, dy = (y - 13) / 11., d = dx * dx + dy * dy;
                if (d < 1) g.fillRect(QRectF(x, y, 1.3, 1.3), QColor(190, 190, 190, qRound(51 * (1 - d))));
            }
        }
        const double s = ease(spread_), size = 5.2 + 1.3 * s;
        const double base = time_ * (busy_ ? .9 : .25);
        g.setCompositionMode(QPainter::CompositionMode_Plus);
        for (int i = 0; i < (busy_ || level_ == ultra ? 5 : 3); ++i) {
            const double a = base + i * 2 * std::numbers::pi / 5;
            const QColor color = level_ == ultra ? hsl(hue() + i * 58, .78, .70, .8) : QColor(214, 214, 214, 184);
            g.save();
            g.translate(26 + std::cos(a) * (2 + 13 * s), 13 + std::sin(a) * (1.5 + 7 * s));
            g.rotate(45);
            const double radius = size * .7 + 3;
            QRadialGradient glow(0, 0, radius);
            auto shadow = color;
            shadow.setAlphaF(color.alphaF() * color.alphaF() * .85f);
            glow.setColorAt(0, shadow);
            shadow.setAlpha(0);
            glow.setColorAt(1, shadow);
            g.fillRect(QRectF(-radius, -radius, 2 * radius, 2 * radius), glow);
            g.fillRect(QRectF(-size / 2, -size / 2, size, size), color);
            g.restore();
        }
    }
};

} // namespace shadcn::detail
