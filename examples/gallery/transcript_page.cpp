// SPDX-License-Identifier: MIT
#include <shadcn/ai.hpp>
#include <shadcn/ai_core.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/feedback.hpp>
#include <shadcn/widgets.hpp>

#include <QDesktopServices>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <string>
#include <utility>

namespace gallery {
namespace {
using namespace shadcn;
using ai::MessageRole;
using ai::ToolUIPartState;
using ai::UIMessagePartKind;

// [demo:wasm-chat] Transcript model
class TranscriptCard final : public Card {
public:
    explicit TranscriptCard(QWidget* parent) : Card(parent) {
        layout()->setContentsMargins(0, 16, 0, 16);
        auto& body = content();
        body.setContentsMargins(16, 0, 16, 0);
        body.setSpacing(16);

        status_->setVariant(Variant::Secondary);
        auto* usage = new QHBoxLayout;
        usage->setSpacing(6);
        usage->addWidget(context_);
        usage->addWidget(tokens_);
        summary_->setSpacing(8);
        summary_->addWidget(status_, 0, Qt::AlignRight);
        summary_->addLayout(usage);
        body.addLayout(summary_);
        body.setAlignment(summary_, Qt::AlignRight);

        thread_->setSpacing(16);
        body.addLayout(thread_);
        auto* composer = new InputGroup(this);
        input_ = new Input(composer);
        input_->setAccessibleName(QStringLiteral("Message"));
        input_->setPlaceholderText(QStringLiteral("Send a message to the C++ model"));
        composer->addInput(*input_);
        auto& send = composer->addButton(QStringLiteral("Send"));
        send.setButtonSize(ButtonSize::Sm);
        send.setVariant(Variant::Default);
        body.addWidget(composer);
        connect(&send, &Button::clicked, this, &TranscriptCard::submit);
        connect(input_, &Input::returnPressed, this, &TranscriptCard::submit);

        QElapsedTimer timer;
        timer.start();
        startConversation();
        updateSummary(timer);
        appendTurn();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        Card::resizeEvent(event);
        summary_->setDirection(width() < 380 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        confirmation_->setTitle(width() < 360 ? QStringLiteral("Allow?")
                                              : QStringLiteral("Allow this command?"));
    }

private:
    void startConversation() {
        chat_.setUsage({8420, 1260, 980, 128000});
        chat_.pushMessage({"u1", MessageRole::User, {}});
        chat_.appendTextDelta("u1", "Bring shadcn-cpp up to date with the latest AI components and themes.");

        ai::UIMessagePart reasoning;
        reasoning.kind = UIMessagePartKind::Reasoning;
        reasoning.text = "Inspecting shadcn-ui/ui @ 7d685c2, vercel/ai-elements @ 3f8282d, and vercel/ai @ 09efe89. "
                         "Mapping OKLCH themes and UIMessagePart types to pure C++23.";
        ai::UIMessagePart source;
        source.kind = UIMessagePartKind::SourceUrl;
        source.title = "shadcn/ui AI Elements";
        source.url = "https://www.ui.shadcn.com/docs/ai-elements";
        ai::UIMessagePart build;
        build.kind = UIMessagePartKind::Tool;
        build.toolName = "run_command";
        build.toolCallId = "call_build_wasm";
        build.toolState = ToolUIPartState::ApprovalRequested;
        build.inputJson = R"({"cmd":"bash tools/build-wasm.sh"})";
        chat_.pushMessage({"a1", MessageRole::Assistant, {reasoning, source, build}});
        chat_.appendTextDelta("a1", "I ported all 24 official themes, CodeBlock, Trace, and every AI Elements widget. "
                                    "Ready to run the ftlc-wasm32-wasi build check.");
        chat_.addCheckpoint("cp1", "Initial AI sync");
    }

    const ai::UIMessagePart& buildPart() const {
        const auto& parts = chat_.messages()[1].parts;
        return *std::ranges::find(parts, UIMessagePartKind::Tool, &ai::UIMessagePart::kind);
    }

    void respond(bool approved) {
        QElapsedTimer timer;
        timer.start();
        const auto& request = buildPart();
        if (request.toolState != ToolUIPartState::ApprovalRequested ||
            !chat_.respondToolApproval("a1", request.toolCallId, approved)) return;

        // The command and result are transcript data only, never a process invocation.
        auto result = request;
        if (approved) {
            result.toolState = ToolUIPartState::OutputAvailable;
            result.outputJson = R"({"exit":0,"compiler":"ftlc-wasm32-wasi","tests":"6/6 passed"})";
            if (chat_.checkpoints().size() == 1) chat_.setUsage({9120, 1840, 1120, 128000});
        } else {
            result.toolState = ToolUIPartState::OutputDenied;
            result.errorText = "Tool execution denied by user.";
        }
        chat_.upsertToolPart("a1", std::move(result));
        chat_.setStatus(ai::ChatStatus::Ready);
        updateSummary(timer);
        updateTool();
    }

    void submit() {
        const auto prompt = input_->text().trimmed().toStdString();
        if (prompt.empty()) return;
        input_->clear();
        QElapsedTimer timer;
        timer.start();
        // A prompt is not permission to run a tool. Keep any outstanding request actionable.
        const auto turn = std::to_string(chat_.checkpoints().size() + 1);
        const auto user = "u" + turn;
        const auto reply = "a" + turn;
        chat_.pushMessage({user, MessageRole::User, {}});
        chat_.appendTextDelta(user, prompt);
        chat_.pushMessage({reply, MessageRole::Assistant, {}});
        chat_.appendReasoningDelta(reply, "Processed prompt inside ftlc-wasm32-wasi C++23 runtime.");
        chat_.appendTextDelta(reply, "WASM C++23 received: ");
        chat_.appendTextDelta(reply, prompt);
        chat_.appendTextDelta(reply, " — rendered via shadcn::ai::ChatTranscript.");
        chat_.addCheckpoint("cp" + turn, "After user prompt");
        chat_.setStatus(ai::ChatStatus::Ready);
        chat_.setUsage({10240, 2240, 1480, 128000});
        updateSummary(timer);
        appendTurn();
        input_->setFocus();
        QTimer::singleShot(0, this, [this] {
            for (auto* host = parentWidget(); host; host = host->parentWidget()) {
                if (auto* area = qobject_cast<QScrollArea*>(host)) {
                    area->ensureWidgetVisible(input_);
                    break;
                }
            }
        });
    }

    void updateSummary(const QElapsedTimer& timer) {
        const double ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        status_->setText(QStringLiteral("%1 · %2 ms").arg(QString::fromUtf8(ai::status_name(chat_.status())))
                             .arg(ms, 0, 'f', 1));
        const auto usage = chat_.usage();
        context_->setUsage(usage.input, usage.output, usage.reasoning, usage.limit);
        tokens_->setText(QStringLiteral("(%1 / %2)").arg(QString::fromStdString(ai::format_tokens(usage.total())),
                                                         QString::fromStdString(ai::format_tokens(usage.limit))));
    }

    void updateTool() {
        const auto& part = buildPart();
        const bool pending = part.toolState == ToolUIPartState::ApprovalRequested;
        if (!part.errorText.empty()) tool_->setErrorText(QString::fromStdString(part.errorText));
        else tool_->setOutput(QString::fromStdString(part.outputJson), QStringLiteral("json"));
        tool_->setPartState(part.toolState);
        tool_->setTitle(QString::fromStdString(part.toolName));
        if (pending) tool_->setDescription(QStringLiteral("Pending"));
        tool_->setOpen(true);
        if (pending) confirmation_->setState(ConfirmationState::Pending);
        confirmation_->setVisible(pending);
    }

    void addSteps(Trace& steps, const ai::UIMessage& reply) {
        for (const auto& part : reply.parts) {
            if (part.kind == UIMessagePartKind::Reasoning) {
                auto* reasoning = new Reasoning(&steps);
                reasoning->setReasoningText(QString::fromStdString(part.text));
                reasoning->setTitle(QStringLiteral("Reasoning"));
                steps.addWidget(*reasoning);
            } else if (part.kind == UIMessagePartKind::SourceUrl) {
                const auto host = ai::extract_hostname(part.url);
                auto& link = steps.addLink(QString::fromStdString(host.empty() ? part.title : host),
                                           QUrl(QString::fromStdString(part.url)));
                link.setToolTip(QString::fromStdString(part.title));
                connect(&steps, &Trace::linkActivated, &steps, [](const QUrl& url) {
                    if (url.scheme() == QStringLiteral("https")) QDesktopServices::openUrl(url);
                });
            } else if (part.kind == UIMessagePartKind::Tool) {
                tool_ = new ToolCall(QString::fromStdString(part.toolName), &steps);
                tool_->setSpread(true);
                tool_->setInput(QString::fromStdString(part.inputJson));
                steps.addWidget(*tool_);
                confirmation_ = new Confirmation(&steps);
                confirmation_->setTitle(QStringLiteral("Allow this command?"));
                steps.addWidget(*confirmation_);
                connect(confirmation_, &Confirmation::approved, this, [this] { respond(true); });
                connect(confirmation_, &Confirmation::denied, this, [this] { respond(false); });
                updateTool();
            }
        }
    }

    void appendTurn() {
        const auto& checkpoint = chat_.checkpoints().back();
        const auto& user = chat_.messages()[checkpoint.messageIndex - 2];
        const auto& reply = chat_.messages()[checkpoint.messageIndex - 1];
        auto* turn = new QWidget(this);
        auto* items = new QVBoxLayout(turn);
        items->setContentsMargins(0, 0, 0, 0);
        items->setSpacing(16);
        auto* bubble = new Bubble({}, turn);
        bubble->setAlign(BubbleAlign::End);
        bubble->setVariant(BubbleVariant::Secondary);
        bubble->setMaximumWidth(576);
        bubble->setText(QString::fromStdString(user.plainText()));
        items->addWidget(bubble, 0, Qt::AlignRight);

        auto* response = new AssistantMessage(turn);
        auto* steps = new Trace(response);
        steps->content().setSpacing(10);
        addSteps(*steps, reply);
        response->addTraceWidget(*steps);
        response->setText(QString::fromStdString(reply.plainText())); // Plain text, never Markdown.
        response->setActionsVisible(false);
        items->addWidget(response);

        auto* marker = new Checkpoint(QString::fromStdString(checkpoint.label), turn);
        items->addWidget(marker);
        thread_->addWidget(turn);
        // Core checkpoints truncate messages, but don't snapshot edits to an earlier tool or usage.
        connect(marker, &Checkpoint::restoreRequested, this,
                [this, id = checkpoint.id, usage = chat_.usage(), build = buildPart()] {
            QElapsedTimer timer;
            timer.start();
            if (!chat_.restoreCheckpoint(id)) return;
            chat_.setUsage(usage);
            chat_.upsertToolPart("a1", build);
            updateSummary(timer);
            updateTool();
            while (thread_->count() > static_cast<int>(chat_.checkpoints().size())) {
                auto* tail = thread_->itemAt(thread_->count() - 1)->widget();
                thread_->removeWidget(tail);
                tail->hide();
                tail->deleteLater();
            }
        });
    }

    ai::ChatTranscript chat_;
    QHBoxLayout* summary_ = new QHBoxLayout;
    Badge* status_ = new Badge({}, this);
    ContextUsage* context_ = new ContextUsage(this);
    QLabel* tokens_ = new QLabel(this);
    QVBoxLayout* thread_ = new QVBoxLayout;
    Input* input_;
    ToolCall* tool_ = nullptr;
    Confirmation* confirmation_ = nullptr;
};
} // namespace

QWidget* transcriptPage(QWidget* parent) {
    return new TranscriptCard(parent);
}
// [/demo:wasm-chat]

} // namespace gallery
