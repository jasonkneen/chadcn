// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/widgets.hpp>
#include <QStringList>

namespace shadcn {

class Select;

struct KpiMetric {
    QString id;
    QString name;
    QList<double> values;
    QList<double> previous = {};
    QStringList labels = {};
    QString prefix = {};
    bool lowerIsBetter = false;
    bool visible = true;
};

/// Values are samples, summed for the headline and compared with the previous series.
class KpiBoard : public QWidget {
    Q_OBJECT
public:
    explicit KpiBoard(QWidget* parent = nullptr);
    void setMetrics(QList<KpiMetric> metrics);
    [[nodiscard]] const QList<KpiMetric>& metrics() const { return metrics_; }
    void moveMetric(int from, int to);
    void setMetricVisible(int index, bool visible);
signals:
    void orderChanged(const QStringList& ids);
    void visibilityChanged(const QString& id, bool visible);
private:
    void refresh(int selected);
    void updateControls();
    QList<KpiMetric> metrics_;
    Select* picker_;
    Button* earlier_;
    Button* later_;
    Checkbox* show_;
    QLabel* empty_;
    QHBoxLayout* cards_;
};

/// Money uses integer cents. A negative initial credit means the full pre-tax line.
struct InvoiceLine {
    QString name;
    int quantity = 1;
    qint64 unitCents = 0;
    int taxBasisPoints = 0; // 100 = 1%
    qint64 creditCents = -1;
    bool selected = true;
    bool operator==(const InvoiceLine&) const = default;
};

struct InvoiceTotals {
    qint64 subtotalCents = 0;
    qint64 taxCents = 0;
    [[nodiscard]] qint64 totalCents() const { return subtotalCents + taxCents; }
};

/// Local invoice and credit-note editor. Tax is rounded per line, half up.
class InvoiceCredit : public QWidget {
    Q_OBJECT
public:
    explicit InvoiceCredit(QWidget* parent = nullptr);
    void setDocument(const QString& number, const QString& seller, const QString& buyer,
                     const QString& dueDate);
    void setLines(QList<InvoiceLine> lines);
    [[nodiscard]] const QList<InvoiceLine>& lines() const { return lines_; }
    void setLine(int index, InvoiceLine line);
    [[nodiscard]] InvoiceTotals invoiceTotals() const;
    [[nodiscard]] InvoiceTotals creditTotals() const;
    void setCreditMode(bool credit);
    [[nodiscard]] bool creditMode() const { return credit_; }
    [[nodiscard]] bool isIssued() const { return issued_; }
    void issueCredit();
    void editCredit();
signals:
    void linesChanged();
    void creditIssued(qint64 totalCents);
    void issuedChanged(bool issued);
private:
    class Row;
    void refresh();
    QList<InvoiceLine> lines_;
    QList<Row*> rows_;
    Card* sheet_;
    QVBoxLayout* items_;
    QAbstractButton* document_;
    QAbstractButton* note_;
    QLabel* subtotal_;
    QLabel* tax_;
    QLabel* total_;
    QLabel* balance_;
    Button* add_;
    Button* action_;
    bool credit_ = false;
    bool issued_ = false;
};

enum class BillingCycle { Monthly, Yearly };

struct PricingPlan {
    QString id;
    QString name;
    qint64 monthlyCents = 0;
    qint64 yearlyMonthlyCents = 0; // Monthly equivalent on the annual cycle.
    QStringList limits = {};
    QStringList features = {};
    QString badge = {};
};

/// Changing the displayed cycle previews prices without changing the subscription.
class PricingPlans : public QWidget {
    Q_OBJECT
public:
    explicit PricingPlans(QWidget* parent = nullptr);
    void setPlans(QList<PricingPlan> plans);
    [[nodiscard]] const QList<PricingPlan>& plans() const { return plans_; }
    void setCycle(BillingCycle cycle);
    [[nodiscard]] BillingCycle cycle() const { return cycle_; }
    void selectPlan(const QString& id);
    [[nodiscard]] QString selectedPlan() const { return selected_; }
    [[nodiscard]] BillingCycle selectedCycle() const { return selectedCycle_; }
    void setDetailsVisible(bool visible);
    [[nodiscard]] bool detailsVisible() const { return details_; }
signals:
    void plansChanged();
    void cycleChanged(shadcn::BillingCycle cycle);
    void planChanged(const QString& id, shadcn::BillingCycle cycle);
    void detailsVisibleChanged(bool visible);
private:
    class Tile;
    void refresh();
    QList<PricingPlan> plans_;
    QList<Tile*> tiles_;
    QHBoxLayout* cards_;
    QAbstractButton* monthly_;
    QAbstractButton* yearly_;
    Button* detailsButton_;
    BillingCycle cycle_ = BillingCycle::Monthly;
    BillingCycle selectedCycle_ = BillingCycle::Monthly;
    QString selected_;
    bool details_ = true;
};

/// Subscription status and contact settings paired with a plan picker. No I/O.
class BillingSettings : public QWidget {
    Q_OBJECT
public:
    explicit BillingSettings(QWidget* parent = nullptr);
    [[nodiscard]] PricingPlans& pricing() const { return *pricing_; }
    void setCanceled(bool canceled);
    [[nodiscard]] bool isCanceled() const { return canceled_; }
    void setBillingEmail(const QString& email);
    [[nodiscard]] QString billingEmail() const { return email_; }
signals:
    void canceledChanged(bool canceled);
    void billingEmailChanged(const QString& email);
private:
    void refresh();
    PricingPlans* pricing_;
    QLabel* current_;
    Button* cancel_;
    Input* contact_;
    QString email_;
    bool canceled_ = false;
};

} // namespace shadcn

Q_DECLARE_METATYPE(shadcn::BillingCycle)
