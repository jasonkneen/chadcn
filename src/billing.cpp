// SPDX-License-Identifier: MIT
#include <shadcn/billing.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/werk_icons.hpp>

#include <QKeyEvent>
#include <QLocale>
#include <QRegularExpressionValidator>
#include <QSet>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace shadcn {
namespace {

// Report the wrapped height to scroll areas before geometry is assigned. No
// reparenting on resize: tab order and in-progress edits survive a column change.
class Columns final : public QHBoxLayout {
public:
    explicit Columns(int cell = 236) : cell_(cell) {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(12);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange({0, 0, width, 0}, false); }
    int minimumHeightForWidth(int width) const override { return heightForWidth(width); }
    QSize minimumSize() const override {
        QSize result(0, 0);
        for (int i = 0; i < count(); ++i) result = result.expandedTo(itemAt(i)->minimumSize());
        return result;
    }
    QSize sizeHint() const override {
        const int width = std::min(3, count()) * (cell_ + 48);
        return {width, heightForWidth(width)};
    }
    void setGeometry(const QRect& box) override {
        QLayout::setGeometry(box);
        arrange(box, true);
    }
private:
    int arrange(const QRect& box, bool place) const {
        const int gap = spacing();
        const int cols = std::clamp((box.width() + gap) / (cell_ + gap), 1, std::max(1, count()));
        const int w = std::max(1, (box.width() - (cols - 1) * gap) / cols);
        int y = box.y();
        for (int start = 0; start < count(); start += cols) {
            const int end = std::min(count(), start + cols);
            int h = 0;
            for (int i = start; i < end; ++i) {
                auto* item = itemAt(i);
                h = std::max(h, item->hasHeightForWidth() ? item->heightForWidth(w) : item->sizeHint().height());
                h = std::max(h, item->minimumSize().height());
            }
            if (place) {
                for (int i = start; i < end; ++i) {
                    const QRect cell(box.x() + (i - start) * (w + gap), y, w, h);
                    itemAt(i)->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(), box, cell));
                }
            }
            y += h + gap;
        }
        return count() ? y - box.y() - gap : 0;
    }
    int cell_;
};

QVBoxLayout* stack(QWidget* parent, int gap = 12) {
    auto* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(gap);
    return layout;
}

QLabel* text(QWidget* parent, const QString& value, int pixels = 13, bool muted = false) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(value);
    auto font = label->font();
    font.setPixelSize(pixels);
    if (pixels >= 16) font.setWeight(QFont::DemiBold);
    label->setFont(font);
    if (muted) label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

Button* button(QWidget* parent, const QString& title, Variant variant = Variant::Outline,
               const QString& icon = {}) {
    auto* result = new Button(title, parent);
    result->setVariant(variant);
    result->setButtonSize(title.isEmpty() ? ButtonSize::IconSm : ButtonSize::Sm);
    if (!icon.isEmpty()) result->setIcon(werkIcon(icon));
    return result;
}

QHBoxLayout* choices(QWidget* owner, QAbstractButton*& first, QAbstractButton*& second,
                     const QString& left, const QString& right) {
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    auto* group = new QButtonGroup(owner);
    auto add = [&](const QString& title) {
        auto* toggle = new Toggle(title, owner);
        toggle->setVariant(ToggleVariant::Outline);
        toggle->setToggleSize(ToggleSize::Sm);
        toggle->setAccessibleName(title);
        group->addButton(toggle);
        row->addWidget(toggle);
        return toggle;
    };
    first = add(left);
    second = add(right);
    first->setChecked(true);
    row->addStretch();
    return row;
}

void clearWidgets(QBoxLayout* layout) {
    while (auto* item = layout->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
}

// The chart already provides pointer inspection, theme colours and reduced
// motion. Offer the same samples with arrow keys in its comparison caption.
class Trend final : public Chart {
public:
    Trend(const KpiMetric& metric, QLabel* caption, QWidget* parent)
        : Chart(parent), metric_(metric), caption_(caption), summary_(caption->text()) {
        setChartType(ChartType::Area);
        setLegendVisible(!metric.previous.isEmpty());
        setLabels(metric.labels);
        QList<ChartSeries> series{{tr("Now"), metric.values, Role::Chart3}};
        if (!metric.previous.isEmpty()) series.append({tr("Prior"), metric.previous, Role::Chart1});
        setSeries(series);
        setFixedHeight(152);
        setAccessibleName(tr("%1 trend. Use left and right arrows for values.").arg(metric.name));
        if (!metric.values.isEmpty()) setFocusPolicy(Qt::StrongFocus);
    }
protected:
    void focusInEvent(QFocusEvent* event) override { Chart::focusInEvent(event); inspect(); }
    void focusOutEvent(QFocusEvent* event) override {
        Chart::focusOutEvent(event);
        caption_->setText(summary_);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Left) --at_;
        else if (event->key() == Qt::Key_Right) ++at_;
        else return Chart::keyPressEvent(event);
        inspect();
    }
private:
    void inspect() {
        if (metric_.values.isEmpty()) return;
        at_ = std::clamp<qsizetype>(at_, 0, metric_.values.size() - 1);
        QString value = metric_.labels.value(at_, QString::number(at_ + 1)) + ": " + metric_.prefix
                      + QString::number(metric_.values.at(at_));
        if (at_ < metric_.previous.size())
            value += tr(" · Prior %1%2").arg(metric_.prefix, QString::number(metric_.previous.at(at_)));
        caption_->setText(value);
    }
    KpiMetric metric_;
    QLabel* caption_;
    QString summary_;
    qsizetype at_ = 0;
};

Card* metricCard(const KpiMetric& metric, QWidget* parent) {
    auto* card = new Card(parent);
    auto& body = card->content();
    body.setSpacing(6);
    body.addWidget(text(card, metric.name, 14));
    auto* row = new QHBoxLayout;
    body.addLayout(row);
    const auto sum = [](const QList<double>& values) {
        return std::accumulate(values.begin(), values.end(), 0.0);
    };
    const double now = sum(metric.values), previous = sum(metric.previous);
    auto format = [&](double value) {
        return metric.prefix + QLocale().toString(value, 'f', std::trunc(value) == value ? 0 : 2);
    };
    row->addWidget(text(card, metric.values.isEmpty() ? QStringLiteral("—") : format(now), 24), 1);
    if (previous != 0 && !metric.values.isEmpty()) {
        const double change = (now - previous) / std::abs(previous) * 100;
        auto* badge = new Badge((change > 0 ? "+" : "") + QString::number(change, 'f', 1) + "%", card);
        const bool worse = metric.lowerIsBetter ? change > 0 : change < 0;
        badge->setVariant(worse ? Variant::Destructive : Variant::Secondary);
        row->addWidget(badge);
    }
    auto* caption = text(card, metric.previous.isEmpty() ? QObject::tr("This period")
                          : QObject::tr("Prior period: %1").arg(format(previous)), 12, true);
    body.addWidget(caption);
    body.addWidget(new Trend(metric, caption, card));
    return card;
}

QString decimal(qint64 cents) {
    return QStringLiteral("%1.%2").arg(cents / 100).arg(cents % 100, 2, 10, QLatin1Char('0'));
}
QString money(qint64 cents) { return "$" + decimal(cents); }
qint64 parseDecimal(const QString& amount) {
    return amount.section('.', 0, 0).toLongLong() * 100
         + amount.section('.', 1, 1).leftJustified(2, '0').toInt();
}
qint64 base(const InvoiceLine& line) { return line.quantity * line.unitCents; }

InvoiceLine normalized(InvoiceLine line) {
    // Editor limits also keep the integer tax product within qint64.
    line.quantity = std::clamp(line.quantity, 0, 99999);
    line.unitCents = std::clamp<qint64>(line.unitCents, 0, 99999999);
    line.taxBasisPoints = std::clamp(line.taxBasisPoints, 0, 10000);
    line.creditCents = line.creditCents < 0 ? base(line) : std::min(line.creditCents, base(line));
    return line;
}
InvoiceTotals totals(const QList<InvoiceLine>& lines, bool credit) {
    InvoiceTotals result;
    for (const auto& line : lines) {
        if (credit && !line.selected) continue;
        const qint64 amount = credit ? line.creditCents : base(line);
        result.subtotalCents += amount;
        result.taxCents += (amount * line.taxBasisPoints + 5000) / 10000;
    }
    return result;
}

} // namespace

KpiBoard::KpiBoard(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Key metrics"));
    auto* root = stack(this);
    auto* toolbar = new QHBoxLayout;
    toolbar->setSpacing(6);
    picker_ = new Select(this);
    picker_->setAccessibleName(tr("Metric to organize"));
    picker_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    picker_->setMinimumWidth(80);
    picker_->setMaximumWidth(240);
    earlier_ = button(this, {}, Variant::Outline, "arrow-up");
    later_ = button(this, {}, Variant::Outline, "arrow-down");
    earlier_->setAccessibleName(tr("Move metric earlier"));
    later_->setAccessibleName(tr("Move metric later"));
    earlier_->setToolTip(earlier_->accessibleName());
    later_->setToolTip(later_->accessibleName());
    show_ = new Checkbox(tr("Show"), this);
    show_->setAccessibleName(tr("Show metric"));
    toolbar->addWidget(picker_, 1);
    toolbar->addWidget(earlier_);
    toolbar->addWidget(later_);
    toolbar->addWidget(show_);
    toolbar->addStretch();
    root->addLayout(toolbar);
    empty_ = text(this, {}, 13, true);
    root->addWidget(empty_);
    cards_ = new Columns;
    root->addLayout(cards_);
    connect(picker_, &Select::currentIndexChanged, this, &KpiBoard::updateControls);
    connect(earlier_, &Button::clicked, this, [this] { moveMetric(picker_->currentIndex(), picker_->currentIndex() - 1); });
    connect(later_, &Button::clicked, this, [this] { moveMetric(picker_->currentIndex(), picker_->currentIndex() + 1); });
    connect(show_, &Checkbox::clicked, this, [this](bool on) { setMetricVisible(picker_->currentIndex(), on); });
    refresh(0);
}
void KpiBoard::setMetrics(QList<KpiMetric> metrics) {
    for (auto& metric : metrics) {
        for (auto* samples : {&metric.values, &metric.previous})
            for (double& sample : *samples) if (!std::isfinite(sample)) sample = 0;
    }
    metrics_ = std::move(metrics);
    refresh(0);
}
void KpiBoard::moveMetric(int from, int to) {
    if (from == to || from < 0 || to < 0 || from >= metrics_.size() || to >= metrics_.size()) return;
    metrics_.move(from, to);
    refresh(to);
    QStringList ids;
    for (const auto& metric : std::as_const(metrics_)) ids << metric.id;
    emit orderChanged(ids);
}
void KpiBoard::setMetricVisible(int index, bool visible) {
    if (index < 0 || index >= metrics_.size() || metrics_.at(index).visible == visible) return;
    metrics_[index].visible = visible;
    const auto id = metrics_.at(index).id;
    refresh(index);
    emit visibilityChanged(id, visible);
}
void KpiBoard::refresh(int selected) {
    const QSignalBlocker blocker(picker_);
    picker_->clear();
    clearWidgets(cards_);
    for (const auto& metric : std::as_const(metrics_)) {
        picker_->addItem(metric.name, metric.id);
        if (metric.visible) cards_->addWidget(metricCard(metric, this));
    }
    picker_->setCurrentIndex(selected);
    empty_->setText(metrics_.isEmpty() ? tr("No metrics yet") : tr("Select a metric and check Show to restore it."));
    empty_->setVisible(cards_->count() == 0);
    updateControls();
}
void KpiBoard::updateControls() {
    const int index = picker_->currentIndex();
    picker_->setEnabled(index >= 0);
    earlier_->setEnabled(index > 0);
    later_->setEnabled(index >= 0 && index + 1 < metrics_.size());
    show_->setEnabled(index >= 0);
    show_->setChecked(index >= 0 && metrics_.at(index).visible);
}

class InvoiceCredit::Row final : public QWidget {
public:
    Row(InvoiceCredit* owner, int index) : QWidget(owner->sheet_), owner_(owner), index_(index) {
        auto* layout = stack(this, 6);
        auto* heading = new QHBoxLayout;
        summary_ = text(this, {}, 13, true);
        remove_ = button(this, tr("Remove"), Variant::Ghost);
        remove_->setAccessibleName(tr("Remove line %1").arg(index + 1));
        heading->addWidget(summary_, 1);
        heading->addWidget(remove_);
        layout->addLayout(heading);
        connect(remove_, &Button::clicked, this, [this] {
            auto lines = owner_->lines();
            lines.removeAt(index_);
            owner_->setLines(std::move(lines));
        });
        editor_ = new QWidget(this);
        auto* columns = new Columns(228);
        editor_->setLayout(columns);
        columns->setSpacing(8);
        auto* title = new QWidget(editor_);
        auto* titleLayout = stack(title, 4);
        titleLayout->addWidget(text(title, tr("Item"), 12, true));
        name_ = field(title, tr("Item name"));
        titleLayout->addWidget(name_);
        columns->addWidget(title);
        auto* numbers = new QWidget(editor_);
        auto* fields = new QHBoxLayout(numbers);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->setSpacing(6);
        auto number = [&](const QString& label, const QString& pattern) {
            auto* group = new QVBoxLayout;
            group->setSpacing(4);
            group->addWidget(text(numbers, label, 12, true));
            auto* input = field(numbers, label, pattern);
            group->addWidget(input);
            fields->addLayout(group, 1);
            return input;
        };
        quantity_ = number(tr("Qty"), "[0-9]{0,5}");
        rate_ = number(tr("Unit ($)"), "[0-9]{0,6}(\\.[0-9]{0,2})?");
        tax_ = number(tr("Tax (%)"), "[0-9]{0,3}(\\.[0-9]{0,2})?");
        columns->addWidget(numbers);
        layout->addWidget(editor_);
        creditRow_ = new QWidget(this);
        auto* credit = new QHBoxLayout(creditRow_);
        credit->setContentsMargins(0, 0, 0, 0);
        picked_ = new Checkbox({}, creditRow_);
        item_ = text(creditRow_, {});
        amount_ = field(creditRow_, tr("Credit amount"), "[0-9]{0,11}(\\.[0-9]{0,2})?");
        amount_->setFixedWidth(112);
        credit->addWidget(picked_);
        credit->addWidget(item_, 1);
        credit->addWidget(amount_);
        layout->addWidget(creditRow_);
        connect(picked_, &Checkbox::clicked, this, [this](bool checked) {
            auto line = owner_->lines_.at(index_);
            line.selected = checked;
            owner_->setLine(index_, line);
        });
    }
    void sync() {
        const auto& line = owner_->lines_.at(index_);
        const bool credit = owner_->credit_;
        const bool locked = owner_->issued_;
        summary_->setText(tr("Line %1 · %2 before tax").arg(index_ + 1).arg(money(base(line))));
        remove_->setVisible(!credit && !locked);
        editor_->setVisible(!credit);
        editor_->setEnabled(!locked);
        creditRow_->setVisible(credit);
        picked_->setChecked(line.selected);
        picked_->setEnabled(!locked);
        picked_->setAccessibleName(tr("Credit %1").arg(line.name));
        item_->setText(line.name);
        amount_->setAccessibleName(tr("Credit amount for %1").arg(line.name));
        amount_->setEnabled(!locked && line.selected);
        auto display = [this](Input* input, const QString& value) {
            if (input != typing_ && input->text() != value) input->setText(value);
        };
        display(name_, line.name);
        display(quantity_, QString::number(line.quantity));
        display(rate_, decimal(line.unitCents));
        display(tax_, decimal(line.taxBasisPoints));
        display(amount_, decimal(line.creditCents));
    }
private:
    Input* field(QWidget* parent, const QString& label, const QString& pattern = {}) {
        auto* input = new Input(parent);
        input->setAccessibleName(tr("%1, line %2").arg(label).arg(index_ + 1));
        if (!pattern.isEmpty()) {
            input->setValidator(new QRegularExpressionValidator(QRegularExpression(pattern), input));
            input->setAlignment(Qt::AlignRight);
        }
        connect(input, &Input::textEdited, this, [this, input](const QString& value) {
            auto line = owner_->lines_.at(index_);
            const bool full = line.creditCents == base(line);
            if (input == name_) line.name = value;
            if (input == quantity_) line.quantity = value.toInt();
            if (input == rate_) line.unitCents = parseDecimal(value);
            if (input == tax_) line.taxBasisPoints = static_cast<int>(parseDecimal(value));
            if (input == amount_) line.creditCents = parseDecimal(value);
            if (full && (input == quantity_ || input == rate_)) line.creditCents = -1;
            typing_ = input;
            owner_->setLine(index_, line);
            typing_ = nullptr;
        });
        connect(input, &Input::editingFinished, this, &Row::sync);
        return input;
    }
    InvoiceCredit* owner_;
    int index_;
    QWidget *editor_, *creditRow_;
    QLabel *summary_, *item_;
    Button* remove_;
    Checkbox* picked_;
    Input *name_, *quantity_, *rate_, *tax_, *amount_, *typing_ = nullptr;
};

InvoiceCredit::InvoiceCredit(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Invoice and credit note"));
    auto* root = stack(this);
    root->addLayout(choices(this, document_, note_, tr("Invoice"), tr("Credit note")));
    connect(document_, &QAbstractButton::clicked, this, [this] { setCreditMode(false); });
    connect(note_, &QAbstractButton::clicked, this, [this] { setCreditMode(true); });
    sheet_ = new Card(this);
    root->addWidget(sheet_);
    auto& body = sheet_->content();
    items_ = new QVBoxLayout;
    items_->setSpacing(12);
    body.addLayout(items_);
    add_ = button(sheet_, tr("Add item"), Variant::Outline, "plus");
    body.addWidget(add_, 0, Qt::AlignLeading);
    connect(add_, &Button::clicked, this, [this] {
        auto lines = lines_;
        lines.append(InvoiceLine{tr("New item")});
        setLines(std::move(lines));
    });
    body.addWidget(new Separator(Qt::Horizontal, sheet_));
    auto total = [&](const QString& label, int pixels = 13) {
        auto* row = new QHBoxLayout;
        row->addWidget(text(sheet_, label, pixels), 1);
        auto* amount = text(sheet_, {}, pixels);
        amount->setAccessibleName(label);
        row->addWidget(amount);
        body.addLayout(row);
        return amount;
    };
    subtotal_ = total(tr("Subtotal"));
    tax_ = total(tr("Tax"));
    total_ = total(tr("Total"), 18);
    balance_ = text(sheet_, {}, 13, true);
    body.addWidget(balance_);
    action_ = button(sheet_, tr("Credit invoice"), Variant::Default);
    body.addWidget(action_, 0, Qt::AlignTrailing);
    connect(action_, &Button::clicked, this, [this] {
        if (!credit_) setCreditMode(true);
        else if (issued_) editCredit();
        else issueCredit();
    });
    refresh();
}
void InvoiceCredit::setDocument(const QString& number, const QString& seller, const QString& buyer,
                                const QString& dueDate) {
    sheet_->setTitle(tr("Invoice %1").arg(number));
    sheet_->setDescription(tr("%1 to %2 · Due %3").arg(seller, buyer, dueDate));
}
void InvoiceCredit::setLines(QList<InvoiceLine> lines) {
    clearWidgets(items_);
    rows_.clear();
    const bool wasIssued = std::exchange(issued_, false);
    lines_ = std::move(lines);
    for (int i = 0; i < lines_.size(); ++i) {
        lines_[i] = normalized(lines_.at(i));
        auto* row = new Row(this, i);
        items_->addWidget(row);
        rows_.append(row);
    }
    refresh();
    if (wasIssued) emit issuedChanged(false);
    emit linesChanged();
}
void InvoiceCredit::setLine(int index, InvoiceLine line) {
    if (issued_ || index < 0 || index >= lines_.size()) return;
    line = normalized(std::move(line));
    if (lines_.at(index) == line) return;
    lines_[index] = std::move(line);
    refresh();
    emit linesChanged();
}
InvoiceTotals InvoiceCredit::invoiceTotals() const { return totals(lines_, false); }
InvoiceTotals InvoiceCredit::creditTotals() const { return totals(lines_, true); }
void InvoiceCredit::setCreditMode(bool credit) {
    credit_ = credit;
    (credit ? note_ : document_)->setChecked(true);
    refresh();
}
void InvoiceCredit::issueCredit() {
    const auto cents = creditTotals().totalCents();
    if (issued_ || cents <= 0) return;
    issued_ = true;
    refresh();
    emit issuedChanged(true);
    emit creditIssued(cents);
}
void InvoiceCredit::editCredit() {
    if (!issued_) return;
    issued_ = false;
    refresh();
    emit issuedChanged(false);
}
void InvoiceCredit::refresh() {
    for (auto* row : std::as_const(rows_)) row->sync();
    add_->setVisible(!issued_ && !credit_);
    const auto invoice = invoiceTotals(), credit = creditTotals();
    const auto shown = credit_ ? credit : invoice;
    subtotal_->setText(money(shown.subtotalCents));
    tax_->setText(money(shown.taxCents));
    total_->setText((credit_ && credit.totalCents() ? "−" : "") + money(shown.totalCents()));
    balance_->setVisible(credit_ || issued_);
    balance_->setText((issued_ ? tr("Credit issued · Balance %1") : tr("Balance after credit: %1"))
                      .arg(money(invoice.totalCents() - credit.totalCents())));
    action_->setText(!credit_ ? (issued_ ? tr("View credit note") : tr("Credit invoice"))
                             : (issued_ ? tr("Edit credit note") : tr("Issue credit note")));
    action_->setEnabled(shown.totalCents() > 0);
}

class PricingPlans::Tile final : public Card {
public:
    Tile(const PricingPlan& plan, PricingPlans* owner) : Card(owner) {
        auto& body = content();
        body.setSpacing(9);
        auto* heading = new QHBoxLayout;
        heading->addWidget(text(this, plan.name, 16), 1);
        if (!plan.badge.isEmpty()) heading->addWidget(new Badge(plan.badge, this));
        body.addLayout(heading);
        price = text(this, {}, 24);
        term = text(this, {}, 12, true);
        body.addWidget(price);
        body.addWidget(term);
        body.addWidget(new Separator(Qt::Horizontal, this));
        for (const auto& limit : plan.limits) body.addWidget(text(this, limit));
        choose = button(this, tr("Choose plan"));
        choose->setButtonSize(ButtonSize::Default);
        body.addWidget(choose);
        connect(choose, &Button::clicked, owner, [owner, id = plan.id] { owner->selectPlan(id); });
        features = text(this, plan.features.join("\n"), 13, true);
        body.addWidget(features);
        body.addStretch();
    }
    QLabel *price, *term, *features;
    Button* choose;
};

PricingPlans::PricingPlans(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Pricing plans"));
    auto* root = stack(this);
    root->addLayout(choices(this, monthly_, yearly_, tr("Monthly"), tr("Yearly")));
    connect(monthly_, &QAbstractButton::clicked, this, [this] { setCycle(BillingCycle::Monthly); });
    connect(yearly_, &QAbstractButton::clicked, this, [this] { setCycle(BillingCycle::Yearly); });
    cards_ = new Columns;
    root->addLayout(cards_);
    detailsButton_ = button(this, tr("Hide details"), Variant::Ghost);
    root->addWidget(detailsButton_, 0, Qt::AlignHCenter);
    connect(detailsButton_, &Button::clicked, this, [this] { setDetailsVisible(!details_); });
    refresh();
}
void PricingPlans::setPlans(QList<PricingPlan> plans) {
    QSet<QString> ids;
    plans.removeIf([&ids](const PricingPlan& plan) {
        if (plan.id.isEmpty() || ids.contains(plan.id)) return true;
        ids.insert(plan.id);
        return false;
    });
    clearWidgets(cards_);
    tiles_.clear();
    plans_ = std::move(plans);
    for (auto& plan : plans_) {
        plan.monthlyCents = std::max<qint64>(0, plan.monthlyCents);
        plan.yearlyMonthlyCents = std::clamp<qint64>(plan.yearlyMonthlyCents, 0, std::numeric_limits<qint64>::max() / 12);
        auto* tile = new Tile(plan, this);
        tiles_.append(tile);
        cards_->addWidget(tile);
    }
    const bool removed = !selected_.isEmpty() && !ids.contains(selected_);
    if (removed) selected_.clear();
    refresh();
    emit plansChanged();
    if (removed) emit planChanged({}, selectedCycle_);
}
void PricingPlans::setCycle(BillingCycle cycle) {
    if (cycle == cycle_) return;
    cycle_ = cycle;
    (cycle == BillingCycle::Monthly ? monthly_ : yearly_)->setChecked(true);
    refresh();
    emit cycleChanged(cycle_);
}
void PricingPlans::selectPlan(const QString& id) {
    if (selected_ == id && selectedCycle_ == cycle_) return;
    if (std::ranges::find(plans_, id, &PricingPlan::id) == plans_.end()) return;
    selected_ = id;
    selectedCycle_ = cycle_;
    refresh();
    emit planChanged(selected_, selectedCycle_);
}
void PricingPlans::setDetailsVisible(bool visible) {
    if (details_ == visible) return;
    details_ = visible;
    refresh();
    emit detailsVisibleChanged(details_);
}
void PricingPlans::refresh() {
    bool anyDetails = false;
    for (int i = 0; i < plans_.size(); ++i) {
        const auto& plan = plans_.at(i);
        auto* tile = tiles_.at(i);
        const bool current = selected_ == plan.id && selectedCycle_ == cycle_;
        const bool yearly = cycle_ == BillingCycle::Yearly;
        const qint64 price = yearly ? plan.yearlyMonthlyCents : plan.monthlyCents;
        tile->price->setText(tr("%1 / mo").arg(money(price)));
        tile->term->setText(yearly ? tr("%1 billed yearly").arg(money(price * 12)) : tr("Billed monthly"));
        tile->choose->setText(current ? tr("Current plan") : tr("Choose plan"));
        tile->choose->setAccessibleName((current ? tr("Current plan: %1") : tr("Choose %1")).arg(plan.name));
        tile->choose->setVariant(current ? Variant::Secondary : plan.badge.isEmpty() ? Variant::Outline : Variant::Default);
        tile->choose->setIcon(current ? werkIcon("check") : QIcon{});
        tile->choose->setEnabled(!current);
        tile->features->setVisible(details_ && !plan.features.isEmpty());
        anyDetails |= !plan.features.isEmpty();
    }
    detailsButton_->setVisible(anyDetails);
    detailsButton_->setText(details_ ? tr("Hide details") : tr("Show details"));
    detailsButton_->setIcon(werkIcon(details_ ? "chevron-up" : "chevron-down"));
}

BillingSettings::BillingSettings(QWidget* parent) : QWidget(parent) {
    setAccessibleName(tr("Billing settings"));
    auto* root = stack(this);
    auto* card = new Card(this);
    root->addWidget(card);
    auto& body = card->content();
    body.addWidget(text(card, tr("Current subscription"), 12, true));
    auto* status = new QHBoxLayout;
    current_ = text(card, {}, 16);
    cancel_ = button(card, tr("Cancel plan"));
    status->addWidget(current_, 1);
    status->addWidget(cancel_);
    body.addLayout(status);
    connect(cancel_, &Button::clicked, this, [this] { setCanceled(!canceled_); });
    auto* contact = new QHBoxLayout;
    contact->setSpacing(6);
    contact_ = new Input(card);
    contact_->setAccessibleName(tr("Billing email"));
    contact_->setPlaceholderText(tr("Billing email"));
    contact_->setInputMethodHints(Qt::ImhEmailCharactersOnly);
    auto* save = button(card, tr("Save"), Variant::Secondary);
    auto* discard = button(card, tr("Discard"), Variant::Ghost);
    save->setAccessibleName(tr("Save billing email"));
    discard->setAccessibleName(tr("Discard billing email changes"));
    contact->addWidget(contact_, 1);
    contact->addWidget(save);
    contact->addWidget(discard);
    body.addLayout(contact);
    connect(save, &Button::clicked, this, [this] { setBillingEmail(contact_->text()); });
    connect(contact_, &Input::returnPressed, save, &Button::click);
    connect(discard, &Button::clicked, this, [this] { contact_->setText(email_); });
    pricing_ = new PricingPlans(this);
    root->addWidget(pricing_);
    connect(pricing_, &PricingPlans::plansChanged, this, &BillingSettings::refresh);
    connect(pricing_, &PricingPlans::planChanged, this, [this] {
        setCanceled(false);
        refresh();
    });
    refresh();
}
void BillingSettings::setCanceled(bool canceled) {
    if (canceled_ == canceled || (canceled && pricing_->selectedPlan().isEmpty())) return;
    canceled_ = canceled;
    refresh();
    emit canceledChanged(canceled_);
}
void BillingSettings::setBillingEmail(const QString& email) {
    const auto trimmed = email.trimmed();
    contact_->setText(trimmed);
    if (trimmed == email_) return;
    email_ = trimmed;
    emit billingEmailChanged(email_);
}
void BillingSettings::refresh() {
    const auto& plans = pricing_->plans();
    const auto it = std::ranges::find(plans, pricing_->selectedPlan(), &PricingPlan::id);
    cancel_->setVisible(it != plans.end());
    cancel_->setText(canceled_ ? tr("Resume plan") : tr("Cancel plan"));
    const auto cycle = pricing_->selectedCycle() == BillingCycle::Monthly ? tr("Monthly") : tr("Yearly");
    current_->setText(it == plans.end() ? tr("No plan selected")
        : tr("%1 · %2 · %3").arg(it->name, cycle, canceled_ ? tr("Cancels at renewal") : tr("Active")));
}

} // namespace shadcn
