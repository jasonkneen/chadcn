// SPDX-License-Identifier: MIT
// Local previews of chadcn studio blocks, Copyright (c) 2026 Jason Kneen.
#include <shadcn/studio_blocks.hpp>
#include <shadcn/widgets.hpp>

namespace gallery {
QWidget* studioBlocks(const QString& slug, QWidget* parent) {
    const bool schema = slug == "schema-builder", chat = slug == "ai-chat-bar";
    if (!schema && !chat && slug != "ai-todo-list") return nullptr;
    auto* stage = new QWidget(parent);
    stage->setMinimumHeight(schema ? 440 : chat ? 320 : 280);
    auto* layout = new QVBoxLayout(stage);
    layout->setContentsMargins(8, 24, 8, 24);
    layout->setAlignment(schema ? Qt::AlignTop : Qt::AlignVCenter);
    auto* body = new QWidget(stage);
    body->setMaximumWidth(schema ? 540 : 471);
    body->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* content = new QVBoxLayout(body);
    content->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(body);
    if (schema) content->addWidget(new shadcn::SchemaBuilder(body));
    else if (chat) {
        auto* bar = new shadcn::AIChatBar(body);
        auto* status = new shadcn::Label("Local preview · No messages leave this window", body);
        status->setWordWrap(true);
        status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        status->setTextFormat(Qt::PlainText);
        content->addWidget(bar);
        content->addWidget(status);
        auto* delay = new QTimer(bar);
        delay->setSingleShot(true);
        QObject::connect(bar, &shadcn::AIChatBar::submitted, bar, [=](const auto& message) {
            bar->setBusy(true);
            status->setText(QString("Local preview · %1 · %2").arg(message.mode,
                message.text.isEmpty() ? QString("Attachment") : message.text.left(100)));
            delay->start(6500);
        });
        QObject::connect(delay, &QTimer::timeout, bar, [bar] { bar->setBusy(false); });
        QObject::connect(bar, &shadcn::AIChatBar::stopRequested, bar, [=] {
            delay->stop();
            status->setText("Local preview stopped");
        });
    } else content->addWidget(new shadcn::AITodoList(body));
    return stage;
}
} // namespace gallery
