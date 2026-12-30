// SPDX-License-Identifier: MIT
// Native version of the supplied Agent Composer. World coordinates follow the
// original 1200 x 847 artboard; the inspector and HUD stay in viewport space.
#include <shadcn/agent_composer.hpp>
#include <shadcn/widgets.hpp>

#include "composer_inspector.hpp"
#include "composer_messages.hpp"
#include "composer_pickers.hpp"
#include "composer_effort.hpp"
#include "composer_stage.hpp"
#ifdef SHADCN_GPU_HOOKS
#include "gpu_path.hpp"
#endif

#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QScrollBar>
#include <QRegularExpression>
#include <QSettings>
#include <QJsonArray>
#include <QShortcut>
#include <QToolTip>
#include <QWheelEvent>
#include <array>
#include <cmath>
#include <utility>

static void initComposerAssets() { Q_INIT_RESOURCE(composer); }

namespace shadcn {
namespace {
using namespace detail::composer;

const QStringList capabilities{QStringLiteral("Workspace file discovery"), QStringLiteral("Text search & file reads"),
                               QStringLiteral("Proposed changes"), QStringLiteral("Approved test commands")};
const QStringList capabilityMarks{"bookmark", "document", "image", "check"};
const QStringList roleMarks{"layers", "box", "search", "check", "image"};
const QList<QStringList> teams{{"Builder"}, {"Explorer", "Builder"}, {"Explorer", "Builder", "Reviewer"},
                               {"Planner", "Explorer", "Builder", "Reviewer"},
                               {"Planner", "Explorer", "Builder", "Tester", "Reviewer"}};

struct Worker {
    AgentComposer::Status status = AgentComposer::Status::Waiting;
    QString detail = QStringLiteral("Ready");
    QString output;
    bool expanded = false;
    double started = 0;
};

struct Target {
    QString action;
    QRectF rect;
    QString hint;
    int drag = -1;
};

// Colors and the dither artwork belong to this workspace, independently of
// the theme on the surrounding application.
QColor tone(const char* value) { return QColor(QLatin1String(value)); }

QStringList eventRoles(const QJsonValue& value) {
    QStringList result;
    for (const auto& item : value.toArray()) if (item.isString()) result.append(item.toString());
    return result;
}
} // namespace

struct AgentComposer::State : ConnectedLayout {
    explicit State(AgentComposer& owner) : q(owner), prompt(new QPlainTextEdit(&owner)),
        promptOpacity(new QGraphicsOpacityEffect(prompt)), inspector(new detail::ComposerInspector(owner)) {
        static const bool loaded = [] { initComposerAssets(); return true; }();
        Q_UNUSED(loaded);
        for (int i = 1; i <= 6; ++i) images.append(QImage(QStringLiteral(":/shadcn/composer/ref-%1.png").arg(i)));
        prompt->setObjectName("composerPrompt");
        prompt->setAccessibleName(tr("Prompt for agents"));
        prompt->setPlaceholderText(tr("Describe what you want built or changed…"));
        prompt->setTabChangesFocus(true);
        prompt->setFrameShape(QFrame::NoFrame);
        prompt->document()->setDocumentMargin(0);
        prompt->setStyleSheet("QPlainTextEdit{background:transparent;color:#e9e9e9;border:none;padding:0;"
                              "selection-background-color:#65898a;selection-color:white;}");
        prompt->viewport()->setAutoFillBackground(false);
        auto palette = prompt->palette();
        palette.setColor(QPalette::PlaceholderText, tone("#858585"));
        prompt->setPalette(palette);
        prompt->setGraphicsEffect(promptOpacity);
        clock.start();
        frames.setTimerType(Qt::PreciseTimer);
        frames.setInterval(16);
        toastExpiry.setSingleShot(true);
    }

    AgentComposer& q;
    QPlainTextEdit* prompt;
    QGraphicsOpacityEffect* promptOpacity;
    detail::ComposerInspector* inspector;
    QElapsedTimer clock;
    QTimer frames, toastExpiry;
    QList<QImage> images;
    QList<int> selected;
    QString workspace = QStringLiteral("workspace"), workspacePath, branch = QStringLiteral("no git");
    QStringList folders, folderFocus, skills;
    QHash<QString, QList<PickerRow>> choices;
    QHash<QString, QString> pickerErrors;
    detail::ComposerEffort effort;
    detail::ComposerMessages messages;
    ComposerPicker picker;
    QString slashQuery;
    int slashStart = -1;
    bool insertingSkill = false, effortDrag = false, restorePan = false;
    QPointF pickerPan;
    double skeletonUntil = 0, messageHeight = 0;
    int resizeIndex = -1;
    QSizeF resizeFrom;
    QString resizeEdge;
    QStringList models{QStringLiteral("Configure model")};
    QString model = models.first(), mode = QStringLiteral("Build");
    QStringList roles = teams.at(2);
    QList<Worker> workers{Worker{}, Worker{}, Worker{}};
    QString promptText, answer;
    QString runStatus = tr("No runs yet");
    bool busy = false, shortcuts = false, connected = false, simulated = false;
    bool initial = true, recentering = false;
    // Input and animation state for the active canvas.
    bool reduced = false, fitted = true, panelOpen = false;
    bool moving = false, panning = false;
    int drag = -1;
    QPointF down, original, pan;
    double scale = 1, time = 0, animateUntil = 0;
    QPointF fromPan, toPan;
    double fromZoom = 1, toZoom = 1, fitStart = -1000;
    QList<Target> targets;
    QHash<QString, Fade> fades;
    QString hovered, hoveredCard, pressed, focus, toast;
    double panelAt = -1000, panelFrom = 0, panelOpacityFrom = 0;
    double transition(double duration) const { return reduced ? 0. : duration; }
    int lastCard() const { return FirstAgent + static_cast<int>(roles.size()); }
    double now() const { return static_cast<double>(clock.elapsed()); }
    QPointF viewport(QPointF point) const { return pan + scale * point; }
    QPointF world(QPointF pixel) const { return (pixel - pan) / scale; }
    QRectF worldBox(const QRectF& box) const { return {viewport(box.topLeft()), box.size() * scale}; }
    double amount(const QString& id) const { return fades.value(id).value(time); }
    void animate(double duration) {
        animateUntil = std::max(animateUntil, time + transition(duration));
        q.update();
    }
    void fade(const QString& id, bool on, double duration) {
        auto& f = fades[id];
        f.to(on ? 1. : 0., time, transition(duration));
        animate(duration);
    }
    void setMotion() {
        const auto* style = Style::resolve(q);
        reduced = (style && style->motion() == MotionPolicy::Reduced);
        if (reduced) {
            frames.stop();
            for (auto& f : fades) f.duration = 0;
            for (auto& item : blooms) item.set(item.open(), time, true);
            picker.bloom.set(picker.bloom.open(), time, true);
            settle(time, drag, true);
            if (fitStart >= 0) { pan = toPan; scale = toZoom; fitStart = -1000; }
            if (std::exchange(recentering, false)) emit q.replayFinished();
            syncPanel();
            placeEditor();
            q.update();
        } else if (q.isVisible()) frames.start();
    }
    double presence(int index) const {
        if (index == Prompt || index == Conversation) return 1.;
        return blooms.at(size_t(index)).fraction(time);
    }
    QRectF box(int index) const {
        const auto i = size_t(index);
        QRectF area(positions.at(i), sizes.at(i));
        if (index >= FirstAgent && index < lastCard() && workers.at(index - FirstAgent).expanded)
            area.setHeight(std::max(195., area.height()));
        if (index == Folders) area.setHeight(std::max(area.height(), 80. + 33. * double(folderFocus.size())));
        if (index == Skills) area.setHeight(std::max(area.height(), 48. + 33. * double(skills.size())));
        return area;
    }
    QTransform pose(int index) const {
        const auto pt = positions.at(size_t(index));
        return QTransform::fromTranslate(pt.x(), pt.y());
    }
    QRectF editorRect() const {
        const auto cardRect = box(Prompt);
        return cardRect.adjusted(20, 53, -20, -69);
    }
    QRectF effortRect() const { return {box(Prompt).right() - 114, box(Prompt).y() + 8, 98, 24}; }
    QRectF threadRect() const {
        const auto c = box(Prompt);
        const double bottom = (picker.bloom.open() && picker.above() ? picker.rect.top() : c.top()) - 14;
        const double height = std::max(90., messageHeight > 0 ? messageHeight : bottom - 10);
        return {c.left(), bottom - height, c.width(), height};
    }
    void positionPicker() {
        if (picker.kind.isEmpty()) return;
        double leftmost = box(Prompt).left();
        for (int i : order) if (blooms.at(size_t(i)).open()) leftmost = std::min(leftmost, box(i).left());
        picker.layout(box(Prompt), box(Repo), box(Folders), 52 + 33. * std::max(1, int(folderFocus.size())), leftmost);
    }
    void layoutCards(bool instant = false) {
        time = now();
        const bool snap = instant || initial || reduced;
        const auto show = [&](int i, bool visible) {
            auto& bloom = blooms.at(size_t(i));
            if (visible && !bloom.open()) positions.at(size_t(i)) = destinations.at(size_t(i));
            bloom.set(visible, time, snap);
        };
        const auto c = box(Prompt);
        const auto home = cards[Prompt].bounds;
        const auto wanted = [&](int i) {
            return i == Repo ? workspaceShown : i == Folders ? foldersShown :
                   i == Skills ? !skills.isEmpty() : !selected.isEmpty();
        };
        double total = -12;
        for (int i : order) if (wanted(i)) total += box(i).height() + 12;
        double y = std::round(c.center().y() - total / 2);
        for (int i : order) {
            const auto idx = size_t(i);
            if (wanted(i)) {
                destinations[idx] = {cards[idx].bounds.x() + c.x() - home.x(), y};
                y += box(i).height() + 12;
            }
            show(i, wanted(i));
        }
        positionPicker();
        const bool below = picker.bloom.open() && picker.below();
        destinations[Research] = {c.left(), below ? picker.rect.bottom() + 26 : c.bottom() + 26};
        show(Research, context);
        for (int i = FirstAgent; i < int(cards.size()); ++i) {
            const auto pt = cards[size_t(i)].bounds.topLeft();
            destinations[size_t(i)] = pt + QPointF(c.right() - home.right(), c.center().y() - home.center().y());
            show(i, i < lastCard());
        }
        settle(time, drag, snap || drag == Prompt || resizeIndex == Prompt);
        positionPicker();
        messages.setWorkspace(workspace + "/" + branch);
        animate(390);
    }
    void placeEditor() {
        const auto visible = presence(Prompt);
        const auto rect = worldBox(editorRect());
        const bool onScreen = visible > .01 && rect.intersects(q.rect());
        prompt->setVisible(onScreen);
        if (!onScreen) return;
        auto f = q.font();
        f.setPixelSize(std::max(4, qRound(12.4 * scale)));
        f.setWeight(QFont::Normal);
        if (prompt->font() != f) prompt->setFont(f);
        promptOpacity->setOpacity(visible);
        prompt->setGeometry(rect.toRect());
        if (shortcuts) prompt->hide();
    }
    void fit(bool animated) {
        const double bottom = roles.size() == 5 ? 965. : 847.;
        double target = std::min({q.width() / 1200., q.height() / bottom, 1.65});
        if (q.width() < 750) target *= .96;
        target = std::max(target, .05);
        const QPointF center((q.width() - 1200 * target) / 2, (q.height() - bottom * target) / 2);
        fitted = true;
        if (animated && !reduced && q.isVisible()) {
            fromZoom = scale;
            fromPan = pan;
            toZoom = target;
            toPan = center;
            fitStart = now();
        } else {
            fitStart = -1000;
            pan = center;
            scale = target;
            placeEditor();
            emit q.zoomChanged(scale);
        }
        q.update();
    }
    void zoomAt(double target, QPointF at) {
        if (!std::isfinite(target)) return;
        fitted = false;
        fitStart = -1000;
        const auto anchor = world(at);
        scale = std::clamp(target, .33, 2.5);
        pan = at - scale * anchor;
        placeEditor();
        q.update();
        emit q.zoomChanged(scale);
    }
    void focusPrompt() {
        if (scale < .62 || !q.rect().contains(worldBox(box(Prompt)).toRect())) {
            fitted = false;
            fitStart = -1000;
            scale = std::clamp((q.width() - 16) / 422., .56, 1.);
            pan = QPointF(q.width() / 2., q.height() * .47) - scale * box(Prompt).center();
            placeEditor();
            q.update();
            emit q.zoomChanged(scale);
        }
        prompt->setFocus(Qt::OtherFocusReason);
    }
    double panelFraction(bool opacity) const {
        if (reduced) return panelOpen ? 1 : 0;
        const double fraction = opacity ? clamp((time - panelAt) / 250.) : slide((time - panelAt) / 350.);
        return std::lerp(opacity ? panelOpacityFrom : panelFrom, panelOpen ? 1. : 0., fraction);
    }
    void syncPanel() {
        if (inspector->isHidden()) return;
        if (!panelOpen && (reduced || time - panelAt >= 350)) inspector->hide();
        else inspector->setProgress(panelFraction(false), panelFraction(true));
    }
    void togglePanel(bool open) {
        time = now();
        if (panelOpen != open) {
            panelFrom = panelFraction(false);
            panelOpacityFrom = panelFraction(true);
            panelAt = time;
            panelOpen = open;
            animate(350);
        }
        syncPanel();
    }
    void tick() {
        // Paint the end state even when a slow frame steps past the deadline.
        const bool finishing = time < animateUntil;
        time = now();
        bool all = finishing || time <= animateUntil;
        if (fitStart >= 0) {
            const auto t = recenter((time - fitStart) / 350.);
            pan = fromPan + t * (toPan - fromPan);
            scale = std::lerp(fromZoom, toZoom, t);
            if (time >= fitStart + 350) {
                fitStart = -1000;
                emit q.zoomChanged(scale);
                if (std::exchange(recentering, false)) emit q.replayFinished();
            }
            all = true;
        }
        all = settle(time, drag, false) || all;
        if (all) { positionPicker(); placeEditor(); syncPanel(); }
        const bool meter = effort.tick(time, hovered == "effort-label", effortDrag, busy, reduced);
        if (busy || all) q.update();
        else if (meter) q.update(worldBox(box(Prompt)).toAlignedRect());
    }

    // Rebuild the hit regions with the same transform that draws the cards.
    // The last drawn item wins if the user has moved two cards over one another.
    void hit(QPainter& p, const QString& id, const QRectF& r, const QString& hint = {}, int dragId = -1) {
        const auto transform = p.worldTransform();
        targets.append({id, transform.mapRect(r), hint, dragId});
        if (!focus.isEmpty() && focus == id && q.hasFocus()) {
            p.save();
            pill(p, r.adjusted(-1, -1, 1, 1), Qt::transparent, 6, tone(cyan));
            p.restore();
        }
    }
    Target at(QPointF pixel) const {
        for (auto i = targets.crbegin(); i != targets.crend(); ++i) if (i->rect.contains(pixel)) return *i;
        return {};
    }
    void hoverAt(const Target& target) {
        QString nextCard;
        for (int i = lastCard() - 1; i >= Repo && !target.action.isEmpty(); --i) {
            if (presence(i) < 1.) continue;
            if (box(i).contains(world(target.rect.center()))) {
                nextCard = "card-" + cards.at(size_t(i)).id;
                break;
            }
        }
        if (nextCard != hoveredCard) {
            if (!hoveredCard.isEmpty()) fade(hoveredCard, false, 200);
            hoveredCard = nextCard;
            if (!hoveredCard.isEmpty()) fade(hoveredCard, true, 200);
        }
        if (hovered == target.action) return;
        time = now();
        if (!hovered.isEmpty() && !hovered.startsWith("card-")) fade(hovered, false, 160);
        hovered = target.action;
        if (!hovered.isEmpty() && !hovered.startsWith("card-"))
            fade(hovered, true, hovered == "send" ? 130 : hovered.startsWith("ref-") ? 140 : 160);
        fade("hud", hovered.startsWith("hud-"), 180);
        q.setCursor(hovered.isEmpty() || target.drag >= 0 ? Qt::OpenHandCursor : Qt::PointingHandCursor);
    }
    template<class Link> void forEachLink(Link link) const {
        const auto c = box(Prompt);
        const auto connectLeft = [&](int i, double offset, double to) {
            if (presence(i) <= 0.) return;
            const auto r = box(i);
            link({r.right(), r.top() + offset}, {c.left(), c.top() + to}, false, 0, 0);
        };
        connectLeft(Repo, 66.5, 64.5);
        connectLeft(Folders, 78.5, 98.5);
        connectLeft(Skills, 49.5, 98.5);
        connectLeft(Refs, 72.5, 127.5);
        if (presence(Research) > 0) {
            const auto r = box(Research);
            link({r.x() + 88, r.y()}, {c.x() + 88, c.bottom()}, true, 0, 0);
        }
        const double sockets[]{57.5, 97.5, 134.5};
        for (int i = 0; i < 5; ++i) {
            if (presence(FirstAgent + i) <= 0.) continue;
            const auto agent = box(FirstAgent + i);
            link({c.right(), c.y() + sockets[std::min(2, i)]}, {agent.left(), agent.y() + 58.5},
                 false, amount("run"), reduced ? .65 : wave(time, 3800));
        }
    }
    void drawLinks(QPainter& p) const {
        forEachLink([&](QPointF a, QPointF b, bool vertical, double activity, double phase) {
            wire(p, a, b, vertical, activity, phase);
        });
    }

    // Cards that overlap, move above other content or reveal through a changing
    // clip stay in the foreground to retain the original paint and hit order.
    bool isolated(int index) const {
        if (index == drag || presence(index) < 1.) return false;
        const auto rect = box(index).adjusted(-10, -10, 10, 10);
        if (rect.intersects(threadRect())) return false;
        for (int i = Repo; i < lastCard(); ++i)
            if (i != index && presence(i) > 0 && rect.intersects(box(i))) return false;
        return true;
    }

    QColor cardColor(int index, double hover) const {
        return mix(tone(index == Prompt ? "#404040" : card), tone("#454545"), hover);
    }
    QColor cardBorder(int index) const {
        const bool active = index >= FirstAgent && index < lastCard() && workers.at(index - FirstAgent).status == Status::Active;
        return active ? QColor(105, 153, 154, 110) : QColor(255, 255, 255, 6);
    }
#ifdef SHADCN_GPU_HOOKS
    void drawBackground(cpp3::ui::Frame& frame) const {
        using detail::gpu::rgba;
        frame.rectangle({0, 0, float(q.width()), float(q.height())}, 0, rgba(tone(background)));
        forEachLink([&](QPointF a, QPointF b, bool vertical, double activity, double phase) {
            const detail::gpu::Path route(wirePath(a, b, vertical));
            route.draw(frame, pan + QPointF(0, scale), scale, 7.5 * scale, tone("#202020"));
            route.draw(frame, pan, scale, 7.5 * scale, wireColor(activity, phase));
        });
        for (int i = Repo; i < lastCard(); ++i) {
            if (!isolated(i)) continue;
            const auto rect = box(i);
            const auto hover = amount("card-" + cards.at(size_t(i)).id);
            const auto spread = 6 + qRound(4 * hover);
            const auto shadowRect = worldBox(rect.translated(0, 3 + hover));
            frame.shadow(detail::gpu::box(shadowRect), float(11 * scale),
                         rgba(QColor(12, 12, 12, 40 + (spread - 6) * 9)), float((spread + 1) * scale));
            frame.rectangle(detail::gpu::box(worldBox(rect)), float((i == Prompt ? 12 : 11) * scale),
                            rgba(cardColor(i, hover)), rgba(cardBorder(i)), float(scale));
        }
    }
#endif
    void drawConversation(QPainter& p) {
        const auto area = threadRect();
        messages.paint(p, area, connected, simulated, time, reduced);
        if (messages.hasMessages()) hit(p, "messages", area);
        hit(p, "resize-thread", {area.left(), area.top(), area.width(), 6}, tr("Resize conversation"));
    }
    void drawPrompt(QPainter& p) {
        const auto size = box(Prompt).size();
        const auto w = size.width(), h = size.height();
        const QRectF label(w - 186, 8, 62, 24), track(w - 114, 8, 98, 24);
        effort.paint(p, {13, 6, 46, 26}, label, track);
        hit(p, "effort-label", label, tr("Change thinking effort"));
        hit(p, "effort", track.adjusted(-2, -2, 2, 2), tr("Drag to change thinking effort"));
        glyph(p, "sun", {70, 20}, tone("#e49970"), 16);
        const double badge = mode == "Build" ? 0. : 48.;
        const double available = std::max(32., label.left() - 86. - badge);
        text(p, {82, 0, available, 40}, model, 12, tone(ink));
        if (badge > 0) {
            pill(p, {label.left() - 51, 11, 45, 18}, tone("#4e5051"), 5);
            text(p, {label.left() - 51, 11, 45, 18}, mode, 10, tone("#b4dcf4"), Qt::AlignHCenter);
        }
        hit(p, "model", {62, 2, std::min(label.left() - 63, 30. + p.fontMetrics().horizontalAdvance(model) + badge), 35}, tr("Mode and model"));
        const QRectF fieldRect(8, 40, w - 16, h - 81);
        pill(p, fieldRect, tone("#373737"), 8);
        hit(p, "editor", fieldRect, tr("Prompt for agents"));
        const auto square = [&](const QString& id, const QString& mark, double x, double y, const QString& hint, bool active) {
            const QRectF r(x, y, 33, 31);
            pill(p, r, mix(tone(active ? "#455050" : "#3a3a3a"), tone("#505050"), amount(id)));
            icon(p, mark, x + 8.5, y + 7.5, tone(active ? cyan : "#ccc"), 16);
            hit(p, id, r, hint);
        };
        const double row = h - 37;
        square("mic", "mic", 10, h - 79, tr("Voice input"), false);
        square("refs", "image", 10, row, tr("Reference images"), !selected.isEmpty() || picker.kind == "refs");
        square("cards", "layers", 48, row, tr("Show or hide cards"), !workspaceShown || !foldersShown || !context);
        const QRectF contextBox(86, row + 2, 86, 27);
        pill(p, contextBox, mix(tone(context ? "#606060" : "#454545"), tone("#666"), amount("context")), 6);
        icon(p, "globe", 96, row + 9, tone("#ddd"), 13);
        text(p, {116, row + 2, 51, 27}, tr("Context"), 11, tone(context ? ink : muted));
        hit(p, "context", contextBox, tr("Toggle capabilities"));
        pill(p, {177, row + 2, 87, 27}, tone("#555"), 6);
        icon(p, "bot", 203, row + 9, tone("#ddd"), 13);
        pill(p, {222, row + 6, 16, 19}, tone("#494949"), 4);
        text(p, {222, row + 6, 16, 19}, QString::number(roles.size()), 10, tone(ink), Qt::AlignHCenter);
        for (const bool plus : {false, true}) {
            const bool allowed = !busy && (plus ? roles.size() < 5 : roles.size() > 1);
            const auto key = plus ? QStringLiteral("agentPlus") : QStringLiteral("agentMinus");
            const double x = plus ? 251 : 190;
            const double radius = 6.2 + (reduced ? 0 : .8 * amount(key));
            const auto center = QPointF(x, row + 15.5);
            p.setPen(Qt::NoPen);
            p.setBrush(tone(allowed ? "#dadada" : "#858585"));
            p.drawEllipse(center, radius, radius);
            p.setPen(QPen(tone("#454545"), 1.35, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(center - QPointF(3, 0), center + QPointF(3, 0));
            if (plus) p.drawLine(center - QPointF(0, 3), center + QPointF(0, 3));
            if (allowed) hit(p, key, {x - 12, row + 2, 24, 27}, plus ? tr("Add an agent") : tr("Remove an agent"));
        }
        auto send = QRectF(w - 39, h - 39, 34, 35).translated(0, reduced ? 0 : -2 * amount("send"));
        if (pressed == "send" && !reduced) send.adjust(1, 1, -1, -1);
        const auto fill = mix(tone("#f3f3f3"), tone("#db9d89"), amount("run"));
        pill(p, send, mix(fill, busy ? tone("#efbda8") : QColor(Qt::white), amount("send")));
        if (busy) pill(p, send.adjusted(10, 10, -10, -10), tone("#252525"), 2);
        else icon(p, "arrow-up", send.x() + 8.5, send.y() + 9, tone("#222"), 17);
        hit(p, "send", send, busy ? tr("Stop run") : tr("Run agents (Ctrl/Cmd+Enter)"));
    }
    void drawWorker(QPainter& p, int index) {
        const auto& agent = workers.at(index);
        const auto key = QStringLiteral("detail-%1").arg(index);
        header(p, "bot", tr("Agent %1").arg(index + 1), tone("#95d2d6"));
        const QRectF r(9, 39, 189, agent.expanded ? 147 : 64);
        pill(p, r, mix(tone(field), tone("#444"), amount(key)), 8);
        pill(p, {17, 48, 31, 31}, tone("#4f4f4f"), 6);
        icon(p, roleMarks.at(index), 23.5, 54.5, tone("#d4d4d4"), 18);
        text(p, {58, 47, 115, 16}, roles.at(index));
        text(p, {58, 66, 116, 15}, agent.detail, 11, tone(muted));
        if (agent.status == Status::Done) icon(p, "check", 177, 51, tone(cyan), 13);
        if (agent.status == Status::Failed) glyph(p, "circle-x", {183, 57}, tone("#db9d89"), 14);
        progress(p, time - agent.started, !reduced, agent.status);
        hit(p, key, r, tr("Expand %1").arg(roles.at(index)));
        if (agent.expanded) {
            p.fillRect(QRectF(17, 104, 173, 1), tone("#555"));
            paragraph(p, {20, 111, 164, 43}, agent.output.isEmpty() ? agent.detail : agent.output.right(200), 11, tone(muted));
            text(p, {20, 156, 164, 23}, tr("View activity ↗"), 11, tone(cyan));
            hit(p, "activity", {16, 153, 170, 29}, tr("View activity"));
        }
    }
    void drawResources(QPainter& p, int index) {
        const double w = box(index).width();
        if (index == Repo) {
            header(p, "github", tr("Workspace"), tone("#db8d8c"));
            pill(p, {9, 36, w - 18, 56}, mix(tone("#353535"), tone("#484848"), amount("repo")));
            text(p, {20, 44, w - 40, 19}, workspace, 12, tone(ink), Qt::AlignLeft, QFont::Medium);
            text(p, {20, 65, w - 40, 19}, tr("%1 files · local workspace").arg(fileCount), 11, tone(muted));
            pill(p, {9, 97, w - 18, 28}, mix(tone("#353535"), tone("#4e4e4e"), amount("branch")), 6);
            icon(p, "branch", 19, 104, tone("#78c98f"));
            text(p, {40, 97, w - 76, 28}, branch);
            glyph(p, "chevron-down", {w - 25, 111}, tone(muted), 12);
            hit(p, "repo", {9, 36, w - 18, 56}, tr("Choose workspace"));
            hit(p, "branch", {9, 97, w - 18, 28}, tr("Choose branch"));
        } else if (index == Folders || index == Skills) {
            const bool dirs = index == Folders;
            const auto& list = dirs ? folderFocus : skills;
            header(p, dirs ? "folder" : "layers", dirs ? tr("Folders") : tr("Skills"),
                   tone(dirs ? "#edc65d" : "#b883e3"), int(list.size()));
            if (dirs && list.isEmpty()) {
                pill(p, {9, 37, w - 18, 28}, tone(field));
                icon(p, "folder", 18, 44, tone("#8a7a4a"));
                text(p, {39, 37, w - 55, 28}, tr("Whole workspace"), 11, tone(muted));
            }
            for (int i = 0; i < list.size(); ++i) {
                const auto key = (dirs ? QStringLiteral("unfocus:") : QStringLiteral("detach:")) + list.at(i);
                const auto y = 37. + i * 33;
                const auto skill = skillInfo(list.at(i));
                pill(p, {9, y, w - 18, 28}, mix(tone(field), tone("#4c4c4c"), amount(key)));
                icon(p, dirs ? "folder" : skill.icon, 18, y + 7, dirs ? tone("#edc65d") : skill.color);
                text(p, {39, y, w - 77, 28}, dirs ? list.at(i) : skill.label);
                glyph(p, "x", {w - 23, y + 14}, tone(muted), 12);
                hit(p, key, {w - 35, y, 26, 28}, tr("Remove %1").arg(list.at(i)));
            }
            if (dirs) {
                const double y = 38. + 33. * std::max(1, int(folderFocus.size()));
                icon(p, "plus-circle", 19, y + 7, tone(muted));
                text(p, {40, y, w - 53, 28}, tr("Add folder"), 12, tone(muted));
                hit(p, "folders", {9, y, w - 18, 28}, tr("Folders in context"));
            }
        } else if (index == Refs) {
            header(p, "image", tr("References"), tone("#88b6ec"), int(selected.size()));
            const double side = (w - 28) / 3;
            for (int i = 0; i <= selected.size() && i < 5; ++i) {
                const auto key = i == selected.size() ? QStringLiteral("refs") : QStringLiteral("detach-ref:%1").arg(selected.at(i));
                const auto hover = amount(key);
                const QRectF r(9 + (side + 5) * (i % 3), 37 + 65. * (i / 3) - (reduced ? 0 : hover * 2), side, 60);
                if (i == selected.size()) {
                    pill(p, r, tone(field), 6, tone("#555"));
                    glyph(p, "plus", r.center(), tone(muted), 16);
                    hit(p, key, r, tr("Choose images"));
                } else {
                    image(p, r, images.at(selected.at(i)), hover);
                    if (hover > 0) glyph(p, "x", r.topRight() + QPointF(-10, 10), Qt::white, 12);
                    hit(p, key, r, tr("Remove reference"));
                }
            }
        } else if (index == Research) {
            header(p, "globe", tr("Capabilities"), tone("#a7d9f5"), int(capabilities.size()));
            for (int i = 0; i < capabilities.size(); ++i) {
                const auto key = QStringLiteral("cap-%1").arg(i);
                const double y = 39. + i * 31;
                pill(p, {9, y, w - 18, 27}, mix(tone(field), tone("#4c4c4c"), amount(key)));
                if (!reduced && time < skeletonUntil) {
                    pill(p, {18, y + 8, (w - 46) * (.52 + .19 * wave(time + i * 75, 500)), 10}, tone("#505050"), 4);
                    continue;
                }
                pill(p, {17, y + 4, 18, 19}, tone("#455159"), 5);
                icon(p, capabilityMarks.at(i), 20.5, y + 8, tone("#a9d1f4"), 11);
                text(p, {42, y, w - 60, 27}, capabilities.at(i), 11);
                hit(p, key, {9, y, w - 18, 27}, capabilities.at(i));
            }
        }
    }
    void drawCard(QPainter& p, int index, bool gpu) {
        const double t = presence(index);
        if (t <= 0.) return;
        p.save();
        p.setWorldTransform(pose(index), true);
        const auto name = cards.at(size_t(index)).id;
        const auto bounds = QRectF(QPointF{}, box(index).size());
        const auto& bloom = blooms.at(size_t(index));
        const bool agent = index >= FirstAgent;
        const auto anchor = index == Research ? QPointF(88, 0) : QPointF(agent ? 0 : bounds.width(), agent ? 58.5 : index == Skills ? 49.5 : 66.5);
        bloom.clip(p, bounds.adjusted(-12, -12, 12, 12), anchor, time);
        const bool painted = gpu && isolated(index);
        const auto hover = amount("card-" + name);
        const auto color = cardColor(index, hover);
        if (!painted) shadow(p, bounds, hover, drag == index && moving);
        if (index == Prompt) {
            for (const int y : {52, 86, 115}) pill(p, {-9, double(y), 19, 23}, color, 10);
            for (const int y : {45, 85, 122}) pill(p, {bounds.right() - 10, double(y), 19, 23}, color, 10);
            pill(p, {79, bounds.bottom() - 6, 22, 15}, color, 8);
        } else if (index == Research) pill(p, {75, -9, 23, 19}, color, 9);
        else if (agent) pill(p, {-9, 46, 19, 23}, color, 10);
        else {
            const int y = index == Folders ? 66 : index == Skills ? 37 : index == Refs ? 60 : 54;
            pill(p, {bounds.right() - 10, double(y), 19, 23}, color, 10);
        }
        if (!painted) pill(p, bounds, color, index == Prompt ? 12 : 11, cardBorder(index));
        if (!bloom.open() || (agent && index >= lastCard())) { p.restore(); return; }
        hit(p, "card-" + name, bounds);
        hit(p, "drag-" + name, {0, 0, bounds.width(), 36}, tr("Drag to rearrange"), index);
        if (index == Prompt) drawPrompt(p);
        else if (agent) drawWorker(p, index - FirstAgent);
        else drawResources(p, index);
        if (index != Prompt) {
            const auto key = agent ? QStringLiteral("remove-%1").arg(index - FirstAgent) : "close:" + name;
            const auto hint = agent ? tr("Remove agent %1").arg(index - FirstAgent + 1) : tr("Close %1").arg(name);
            const QRectF close(agent ? bounds.width() + 10 : -28, agent ? 27 : 23, 17, 17);
            closeMark(p, close, amount(key));
            hit(p, key, close.adjusted(-3, -3, 3, 3), hint);
        }
        const auto slot = QString::number(index);
        hit(p, "resize-e:" + slot, {bounds.width() - 3, 5, 6, bounds.height() - 14}, tr("Resize card"));
        hit(p, "resize-s:" + slot, {6, bounds.height() - 3, bounds.width() - 16, 6}, tr("Resize card"));
        hit(p, "resize-se:" + slot, {bounds.width() - 9, bounds.height() - 9, 12, 12}, tr("Resize card"));
        p.restore();
    }
    void drawHud(QPainter& p) {
        const int w = q.width(), h = q.height();
        const bool small = w <= 650;
        const double top = small ? 8 : 14;
        const double left = small ? 9 : 15;
        glyph(p, "sparkles", {left + 12, top + 17}, tone(cyan), 21);
        if (w > 365) text(p, {left + 30, top, 126, 34}, tr("Agent Composer"), 14, tone(ink), Qt::AlignLeft, QFont::DemiBold);
        if (w > 900) text(p, {left + 160, top, 83, 34}, tr("WORKSPACE"), 9, tone(muted), Qt::AlignLeft, QFont::Medium);
        double x = w - left;
        const auto topButton = [&](const QString& id, const QString& title, const QString& mark, int width) {
            x -= width;
            const QRectF r(x, top, width, 34);
            pill(p, r, mix(QColor(55, 55, 55, 237), tone("#474747"), amount(id)), 8, tone("#4d4d4d"));
            glyph(p, mark, {x + 17, top + 17}, id == "settings" ? tone(cyan) : tone("#ccc"), 13);
            if (width > 35) text(p, {x + 30, top, width - 37., 34}, title, 11, tone("#ddd"));
            hit(p, id, r, title);
            x -= 8;
        };
        topButton("settings", tr("Settings"), "circle-dot", small ? 34 : 87);
        const auto changes = inspector->changes.size();
        topButton("activity", changes ? tr("Activity · %1").arg(changes) : tr("Activity"), "list-todo", changes ? 106 : 85);
        topButton("workspace", workspace, "folder", small ? 34 : 118);
        if (!small && busy) text(p, {x - 116, top, 111, 34}, tr("Agents running"), 11, tone(cyan), Qt::AlignRight);
        const auto baseX = w - 19. - 5 * 35. - 54.;
        const auto baseY = h - 47.;
        p.save();
        p.setOpacity(.30 + .70 * amount("hud"));
        const QStringList keys{"replay", "out", "readout", "in", "fit", "help"};
        const QStringList marks{"retry", "minus", {}, "plus", "panel-top", {}};
        const QStringList names{tr("Recenter canvas"), tr("Zoom out"), tr("Fit canvas"), tr("Zoom in"), tr("Fit canvas"), tr("Keyboard shortcuts")};
        x = baseX;
        for (int i = 0; i < keys.size(); ++i) {
            const auto id = "hud-" + keys.at(i);
            const QRectF r(x, baseY, i == 2 ? 48. : 29., 29);
            pill(p, r, mix(tone("#383838"), tone("#505050"), amount(id)), 7, tone("#555"));
            if (i == 2 || i == 5) text(p, r, i == 2 ? QString::number(qRound(100 * scale)) + "%" : QString("?"), 12, tone(ink), Qt::AlignHCenter);
            else glyph(p, marks.at(i), r.center(), tone(ink), 15);
            hit(p, id, r, names.at(i));
            x += r.width() + 6;
        }
        p.restore();
        if (w > 660) {
            p.save();
            p.setOpacity(.8 * amount("help"));
            text(p, {18, h - 41., 410, 25}, tr("Drag cards to rearrange · Scroll to zoom · Drag the canvas to pan"), 11, tone(muted));
            p.restore();
        }
        if (const auto visibility = amount("toast"); visibility > 0) {
            const double tw = std::min(460., w - 32.);
            p.save();
            p.setOpacity(visibility);
            QRectF r((w - tw) / 2, h - 101. + 10 * (1 - visibility), tw, 40);
            pill(p, r, tone("#424242"), 8, tone("#565656"));
            text(p, r.adjusted(12, 0, -12, 0), toast, 12, tone(ink), Qt::AlignHCenter);
            p.restore();
        }
        if (shortcuts) {
            p.fillRect(q.rect(), QColor(18, 18, 18, 160));
            const double width = std::min(w - 24., 380.);
            const QRectF shell((w - width) / 2, (h - 274.) / 2, width, 274);
            pill(p, shell, tone("#353535"), 14, tone("#535353"));
            text(p, shell.adjusted(18, 13, -18, -222), tr("Canvas shortcuts"), 16, tone(ink), Qt::AlignLeft, QFont::DemiBold);
            const QStringList labels{tr("Pan"), tr("Zoom"), tr("Fit canvas"), tr("Recenter canvas"), tr("Run prompt"), tr("Close")};
            const QStringList values{tr("Drag background"), tr("Scroll / + / −"), "F", "R", tr("Ctrl/Cmd + Enter"), tr("Esc")};
            for (int i = 0; i < labels.size(); ++i) {
                const QRectF r(shell.x() + 18, shell.y() + 55 + i * 33, width - 36, 29);
                text(p, r, labels.at(i));
                text(p, r, values.at(i), 11, tone(cyan), Qt::AlignRight);
            }
        }
    }
    int fileCount = 0;
    QString openPickerName() const { return picker.bloom.open() ? picker.kind : QString{}; }
    PickerRow skillInfo(const QString& id) const {
        const auto catalog = choices.value("skills");
        for (const auto& item : catalog) if (item.id == id) return item;
        return {id, id, "layers", {}, tone("#b883e3"), false};
    }
    void ensurePickerVisible() {
        if (!picker.bloom.open()) return;
        const auto r = worldBox(picker.rect);
        const auto x = r.left() < 16 ? 16 - r.left() : std::min(0., q.width() - 16. - r.right());
        const auto y = r.top() < 60 ? 60 - r.top() : std::min(0., q.height() - 16. - r.bottom());
        if (qFuzzyIsNull(x) && qFuzzyIsNull(y)) return;
        if (!restorePan) pickerPan = pan;
        restorePan = true;
        fitStart = -1000;
        pan += QPointF(x, y);
        placeEditor();
    }
    void refreshPicker() {
        if (!picker.bloom.open()) return;
        const auto kind = picker.kind;
        picker.rows.clear();
        picker.title.clear();
        picker.error = pickerErrors.value(kind);
        auto add = [&](const QString& id, const QString& label, const QString& mark, const QColor& color, bool on, const QString& tip = {}) {
            picker.rows.append({id, label, mark, tip, color, on});
        };
        if (kind == "cards") {
            picker.title = tr("Show on canvas");
            add("repo", tr("Workspace"), "github", tone("#db8d8c"), workspaceShown);
            add("folders", tr("Folders"), "folder", tone("#efc55b"), foldersShown);
            add("context", tr("Capabilities"), "globe", tone("#a7d9f5"), context);
        } else if (kind == "refs") {
            for (int i = 0; i < images.size(); ++i)
                add(QString::number(i), tr("Reference %1").arg(i + 1), {}, {}, selected.contains(i));
            add("upload", tr("Upload"), "plus-circle", {}, false);
        } else if (kind == "folders") {
            picker.title = tr("Folders in context");
            for (const auto& path : std::as_const(folders)) {
                if (picker.rows.size() >= 80) break;
                add(path, path, "folder", tone("#efc55b"), folderFocus.contains(path));
            }
            if (folders.isEmpty()) picker.error = tr("No folders in this workspace");
        } else if (kind == "slash") {
            const auto catalog = choices.value("skills");
            for (bool prefix : {true, false}) for (const auto& item : catalog) {
                if (item.label.startsWith(slashQuery, Qt::CaseInsensitive) != prefix) continue;
                if (!prefix && !item.label.contains(slashQuery, Qt::CaseInsensitive) &&
                    !item.hint.contains(slashQuery, Qt::CaseInsensitive)) continue;
                add(item.id, "/" + item.label, item.icon, item.color, skills.contains(item.id), item.hint);
            }
            if (picker.rows.isEmpty()) { closePicker(); return; }
        } else if (kind == "model") {
            picker.title = tr("Model");
            for (const auto& id : std::as_const(models)) add(id, id, {}, {}, id == model);
        } else {
            picker.title = kind == "repo" ? tr("Workspaces") : tr("Branches");
            picker.rows = choices.value(kind);
            for (auto& row : picker.rows) {
                row.icon = kind == "repo" ? "github" : "branch";
                row.color = tone(kind == "repo" ? "#db8d8c" : "#78c98f");
            }
        }
        if (picker.active >= 0 && !picker.rows.isEmpty()) picker.scrollTo(std::min(picker.active, int(picker.rows.size()) - 1));
        else picker.first = 0;
        layoutCards();
        ensurePickerVisible();
    }
    void closePicker() {
        if (!picker.bloom.open()) return;
        time = now();
        picker.bloom.set(false, time, reduced);
        if (restorePan) { pan = pickerPan; restorePan = false; placeEditor(); }
        focus.clear();
        layoutCards();
    }
    void openPicker(const QString& kind) {
        if (kind == openPickerName()) { closePicker(); return; }
        closePicker();
        time = now();
        picker = {};
        picker.kind = kind;
        picker.bloom.set(true, time, reduced);
        if (kind == "slash") picker.active = 0;
        refreshPicker();
        if (kind == "repo" || kind == "model" || kind == "folders" || kind == "branch") emit q.pickerRequested(kind);
    }
    void syncSlash() {
        if (insertingSkill) return;
        const auto cursor = prompt->textCursor();
        const auto input = prompt->toPlainText().left(cursor.position());
        static const QRegularExpression pattern(QStringLiteral(R"((?:^|\s)/([\w-]*)$)"));
        const auto match = pattern.match(input);
        if (!match.hasMatch() || cursor.hasSelection()) {
            slashStart = -1;
            if (openPickerName() == "slash") closePicker();
            return;
        }
        const bool pending = slashStart >= 0;
        slashStart = int(match.capturedStart(1)) - 1;
        slashQuery = match.captured(1).toLower();
        if (openPickerName() == "slash") { picker.active = 0; refreshPicker(); }
        else if (!choices.value("skills").isEmpty()) openPicker("slash");
        else if (!pending) emit q.pickerRequested("skills");
    }
    void toggleContext() {
        context = !context;
        time = now();
        skeletonUntil = context && !reduced ? time + 520 : 0;
        layoutCards();
        if (context) animate(530);
        if (openPickerName() == "cards") refreshPicker();
    }
    void toggleCard(const QString& id) {
        if (id == "context" || id == "research") return toggleContext();
        if (id == "repo") workspaceShown = !workspaceShown;
        else if (id == "folders") {
            foldersShown = !foldersShown;
            if (!foldersShown) folderFocus.clear();
        } else if (id == "skills") skills.clear();
        else if (id == "refs") { selected.clear(); emit q.referencesChanged(); }
        else return;
        savePreferences();
        layoutCards();
        if (openPickerName() == "cards") refreshPicker();
    }
    void selectRow(int n) {
        if (!picker.bloom.open() || n < 0 || n >= picker.rows.size()) return;
        const auto row = picker.rows.at(n);
        const auto kind = picker.kind;
        if (kind == "cards") return toggleCard(row.id);
        if (kind == "folders") {
            if (!folderFocus.removeOne(row.id) && folderFocus.size() < 12) folderFocus.append(row.id);
            return refreshPicker();
        }
        if (kind == "refs") {
            if (row.id == "upload") { emit q.imageRequested(); return; }
            const auto i = row.id.toInt();
            if (!selected.removeOne(i)) {
                if (selected.size() >= 4) { q.notify(tr("Up to 4 references per run")); return; }
                selected.append(i);
            }
            refreshPicker();
            emit q.referencesChanged();
            return;
        }
        if (kind == "slash") {
            auto cursor = prompt->textCursor();
            if (slashStart < 0 || cursor.position() < slashStart) return closePicker();
            insertingSkill = true;
            cursor.setPosition(slashStart, QTextCursor::KeepAnchor);
            cursor.insertText("/" + row.id + " ");
            prompt->setTextCursor(cursor);
            if (!skills.contains(row.id)) skills.append(row.id);
            slashStart = -1;
            closePicker();
            prompt->setFocus(Qt::OtherFocusReason);
            insertingSkill = false;
            return;
        }
        closePicker();
        if (!row.selected && !busy) emit q.choiceRequested(kind, row.id);
    }
    bool pickerKey(const QKeyEvent& event) {
        if (!picker.bloom.open()) return false;
        if (event.key() == Qt::Key_Escape) { closePicker(); return true; }
        if (event.modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)) return false;
        const bool up = event.key() == Qt::Key_Up;
        if (up || event.key() == Qt::Key_Down) {
            picker.scrollTo(up ? (picker.active < 0 ? -1 : picker.active - 1) : picker.active + 1);
            q.update();
            return true;
        }
        if (event.key() == Qt::Key_Return || event.key() == Qt::Key_Enter ||
            (picker.kind == "slash" && event.key() == Qt::Key_Tab && !event.modifiers())) {
            selectRow(std::max(0, picker.active));
            return true;
        }
        return false;
    }
    void adjustEffort(QPointF point) {
        const auto area = effortRect();
        effort.setPosition((world(point).x() - area.left() - 6.) / (area.width() - 12.));
        effort.tick(now(), false, effortDrag, busy, reduced);
        q.update();
    }
    void activate(const QString& key) {
        if (key == "send") { if (busy) q.stop(); else q.submit(); }
        else if (key == "editor") focusPrompt();
        else if (key == "settings" || key == "workspace" || key == "picker-settings") {
            closePicker();
            emit q.settingsRequested();
        } else if (key == "model" || key == "cards" || key == "repo" || key == "refs" || key == "folders" || key == "branch") {
            openPicker(key);
        } else if (key.startsWith("pick:")) selectRow(key.mid(5).toInt());
        else if (key.startsWith("mode:")) { mode = key.mid(5); q.update(); }
        else if (key == "context") toggleContext();
        else if (key == "effort-label") {
            effort.step(1);
            effort.tick(now(), true, false, busy, reduced);
        } else if (key == "activity" || key.startsWith("cap-")) q.showInspector();
        else if (key == "mic") {
            if (q.isSignalConnected(QMetaMethod::fromSignal(&AgentComposer::voiceRequested))) emit q.voiceRequested();
            else q.notify(tr("Voice input requires a connected speech provider."));
        } else if (key == "messages") {
            const auto action = messages.click(world(down));
            if (action == "activity") q.showInspector();
            else if (action == "changes") q.showInspector(Panel::Changes);
        } else if (key.startsWith("close:")) toggleCard(key.mid(6));
        else if (key.startsWith("unfocus:")) {
            folderFocus.removeAll(key.mid(8));
            layoutCards();
            refreshPicker();
        } else if (key.startsWith("detach:")) {
            skills.removeAll(key.mid(7));
            layoutCards();
        } else if (key.startsWith("detach-ref:")) {
            if (selected.removeOne(key.mid(11).toInt())) {
                layoutCards();
                refreshPicker();
                emit q.referencesChanged();
            }
        } else if (!busy && (key == "agentPlus" || key == "agentMinus" || key.startsWith("remove-"))) {
            const int desired = int(roles.size()) + (key == "agentPlus" ? 1 : -1);
            if (desired >= 1 && desired <= teams.size()) q.setRoles(teams.at(desired - 1));
            else q.notify(tr("Keep at least one agent"));
        } else if (key.startsWith("detail-")) {
            const int index = key.mid(7).toInt();
            if (index >= 0 && index < workers.size()) workers[index].expanded = !workers.at(index).expanded;
        } else if (key == "hud-replay") q.replay();
        else if (key == "hud-in") q.setZoom(scale * 1.15);
        else if (key == "hud-out") q.setZoom(scale / 1.15);
        else if (key == "hud-fit" || key == "hud-readout") q.fitView();
        else if (key == "hud-help") { q.closeInspector(); shortcuts = true; placeEditor(); }
        q.update();
    }
    void setBusy(bool value) {
        if (busy == value) return;
        busy = value;
        time = now();
        fade("run", value, 200);
        if (!value) inspector->clearDecisions();
        emit q.runningChanged(value);
        inspector->refresh();
    }
};

AgentComposer::AgentComposer(QWidget* parent) : QWidget(parent), d(std::make_unique<State>(*this)) {
    setAccessibleName(tr("Agent Composer"));
    setAccessibleDescription(tr("Drag the cards or background. Press F to fit, R to recenter, Ctrl/Cmd+Enter to run."));
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::OpenHandCursor);
    setAttribute(Qt::WA_OpaquePaintEvent);
#ifdef SHADCN_GPU_HOOKS
    detail::gpu::add(*this, detail::gpu::Kind::Composer,
                     [this](cpp3::ui::Frame& frame) { d->drawBackground(frame); },
                     [this](QPainter& painter) { paintContent(painter, true); });
#endif
    d->prompt->installEventFilter(this);
    d->prompt->viewport()->installEventFilter(this);
    connect(d->prompt, &QPlainTextEdit::textChanged, this, [this] { d->syncSlash(); });
    connect(d->prompt, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        if (d->prompt->hasFocus()) d->syncSlash();
    });
    connect(&d->frames, &QTimer::timeout, this, [this] { d->tick(); });
    connect(&d->toastExpiry, &QTimer::timeout, this, [this] { d->time = d->now(); d->fade("toast", false, 200); });
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, [this] {
        if (d->picker.bloom.open()) { d->closePicker(); return; }
        if (d->shortcuts) d->shortcuts = false;
        else if (inspectorVisible()) closeInspector();
        setFocus();
        d->placeEditor();
        update();
    });
}
AgentComposer::~AgentComposer() = default;
QSize AgentComposer::sizeHint() const { return {1200, 847}; }
QSize AgentComposer::minimumSizeHint() const { return {250, 310}; }
QPlainTextEdit& AgentComposer::editor() const { return *d->prompt; }
QString AgentComposer::model() const { return d->model; }
QString AgentComposer::mode() const { return d->mode; }
QStringList AgentComposer::roles() const { return d->roles; }
bool AgentComposer::running() const { return d->busy; }
bool AgentComposer::inspectorVisible() const { return d->panelOpen; }
AgentComposer::Panel AgentComposer::panel() const { return d->inspector->current; }
double AgentComposer::zoom() const { return d->scale; }
QPointF AgentComposer::cardPosition(const QString& id) const {
    for (int i = 0; i < d->lastCard(); ++i) if (cards.at(size_t(i)).id == id) return d->positions.at(size_t(i));
    return {};
}
bool AgentComposer::isAgentExpanded(int index) const {
    return index >= 0 && index < d->workers.size() && d->workers.at(index).expanded;
}

QJsonObject AgentComposer::runOptions() const {
    return {{"focus", QJsonArray::fromStringList(d->folderFocus)}, {"skills", QJsonArray::fromStringList(d->skills)},
            {"context", d->context}, {"effort", d->effort.value()}};
}
QString AgentComposer::activePicker() const { return d->openPickerName(); }
bool AgentComposer::cardVisible(const QString& id) const {
    const int i = d->cardIndex(id);
    return i >= 0 && i < d->lastCard() && d->blooms.at(size_t(i)).open();
}
void AgentComposer::setWorkspace(const QString& name, const QStringList& paths) {
    if (d->workspacePath != name) {
        d->folderFocus.clear();
        d->branch = tr("no git");
        d->workspacePath = name;
        d->choices.remove("branch");
    }
    d->workspace = QString(name).replace('\\', '/').section('/', -1);
    if (d->workspace.isEmpty()) d->workspace = tr("Local workspace");
    auto* drawer = d->inspector;
    drawer->fileName.clear();
    drawer->fileContent.clear();
    drawer->files.clear();
    d->folders.clear();
    d->fileCount = int(paths.size());
    for (const auto& path : paths) {
        if (path.endsWith('/')) d->folders.append(path.chopped(1));
        else drawer->files.append(path);
    }
    d->folderFocus.removeIf([this](const auto& dir) { return !d->folders.contains(dir); });
    d->layoutCards();
    if (activePicker() == "folders") d->refreshPicker();
    drawer->refresh();
    update();
}
void AgentComposer::setModels(const QStringList& names, const QString& selected) {
    d->models = names;
    d->models.removeDuplicates();
    d->models.removeAll({});
    if (d->models.isEmpty()) d->models.append(tr("Configure model"));
    d->model = d->models.contains(selected) ? selected : d->models.first();
    update();
}
void AgentComposer::setRoles(const QStringList& names) {
    QStringList roles;
    for (const auto& role : names) {
        const auto value = role.trimmed();
        if (!value.isEmpty() && !roles.contains(value)) roles.append(value);
        if (roles.size() == 5) break;
    }
    if (roles.isEmpty()) roles.append(tr("Builder"));
    d->roles = roles;
    d->workers = QList<Worker>(roles.size());
    d->layoutCards();
    if (d->fitted && isVisible()) d->fit(false);
    update();
}
void AgentComposer::setReferences(const QList<QImage>& images) {
    d->images.clear();
    d->selected.clear();
    for (const auto& image : images) {
        if (!image.isNull()) d->images.append(image);
        if (d->images.size() == 6) break;
    }
    d->layoutCards();
    d->refreshPicker();
    emit referencesChanged();
    update();
}
bool AgentComposer::addReference(const QImage& image) {
    if (image.isNull() || d->selected.size() >= 4) {
        notify(image.isNull() ? tr("Could not read this image.") : tr("Select up to four references."));
        return false;
    }
    d->selected.append(int(d->images.size()));
    d->images.append(image);
    d->layoutCards();
    d->refreshPicker();
    emit referencesChanged();
    update();
    return true;
}
QList<QImage> AgentComposer::selectedReferences() const {
    QList<QImage> result;
    for (int i : d->selected) result.append(d->images.at(i));
    return result;
}
void AgentComposer::notify(const QString& message) {
    d->time = d->now();
    d->toast = message;
    d->fade("toast", true, 200);
    d->toastExpiry.start(2800);
}
void AgentComposer::showInspector(Panel tab) {
    d->closePicker();
    d->inspector->showTab(tab);
    d->togglePanel(true);
    d->inspector->raise();
}
void AgentComposer::closeInspector() { d->togglePanel(false); }
void AgentComposer::fitView() { d->fit(true); }
void AgentComposer::setZoom(double factor) { d->zoomAt(factor, QRectF(rect()).center()); }
void AgentComposer::replay() {
    // The running application's circular arrow recenters. Never replay a run,
    // change the open cards, or discard a manually arranged layout.
    fitView();
    notify(tr("Canvas recentered"));
    if (d->fitStart < 0) emit replayFinished();
    else d->recentering = true;
}
void AgentComposer::submit() {
    if (running()) return;
    const QString message = d->prompt->toPlainText().trimmed();
    if (message.isEmpty()) { d->focusPrompt(); notify(tr("Describe a task first.")); return; }
    d->closePicker();
    d->promptText = message;
    d->answer.clear();
    d->prompt->clear();
    d->prompt->setPlaceholderText(tr("Ask a follow-up when the run finishes…"));
    d->runStatus = tr("Agents running…");
    d->workers = QList<Worker>(d->roles.size());
    d->inspector->activity.clear();
    d->inspector->clearDecisions();
    d->inspector->addEvent(tr("Request"), message);
    d->setBusy(true);
    const auto team = roles();
    emit submitted(message, model(), mode(), team);
}
void AgentComposer::stop() {
    if (!running()) return;
    d->setBusy(false);
    d->runStatus = tr("Run stopped");
    for (auto& worker : d->workers) if (worker.status == Status::Active) worker.status = Status::Waiting;
    emit stopRequested();
}
void AgentComposer::setAgentStatus(int index, Status status, const QString& detail) {
    if (index < 0 || index >= d->workers.size()) return;
    auto& worker = d->workers[index];
    if (worker.status != status) worker.started = d->now();
    worker.status = status;
    if (!detail.isEmpty()) worker.detail = detail;
    update();
}
void AgentComposer::acceptEvent(const QJsonObject& e) {
    const auto type = e.value("type").toString();
    const auto role = e.value("role").toString();
    const auto text = e.value("text").toString();
    const int i = int(d->roles.indexOf(role));
    auto* drawer = d->inspector;
    if (type == "started") d->messages.begin(e.value("prompt").toString(d->promptText), selectedReferences());
    d->messages.accept(e);
    if (type == "choices") {
        const auto kind = e.value("kind").toString();
        QList<PickerRow> rows;
        for (const auto& raw : e.value("items").toArray()) {
            const auto item = raw.toObject();
            const auto id = item["id"].toString();
            if (id.isEmpty()) continue;
            rows.append({id, item["label"].toString(id), item["icon"].toString(),
                         item["desc"].toString(item["detail"].toString()), QColor(item["color"].toString()), item["checked"].toBool()});
        }
        d->choices.insert(kind, rows);
        d->pickerErrors.insert(kind, e.value("error").toString());
        if (kind == activePicker()) d->refreshPicker();
        if (kind == "skills" && !rows.isEmpty() && d->slashStart >= 0 && d->prompt->hasFocus()) d->syncSlash();
    } else if (type == "branch") {
        d->branch = e.value("name").toString(tr("no git"));
        d->messages.setWorkspace(d->workspace + "/" + d->branch);
    } else if (type == "connection") {
        d->connected = e.value("connected").toBool();
        d->simulated = e.value("simulated").toBool();
    } else if (type == "history") {
        drawer->history.clear();
        const auto sessions = e.value("sessions").toArray();
        if (!d->messages.hasMessages()) d->messages.setHistory(sessions);
        for (const auto& item : sessions) {
            const auto session = item.toObject();
            drawer->remember(session.value("prompt").toString(), session.value("answer").toString());
        }
        drawer->refresh();
    } else if (type == "decision_error") {
        drawer->deciding = false;
        drawer->pending.remove(e.value("id").toString());
        drawer->refresh();
        notify(e.value("message").toString());
    } else if (type == "change_preview") {
        const auto path = e.value("path").toString();
        for (const auto& item : std::as_const(drawer->changes)) {
            if (item.toObject().value("path").toString() != path) continue;
            drawer->previewPath = path;
            drawer->original = e.value("original").toString();
            drawer->proposed = e.value("content").toString();
            drawer->refresh();
            break;
        }
    } else if (type == "started") {
        if (e.contains("prompt")) d->promptText = e.value("prompt").toString();
        const auto team = eventRoles(e.value("roles"));
        if (!team.isEmpty()) setRoles(team);
        d->setBusy(true);
        d->runStatus = tr("Agents running…");
    } else if (type == "agent_start" || type == "agent_step" || type == "tool_start") {
        const auto args = e.value("args").toObject();
        const auto target = args.value("path").toString(args.value("command").toString(args.value("query").toString(text)));
        const auto detail = type == "tool_start" ? e.value("tool").toString() + ": " + target : text;
        setAgentStatus(i, Status::Active, detail.isEmpty() ? tr("Thinking and using tools…") : detail);
        drawer->addEvent(role, detail.isEmpty() ? tr("Started") : detail);
        d->runStatus = role + " · " + detail;
    } else if (type == "delta") {
        if (i >= 0) {
            auto& worker = d->workers[i];
            worker.output = (worker.output + text).right(45000);
            d->runStatus = role + " · " + worker.output.right(90);
        }
        drawer->addEvent(role + tr(" · Output"), text, true);
    } else if (type == "agent_done") {
        setAgentStatus(i, Status::Done, tr("Finished"));
        if (i >= 0 && !text.isEmpty()) d->workers[i].output = text.left(45000);
        drawer->addEvent(role + tr(" · Finished"), text);
    } else if (type == "approval") {
        const auto id = e.value("id").toString();
        if (id.isEmpty()) return;
        drawer->requests.insert(id, e.value("command").toString());
        showInspector();
    } else if (type == "approval_resolved") {
        const auto id = e.value("id").toString();
        drawer->requests.remove(id);
        drawer->pending.remove(id);
        drawer->refresh();
    } else if (type == "file") {
        drawer->fileName = e.value("path").toString();
        drawer->fileContent = text;
        showInspector(Panel::Files);
    } else if (type == "complete" || type == "changes") {
        if (e.contains("changes")) {
            drawer->changes = e.value("changes").toArray();
            drawer->clearPreview();
        }
        drawer->deciding = false;
        if (type == "complete") {
            d->setBusy(false);
            d->answer = e.value("answer").toString();
            d->runStatus = tr("Completed · %1 proposed files").arg(drawer->changes.size());
            drawer->addEvent(tr("Completed"), d->answer);
            drawer->remember(d->promptText, d->answer);
            notify(d->runStatus);
        }
        drawer->refresh();
    } else if (type == "error" || type == "cancelled") {
        const auto message = type == "error" ? e.value("message").toString(tr("Agent error")) : tr("Run stopped");
        for (int j = 0; j < d->workers.size(); ++j)
            if (d->workers.at(j).status == Status::Active) setAgentStatus(j, type == "error" ? Status::Failed : Status::Waiting, message);
        d->setBusy(false);
        d->runStatus = message;
        drawer->addEvent(message);
        notify(message);
    } else if (!text.isEmpty()) drawer->addEvent(role.isEmpty() ? type : role, text);
    update();
}

void AgentComposer::setLayoutSettingsKey(const QString& key) {
    setProperty("rememberComposerLayout", !key.isEmpty());
    d->settingsGroup = "shadcn/composer/" + QString::fromLatin1(key.toUtf8().toHex());
    d->persistLayout = !key.isEmpty();
    if (d->initial) return;
    d->workspaceShown = d->foldersShown = true;
    d->order = {Repo, Folders, Skills, Refs};
    d->loadPreferences();
    d->layoutCards(true);
    update();
}

void AgentComposer::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    d->time = d->now();
    d->setMotion();
    if (d->initial) {
        d->initial = false;
        d->persistLayout = property("rememberComposerLayout").toBool();
        d->loadPreferences();
        d->layoutCards(true);
        d->fit(false);
    }
}
void AgentComposer::hideEvent(QHideEvent* event) {
    d->frames.stop();
    d->effortDrag = false;
    d->resizeIndex = -1;
    d->closePicker();
    d->drag = -1;
    d->moving = d->panning = false;
    QWidget::hideEvent(event);
}
void AgentComposer::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (d->fitted) d->fit(false);
    else d->placeEditor();
    d->syncPanel();
}
void AgentComposer::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (d && (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)) d->setMotion();
}
void AgentComposer::paintEvent(QPaintEvent*) {
    QPainter p(this);
    paintContent(p, false);
}

void AgentComposer::paintContent(QPainter& p, bool gpu) {
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    if (!gpu) p.fillRect(rect(), tone(background));
    d->targets.clear();
    p.save();
    p.translate(d->pan);
    p.scale(d->scale, d->scale);
    if (!gpu) d->drawLinks(p);
    d->drawConversation(p);
    for (int i = Repo; i < int(cards.size()); ++i) if (i != d->drag) d->drawCard(p, i, gpu);
    if (d->drag >= 0 && d->drag < d->lastCard()) d->drawCard(p, d->drag, gpu);
    d->picker.paint(p, d->time, d->mode, d->images, d->selected, d->hovered,
        [&](const QString& id, const QRectF& area, const QString& hint) { d->hit(p, id, area, hint); });
    p.restore();
    d->drawHud(p);
}
bool AgentComposer::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        auto* gesture = static_cast<QNativeGestureEvent*>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            d->zoomAt(d->scale * (1. + gesture->value()), gesture->position());
            return true;
        }
    }
    if (event->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(event);
        const auto hit = d->at(help->pos());
        if (!hit.hint.isEmpty()) { QToolTip::showText(help->globalPos(), hit.hint.toHtmlEscaped(), this); return true; }
    }
    if (event->type() == QEvent::Enter) { d->time = d->now(); d->fade("help", true, 200); }
    if (event->type() == QEvent::KeyPress && hasFocus()) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (d->pickerKey(*key)) return true;
        if (!d->shortcuts && (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)) {
            QStringList available;
            for (const auto& target : std::as_const(d->targets))
                if (!target.hint.isEmpty() && target.drag < 0 && !available.contains(target.action)) available.append(target.action);
            if (!available.isEmpty()) {
                const bool back = key->key() == Qt::Key_Backtab || key->modifiers().testFlag(Qt::ShiftModifier);
                const auto current = available.indexOf(d->focus);
                const auto next = current < 0 ? (back ? available.size() - 1 : 0) : current + (back ? -1 : 1);
                if (next >= 0 && next < available.size()) {
                    d->focus = available.at(next);
                    d->fade("hud", d->focus.startsWith("hud-"), 180);
                    update();
                    return true;
                }
                d->focus.clear();
            }
        }
    }
    return QWidget::event(event);
}
bool AgentComposer::eventFilter(QObject* object, QEvent* event) {
    if (object == d->prompt->viewport() && event->type() == QEvent::MouseButtonPress && activePicker() != "slash")
        d->closePicker();
    if (object == d->prompt) {
        if (event->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (d->pickerKey(*key)) return true;
            if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
                (key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
                if (!key->isAutoRepeat()) submit();
                return true;
            }
        } else if (event->type() == QEvent::FocusIn && d->scale < .62) {
            QTimer::singleShot(0, this, [this] { if (d->prompt->hasFocus() && d->scale < .62) d->focusPrompt(); });
        }
    }
    return QWidget::eventFilter(object, event);
}
void AgentComposer::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) return;
    if (d->shortcuts) { d->shortcuts = false; d->placeEditor(); update(); return; }
    const auto target = d->at(event->position());
    const auto& id = target.action;
    const auto kind = activePicker();
    const bool inPicker = id == "picker" || id.startsWith("pick:") || id.startsWith("mode:") || id == "picker-settings";
    if (!kind.isEmpty() && !inPicker && id != kind && !(kind == "refs" && id.startsWith("detach-ref:")) &&
        !(kind == "folders" && id.startsWith("unfocus:"))) d->closePicker();
    if (!(inPicker && kind == "slash")) setFocus(Qt::MouseFocusReason);
    d->focus.clear();
    d->down = event->position();
    if (id == "effort") {
        d->effortDrag = true;
        d->focus = id;
        d->adjustEffort(d->down);
        return;
    }
    if (id.startsWith("resize-")) {
        d->resizeIndex = id == "resize-thread" ? Conversation : id.section(':', 1).toInt();
        d->resizeEdge = id.section(':', 0, 0).mid(7);
        d->resizeFrom = d->resizeIndex == Conversation ? d->threadRect().size() : d->box(d->resizeIndex).size();
        return;
    }
    d->fitStart = -1000;
    d->pressed = target.action;
    d->panning = target.action.isEmpty() || event->button() == Qt::MiddleButton;
    d->drag = d->panning ? -1 : target.drag;
    d->moving = false;
    d->original = d->drag >= 0 ? d->positions.at(size_t(d->drag)) : d->pan;
    if (d->panning || d->drag >= 0) setCursor(Qt::ClosedHandCursor);
    update();
}
void AgentComposer::mouseMoveEvent(QMouseEvent* event) {
    if (d->shortcuts) return;
    if (d->effortDrag) { d->adjustEffort(event->position()); return; }
    const auto delta = event->position() - d->down;
    if (d->resizeIndex >= 0) {
        const auto i = d->resizeIndex;
        if (i == Conversation) d->messageHeight = std::max(120., d->resizeFrom.height() - delta.y() / d->scale);
        else {
            auto& size = d->sizes.at(size_t(i));
            if (d->resizeEdge.contains('e')) {
                const int minimum = i == Prompt ? 340 : i == Folders || i == Skills ? 150 : i >= FirstAgent ? 160 : 170;
                size.setWidth(std::max(double(minimum), d->resizeFrom.width() + delta.x() / d->scale));
            }
            if (d->resizeEdge.contains('s'))
                size.setHeight(std::max(cards.at(size_t(i)).bounds.height(), d->resizeFrom.height() + delta.y() / d->scale));
        }
        d->layoutCards();
        d->placeEditor();
        return;
    }
    if (!d->panning && d->drag < 0) {
        const auto target = d->at(event->position());
        d->hoverAt(target);
        if (target.action.startsWith("resize-se:")) setCursor(Qt::SizeFDiagCursor);
        else if (target.action.startsWith("resize-e:") || target.action == "effort") setCursor(Qt::SizeHorCursor);
        else if (target.action.startsWith("resize-")) setCursor(Qt::SizeVerCursor);
        return;
    }
    if (!d->moving && delta.manhattanLength() < QApplication::startDragDistance()) return;
    d->moving = true;
    if (d->panning) { d->fitted = false; d->restorePan = false; d->pan = d->original + delta; }
    else {
        d->positions.at(size_t(d->drag)) = d->original + delta / d->scale;
        if (d->drag >= Repo && d->drag <= Refs) {
            const auto center = d->box(d->drag).center().y();
            const auto current = d->order.indexOf(d->drag);
            for (int i : std::as_const(d->order)) {
                if (i == d->drag || !d->blooms.at(size_t(i)).open()) continue;
                const auto other = d->order.indexOf(i);
                if ((other < current) == (center < d->box(i).center().y())) {
                    d->order.move(current, other);
                    break;
                }
            }
        }
        d->layoutCards();
    }
    d->placeEditor();
    update();
}
void AgentComposer::mouseReleaseEvent(QMouseEvent* event) {
    if (std::exchange(d->effortDrag, false)) { d->adjustEffort(event->position()); return; }
    if (std::exchange(d->resizeIndex, -1) >= 0) { d->layoutCards(); return; }
    const auto pressed = std::exchange(d->pressed, {});
    const auto index = std::exchange(d->drag, -1);
    const auto moved = std::exchange(d->moving, false);
    const auto panned = std::exchange(d->panning, false);
    const auto target = d->at(event->position());
    if (index >= 0 && moved) {
        if (index >= Repo && index <= Refs) d->savePreferences();
        d->layoutCards();
        emit cardMoved(cards.at(size_t(index)).id, d->positions.at(size_t(index)));
    }
    else if (!moved && !panned && !pressed.isEmpty() && target.action == pressed) d->activate(pressed);
    setCursor(target.drag >= 0 || target.action.isEmpty() ? Qt::OpenHandCursor : Qt::PointingHandCursor);
    update();
}
void AgentComposer::leaveEvent(QEvent* event) {
    d->hoverAt({});
    d->fade("help", false, 200);
    QWidget::leaveEvent(event);
}
void AgentComposer::wheelEvent(QWheelEvent* event) {
    const int dy = event->pixelDelta().isNull() ? event->angleDelta().y() : event->pixelDelta().y();
    const auto at = d->world(event->position());
    if (d->picker.bloom.open() && d->picker.rect.contains(at)) {
        auto& picker = d->picker;
        const int limit = std::max(0, int(picker.rows.size()) - picker.capacity());
        const int increment = picker.kind == "refs" ? 4 : 1;
        picker.first = std::clamp(picker.first + (dy < 0 ? increment : -increment), 0, limit);
        update();
    } else if (d->threadRect().contains(at) && d->messages.scroll(event->pixelDelta().isNull() ? dy / 2. : dy / d->scale)) {
        update();
    } else if (dy != 0) {
        d->restorePan = false;
        d->zoomAt(d->scale * std::exp(std::clamp(dy * .00135, -.5, .5)), event->position());
    }
    event->accept();
}
void AgentComposer::keyPressEvent(QKeyEvent* event) {
    if (d->shortcuts) { d->shortcuts = false; d->placeEditor(); update(); return; }
    const int key = event->key();
    if (d->focus == "effort") {
        const int step = event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 5;
        if (key == Qt::Key_Home || key == Qt::Key_End) d->effort.setPosition(key == Qt::Key_End ? 1. : 0.);
        else if (key == Qt::Key_Right || key == Qt::Key_Up) d->effort.step(step);
        else if (key == Qt::Key_Left || key == Qt::Key_Down) d->effort.step(-step);
        else { QWidget::keyPressEvent(event); return; }
        d->effort.tick(d->now(), false, false, running(), d->reduced);
        update();
        return;
    }
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) return submit();
    if (!event->modifiers() || event->modifiers() == Qt::ShiftModifier) {
        switch (key) {
        case Qt::Key_F: return fitView();
        case Qt::Key_R: return replay();
        case Qt::Key_Plus: case Qt::Key_Equal: return setZoom(zoom() * 1.15);
        case Qt::Key_Minus: return setZoom(zoom() / 1.15);
        case Qt::Key_Question: return d->activate("hud-help");
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space:
            if (d->focus.isEmpty()) d->focusPrompt(); else d->activate(d->focus);
            return;
        default: break;
        }
    }
    QWidget::keyPressEvent(event);
}
} // namespace shadcn
