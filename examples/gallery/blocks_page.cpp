// SPDX-License-Identifier: MIT
#include "demos.hpp"
#include "host.hpp"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWidget>

namespace gallery {
QWidget* blocksPage(QWidget* parent) {
    auto* page = new QWidget(parent);
    auto* stack = new QVBoxLayout(page);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(40);
    stack->setAlignment(Qt::AlignTop);

    const auto add = [=](const QString& id, const QString& title, const QString& description) {
        // A single expanding item fills the stage up to its cap, then stays centred.
        auto* stage = new QWidget(page);
        auto* row = new QHBoxLayout(stage);
        row->setContentsMargins(0, 0, 0, 0);
        auto* preview = block(id, stage);
        preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        row->addWidget(preview, 1);
        stack->addWidget(section(page, title, description, stage, id));
    };
    add("block-dashboard", "Dashboard", "Figures, a chart and a sortable table.");
    add("block-agent-run", "Agent run", "A plan that waits for approval before a risky step.");
    add("block-team", "Team members", "Invites, roles and removal.");
    add("block-sign-in", "Sign in", "A form with inline validation.");
    return page;
}
} // namespace gallery
