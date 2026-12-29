// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "brands.hpp"

#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/werk_conversation.hpp>
#include <QButtonGroup>
#include <QHelpEvent>
#include <QLocale>
#include <QPainter>
#include <QSignalBlocker>
#include <QToolTip>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace werkapp {
namespace {

enum class Measure { Cost, Tokens, Turns };
constexpr auto measures = std::array{Measure::Cost, Measure::Tokens, Measure::Turns};
const QString all = "all";
const QString unknown = "__unrecorded__";

QString nameOf(Measure measure) {
    if (measure == Measure::Cost) return "Cost";
    return measure == Measure::Tokens ? "Tokens" : "Turns";
}

Role colourOf(Measure measure) {
    if (measure == Measure::Cost) return Role::Chart4;
    return measure == Measure::Tokens ? Role::Chart1 : Role::Chart2;
}

QString number(qint64 n) {
    static const QLocale locale(QLocale::English, QLocale::UnitedStates);
    return locale.toString(n);
}

QString count(qint64 n, const QString& unit) {
    return number(n) + " " + unit + (n == 1 ? "" : "s");
}

QString usd(double amount) {
    // Keep sub-cent reports visible; don't round a small charge to $0.00.
    auto s = QString::number(amount, 'g', 15);
    if (!s.contains('e')) {
        if (!s.contains('.')) s += ".00";
        else if (s.indexOf('.') == s.size() - 2) s += '0';
    }
    return "$" + s;
}

struct Totals {
    qint64 input = 0, output = 0;
    double cost = 0;
    int turns = 0, priced = 0, metered = 0;

    qint64 tokens() const { return input + output; }
    bool add(const Turn& turn) {
        // Turn has a presence bit for USD, but none for tokens. In particular,
        // imported turns and providers with no usage have two zero counts.
        const auto in = std::max<qint64>(0, turn.inputTokens);
        const auto out = std::max<qint64>(0, turn.outputTokens);
        const auto room = std::numeric_limits<qint64>::max() - tokens();
        if (in > room || out > room - in) return false;
        if (turn.hasCost && std::isfinite(turn.cost) && turn.cost >= 0) {
            if (!std::isfinite(cost + turn.cost)) return false;
            cost += turn.cost;
            ++priced;
        }
        input += in;
        output += out;
        if (in || out) ++metered;
        ++turns;
        return true;
    }
    int reports(Measure m) const {
        if (m == Measure::Cost) return priced;
        return m == Measure::Tokens ? metered : turns;
    }
    double value(Measure m) const {
        if (m == Measure::Cost) return cost;
        return m == Measure::Tokens ? static_cast<double>(tokens()) : turns;
    }
    QString figure(Measure m) const {
        if (m == Measure::Turns) return number(turns);
        if (!reports(m)) return "Unreported";
        return m == Measure::Cost ? usd(cost) : number(tokens());
    }
    QString coverage(Measure m) const {
        return QString("%1 of %2 turns").arg(number(reports(m)), number(turns));
    }
    QString details() const {
        if (!turns) return "No turns in this period.";
        QStringList parts{count(turns, "turn")};
        if (metered) {
            const auto split = (input ? number(input) : QString("Unreported")) + " input, "
                             + (output ? number(output) : QString("unreported")) + " output";
            parts << count(tokens(), "token") + " (" + split + ")";
        } else parts << "Tokens unreported";
        parts << (priced ? usd(cost) + " USD" : QString("Cost unreported"));
        if (metered && metered < turns) parts << "Tokens unreported for " + count(turns - metered, "turn");
        if (priced && priced < turns) parts << "Cost unreported for " + count(turns - priced, "turn");
        return parts.join("  ·  ");
    }
};

struct Breakdown {
    Totals total;
    QMap<QString, Totals> models, threads, workspaces;

    bool add(const Thread& thread, const Turn& turn, const QString& model, const QString& workspace) {
        if (!total.add(turn)) return false;
        models[model].add(turn);
        threads[thread.id].add(turn);
        workspaces[workspace].add(turn);
        return true;
    }
};

struct Period {
    SpendBucket bucket;
    Breakdown usage;
};

// The metric tabs are also the persistent range totals. Inspecting a column
// narrows the detail and table, not these totals or the rest of the plot.
class MetricTab final : public NavigationButton {
    QString value_, detail_;
public:
    explicit MetricTab(Measure measure) {
        setText(nameOf(measure));
        setObjectName("usage" + text());
        setAccessibleName(text());
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(86);
    }
    void display(const QString& value, const QString& detail) {
        value_ = value;
        detail_ = detail;
        setAccessibleDescription(value + " · " + detail);
        setToolTip(text() + ": " + accessibleDescription());
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (isChecked() || underMouse() || isDown()) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink(isChecked() ? Role::Secondary : Role::Accent));
            p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 7, 7);
        }
        const int pad = width() < 140 ? 7 : 16;
        const int room = std::max(1, width() - 2 * pad);
        auto line = [&](const QString& s, int y, int h, int size, QFont::Weight weight, Role role) {
            auto f = font();
            f.setWeight(weight);
            f.setPixelSize(size);
            while (f.pixelSize() > 11 && QFontMetrics(f).horizontalAdvance(s) > room)
                f.setPixelSize(f.pixelSize() - 1);
            p.setFont(f);
            p.setPen(ink(role));
            p.drawText(QRect(pad, y, room, h), Qt::AlignVCenter | Qt::AlignLeft,
                       p.fontMetrics().elidedText(s, Qt::ElideRight, room));
        };
        line(text(), 9, 17, 12, QFont::Medium, Role::MutedForeground);
        line(value_, 27, 29, value_ == "Unreported" ? 16 : 22, QFont::DemiBold, Role::Foreground);
        line(detail_, 58, 17, 12, QFont::Normal, Role::MutedForeground);
        if (isChecked()) p.fillRect(1, height() - 2, width() - 2, 2, ink(Role::Foreground));
        if (focusVisible()) {
            p.setPen(QPen(ink(Role::Ring), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect().adjusted(2, 2, -2, -2), 6, 6);
        }
    }
};

// SpendChart owns the buckets, hit testing, drag/keyboard inspection and
// selection. Its stock spend presentation assumes USD for every column and
// task/bot attribution. Adapt the plot's units, never put counts in cost.
class UsageChart final : public SpendChart {
    Chart* plot_ = findChild<Chart*>();
    QList<Totals> totals_;
    Measure measure_ = Measure::Turns;

    void describe() {
        // The built-in summary would announce unreported task, bot and cache
        // figures as zero. The page supplies its own exact, wrapping summary.
        const auto stock = inspection();
        for (auto* label : findChildren<QLabel*>(QString(), Qt::FindDirectChildrenOnly)) {
            label->setText(label->text() == stock ? accessibleDescription() : QString{});
            label->hide();
        }
        const auto unit = granularity() == Granularity::Hour ? "hour" : "day";
        setAccessibleName(nameOf(measure_) + " by " + unit);
        plot_->setAccessibleName(accessibleName());
        plot_->setAccessibleDescription(accessibleDescription() + " Use arrows to inspect, Escape to clear.");
        plot_->update();
    }
    bool nativeSpend(const QList<SpendBucket>& bars) const {
        if (measure_ != Measure::Cost || bars.isEmpty()) return false;
        const auto width = plot_->width() / bars.size();
        for (int i = 0; i < bars.size(); ++i) {
            const auto& t = totals_.at(i);
            if (!t.priced || t.priced != t.turns || width < 64 ||
                usd(t.cost) != "$" + QString::number(t.cost, 'f', t.cost > 0 && t.cost < .01 ? 4 : 2) ||
                plot_->fontMetrics().horizontalAdvance(usd(t.cost)) + 6 > width) return false;
        }
        return true;
    }
    void drawColumns(const QList<SpendBucket>& bars) {
        QPainter p(plot_);
        p.setRenderHint(QPainter::Antialiasing);
        auto f = plot_->font();
        f.setPixelSize(11);
        f.setWeight(QFont::Medium);
        p.setFont(f);
        const int w = plot_->width(), h = plot_->height();
        const int base = h - 25, height = base - 25;
        const double step = (w + 3.) / bars.size(); // same slots as SpendChart's pointer input
        const double bar = std::clamp(step * .68, 1., 38.);
        const auto selected = selection();
        double peak = 0;
        QString peakLabel;
        int reports = 0, widest = 0;
        for (const auto& t : std::as_const(totals_)) {
            if (!t.reports(measure_)) continue;
            const auto figure = t.figure(measure_);
            if (t.value(measure_) > peak) {
                peak = t.value(measure_);
                peakLabel = figure;
            }
            reports += t.reports(measure_);
            widest = std::max(widest, p.fontMetrics().horizontalAdvance(figure));
        }
        for (int i = 0; i <= 4; ++i)
            if (peak || i != 2) p.fillRect(0, base - i * height / 4, w, 1, ink(Role::Border));
        const bool labels = step > std::max(36, widest + 8);
        const int last = static_cast<int>(bars.size()) - 1;
        const int ticks = std::min(last, std::max(1, w / 64));
        int tick = 0;
        for (int i = 0; i <= last; ++i) {
            const auto& b = bars.at(i);
            const auto& t = totals_.at(i);
            const bool active = b.key == selected;
            const double center = (i + .5) * step - 1.5;
            if (active) {
                const double width = std::max(3., step - 2);
                p.setPen(ink(Role::Ring));
                p.setBrush(ink(Role::Secondary));
                p.drawRoundedRect(QRectF(center - width / 2, 1, width, h - 2), 5, 5);
            }
            const double value = t.value(measure_);
            if (value > 0) {
                const double extent = std::max(2., height * (value / peak));
                auto color = ink(colourOf(measure_));
                if (!selected.isEmpty() && !active) color.setAlphaF(.42f);
                else if (!b.current && !active) color.setAlphaF(.8f);
                p.setPen(Qt::NoPen);
                p.setBrush(color);
                const double radius = std::min({3., bar / 2, extent / 2});
                p.drawRoundedRect(QRectF(center - bar / 2, base - extent, bar, extent), radius, radius);
            }
            p.setPen(ink(active || b.current ? Role::Foreground : Role::MutedForeground));
            if (labels && t.turns) {
                p.drawText(QRectF(center - step / 2, 3, step, 18), Qt::AlignCenter,
                           t.reports(measure_) ? t.figure(measure_) : QString("—"));
            }
            if (!ticks || i == qRound(double(tick) * last / ticks)) {
                const double width = p.fontMetrics().horizontalAdvance(b.axisLabel) + 2.;
                const double x = std::clamp(center - width / 2, 0., std::max(0., w - width));
                p.drawText(QRectF(x, base + 5, width, 18), Qt::AlignCenter, b.axisLabel);
                ++tick;
            }
        }
        if (!labels && peak > 0) {
            p.setPen(ink(Role::MutedForeground));
            p.drawText(QRect(0, 2, w, 18), Qt::AlignRight | Qt::AlignVCenter,
                       "Peak · " + peakLabel + " " + (measure_ == Measure::Cost ? QString("USD") : nameOf(measure_).toLower()));
        }
        if (!peak) {
            p.setPen(ink(Role::MutedForeground));
            p.drawText(QRect(0, 25, w, height), Qt::AlignCenter,
                       reports ? "Reported cost: $0.00 USD" : nameOf(measure_) + " unreported");
        }
    }
protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == plot_ && !totals_.isEmpty()) {
            if (event->type() == QEvent::Paint) {
                const auto bars = buckets();
                if (!nativeSpend(bars)) {
                    drawColumns(bars);
                    return true;
                }
            } else if (event->type() == QEvent::ToolTip) {
                const auto* help = static_cast<QHelpEvent*>(event);
                const auto bars = buckets();
                const int index = std::clamp(int(help->pos().x() * bars.size() / (plot_->width() + 3.)),
                                             0, int(bars.size()) - 1);
                QToolTip::showText(help->globalPos(), bars.at(index).label + "\n" + totals_.at(index).details(), plot_);
                return true;
            }
        }
        return SpendChart::eventFilter(object, event);
    }
public:
    UsageChart() {
        setObjectName("usageChart");
        layout()->setContentsMargins(0, 0, 0, 0);
        plot_->setFixedHeight(184);
        plot_->setContextMenuPolicy(Qt::PreventContextMenu);
        plot_->setCursor(Qt::PointingHandCursor);
        plot_->installEventFilter(this);
    }
    void load(const QMap<QString, Period>& periods, bool hourly) {
        const QSignalBlocker quiet(this);
        setGranularity(hourly ? Granularity::Hour : Granularity::Day);
        QList<SpendBucket> bars;
        totals_.clear();
        for (const auto& period : periods) {
            auto bar = period.bucket;
            const auto& t = period.usage.total;
            bar.calls = t.turns;
            bar.tokens = t.tokens();
            bar.cost = t.cost;
            bars << bar;
            totals_ << t;
        }
        if (!setBuckets(bars)) {
            totals_.clear();
            setBuckets({});
        }
    }
    void display(Measure measure, const QString& summary) {
        measure_ = measure;
        setAccessibleDescription(summary);
        describe();
    }
};

struct Entry {
    QString id, label;
    QIcon icon;
    Totals totals;
};

// A full table at desktop widths; in narrow panes keep the active figure,
// share and label, with all three figures available on focus/inspection.
class ShareRow final : public NavigationButton {
    Entry entry_;
    Measure measure_ = Measure::Turns;
    double total_ = 0;
    bool heading_;
public:
    explicit ShareRow(bool heading = false) : heading_(heading) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(heading ? 32 : 46);
        setFocusPolicy(heading ? Qt::NoFocus : Qt::StrongFocus);
        if (!heading) setCursor(Qt::PointingHandCursor);
    }
    QString id() const { return entry_.id; }
    void display(const Entry& entry, Measure measure, double total) {
        entry_ = entry;
        measure_ = measure;
        total_ = total;
        setAccessibleName(entry.label);
        if (!heading_) {
            setAccessibleDescription(entry.totals.details());
            setToolTip((entry.label + "\n" + accessibleDescription()).toHtmlEscaped());
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool small = width() < 580;
        const int end = width() - 12;
        const int lineHeight = small && !heading_ ? 30 : height();
        if (!heading_ && (underMouse() || focusVisible() || isDown())) {
            p.setPen(focusVisible() ? QPen(ink(Role::Ring)) : QPen(Qt::NoPen));
            p.setBrush(ink(Role::Accent));
            p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 6, 6);
        }
        if (heading_) p.fillRect(0, height() - 1, width(), 1, ink(Role::Border));
        auto cell = [&](const QString& s, int x, int room, bool strong, bool left = false) {
            if (room <= 0) return;
            auto f = font();
            f.setPixelSize(strong && !heading_ ? 13 : 12);
            f.setWeight(strong ? QFont::Medium : QFont::Normal);
            p.setFont(f);
            p.setPen(ink(strong && !heading_ ? Role::Foreground : Role::MutedForeground));
            p.drawText(QRect(x, 0, room, lineHeight), Qt::AlignVCenter | (left ? Qt::AlignLeft : Qt::AlignRight),
                       p.fontMetrics().elidedText(s, Qt::ElideRight, room));
        };
        int left = 12;
        if (!heading_ && !entry_.icon.isNull()) {
            p.setPen(ink(Role::Foreground));
            entry_.icon.paint(&p, left, (lineHeight - 16) / 2, 16, 16);
            left += 24;
        }
        const auto& t = entry_.totals;
        auto figure = [&](Measure m) {
            if (heading_) return m == Measure::Cost ? QString("Cost (USD)") : nameOf(m);
            return t.figure(m);
        };
        const int shareRight = end - 296;
        const int shareLeft = shareRight - 126;
        if (small) {
            const int amount = std::min(end / 2, 128);
            cell(entry_.label, left, end - amount - left - 6, true, true);
            cell(figure(measure_), end - amount, amount, true);
        } else {
            cell(entry_.label, left, shareLeft - left - 8, true, true);
            cell(figure(Measure::Tokens), end - 286, 96, measure_ == Measure::Tokens);
            cell(figure(Measure::Turns), end - 184, 64, measure_ == Measure::Turns);
            cell(figure(Measure::Cost), end - 112, 112, measure_ == Measure::Cost);
            if (heading_) cell("Share of " + nameOf(measure_).toLower(), shareLeft, 126, false);
        }
        if (heading_) return;
        const auto share = total_ > 0 && t.reports(measure_) ? std::min(1., t.value(measure_) / total_) : -1.;
        const auto pct = share < 0 ? QString("—") : share > 0 && share < .01 ? QString("<1%")
                                                                       : QString::number(qRound(share * 100)) + "%";
        const int start = small ? 12 : shareLeft;
        const int right = small ? end : shareRight;
        const int y = small ? 32 : height() / 2 - 3;
        const int room = right - 44 - start;
        p.setPen(Qt::NoPen);
        p.setBrush(ink(Role::Border));
        p.drawRoundedRect(QRectF(start, y, room, 6), 3, 3);
        if (share > 0) {
            p.setBrush(ink(colourOf(measure_)));
            p.drawRoundedRect(QRectF(start, y, std::max(2., room * share), 6), 3, 3);
        }
        if (small) p.translate(0, 20);
        cell(pct, right - 42, 42, false);
    }
};

Card* panel() {
    auto* card = new Card;
    card->layout()->setContentsMargins(2, 2, 2, 2);
    card->content().setContentsMargins(0, 0, 0, 0);
    card->content().setSpacing(0);
    return card;
}

using Options = QMap<QString, SettingsSelect::Option>;

void updateOptions(SettingsSelect* picker, const Options& choices, const QString& title) {
    const auto old = picker->options();
    QList<SettingsSelect::Option> options{{all, title}};
    for (const auto& option : choices) options << option;
    // Keep a removed selection visible until the user clears it. In particular
    // a rewind must not silently widen an active filter to all models.
    for (const auto& option : old)
        if (option.value != all && option.value == picker->value() && !choices.contains(option.value)) options << option;
    if (!std::equal(options.cbegin(), options.cend(), old.cbegin(), old.cend(), [](const auto& a, const auto& b) {
            return a.value == b.value && a.label == b.label && a.icon.isNull() == b.icon.isNull();
        })) picker->setOptions(options);
}

class UsageView final : public QObject {
    Shell& app_;
    ScrollArea* root_;
    SettingsSelect* range_ = choice({"Today", "Last 24 hours", "Last 7 days", "Last 30 days", "Last 90 days", "All time"}, "Last 7 days");
    SearchSelect *models_ = new SearchSelect, *workspaces_ = new SearchSelect;
    Button* reset_;
    std::array<MetricTab*, 3> tabs_{};
    Measure measure_ = Measure::Turns;
    bool picked_ = false;
    UsageChart* chart_ = new UsageChart;
    QLabel* detail_ = text({}, 12, true, QFont::Normal, true);
    Button* clear_;
    Empty* empty_ = new Empty;
    Card* table_ = panel();
    PanelSubTabs* groups_ = new PanelSubTabs;
    ShareRow* heading_ = new ShareRow(true);
    std::array<ShareRow*, 8> rows_{};
    QWidget* pager_ = new QWidget;
    QLabel* position_ = text({}, 12, true);
    Button *previous_, *next_;
    int page_ = 0;
    QTimer refresh_, clock_;
    Breakdown rangeData_;
    QMap<QString, Period> periods_;
    Options modelOptions_, workspaceOptions_, threadOptions_;

    SettingsSelect::Option modelOption(const QString& id) const {
        if (id == unknown) return {id, "Model unreported"};
        const auto model = app_.models.model(id);
        const auto provider = app_.models.connection(model.connection);
        const auto label = model.name.isEmpty() ? id : model.name;
        return {id, provider.name.isEmpty() ? label : label + " · " + provider.name,
                modelIcon(model.modelId.isEmpty() ? id : model.modelId, label, model.connection, provider.name)};
    }

    bool collect(const QDateTime& now) {
        rangeData_ = {};
        periods_.clear();
        modelOptions_.clear();
        workspaceOptions_.clear();
        threadOptions_.clear();
        const auto range = range_->value();
        const bool today = range == "Today", hourly = today || range == "Last 24 hours";
        const bool allTime = range == "All time";
        const auto date = now.date();
        const auto hour = now.addMSecs(-(now.time().msecsSinceStartOfDay() % 3600000));
        const auto start = today ? date.startOfDay() : hour.addSecs(-23 * 3600);
        auto day = [&](QDate d) -> QString {
            const auto key = d.isValid() ? d.toString(Qt::ISODate) : unknown;
            if (!periods_.contains(key)) {
                auto& b = periods_[key].bucket;
                b.key = key;
                b.label = d.isValid() ? d.toString("ddd, MMM d, yyyy") : "Date unreported";
                b.axisLabel = d.isValid() ? d.toString(range == "Last 7 days" ? "ddd d" : "MMM d") : "—";
                b.current = d == date;
            }
            return key;
        };
        if (hourly) {
            // Step in elapsed hours between local midnights (23/25 on DST days).
            const auto end = today ? date.addDays(1).startOfDay() : hour.addSecs(3600);
            for (auto at = start; at < end; at = at.addSecs(3600)) {
                const auto key = at.toUTC().toString(Qt::ISODate);
                auto& b = periods_[key].bucket;
                b.key = key;
                b.label = at.toString("ddd, MMM d · HH:mm t");
                b.axisLabel = at.toString("HH:mm");
                b.current = now >= at && now < at.addSecs(3600);
            }
        } else if (!allTime) {
            const int days = range == "Last 90 days" ? 90 : range == "Last 30 days" ? 30 : 7;
            for (int i = days - 1; i >= 0; --i) day(date.addDays(-i));
        }
        for (const auto& ws : app_.workspaces()) workspaceOptions_[ws.id] = {ws.id, ws.name, icon("folder")};
        for (const auto& thread : app_.threads()) {
            const auto workspace = thread.workspace.isEmpty() ? unknown : thread.workspace;
            if (!workspaceOptions_.contains(workspace))
                workspaceOptions_[workspace] = {workspace, workspace == unknown ? "Workspace unreported" : workspace, icon("folder")};
            for (const auto& turn : thread.turns) {
                const auto model = turn.modelId.isEmpty() ? unknown : turn.modelId;
                if (!modelOptions_.contains(model)) modelOptions_[model] = modelOption(model);
                if (models_->value() != all && models_->value() != model) continue;
                if (workspaces_->value() != all && workspaces_->value() != workspace) continue;
                const auto local = turn.created.toLocalTime();
                QString key;
                if (allTime) key = day(local.date());
                else if (!local.isValid() || local > now) continue;
                else if (hourly) {
                    if (local < start) continue;
                    key = start.addSecs(start.secsTo(local) / 3600 * 3600).toUTC().toString(Qt::ISODate);
                } else key = local.date().toString(Qt::ISODate);
                auto period = periods_.find(key);
                if (period == periods_.end()) continue;
                if (!rangeData_.add(thread, turn, model, workspace) ||
                    !period->usage.add(thread, turn, model, workspace)) return false;
                if (!threadOptions_.contains(thread.id))
                    threadOptions_[thread.id] = {thread.id, thread.title.isEmpty() ? "Untitled thread" : thread.title, icon("messages")};
            }
        }
        return true;
    }

    void activate(const QString& id) {
        const auto group = groups_->currentValue();
        if (group == "threads") { app_.go(id); return; }
        if (group == "dates") {
            if (chart_->selection() == id) chart_->clearSelection();
            else chart_->setSelection(id);
            return;
        }
        auto* filter = group == "models" ? models_ : workspaces_;
        filter->setValue(filter->value() == id ? all : id);
    }

    void showRows(const Breakdown& data) {
        const auto group = groups_->currentValue();
        const bool dates = group == "dates";
        const auto& total = dates ? rangeData_.total : data.total;
        QList<Entry> entries;
        QString name;
        if (dates) {
            name = chart_->granularity() == SpendChart::Granularity::Hour ? "Hour" : "Date";
            for (const auto& p : std::as_const(periods_))
                if (p.usage.total.turns) entries << Entry{p.bucket.key, p.bucket.label, icon("calendar"), p.usage.total};
            std::reverse(entries.begin(), entries.end());
        } else {
            const bool models = group == "models", threads = group == "threads";
            name = models ? "Model" : threads ? "Thread" : "Workspace";
            const auto& options = models ? modelOptions_ : threads ? threadOptions_ : workspaceOptions_;
            const auto& items = models ? data.models : threads ? data.threads : data.workspaces;
            for (auto it = items.cbegin(); it != items.cend(); ++it) {
                const auto option = options.value(it.key());
                entries << Entry{it.key(), option.label, option.icon, it.value()};
            }
            std::sort(entries.begin(), entries.end(), [this](const Entry& a, const Entry& b) {
                const auto score = [this](const Totals& t) { return t.reports(measure_) ? t.value(measure_) : -1.; };
                const auto x = score(a.totals), y = score(b.totals);
                return x != y ? x > y : a.label.compare(b.label, Qt::CaseInsensitive) < 0;
            });
        }
        const int size = static_cast<int>(entries.size()), limit = static_cast<int>(rows_.size());
        page_ = std::clamp(page_, 0, std::max(0, size - 1) / limit);
        const int from = page_ * limit;
        heading_->display({{}, size ? name : QString("No turns in this period"), {}, {}}, measure_, total.value(measure_));
        for (int i = 0; i < limit; ++i) {
            auto* r = rows_[i];
            r->setVisible(from + i < size);
            if (from + i < size) r->display(entries.at(from + i), measure_, total.value(measure_));
        }
        pager_->setVisible(size > limit);
        previous_->setEnabled(from > 0);
        next_->setEnabled(from + limit < size);
        position_->setText(QString("%1–%2 of %3").arg(from + 1).arg(std::min(size, from + limit)).arg(size));
    }

    void inspect() {
        const auto it = periods_.constFind(chart_->selection());
        const bool selected = it != periods_.cend();
        const bool hours = chart_->granularity() == SpendChart::Granularity::Hour;
        const auto& data = selected ? it->usage : rangeData_;
        const auto period = selected ? it->bucket.label : hours ? QString("Hourly")
                            : range_->value() == "All time" ? QString("Active days") : QString("Daily");
        const auto summary = period + "  ·  " + data.total.details();
        detail_->setText(summary);
        clear_->setVisible(selected);
        clear_->setText(hours ? "All hours" : "All days");
        chart_->display(measure_, summary);
        showRows(data);
    }

    void render() {
        refresh_.stop();
        const auto now = QDateTime::currentDateTime();
        const bool valid = collect(now);
        if (!valid) rangeData_ = {};
        const auto& t = rangeData_.total;
        const bool haveData = t.turns > 0;
        const bool hourly = range_->value() == "Today" || range_->value() == "Last 24 hours";
        if (!haveData) periods_.clear();
        updateOptions(models_, modelOptions_, "All models");
        updateOptions(workspaces_, workspaceOptions_, "All workspaces");
        reset_->setVisible(models_->value() != all || workspaces_->value() != all);
        chart_->load(periods_, hourly);
        chart_->setVisible(haveData);
        detail_->parentWidget()->setVisible(haveData);
        table_->setVisible(haveData);
        empty_->setVisible(!haveData);
        if (!haveData) {
            const bool first = modelOptions_.isEmpty();
            empty_->setTitle(!valid ? "Usage total out of range" : first ? "No usage yet" : "No turns match these filters");
            empty_->setDescription(!valid ? "Choose a shorter date range or a single model."
                : first ? "Send a message in a thread to see activity here. Token counts and USD costs appear only when reported by the provider."
                        : "Try a different model or workspace, or choose All time to include turns without a date.");
        }
        if (!picked_ && haveData) {
            measure_ = t.cost > 0 ? Measure::Cost : t.metered ? Measure::Tokens : Measure::Turns;
            picked_ = true;
        }
        for (auto m : measures) {
            auto* tab = tabs_[static_cast<int>(m)];
            tab->setChecked(m == measure_);
            const auto note = m == Measure::Turns ? count(rangeData_.threads.size(), "thread")
                : t.reports(m) && t.reports(m) != t.turns ? t.coverage(m)
                : m == Measure::Cost ? QString("USD") : QString("Input + output");
            tab->display(haveData ? t.figure(m) : QString("—"), note);
        }
        inspect();
        // Advance calendar windows even if the page stays open overnight.
        clock_.start(3600000 - now.time().msecsSinceStartOfDay() % 3600000 + 50);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == root_) {
            if (event->type() == QEvent::Show) render();
            else if (event->type() == QEvent::Hide) { refresh_.stop(); clock_.stop(); }
        }
        return QObject::eventFilter(watched, event);
    }
public:
    UsageView(Shell& app, const Page& p) : QObject(p.root), app_(app), root_(p.root) {
        p.body->setSpacing(16);
        range_->setObjectName("usageRange");
        range_->setAccessibleName("Usage period");
        range_->setTriggerIcon(icon("calendar"));
        range_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        p.header->actions().addWidget(range_);
        auto* filters = new QWidget;
        auto* tools = row(filters);
        for (auto* picker : {workspaces_, models_}) {
            const auto label = picker == models_ ? QString("Model") : QString("Workspace");
            picker->setObjectName("usage" + label);
            picker->setHeading(label);
            picker->setAccessibleName("Filter by " + label.toLower());
            picker->setSearchPlaceholder("Find a " + label.toLower() + "…");
            picker->setButtonSize(ButtonSize::Sm);
            picker->setValue(all);
            tools->addWidget(picker);
        }
        reset_ = button("Reset", [this] {
            const QSignalBlocker m(models_), w(workspaces_);
            models_->setValue(all);
            workspaces_->setValue(all);
            page_ = 0;
            render();
        }, Variant::Ghost);
        reset_->setObjectName("usageReset");
        tools->addWidget(reset_);
        tools->addStretch();
        p.header->content().addWidget(filters);

        auto* card = panel();
        auto* tabs = new QWidget;
        tabs->setObjectName("usageMetric");
        tabs->setAccessibleName("Chart metric");
        auto* metrics = row(tabs, 0);
        auto* exclusive = new QButtonGroup(tabs);
        for (auto m : measures) {
            auto* tab = new MetricTab(m);
            tabs_[static_cast<int>(m)] = tab;
            exclusive->addButton(tab);
            metrics->addWidget(tab, 1);
            connect(tab, &QAbstractButton::clicked, this, [this, m] {
                picked_ = true;
                measure_ = m;
                page_ = 0;
                inspect();
            });
        }
        card->content().addWidget(tabs);
        card->content().addWidget(divider());
        auto* plot = new QWidget;
        auto* body = column(plot, 10, 14);
        body->addWidget(chart_);
        auto* footer = new QWidget;
        auto* line = row(footer, 10);
        detail_->setObjectName("usageDetails");
        detail_->setMinimumWidth(1);
        detail_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        line->addWidget(detail_, 1);
        clear_ = button("All days", [this] { chart_->clearSelection(); });
        clear_->setObjectName("usageClear");
        line->addWidget(clear_);
        body->addWidget(footer);
        empty_->setObjectName("usageEmpty");
        body->addWidget(empty_);
        card->content().addWidget(plot);
        p.body->addWidget(card);

        groups_->setObjectName("usageBreakdown");
        groups_->setAccessibleName("Group usage by");
        groups_->setItems({{"models", "Models"}, {"threads", "Threads"}, {"workspaces", "Workspaces"}, {"dates", "Dates"}});
        groups_->setCompact(true);
        groups_->setCurrentValue("models");
        table_->content().addWidget(groups_);
        table_->content().addWidget(heading_);
        for (auto& r : rows_) {
            r = new ShareRow;
            table_->content().addWidget(r);
            connect(r, &QAbstractButton::clicked, this, [this, r] { activate(r->id()); });
        }
        auto* pages = row(pager_, 6, 8);
        previous_ = button("Previous", [this] { --page_; inspect(); }, Variant::Ghost);
        next_ = button("Next", [this] { ++page_; inspect(); }, Variant::Ghost);
        pages->addWidget(position_);
        pages->addStretch();
        pages->addWidget(previous_);
        pages->addWidget(next_);
        table_->content().addWidget(pager_);
        p.body->addWidget(table_);
        p.body->addWidget(text("Each saved turn counts once, regardless of the number of provider calls. Totals and shares include only reported tokens and USD costs. Missing values are not estimated.", 12, true, QFont::Normal, true));
        p.body->addStretch();

        connect(range_, &SettingsSelect::valueChanged, this, [this] {
            const QSignalBlocker quiet(chart_);
            chart_->clearSelection();
            page_ = 0;
            render();
        });
        for (auto* picker : {models_, workspaces_})
            connect(picker, &SettingsSelect::valueChanged, this, [this] { page_ = 0; render(); });
        connect(chart_, &SpendChart::selectionChanged, this, [this] { page_ = 0; inspect(); });
        connect(groups_, &PanelSubTabs::currentChanged, this, [this] { page_ = 0; inspect(); });
        refresh_.setSingleShot(true);
        refresh_.setInterval(120);
        clock_.setSingleShot(true);
        clock_.setTimerType(Qt::PreciseTimer);
        connect(&clock_, &QTimer::timeout, this, &UsageView::render);
        connect(&refresh_, &QTimer::timeout, this, &UsageView::render);
        const auto changed = [this] {
            if (root_->isVisible() && !refresh_.isActive()) refresh_.start();
        };
        connect(&app_, &Shell::threadsChanged, this, changed);
        connect(&app_, &Shell::workspaceChanged, this, changed);
        connect(&app_.models, &ModelStore::changed, this, changed);
        root_->installEventFilter(this);
        render();
    }
};

} // namespace

QWidget* usagePage(Shell& app) {
    const auto p = page("Usage");
    new UsageView(app, p);
    return p.root;
}
} // namespace werkapp
