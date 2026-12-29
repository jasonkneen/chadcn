// SPDX-License-Identifier: MIT
#include <shadcn/billing.hpp>
#include <shadcn/data.hpp>

namespace gallery {
using namespace shadcn;

QWidget* billing(const QString& slug, QWidget* parent) {
    if (slug == "kpi-board") {
        auto* body = new QWidget(parent);
        auto* stack = new QVBoxLayout(body);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(12);
        auto* period = new Select(body);
        period->setAccessibleName(QObject::tr("Reporting period"));
        period->addItems({"Last 7 days", "Last 4 weeks"});
        stack->addWidget(period, 0, Qt::AlignLeading);
        auto* board = new KpiBoard(body);
        stack->addWidget(board);
        const QStringList days{"M", "T", "W", "T", "F", "S", "S"};
        const QStringList weeks{"W1", "W2", "W3", "W4"};
        board->setMetrics({
            {"sales", "Net sales", {210, 285, 248, 370, 322, 465, 521}, {185, 250, 240, 290, 275, 400, 440}, days, "$"},
            {"orders", "Orders", {24, 31, 28, 34, 40, 42, 58}, {19, 23, 25, 32, 36, 40, 44}, days},
            {"returns", "Returns", {4, 2, 5, 3, 2, 1, 2}, {3, 5, 3, 2, 5, 2, 4}, days, {}, true}
        });
        const auto daily = board->metrics();
        const QList<KpiMetric> weekly{
            {"sales", "Net sales", {620, 520, 795, 884}, {550, 540, 620, 760}, weeks, "$"},
            {"orders", "Orders", {78, 68, 88, 96}, {62, 58, 72, 74}, weeks},
            {"returns", "Returns", {6, 4, 2, 5}, {3, 3, 4, 5}, weeks, {}, true}
        };
        QObject::connect(period, &Select::currentIndexChanged, board, [board, daily, weekly](int index) {
            auto metrics = board->metrics();
            for (auto& metric : metrics) {
                for (const auto& sample : index == 0 ? daily : weekly) {
                    if (metric.id != sample.id) continue;
                    const bool visible = metric.visible;
                    metric = sample;
                    metric.visible = visible;
                }
            }
            board->setMetrics(metrics);
        });
        return body;
    }
    if (slug == "invoice-credit") {
        auto* invoice = new InvoiceCredit(parent);
        invoice->setDocument("INV-082", "Fieldwork Studio", "Pine Press", "15 Oct 2026");
        invoice->setLines({{"Layout design", 3, 8500, 800}, {"Proof copies", 18, 375, 800},
                           {"Local delivery", 1, 1400, 0, 1400, false}});
        return invoice;
    }
    if (slug == "pricing-plans") {
        auto* settings = new BillingSettings(parent);
        settings->setBillingEmail("accounts@pine.example");
        settings->pricing().setPlans({
            {"solo", "Solo", 1200, 1000, {"1 editor", "5 projects"}, {"Weekly reports", "Email support"}},
            {"crew", "Crew", 3500, 2800, {"8 editors", "50 projects"}, {"Daily reports", "Version history"}, "Popular"},
            {"studio", "Studio", 8200, 6900, {"25 editors", "Unlimited projects"}, {"Live reports", "Priority support"}}
        });
        settings->pricing().selectPlan("solo");
        return settings;
    }
    return nullptr;
}

} // namespace gallery
