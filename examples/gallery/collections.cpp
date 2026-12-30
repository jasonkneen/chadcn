// SPDX-License-Identifier: MIT
#include "host.hpp"
#include <shadcn/werk_controls.hpp>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace gallery {
QWidget* studioBlocks(const QString&, QWidget*);
QWidget* business(const QString&, QWidget*);
QWidget* agentControls(const QString&, QWidget*);
QWidget* knowledge(const QString&, QWidget*);
QWidget* billing(const QString&, QWidget*);
QWidget* workbench(const QString&, QWidget*);
QWidget* effects(const QString&, QWidget*);
QWidget* feedbackForm(const QString&, QWidget*);

namespace {
struct Entry {
    const char* slug;
    const char* title;
    const char* source;
    const char* module;
    QWidget* (*create)(const QString&, QWidget*);
};
constexpr Entry entries[] = {
    {"schema-builder", "JSON Schema Builder", "chadcn", "studio_blocks", studioBlocks},
    {"ai-chat-bar", "AI Chat Bar", "chadcn", "studio_blocks", studioBlocks},
    {"ai-todo-list", "AI Todo List", "chadcn", "studio_blocks", studioBlocks},
    {"crm-pipeline", "CRM Pipeline", "chadcn", "business", business},
    {"mail-workspace", "Mail Workspace", "chadcn", "business", business},
    {"motion-effects", "Motion Effects", "chadcn · Magic UI", "effects", effects},
    {"command-menu", "Command Menu", "chadcn · Blocks", "effects", effects},
    {"agent-lanes", "Agent Lanes", "AffectUI", "agent_controls", agentControls},
    {"autonomy-dial", "Autonomy Dial", "AffectUI", "agent_controls", agentControls},
    {"decision-inbox", "Decision Inbox", "AffectUI", "agent_controls", agentControls},
    {"prompt-library", "Prompt Library", "AffectUI", "knowledge", knowledge},
    {"memory-panel", "Memory Panel", "AffectUI", "knowledge", knowledge},
    {"experiments", "Experiments & Evaluations", "AffectUI", "knowledge", knowledge},
    {"agent-inspector", "Agent Graph Inspector", "AffectUI", "workbench", workbench},
    {"code-workspace", "Code Workspace", "AffectUI", "workbench", workbench},
    {"kpi-board", "KPI Board", "AffectUI", "billing", billing},
    {"invoice-credit", "Invoices & Credits", "AffectUI", "billing", billing},
    {"pricing-plans", "Pricing & Billing", "AffectUI", "billing", billing},
    {"feedback-form", "Feedback Form", "Forms", "feedback_form", feedbackForm},
};

const Entry* findEntry(const QString& slug) {
    for (const auto& item : entries) if (slug == item.slug) return &item;
    return nullptr;
}

class Collections final : public QWidget {
public:
    explicit Collections(QWidget* parent) : QWidget(parent) {
        layout_->setContentsMargins(0, 0, 0, 0);
        layout_->setSpacing(18);
        layout_->setSizeConstraint(QLayout::SetNoConstraint);
        using Select = shadcn::SearchSelect;
        QList<Select::Option> options;
        for (const auto& item : entries) options.append({item.slug, item.title, {}, item.source});
        select_->setObjectName("collectionPicker");
        select_->setAccessibleName(tr("Browse collections"));
        select_->setSearchPlaceholder(tr("Find a preview…"));
        select_->setOptions(options);
        select_->setMaximumWidth(340);
        layout_->addWidget(select_);
        connect(select_, &Select::activated, this, &navigate);
    }
    void open(const QString& slug) {
        const auto* entry = findEntry(slug);
        if (!entry) entry = entries;
        select_->setValue(entry->slug);
        if (shown_) shown_->hide();
        auto*& page = pages_[entry->slug];
        if (!page) {
            page = section(this, entry->title, entry->source, entry->create(entry->slug, this),
                           QStringLiteral("collection-") + entry->module);
            layout_->addWidget(page);
        }
        page->show();
        shown_ = page;
        updateGeometry();
    }
private:
    QVBoxLayout* layout_ = new QVBoxLayout(this);
    shadcn::SearchSelect* select_ = new shadcn::SearchSelect(this);
    QHash<QString, QWidget*> pages_;
    QWidget* shown_ = nullptr;
};
} // namespace

bool isCollection(const QString& slug) { return findEntry(slug) != nullptr; }
QWidget* collectionsPage(QWidget* parent) { return new Collections(parent); }
void openCollection(QWidget* page, const QString& slug) { static_cast<Collections*>(page)->open(slug); }
} // namespace gallery
