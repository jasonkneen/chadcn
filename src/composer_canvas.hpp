// SPDX-License-Identifier: MIT
// World-space layout and motion for Agent Composer's connected cards.
#pragma once

#include "composer_stage.hpp"
#include <QJsonArray>
#include <QRectF>
#include <QSettings>
#include <array>

namespace shadcn::detail::composer {

enum CardIndex { Conversation, Repo, Folders, Skills, Refs, Prompt, Research, FirstAgent };
struct CardSpec {
    QString id;
    QRectF bounds;
};
inline const std::array<CardSpec, 12> cards{{
    {"conversation", {388, 10, 422, 393}},
    {"repo", {124, 362, 207, 135}},
    {"folders", {76, 509, 207, 145}},
    {"skills", {76, 526, 207, 81}},
    {"refs", {123, 619, 208, 173}},
    {"composer", {388, 417, 422, 181}},
    {"research", {388, 624, 207, 179}},
    {"agent0", {867, 325, 207, 113}},
    {"agent1", {914, 451, 207, 113}},
    {"agent2", {867, 577, 207, 113}},
    {"agent3", {941, 702, 207, 113}},
    {"agent4", {981, 825, 207, 113}},
}};

// Clip from a 12px pill at the actual wire attachment. A reversal starts
// where the previous transition stopped, including when a picker is dismissed
// before its data arrives.
struct Bloom {
    double from = 0, to = 0, start = 0, duration = 0;
    bool open() const { return to > 0; }
    double fraction(double now) const {
        if (duration <= 0 || now >= start + duration) return to;
        static const auto enter = curve({.25, .8}, {.25, 1});
        static const auto leave = curve({.5, 0}, {.75, .4});
        const auto& easing = open() ? enter : leave;
        const auto t = easing.valueForProgress(clamp((now - start) / duration));
        return std::lerp(from, to, t);
    }
    void set(bool on, double now, bool instant) {
        if (open() == on && !instant) return;
        from = fraction(now);
        to = on ? 1. : 0.;
        start = now;
        duration = instant ? 0 : (on ? 380. : 320.);
    }
    void clip(QPainter& painter, const QRectF& bounds, QPointF anchor, double now) const {
        const double t = fraction(now);
        if (t >= 1) return;
        const double knee = open() ? .38 : .30;
        const double f = clamp((t - knee) / (open() ? .62 : .42));
        const double w = std::lerp(46. * std::min(1., t / knee), bounds.width(), f);
        const double h = std::lerp(12., bounds.height(), f);
        const QPointF corner(std::clamp(anchor.x() - w / 2, bounds.left(), std::max(bounds.left(), bounds.right() - w)),
                             std::clamp(anchor.y() - h / 2, bounds.top(), std::max(bounds.top(), bounds.bottom() - h)));
        QPainterPath path;
        path.addRoundedRect(QRectF(corner, QSizeF(w, h)), 10, 10);
        painter.setClipPath(path, Qt::IntersectClip);
    }
};

struct ConnectedLayout {
    std::array<QPointF, cards.size()> positions{}, destinations{};
    std::array<QSizeF, cards.size()> sizes{};
    std::array<Bloom, cards.size()> blooms{};
    QList<int> order{Repo, Folders, Skills, Refs};
    bool workspaceShown = true, foldersShown = true, context = true;
    // Library instances are independent. Only the gallery opts into saving
    // layout choices; tests and embedders don't inherit another window's state.
    bool persistLayout = false;
    QString settingsGroup = "composer";
    double lastFrame = 0;
    ConnectedLayout() {
        for (size_t i = 0; i < cards.size(); ++i) {
            positions[i] = destinations[i] = cards[i].bounds.topLeft();
            sizes[i] = cards[i].bounds.size();
            blooms[i].set(i != Skills && i != Refs && i < FirstAgent + 3, 0, true);
        }
    }
    int cardIndex(const QString& id) const {
        for (size_t i = 0; i < cards.size(); ++i) if (cards[i].id == id) return int(i);
        return -1;
    }
    void loadPreferences() {
        if (!persistLayout) return;
        QSettings settings;
        settings.beginGroup(settingsGroup);
        const auto hidden = settings.value("hidden").toStringList();
        workspaceShown = !hidden.contains("repo");
        foldersShown = !hidden.contains("folders");
        QList<int> restored;
        for (const auto& id : settings.value("order").toStringList()) {
            const int i = cardIndex(id);
            if (i >= Repo && i <= Refs && !restored.contains(i)) restored.append(i);
        }
        if (restored.size() == order.size()) order = restored;
    }
    void savePreferences() const {
        if (!persistLayout) return;
        QSettings settings;
        settings.beginGroup(settingsGroup);
        QStringList hidden, sorted;
        if (!workspaceShown) hidden.append("repo");
        if (!foldersShown) hidden.append("folders");
        for (const int index : order) sorted.append(cards.at(size_t(index)).id);
        settings.setValue("hidden", hidden);
        settings.setValue("order", sorted);
    }
    bool settle(double now, int dragging, bool instant) {
        const double elapsed = std::clamp(now - lastFrame, 0., 60.);
        const double blend = instant ? 1 : 1 - std::exp(-elapsed / 75.);
        lastFrame = now;
        bool moving = false;
        for (size_t i = 0; i < positions.size(); ++i) {
            if (int(i) == dragging || i == Prompt) continue;
            auto& current = positions[i];
            const auto delta = destinations[i] - current;
            if (delta.isNull()) continue;
            current += delta.manhattanLength() < .4 ? delta : blend * delta;
            moving = true;
        }
        return moving;
    }
};

struct PickerRow {
    QString id, label, icon, hint;
    QColor color;
    bool selected = false;
};
struct CardPicker {
    QString kind, title, error;
    QList<PickerRow> rows;
    QRectF rect;
    QPointF anchor, connection;
    int active = -1, first = 0;
    Bloom bloom;
    bool above() const { return kind == "model" || kind == "cards"; }
    bool below() const { return kind == "refs"; }
    bool vertical() const { return above() || below(); }
    int capacity() const { return kind == "refs" ? 12 : kind == "model" ? 6 : 8; }
    void scrollTo(int next) {
        if (rows.isEmpty()) { active = -1; first = 0; return; }
        const int n = int(rows.size());
        active = (next % n + n) % n;
        if (active < first) first = active;
        if (active >= first + capacity()) first = active - capacity() + 1;
        first = std::clamp(first, 0, std::max(0, n - capacity()));
    }
    void layout(const QRectF& prompt, const QRectF& repo, const QRectF& folders,
                double addOffset, double leftmost) {
        const int count = std::min(capacity(), int(rows.size()));
        const double rowHeight = 30. * std::max(1, count);
        if (above()) {
            const double w = kind == "model" ? 210. : 190.;
            const double h = kind == "model" ? 130. + rowHeight + (error.isEmpty() ? 0 : 32) : 127.;
            rect = {prompt.left(), prompt.top() - 24 - h, w, h};
            anchor = {rect.left() + 72, rect.bottom()};
            connection = {anchor.x(), prompt.top()};
        } else if (below()) {
            rect = {prompt.left(), prompt.bottom() + 24, 186., 33. + 45. * std::max(1, (count + 3) / 4)};
            anchor = {rect.left() + 88, rect.top()};
            connection = {anchor.x(), prompt.bottom()};
        } else {
            const bool slash = kind == "slash";
            const bool onFolders = kind == "folders";
            const bool branch = kind == "branch";
            const auto parent = onFolders ? folders : repo;
            const double w = slash ? 190 : branch ? 170 : onFolders ? 200 : 180;
            const double h = (slash ? 12. : 37.) + rowHeight;
            const double y = slash ? prompt.top() + 84 : parent.top() + (onFolders ? addOffset : branch ? 111 : 64);
            rect = {(slash ? leftmost : parent.left()) - 52 - w, y - h / 2, w, h};
            anchor = {rect.right(), y};
            connection = slash ? QPointF(prompt.left(), prompt.top() + 104) : QPointF(parent.left(), y);
        }
    }
};
} // namespace shadcn::detail::composer
