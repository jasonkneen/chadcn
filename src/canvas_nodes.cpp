// SPDX-License-Identifier: MIT
#include "canvas_paint.hpp"
#include "focus_ring.hpp"

#include <shadcn/werk_icons.hpp>

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>

namespace shadcn {
namespace {

QColor tint(const QColor& surface, const QColor& ink, float amount) {
    const float t = amount * ink.alphaF();
    return QColor::fromRgbF(surface.redF() + (ink.redF() - surface.redF()) * t,
                            surface.greenF() + (ink.greenF() - surface.greenF()) * t,
                            surface.blueF() + (ink.blueF() - surface.blueF()) * t, surface.alphaF());
}

} // namespace

CanvasAppearance CanvasAppearance::forPreset(CanvasPreset preset, const QWidget& owner) {
    const auto& theme = detail::ringTheme(owner);
    const auto color = [&](Role role) { return detail::ringColor(theme, role); };
    const bool dark = theme.mode() == ColorMode::Dark;
    CanvasAppearance a;
    a.preset = preset;
    a.background = color(Role::Sidebar);
    a.card = color(Role::Card);
    a.header = color(Role::Secondary);
    a.border = color(Role::Border);
    a.foreground = color(Role::CardForeground);
    a.muted = color(Role::MutedForeground);
    a.selection = color(Role::Ring);
    a.edge = a.selection;
    a.gridColor = detail::ringAlpha(a.muted, .30);
    a.cornerRadius = theme.radius();

    switch (preset) {
    case CanvasPreset::Essential:
        break;
    case CanvasPreset::Iris:
        a.selection = tint(a.selection, dark ? QColor(178, 155, 255) : QColor(107, 72, 224), .88f);
        a.edge = tint(a.selection, a.muted, .24f);
        a.background = tint(color(Role::Background), a.selection, .045f);
        a.gridColor = detail::ringAlpha(a.edge, .24);
        a.gridSize = 24;
        a.header = a.card;
        a.cornerRadius = 15;
        a.headerHeight = 40;
        a.rowHeight = 24;
        a.padding = 14;
        a.portRadius = 5.5;
        a.edgeWidth = 1.8;
        a.titlePixels = 14;
        break;
    case CanvasPreset::Blueprint:
        a.selection = tint(a.selection, dark ? QColor(90, 185, 255) : QColor(11, 108, 211), .92f);
        a.edge = tint(a.selection, a.muted, .30f);
        a.background = tint(color(Role::Background), a.edge, .05f);
        a.gridColor = detail::ringAlpha(a.edge, .13);
        a.grid = CanvasGrid::Lines;
        a.gridSize = 22;
        a.header = tint(a.card, a.selection, dark ? .19f : .12f);
        a.border = tint(a.card, a.selection, .55f);
        a.cornerRadius = 9;
        a.headerHeight = 38;
        a.rowHeight = 24;
        a.portRadius = 5;
        a.edgeWidth = 1.6;
        a.route = CanvasEdgeRoute::SmoothStep;
        a.arrows = CanvasArrow::End;
        break;
    case CanvasPreset::Studio:
        a.selection = tint(a.selection, dark ? QColor(146, 184, 255) : QColor(68, 92, 209), .92f);
        a.edge = tint(a.selection, a.muted, .20f);
        a.background = tint(color(Role::Background), a.muted, dark ? .04f : .10f);
        a.grid = CanvasGrid::None;
        a.gridSize = 28;
        a.header = a.card;
        a.cornerRadius = 21;
        a.headerHeight = 42;
        a.padding = 14;
        a.portRadius = 5.5;
        a.edgeWidth = 2.25;
        a.titlePixels = 14;
        break;
    case CanvasPreset::Circuit:
        a.background = tint(color(Role::Background), a.muted, dark ? .06f : .16f);
        a.gridColor = detail::ringAlpha(a.muted, .17);
        a.grid = CanvasGrid::Lines;
        a.gridSize = 16;
        a.card = tint(a.card, a.foreground, dark ? .055f : .035f);
        a.header = tint(a.card, a.foreground, .115f);
        a.border = tint(a.card, a.foreground, .26f);
        a.selection = tint(a.selection, dark ? QColor(106, 220, 198) : QColor(5, 114, 110), .90f);
        a.edge = tint(a.muted, a.foreground, .18f);
        a.cornerRadius = 5;
        a.headerHeight = 29;
        a.rowHeight = 19;
        a.padding = 10;
        a.portRadius = 5;
        a.edgeWidth = 2.5;
        a.titlePixels = 12;
        a.bodyPixels = 11;
        break;
    }
    return a;
}

namespace detail {
namespace {

using Side = CanvasPortSide;

bool verticalSide(Side side) { return side == Side::Left || side == Side::Right; }

QColor socketColor(const CanvasPort& port, const CanvasAppearance& look, const QColor& accent) {
    if (port.color.isValid()) return port.color;
    if (look.preset == CanvasPreset::Circuit && !port.type.isEmpty()) {
        // The same data type must have the same wire color at both ends, across nodes.
        static constexpr std::array<QRgb, 7> palette{
            0x519efa, 0xc285ff, 0x2cc59a, 0xffaf49, 0xf2739e, 0x39bed9, 0x98c957};
        const auto color = QColor::fromRgb(palette[qHash(port.type, 0) % palette.size()]);
        return look.card.lightnessF() < .5f ? color.lighter(112) : color.darker(128);
    }
    if (accent.isValid()) return accent;
    return port.direction == CanvasPortDirection::Input ? look.edge : look.selection;
}

struct Bank {
    int count = 0;
    int next = 0;
    double radius = 0;
    bool labeled = false;
};

} // namespace

CanvasNodeLayout layoutCanvasNode(const CanvasNodeData& node, const CanvasAppearance& look) {
    CanvasNodeLayout layout;
    const bool legacy = node.ports.isEmpty();
    const auto ports = node.effectivePorts();
    layout.ports.reserve(ports.size());
    std::array<Bank, 5> banks{};
    const auto bank = [&](Side side) -> Bank& { return banks[static_cast<std::size_t>(side)]; };
    for (auto port : ports) {
        if (port.side == Side::Auto)
            port.side = port.direction == CanvasPortDirection::Input ? Side::Left : Side::Right;
        if (port.radius <= 0) port.radius = look.portRadius;
        if (port.shape == CanvasPortShape::Auto) port.shape = look.portShape;
        port.color = socketColor(port, look, node.accent);
        auto& b = bank(port.side);
        ++b.count;
        b.radius = std::max(b.radius, port.radius);
        b.labeled |= !port.label.isEmpty();
        layout.ports.append({port, {}, {}});
    }

    // Top/bottom captions have their own strips. Side banks share rows, never the
    // live widget's rectangle. Fixed offsets move the socket, not the widget.
    const bool open = !node.collapsed;
    const auto strip = [&](const Bank& b) {
        if (!open || !b.count) return 0.;
        return b.radius + (b.labeled ? look.rowHeight : 0.);
    };
    const double top = strip(bank(Side::Top));
    const double bottom = strip(bank(Side::Bottom));
    const auto& left = bank(Side::Left);
    const auto& right = bank(Side::Right);
    const int rows = open && !legacy ? std::max(left.count, right.count) : 0;
    const double pitch = std::max(look.rowHeight, 2 * std::max(left.radius, right.radius) + 4);
    const double rowsHeight = rows ? 4 + rows * pitch : 0;
    const double heading = look.headerHeight + (open && !node.description.isEmpty() ? look.bodyPixels + 4 : 0);
    const double foot = open && !node.footer.isEmpty() ? look.bodyPixels + 14 : 0;
    const double width = node.size.width();
    const double pad = std::min(look.padding, width / 4);
    const double grip = open && node.resizable ? std::min(15., width) : 0;
    const double fixed = top + heading + rowsHeight + foot + bottom;
    const double minimum = fixed + look.bodyPixels + 4 + 4 + (foot > 0 ? 4 : std::max(4., grip - bottom));
    const double height = !open ? heading : legacy ? node.size.height() : std::max(node.size.height(), minimum);
    layout.rect = QRectF(node.position, QSizeF(width, height));
    const auto& r = layout.rect;
    layout.header = QRectF(r.left(), r.top() + top, width, std::min(heading, height));
    const double button = std::min({22., layout.header.height(), width / 3});
    layout.collapse = QRectF(r.right() - std::max(pad * .65, right.radius + 2) - button,
                             layout.header.center().y() - button / 2, button, button);
    const double rowsTop = layout.header.bottom() + 4;
    if (open) {
        const double footHeight = std::min(foot, height - layout.header.height());
        const double end = r.bottom() - bottom - footHeight;
        if (footHeight > 0) layout.footer = QRectF(r.left(), end, width, footHeight);
        if (grip > 0) layout.resize = QRectF(r.right() - grip, r.bottom() - grip, grip, grip);
        // Spend spare height on breathing room only after reserving 76 for controls.
        const double gap = std::min(pad, std::max(4., (height - fixed - 76) / 2));
        const double y = layout.header.bottom() + rowsHeight + gap;
        const double clearance = footHeight > 0 ? gap : std::max(gap, grip - bottom);
        const double x1 = r.left() + std::max(pad, left.radius + 2);
        const double x2 = r.right() - std::max(pad, right.radius + 2);
        if (end > y + clearance && x2 > x1) layout.body = QRectF(x1, y, x2 - x1, end - y - clearance);
    }

    for (auto& item : layout.ports) {
        const auto& port = item.port;
        auto& b = bank(port.side);
        const int index = b.next++;
        const double fraction = open && port.offset >= 0 ? std::min(port.offset, 1.)
                                                         : (index + 1.) / (b.count + 1.);
        if (verticalSide(port.side)) {
            const bool isLeft = port.side == Side::Left;
            const double rowY = rowsTop + index * pitch;
            const double y = legacy ? r.center().y() : open && port.offset < 0 ? rowY + pitch / 2
                                                                                : r.top() + fraction * height;
            item.center = QPointF(isLeft ? r.left() : r.right(), y);
            if (!open || legacy || port.label.isEmpty()) continue;
            const double inset = std::max(pad, b.radius + 5);
            const double span = (left.labeled && right.labeled ? width / 2 - 3 : width - pad) - inset;
            if (span > 0) item.label = QRectF(isLeft ? r.left() + inset : r.right() - inset - span,
                                               rowY, span, pitch);
        } else {
            const bool above = port.side == Side::Top;
            item.center = QPointF(r.left() + width * fraction, above ? r.top() : r.bottom());
            if (!open || port.label.isEmpty()) continue;
            const double cell = (width - pad - (above ? pad : std::max(pad, grip))) / b.count;
            if (cell > 2) item.label = QRectF(r.left() + pad + index * cell + 1,
                                              above ? r.top() + b.radius : r.bottom() - bottom,
                                              cell - 2, look.rowHeight);
        }
    }
    return layout;
}

namespace {

QFont sizedFont(QFont font, int pixels, QFont::Weight weight = QFont::Normal) {
    font.setPixelSize(std::max(1, pixels));
    font.setWeight(weight);
    return font;
}

void textLine(QPainter& p, const QRectF& box, const QString& text, const QFont& font, const QColor& ink,
              Qt::Alignment align = Qt::AlignLeft) {
    if (box.isEmpty() || text.isEmpty()) return;
    p.setFont(font);
    p.setPen(ink);
    const auto line = QFontMetricsF(font).elidedText(text, Qt::ElideRight, box.width());
    const int flags = static_cast<int>(align | Qt::AlignAbsolute | Qt::AlignVCenter);
    p.drawText(box, flags | Qt::TextSingleLine, line);
}

void statusIcon(QPainter& p, CanvasNodeStatus status, const QRectF& box, const CanvasAppearance& look) {
    const bool dark = look.header.lightnessF() < .5f;
    QString icon;
    QColor ink;
    switch (status) {
    case CanvasNodeStatus::Idle: return;
    case CanvasNodeStatus::Queued:
        icon = QStringLiteral("ellipsis");
        ink = dark ? QColor(255, 200, 90) : QColor(167, 96, 8);
        break;
    case CanvasNodeStatus::Running:
        icon = QStringLiteral("loader");
        ink = look.selection;
        break;
    case CanvasNodeStatus::Succeeded:
        icon = QStringLiteral("circle-check");
        ink = dark ? QColor(78, 218, 160) : QColor(10, 133, 87);
        break;
    case CanvasNodeStatus::Failed:
        icon = QStringLiteral("circle-x");
        ink = dark ? QColor(255, 126, 132) : QColor(204, 45, 63);
        break;
    }
    werkIcon(icon, ink).paint(&p, box.toRect());
}

void paintHeading(QPainter& p, const CanvasNodeData& node, const CanvasNodeLayout& layout,
                  const CanvasAppearance& look, const QColor& accent, const QFont& base) {
    const auto& h = layout.header;
    const double mid = h.center().y();
    const bool lang = look.preset == CanvasPreset::Iris;
    const bool flow = look.preset == CanvasPreset::Blueprint;
    const bool media = look.preset == CanvasPreset::Studio;
    const bool dense = look.preset == CanvasPreset::Circuit;
    const QColor ink = tint(accent, look.foreground, .23f);
    double x = h.left() + look.padding;
    double end = layout.collapse.left() - 4;
    const auto chevron = node.collapsed ? QStringLiteral("chevron-right") : QStringLiteral("chevron-down");
    werkIcon(chevron, look.muted).paint(&p, layout.collapse.adjusted(3, 3, -3, -3).toRect());

    const bool subtitle = !node.collapsed && !node.description.isEmpty();
    const double line = look.bodyPixels + 4;
    const double titleMid = subtitle ? mid - (line + 2) / 2 : mid;
    const double descriptionEnd = end;
    if (node.status != CanvasNodeStatus::Idle && end - x > 32) {
        statusIcon(p, node.status, {end - 15, titleMid - 7.5, 15, 15}, look);
        end -= 20;
    }
    auto icon = werkIcon(node.icon, ink);
    if (icon.isNull() && (lang || flow || media))
        icon = werkIcon(flow ? QStringLiteral("split-horizontal") : QStringLiteral("sparkles"), ink);
    if (!icon.isNull() && end - x > 48) {
        const double tile = lang ? 26 : flow ? 24 : media ? 22 : dense ? 14 : 16;
        const QRectF box(x, mid - tile / 2, tile, tile);
        if (lang || flow || media) {
            p.setPen(Qt::NoPen);
            p.setBrush(flow ? look.card : tint(look.header, accent, .18f));
            const double radius = lang ? 8 : tile / 2;
            p.drawRoundedRect(box, radius, radius);
        }
        const double inset = std::max(0., (tile - 16) / 2);
        icon.paint(&p, box.adjusted(inset, inset, -inset, -inset).toRect());
        x += tile + (dense ? 6 : 8);
    } else if (node.accent.isValid() || dense) {
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawEllipse(QPointF(x + 3.5, mid), 3.5, 3.5);
        x += 14;
    }

    if (!node.badge.isEmpty() && end - x > 70) {
        const auto font = sizedFont(base, look.bodyPixels - 1, QFont::Medium);
        const double width = std::min(QFontMetricsF(font).horizontalAdvance(node.badge) + 12, (end - x) * .38);
        const double height = look.bodyPixels + 6;
        const QRectF badge(end - width, titleMid - height / 2, width, height);
        p.setPen(Qt::NoPen);
        p.setBrush(tint(look.header, accent, .15f));
        const double radius = dense ? 4 : height / 2;
        p.drawRoundedRect(badge, radius, radius);
        textLine(p, badge.adjusted(5, 0, -5, 0), node.badge, font, tint(look.foreground, accent, .32f), Qt::AlignHCenter);
        end -= width + 6;
    }
    const QRectF title(x, subtitle ? mid - line - 2 : h.top(), end - x, subtitle ? line + 2 : h.height());
    textLine(p, title, node.title, sizedFont(base, look.titlePixels, QFont::DemiBold), look.foreground);
    if (subtitle)
        textLine(p, {x, mid, descriptionEnd - x, line}, node.description, sizedFont(base, look.bodyPixels), look.muted);
}

void paintLabels(QPainter& p, const CanvasNodeLayout& layout, const CanvasAppearance& look, const QFont& base) {
    const bool dense = look.preset == CanvasPreset::Circuit;
    const bool flow = look.preset == CanvasPreset::Blueprint;
    const bool media = look.preset == CanvasPreset::Studio;
    const auto font = sizedFont(base, look.bodyPixels, dense || media ? QFont::Normal : QFont::Medium);
    for (const auto& item : layout.ports) {
        auto box = item.label;
        if (box.isEmpty()) continue;
        const auto& port = item.port;
        const bool left = port.side == Side::Left;
        const bool side = verticalSide(port.side);
        const auto align = !side ? Qt::AlignHCenter : left ? Qt::AlignLeft : Qt::AlignRight;
        const auto color = port.enabled ? port.color : look.muted;
        if (side && port.offset >= 0 && std::abs(item.center.y() - box.center().y()) > 1.) {
            // Keep an offset jack traceable to its caption even beside a live control.
            const double x = left ? box.left() - 3 : box.right() + 3;
            p.setPen(QPen(ringAlpha(color, .6), 1));
            p.drawLine(item.center, QPointF(x, item.center.y()));
            p.drawLine(QPointF(x, item.center.y()), QPointF(x, box.center().y()));
        }
        if (flow || dense || media) {
            const double radius = flow ? 4 : box.height() / 2;
            if (media && side) {
                const double w = std::min(box.width(), QFontMetricsF(font).horizontalAdvance(port.label) + 16);
                if (left) box.setWidth(w);
                else box.setLeft(box.right() - w);
            }
            p.setPen(Qt::NoPen);
            if (flow) p.setPen(QPen(ringAlpha(look.border, .65), 1));
            p.setBrush(tint(look.card, dense ? look.foreground : color, flow ? .035f : .09f));
            p.drawRoundedRect(box.adjusted(0, 1.5, 0, -1.5), radius, radius);
            box.adjust(7, 0, -7, 0);
        }
        const auto ink = !port.enabled ? ringAlpha(look.muted, .65) : dense ? tint(look.foreground, color, .32f)
                                                                          : media ? look.muted : look.foreground;
        textLine(p, box, port.label, font, ink, align);
    }
}

// A native, resolution-independent preview well; no image lookup or rich text.
void paintMediaWell(QPainter& p, const QRectF& box, const CanvasAppearance& look, const QColor& accent) {
    QPainterPath mask;
    mask.addRoundedRect(box, 11, 11);
    QLinearGradient wash(box.topLeft(), box.bottomRight());
    wash.setColorAt(0, tint(look.card, accent, .09f));
    wash.setColorAt(1, tint(look.card, look.selection, .25f));
    p.fillPath(mask, wash);
    p.save();
    p.setClipPath(mask, Qt::IntersectClip);
    p.setBrush(ringAlpha(accent, .14));
    p.setPen(Qt::NoPen);
    const double w = box.width();
    const double h = box.height();
    p.drawEllipse(QPointF(box.right() - .19 * w, box.top() + .35 * h), .18 * h, .18 * h);
    QPainterPath wave(box.bottomLeft());
    wave.cubicTo(box.left() + w * .45, box.bottom() - h * .7, box.right() - w * .35,
                 box.bottom() + h * .25, box.right(), box.bottom() - h * .5);
    wave.lineTo(box.bottomRight());
    wave.closeSubpath();
    p.drawPath(wave);
    p.restore();
}

} // namespace

void CanvasText::measure(const QString& text, const QFont& base, const CanvasNodeLayout& layout,
                         const CanvasAppearance& look) {
    auto box = layout.body;
    if (look.preset == CanvasPreset::Studio) box.adjust(10, 7, -10, -7);
    if (box.isEmpty() || text.isEmpty()) {
        maximum = 0;
        if (text.isEmpty()) *this = {};
        return;
    }
    const auto body = sizedFont(base, look.bodyPixels);
    if (!lines || width != box.width() || source != text || font != body) {
        width = box.width();
        source = text;
        font = body;
        auto normalized = text;
        normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalized.replace(QChar::CarriageReturn, QChar::LineSeparator);
        normalized.replace(QChar::LineFeed, QChar::LineSeparator);
        lines = std::make_shared<QTextLayout>(normalized, font);
        QTextOption options;
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        lines->setTextOption(options);
        lines->setCacheEnabled(true);
        height = 0;
        lines->beginLayout();
        for (;;) {
            auto line = lines->createLine();
            if (!line.isValid()) break;
            line.setLineWidth(width);
            line.setPosition({0, height});
            height += line.height();
        }
        lines->endLayout();
    }
    maximum = std::max(0., height - box.height());
    offset = std::clamp(offset, 0., maximum);
}

void paintCanvasNode(QPainter& p, const CanvasNodeData& node, const CanvasNodeLayout& layout,
                     const CanvasAppearance& look, bool selected, const CanvasText* text) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const auto base = p.font();
    const auto bodyFont = sizedFont(base, look.bodyPixels);
    const auto& r = layout.rect;
    const auto accent = node.accent.isValid() ? node.accent : look.selection;
    const bool lang = look.preset == CanvasPreset::Iris;
    const bool flow = look.preset == CanvasPreset::Blueprint;
    const bool media = look.preset == CanvasPreset::Studio;
    const bool dense = look.preset == CanvasPreset::Circuit;
    const double radius = look.cornerRadius;
    QPainterPath card;
    card.addRoundedRect(r, radius, radius);
    if (lang || media) {
        p.setPen(Qt::NoPen);
        p.setBrush(ringAlpha(Qt::black, look.card.lightnessF() < .5f ? .16 : .04));
        p.drawRoundedRect(r.adjusted(-2, 1, 2, 5), radius + 2, radius + 2);
        p.drawRoundedRect(r.translated(0, 2), radius, radius);
    }
    p.fillPath(card, look.card);
    p.save();
    p.setClipPath(card, Qt::IntersectClip);
    p.fillRect(layout.header, look.header);
    if (!node.collapsed && !media) {
        p.setPen(QPen(look.border, 1));
        p.drawLine(layout.header.bottomLeft(), layout.header.bottomRight());
    }
    if (lang && !node.collapsed) {
        double end = layout.header.bottom();
        for (const auto& item : layout.ports)
            if (verticalSide(item.port.side) && !item.label.isEmpty()) end = std::max(end, item.label.bottom() + 4);
        if (end > layout.header.bottom()) {
            p.fillRect(QRectF(r.left(), layout.header.bottom(), r.width(), end - layout.header.bottom()),
                       ringAlpha(accent, .045));
            p.drawLine(QPointF(r.left(), end), QPointF(r.right(), end));
        }
    }
    if (flow || dense) p.fillRect(QRectF(r.left(), layout.header.top(), 3, layout.header.height()), accent);
    paintHeading(p, node, layout, look, accent, base);
    paintLabels(p, layout, look, base);
    if (text && !layout.body.isEmpty()) {
        auto box = layout.body;
        if (media) {
            paintMediaWell(p, box, look, accent);
            box.adjust(10, 7, -10, -7);
        }
        if (text->lines && !box.isEmpty()) {
            p.save();
            p.setClipRect(box, Qt::IntersectClip);
            p.setPen(look.foreground);
            text->lines->draw(&p, box.topLeft() - QPointF(0, text->offset), {}, box);
            p.restore();
            if (text->maximum > 0) {
                const double thumb = std::min(box.height(), std::max(12., box.height() * box.height() / text->height));
                const double y = box.top() + (box.height() - thumb) * text->offset / text->maximum;
                p.setPen(Qt::NoPen);
                p.setBrush(ringAlpha(look.muted, .6));
                p.drawRoundedRect(QRectF(box.right() + 2, y, 3, thumb), 1.5, 1.5);
            }
        }
    }
    if (!layout.footer.isEmpty()) {
        const auto& foot = layout.footer;
        if (!media) {
            p.fillRect(foot, lang ? tint(look.card, look.muted, .065f) : look.header);
            p.setPen(QPen(look.border, 1));
            p.drawLine(foot.topLeft(), foot.topRight());
        }
        textLine(p, foot.adjusted(look.padding, 0, -std::max(look.padding, layout.resize.width() + 3), 0),
                 node.footer, bodyFont, look.muted);
    }
    if (!layout.resize.isEmpty()) {
        const auto corner = layout.resize.bottomRight();
        p.setPen(QPen(ringAlpha(look.muted, .75), 1.25, Qt::SolidLine, Qt::RoundCap));
        const double inset = media ? 7 : 4;
        for (double length : {3., 6.})
            p.drawLine(corner - QPointF(inset, inset + length), corner - QPointF(inset + length, inset));
    }
    p.restore();
    p.setBrush(Qt::NoBrush);
    if (selected) {
        p.setPen(QPen(ringAlpha(look.selection, .22), 6));
        p.drawPath(card);
    }
    p.setPen(QPen(selected ? look.selection : look.border, selected ? 2 : flow ? 1.5 : 1));
    p.drawPath(card);
    p.restore();
}

void paintCanvasPort(QPainter& p, const CanvasPortLayout& item, const CanvasAppearance& look,
                     bool hovered, bool incompatible, double zoom) {
    const auto& port = item.port;
    const bool active = hovered && port.enabled;
    const auto shape = port.shape == CanvasPortShape::Auto ? look.portShape : port.shape;
    const double size = port.radius > 0 ? port.radius : look.portRadius;
    const double unit = 1. / std::max(.1, zoom);
    const double radius = std::max(size, std::min(size, 2.75) * unit);
    const double stroke = std::min(.55 * radius, std::max(1.5, unit));
    auto color = socketColor(port, look, {});
    if (incompatible) color = look.card.lightnessF() < .5f ? QColor(255, 126, 132) : QColor(204, 45, 63);
    if (!port.enabled) color = look.muted;

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(item.center);
    if (!port.enabled) p.setOpacity(p.opacity() * .5);
    const QRectF box(-radius, -radius, 2 * radius, 2 * radius);
    QPainterPath path;
    if (shape == CanvasPortShape::Diamond) {
        path.moveTo(0, -radius);
        path.lineTo(radius, 0);
        path.lineTo(0, radius);
        path.lineTo(-radius, 0);
        path.closeSubpath();
    } else if (shape == CanvasPortShape::Square) {
        path.addRect(box);
    } else {
        path.addEllipse(box);
    }
    if (active) p.strokePath(path, QPen(ringAlpha(color, .25), stroke + 7 * unit));
    const bool filled = port.enabled && !incompatible &&
                        (active || look.preset == CanvasPreset::Circuit || look.preset == CanvasPreset::Studio ||
                         (look.preset == CanvasPreset::Iris && port.direction == CanvasPortDirection::Output));
    p.setPen(QPen(filled ? look.card : color, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(filled ? color : look.card);
    p.drawPath(path);
    if (incompatible || !port.enabled) {
        const double d = radius * .48;
        p.setPen(QPen(color, stroke, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(-d, d), QPointF(d, -d));
    } else if (look.preset == CanvasPreset::Blueprint || active) {
        p.setPen(Qt::NoPen);
        p.setBrush(filled ? look.card : color);
        p.drawEllipse(QPointF(), radius * .41, radius * .41);
    }
    p.restore();
}

} // namespace detail
} // namespace shadcn
