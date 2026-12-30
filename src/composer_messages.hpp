// SPDX-License-Identifier: MIT
// Native conversation stack from Agent Composer's messages.js. All coordinates
// are in the same logical space as the prompt and its connected pickers.
#pragma once

#include "composer_stage.hpp"
#include <QAbstractTextDocumentLayout>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTextDocument>
#include <QTextOption>
#include <memory>

namespace shadcn::detail {
class ComposerMessages {
    struct Block {
        QString role, value;
        // Keep untrusted content as plain text, never fetch linked resources.
        mutable std::shared_ptr<QTextDocument> doc;
        mutable int width = 0;
        mutable int height = 0;
        int measure(int pixels, const QFont& font) const {
            if (doc && pixels == width) return height;
            width = pixels;
            doc = std::make_shared<QTextDocument>();
            doc->setDocumentMargin(0);
            auto f = font;
            f.setPixelSize(14);
            f.setWeight(QFont::Normal);
            doc->setDefaultFont(f);
            QTextOption opt;
            opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            doc->setDefaultTextOption(opt);
            doc->setTextWidth(std::max(10, width));
            doc->setPlainText(value);
            height = qCeil(doc->size().height());
            return height;
        }
        void paint(QPainter& p, QPointF pos) const {
            p.save();
            p.translate(pos);
            QAbstractTextDocumentLayout::PaintContext ctx;
            ctx.palette.setColor(QPalette::Text, QColor("#ededed"));
            ctx.clip = p.clipBoundingRect();
            doc->documentLayout()->draw(&p, ctx);
            p.restore();
        }
    };
    struct Run {
        Block prompt;
        QList<QImage> refs;
        QList<Block> replies;
        QStringList steps;
        QString state = QStringLiteral("Thinking");
        QString current;
        QElapsedTimer timer;
        int duration = -1, changes = 0;
        bool live = false, expanded = false, pending = false;
        Block& block(const QString& role) {
            for (auto& item : replies) if (item.role == role) return item;
            replies.append(Block{role, {}, {}});
            return replies.last();
        }
        void finish(const QString& label) {
            if (timer.isValid()) duration = static_cast<int>(timer.elapsed() / 1000);
            live = pending = false;
            state = label;
            current.clear();
        }
    };
    QList<Run> runs_;
    int offset_ = 0, limit_ = 0;
    QRectF clip_;
    QString workspace_;
    struct Action { QRectF box; int run; QString action; };
    QList<Action> actions_;
public:
    void setWorkspace(const QString& label) { workspace_ = label; }
    bool hasMessages() const { return !runs_.isEmpty(); }
    void setHistory(const QJsonArray& sessions) {
        if (!runs_.isEmpty() && runs_.last().live) return;
        runs_.clear();
        offset_ = 0;
        for (const auto& entry : sessions) {
            const auto session = entry.toObject();
            Run run;
            run.prompt.value = session.value("prompt").toString();
            run.state = QStringLiteral("Completed");
            const auto answer = session.value("answer").toString();
            static const QRegularExpression separator(QStringLiteral("(?:^|\\n)#{1,3}\\s+([^\\n]+)\\n"));
            auto matches = separator.globalMatch(answer);
            qsizetype at = 0;
            QString role = QStringLiteral("Agent");
            while (matches.hasNext()) {
                const auto match = matches.next();
                const auto previous = answer.sliced(at, match.capturedStart() - at).trimmed();
                if (!previous.isEmpty()) run.block(role).value = previous;
                role = match.captured(1).trimmed();
                at = match.capturedEnd();
            }
            if (at < answer.size()) run.block(role).value = answer.sliced(at).trimmed();
            runs_.append(std::move(run));
        }
    }
    void begin(const QString& prompt, const QList<QImage>& refs) {
        if (!runs_.isEmpty() && runs_.last().live) return;
        if (runs_.size() >= 60) runs_.removeFirst();
        Run run;
        run.live = true;
        run.timer.start();
        run.prompt.value = prompt;
        for (const auto& ref : refs) run.refs.append(ref.scaled(84, 84, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
        runs_.append(std::move(run));
        offset_ = 0;
    }
    void accept(const QJsonObject& event) {
        const QString type = event.value("type").toString();
        if (type == "started") begin(event.value("prompt").toString(), {});
        if (runs_.isEmpty() || !runs_.last().live) return;
        auto& run = runs_.last();
        const auto role = event.value("role").toString(run.current);
        const auto text = event.value("text").toString();
        if (type == "agent_start") {
            run.current = role;
            run.state = QStringLiteral("Thinking");
        } else if (type == "agent_step" || type == "tool_start") {
            run.current = role;
            const auto args = event.value("args").toObject();
            const auto target = args.value("path").toString(args.value("command").toString(args.value("query").toString()));
            run.state = type == "agent_step" ? text : event.value("tool").toString() + "  " + target;
            run.steps.append(role + "  ·  " + run.state);
        } else if (type == "tool_result" && !run.steps.isEmpty()) {
            run.steps.last() += "  " + text.simplified().left(140);
        } else if (type == "delta" || type == "agent_done") {
            auto& block = run.block(role);
            run.state = QStringLiteral("Writing");
            if (type == "delta") block.value = (block.value + text).right(45000);
            else if (!text.isEmpty()) block.value = text;
            block.doc.reset();
        } else if (type == "approval") {
            run.pending = true;
            run.state = QStringLiteral("Waiting for approval");
        } else if (type == "approval_resolved") {
            run.pending = false;
            run.state = QStringLiteral("Thinking");
        } else if (type == "complete") {
            if (run.replies.isEmpty()) run.block("Agent").value = event.value("answer").toString();
            run.changes = int(event.value("changes").toArray().size());
            run.finish("Worked for");
        } else if (type == "cancelled" || type == "error") {
            run.finish(type == "error" ? event.value("message").toString("Run failed") : QStringLiteral("Stopped"));
        }
    }
    bool scroll(double amount) {
        if (limit_ <= 0) return false;
        offset_ = std::clamp(offset_ + qRound(amount), 0, limit_);
        return true;
    }
    QString click(QPointF point) {
        if (!clip_.contains(point)) return {};
        for (const auto& action : std::as_const(actions_)) if (action.box.contains(point)) {
            if (action.action == "steps" && action.run < runs_.size()) {
                auto& run = runs_[action.run];
                run.expanded = !run.expanded;
            }
            return action.action;
        }
        return {};
    }
    void paint(QPainter& p, QRectF area, bool connected, bool simulated, double ms, bool reduced) {
        using namespace composer;
        actions_.clear();
        clip_ = area;
        if (area.isEmpty()) return;
        p.save();
        p.setClipRect(area, Qt::IntersectClip);
        const double width = area.width() - 6, x = area.x();
        const double bubble = std::floor(width * .86);
        const double userX = x + width - bubble;
        const int introHeight = 78;
        int total = introHeight;
        for (const auto& run : std::as_const(runs_)) {
            total += 14 + (run.refs.isEmpty() ? 0 : 45) + run.prompt.measure(int(bubble) - 28, p.font()) + 42 + 31;
            if (run.expanded) total += 24 * int(run.steps.size());
            for (const auto& b : run.replies) total += 32 + b.measure(int(width), p.font());
            if (run.pending || run.changes) total += 34;
        }
        limit_ = std::max(0, total + 5 - int(area.height()));
        offset_ = std::clamp(offset_, 0, limit_);
        double y = area.bottom() - total - 3 + offset_;
        paragraph(p, {x, y, width, 25}, simulated ? QStringLiteral("Demo mode · Try a simulated agent team.") : connected ? QStringLiteral("Your workspace is connected. Describe a task to begin.") :
                  QStringLiteral("Connect your model in Settings to start a conversation."), 14, QColor(ink));
        paragraph(p, {x, y + 31, width, 46}, simulated ? "Describe a task to see example responses.\nNo files are changed or commands run." : "Explorer reads the project, Builder proposes changes,\nand Reviewer checks them before you approve.", 14, QColor(ink));
        y += introHeight;
        for (int index = 0; index < runs_.size(); ++index) {
            const auto& run = runs_.at(index);
            y += 14;
            if (!run.refs.isEmpty()) {
                int i = int(run.refs.size());
                for (const auto& thumb : run.refs) image(p, {x + width - 47 * i--, y, 42, 40}, thumb);
                y += 45;
            }
            const double height = run.prompt.height + 22.;
            pill(p, {userX, y, bubble, height}, QColor("#424242"), 11);
            run.prompt.paint(p, {userX + 14, y + 10});
            y += height;
            text(p, {x, y, width, 20}, workspace_, 10, QColor(muted), Qt::AlignRight);
            y += 20;
            const int seconds = run.live ? int(run.timer.elapsed() / 1000) : run.duration;
            auto status = run.current.isEmpty() ? run.state : run.current + " · " + run.state;
            if (seconds >= 0) status += QStringLiteral(" %1s").arg(seconds);
            text(p, {x, y, width - 100, 31}, status, 12, QColor("#bbb"));
            if (!run.steps.isEmpty()) {
                text(p, {x + width - 100, y, 80, 31}, QStringLiteral("%1 steps").arg(run.steps.size()), 11, QColor(muted), Qt::AlignRight);
                glyph(p, run.expanded ? "chevron-up" : "chevron-down", {x + width - 9, y + 15}, QColor(muted), 12);
                actions_.append({{x, y, width, 31}, index, "steps"});
            }
            y += 31;
            if (run.expanded) for (const auto& step : run.steps) {
                text(p, {x + 12, y, width - 16, 24}, step, 11, QColor(muted));
                y += 24;
            }
            for (const auto& b : run.replies) {
                const QColor mark(b.role == "Explorer" ? "#8fc3ff" : b.role == "Reviewer" ? "#e6a0a0" :
                                  b.role == "Tester" ? "#e8b27c" : b.role == "Planner" ? "#b8a2e8" : "#8ecbb5");
                pill(p, {x, y + 10, 8, 8}, mark, 4);
                text(p, {x + 13, y, width - 16, 28}, b.role, 11, QColor(muted));
                y += 28;
                b.paint(p, {x, y});
                if (!reduced && run.live && run.current == b.role && std::fmod(ms, 900.) < 450.)
                    p.fillRect(QRectF(x + width - 5, y + std::max(0, b.height - 15), 3, 13), QColor(cyan));
                y += b.height + 4;
            }
            if (run.pending || run.changes) {
                const QRectF box(x, y, std::min(178., width), 30);
                pill(p, box, QColor("#414141"), 7, QColor("#555"));
                text(p, box, run.pending ? QStringLiteral("Review permission") : QStringLiteral("Review %1 changes").arg(run.changes), 12, QColor(cyan), Qt::AlignHCenter);
                actions_.append({box, index, run.pending ? "activity" : "changes"});
                y += 34;
            }
        }
        if (limit_ > 0) {
            const auto track = area.height();
            const auto thumb = std::max(20., track * track / (limit_ + track));
            const auto top = area.top() + (track - thumb) * (1. - double(offset_) / limit_);
            pill(p, {area.right() - 3, top, 3, thumb}, QColor("#5e5e5e"), 1);
        }
        p.restore();
    }
};
} // namespace shadcn::detail
