// SPDX-License-Identifier: MIT
#pragma once

#include "composer_canvas.hpp"

namespace shadcn::detail::composer {
// These popups belong to the world, not the screen. Both the controls and the
// wire endpoint move with their parent when it is panned, dragged or resized.
struct ComposerPicker : CardPicker {
    void paint(QPainter& p, double now, const QString& mode, const QList<QImage>& images,
               const QList<int>& selected, const QString& hovered, auto hit) const {
        const double visibility = bloom.fraction(now);
        if (visibility <= 0.) return;
        p.save();
        p.setOpacity(std::min(1., visibility * 4));
        wire(p, anchor, connection, vertical(), 0, 0);
        bloom.clip(p, rect, anchor, now);
        shadow(p, rect, .2, false);
        pill(p, rect, QColor("#414141"), 11, QColor("#484848"));
        const auto target = [&](const QString& key, const QRectF& area, const QString& hint) {
            if (bloom.open()) hit(key, area, hint);
        };
        target("picker", rect, {});
        const auto x = rect.x(), y = rect.y(), w = rect.width();
        if (kind == "refs") {
            text(p, {x + 12, y + 2, w - 75, 26}, QStringLiteral("References"), 11, QColor(muted));
            text(p, {x + w - 73, y + 2, 62, 26}, QStringLiteral("%1 added").arg(selected.size()), 10, QColor(muted), Qt::AlignRight);
            for (int i = first; i < std::min(int(rows.size()), first + capacity()); ++i) {
                const int cell = i - first;
                const QRectF r(x + 7 + (cell % 4) * 44, y + 29 + (cell / 4) * 45, 40, 40);
                const auto key = QStringLiteral("pick:%1").arg(i);
                if (rows.at(i).id == "upload") {
                    pill(p, r, QColor(field), 6, QColor("#565656"));
                    icon(p, "plus-circle", r.x() + 13, r.y() + 5, QColor(ink), 14);
                    text(p, r.adjusted(1, 19, -1, 0), QStringLiteral("Upload"), 9, QColor(muted), Qt::AlignHCenter);
                } else if (i < images.size()) {
                    image(p, r, images.at(i), hovered == key ? 1 : 0);
                    if (selected.contains(i)) {
                        pill(p, r, Qt::transparent, 6, QColor(cyan));
                        icon(p, "check", r.right() - 16, r.top() + 2, QColor(cyan), 14);
                    }
                }
                if (active == i || hovered == key) pill(p, r.adjusted(-1, -1, 1, 1), Qt::transparent, 7, QColor(cyan));
                target(key, r, rows.at(i).label);
            }
            p.restore();
            return;
        }
        double top = y + 6;
        if (kind == "model") {
            text(p, {x + 12, top, w - 24, 19}, QStringLiteral("Mode"), 11, QColor(muted));
            const QStringList modes{"Quick", "Build", "Review"};
            const double width = (w - 24) / 3;
            for (int i = 0; i < modes.size(); ++i) {
                const auto& choice = modes[i];
                const QString key = "mode:" + choice;
                const QRectF area(x + 8 + (width + 4) * i, top + 22, width, 26);
                pill(p, area, QColor(choice == mode ? "#536265" : hovered == key ? "#505050" : field), 6);
                text(p, area, choice, 11, QColor(choice == mode ? cyan : ink), Qt::AlignHCenter);
                target(key, area, choice);
            }
            top += 53;
            const QRectF settings(x + 7, rect.bottom() - 35, w - 14, 28);
            pill(p, settings, QColor(hovered == "picker-settings" ? "#505050" : field), 6);
            text(p, settings.adjusted(8, 0, -6, 0), QStringLiteral("Model settings…"), 11);
            target("picker-settings", settings, QStringLiteral("Connect your agent"));
        }
        if (!title.isEmpty()) {
            text(p, {x + 8, top, w - 16, 22}, title, 11, QColor(muted));
            top += 25;
        }
        if (rows.isEmpty()) {
            text(p, {x + 12, top, w - 24, 26}, error.isEmpty() ? QStringLiteral("No items") : error, 11, QColor(muted));
        }
        for (int i = first; i < std::min(int(rows.size()), first + capacity()); ++i) {
            const auto& row = rows.at(i);
            const auto key = QStringLiteral("pick:%1").arg(i);
            const QRectF area(x + 6, top, w - 12, 28);
            if (active == i || hovered == key || row.selected)
                pill(p, area, QColor(active == i || hovered == key ? "#505050" : "#484848"), 6);
            const double indent = row.icon.isEmpty() ? 8 : 30;
            if (!row.icon.isEmpty()) icon(p, row.icon, area.x() + 8, top + 7, row.color.isValid() ? row.color : QColor(ink));
            text(p, area.adjusted(indent, 0, -22, 0), row.label, 12);
            if (row.selected) glyph(p, "check", {area.right() - 13, top + 14}, QColor(cyan), 13);
            target(key, area, row.hint.isEmpty() ? row.label : row.hint);
            top += 30;
        }
        if (!rows.isEmpty() && !error.isEmpty() && kind == "model")
            text(p, {x + 12, top, w - 24, 25}, error, 10, QColor(muted));
        if (rows.size() > capacity()) {
            const double length = capacity() * 30.;
            const double at = first * length / double(rows.size());
            pill(p, {rect.right() - 5, top - length + at, 3, length * capacity() / double(rows.size())}, QColor(muted), 1);
        }
        p.restore();
    }
};
} // namespace shadcn::detail::composer
