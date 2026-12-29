// SPDX-License-Identifier: MIT
// Adapted from n8n Werk bot-palette.ts and bot-face.tsx. See LICENSES/werk-notice.txt.
#include <shadcn/werk_icons.hpp>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace shadcn {
namespace {
struct Palette { const char *id, *light, *mid, *deep, *eyes; };
constexpr std::array<Palette, 16> palettes{{
    {"iris", "#c2b8ff", "#8f7dff", "#5b4bea", nullptr},
    {"lagoon", "#9af0e2", "#45c3d0", "#2a7fd0", nullptr},
    {"citrus", "#ffe79c", "#ffc04f", "#f5862f", nullptr},
    {"dusk", "#ffc1a1", "#ff8a7a", "#e0507f", nullptr},
    {"moss", "#d3f29d", "#8fd66a", "#2f9b6b", nullptr},
    {"glacier", "#dcf0ff", "#9fc4ff", "#6a83f0", nullptr},
    {"rose", "#ffd3de", "#ff9ab5", "#d4487c", nullptr},
    {"graphite", "#e4e7eb", "#a9b0b9", "#5c636d", nullptr},
    {"ember", "#ffb8a3", "#ff6a55", "#c92f3e", nullptr},
    {"lemon", "#fff8c2", "#ffe25a", "#dba21c", nullptr},
    {"mint", "#cffbe8", "#74e2b8", "#1f9e86", nullptr},
    {"ocean", "#9ed2ff", "#3f8df0", "#1c48b0", nullptr},
    {"plum", "#f2bdf6", "#c362d6", "#77279b", nullptr},
    {"cocoa", "#ecd0b4", "#bb8a64", "#6b432d", nullptr},
    {"midnight", "#8c98c8", "#47538a", "#1f2548", "#eef0ff"},
    {"pearl", "#ffffff", "#f1ece6", "#bdb2a6", nullptr},
}};
struct Shape { const char* id; int eyeOffset, shineX, shineY; };
constexpr std::array<Shape, 6> shapes{{
    {"orb", 0, 36, 24}, {"cushion", 0, 32, 22}, {"drop", 9, 37, 46},
    {"puff", 1, 36, 27}, {"kitty", 8, 33, 41}, {"ghost", -2, 33, 22},
}};

QPainterPath outline(QLatin1StringView shape) {
    QPainterPath p;
    if (shape == "cushion") {
        p.moveTo(50, 6);
        p.cubicTo(82, 6, 94, 18, 94, 50); p.cubicTo(94, 82, 82, 94, 50, 94);
        p.cubicTo(18, 94, 6, 82, 6, 50); p.cubicTo(6, 18, 18, 6, 50, 6);
    } else if (shape == "drop") {
        p.moveTo(50, 6);
        p.cubicTo(56, 18, 88, 36, 88, 60); p.cubicTo(88, 80, 71, 94, 50, 94);
        p.cubicTo(29, 94, 12, 80, 12, 60); p.cubicTo(12, 36, 44, 18, 50, 6);
    } else if (shape == "puff") {
        constexpr double half = std::numbers::pi / 8;
        const double r = 34.5 * std::sin(half);
        p.setFillRule(Qt::WindingFill);
        p.addEllipse(QPointF(50, 50), 34.5, 34.5);
        for (int i = 0; i < 8; ++i) {
            const double a = 2 * half * i;
            const auto center = QPointF(50, 50) + QPointF(std::sin(a), -std::cos(a)) * (34.5 * std::cos(half));
            p.addEllipse(center, r, r);
        }
        p = p.simplified();
    } else if (shape == "kitty") {
        p.moveTo(10, 58); p.cubicTo(10, 45, 14, 36, 19, 30); p.lineTo(18, 15);
        p.cubicTo(18, 10.5, 21.5, 9, 25, 11.5); p.lineTo(39, 21);
        p.cubicTo(46, 19.5, 54, 19.5, 61, 21); p.lineTo(75, 11.5);
        p.cubicTo(78.5, 9, 82, 10.5, 82, 15); p.lineTo(81, 30);
        p.cubicTo(86, 36, 90, 45, 90, 58); p.cubicTo(90, 80, 73, 94, 50, 94);
        p.cubicTo(27, 94, 10, 80, 10, 58);
    } else if (shape == "ghost") {
        p.moveTo(50, 6); p.cubicTo(74, 6, 89, 23, 89, 47); p.lineTo(89, 83);
        p.cubicTo(89, 92, 81, 95, 75, 90.5); p.cubicTo(70, 86.5, 66, 86.5, 62, 90.5);
        p.cubicTo(56, 96, 44, 96, 38, 90.5); p.cubicTo(34, 86.5, 30, 86.5, 25, 90.5);
        p.cubicTo(19, 95, 11, 92, 11, 83); p.lineTo(11, 47); p.cubicTo(11, 23, 26, 6, 50, 6);
    } else {
        p.addEllipse(QRectF(6, 6, 88, 88));
    }
    p.closeSubpath();
    return p;
}

class BotIcon final : public QIconEngine {
public:
    BotIcon(Palette palette, Shape shape)
        : palette_(palette), shape_(shape), path_(outline(QLatin1StringView(shape.id))) {}
    QIconEngine* clone() const override { return new BotIcon(palette_, shape_); }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, result.rect(), mode, state);
        return result;
    }
    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State) override {
        const int side = std::min(rect.width(), rect.height());
        const bool small = side < 28, tiny = side < 20;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (mode == QIcon::Disabled) p->setOpacity(p->opacity() * .45);
        p->translate(rect.x() + (rect.width() - side) * .5, rect.y() + (rect.height() - side) * .5);
        p->scale(side / 100., side / 100.);
        p->setPen(Qt::NoPen);
        if (!tiny) {
            p->setBrush(QColor(0, 0, 0, 30));
            p->drawEllipse(QRectF(22, 94, 56, 6));
        }
        const QColor mid(palette_.mid), deep(palette_.deep);
        const QColor shade((2 * mid.red() + 3 * deep.red()) / 5, (2 * mid.green() + 3 * deep.green()) / 5,
                           (2 * mid.blue() + 3 * deep.blue()) / 5);
        QRadialGradient body(.38, .28, .78);
        body.setCoordinateMode(QGradient::ObjectBoundingMode);
        body.setColorAt(0, QColor(palette_.light)); body.setColorAt(.55, mid); body.setColorAt(1, shade);
        p->fillPath(path_, body);
        p->setClipPath(path_, Qt::IntersectClip);
        if (!tiny) {
            p->save();
            p->translate(shape_.shineX, shape_.shineY);
            p->rotate(-28); p->scale(1, .5);
            QRadialGradient shine(0, 0, 15);
            shine.setColorAt(0, QColor(255, 255, 255, 204));
            shine.setColorAt(.6, QColor(255, 255, 255, 64));
            shine.setColorAt(1, QColor(255, 255, 255, 0));
            p->setBrush(shine); p->drawEllipse(QRectF(-15, -15, 30, 30));
            p->restore();
        }
        QLinearGradient rim(0, 6, 0, 94);
        rim.setColorAt(0, QColor(255, 255, 255, 128)); rim.setColorAt(.45, Qt::transparent);
        auto bottom = deep; bottom.setAlpha(89); rim.setColorAt(1, bottom);
        p->strokePath(path_, QPen(rim, small ? 5. : 3.5));
        // Werk's idle eyes mix 80% of #0c0b1d into the shaded body colour.
        const auto eyes = palette_.eyes ? QColor(palette_.eyes) :
            QColor((deep.red() + 48) / 5, (deep.green() + 44) / 5, (deep.blue() + 116) / 5);
        const double w = small ? 11 : 9.5, h = small ? 17 : 15;
        for (double x : {37., 63.}) {
            const auto top = 52 + shape_.eyeOffset - h / 2;
            p->setBrush(eyes);
            p->drawRoundedRect(QRectF(x - w / 2, top, w, h), w / 2, w / 2);
            if (!small) { p->setBrush(Qt::white); p->drawEllipse(QPointF(x + 1.7, top + 4), 1.65, 1.65); }
        }
        p->restore();
    }
private:
    Palette palette_;
    Shape shape_;
    QPainterPath path_;
};
} // namespace

QStringList werkBotFaces() {
    QStringList result;
    for (const auto& palette : palettes) result.append(QLatin1StringView(palette.id));
    return result;
}
QStringList werkBotShapes() {
    QStringList result;
    for (const auto& shape : shapes) result.append(QLatin1StringView(shape.id));
    return result;
}
QIcon werkBotIcon(const QString& face, const QString& shape) {
    const auto palette = std::find_if(palettes.begin(), palettes.end(), [&](const auto& p) { return face == QLatin1StringView(p.id); });
    const auto body = std::find_if(shapes.begin(), shapes.end(), [&](const auto& s) { return shape == QLatin1StringView(s.id); });
    static const auto fallback = std::find_if(palettes.begin(), palettes.end(), [](const auto& p) {
        return QLatin1StringView(p.id) == "graphite";
    });
    return QIcon(new BotIcon(palette == palettes.end() ? *fallback : *palette, body == shapes.end() ? shapes.front() : *body));
}
} // namespace shadcn
