// SPDX-License-Identifier: MIT
// Design source: vercel/ai @ f403178 (packages/ai/src/ui/ui-messages.ts, chat.ts, process-ui-message-stream.ts).
#include <shadcn/ai_core.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace shadcn::ai {

int TokenUsage::total() const noexcept {
    const int i = input < 0 ? 0 : input;
    const int o = output < 0 ? 0 : output;
    const int r = reasoning < 0 ? 0 : reasoning;
    const long long sum = static_cast<long long>(i) + o + r;
    return static_cast<int>(std::min<long long>(sum, std::numeric_limits<int>::max()));
}

int TokenUsage::percent() const noexcept {
    if (limit <= 0) return 0;
    const auto used = total();
    if (used >= limit) return 100;
    const double ratio = static_cast<double>(used) / static_cast<double>(limit);
    const int pct = static_cast<int>(std::lround(ratio * 100.0));
    return std::clamp(pct, 0, 100);
}

std::string UIMessage::plainText() const {
    std::string out;
    for (const auto& part : parts) {
        if (part.kind == UIMessagePartKind::Text) out += part.text;
    }
    return out;
}

void ChatTranscript::setError(std::string message) {
    lastError_ = std::move(message);
    status_ = ChatStatus::Error;
}

void ChatTranscript::clearError() noexcept {
    lastError_.clear();
    if (status_ == ChatStatus::Error) status_ = ChatStatus::Ready;
}

void ChatTranscript::pushMessage(UIMessage message) {
    messages_.push_back(std::move(message));
}

UIMessage* ChatTranscript::findMessage(std::string_view messageId) noexcept {
    for (auto& msg : messages_) {
        if (msg.id == messageId) return &msg;
    }
    return nullptr;
}

void ChatTranscript::appendTextDelta(std::string_view messageId, std::string_view delta) {
    auto* msg = findMessage(messageId);
    if (!msg) return;
    if (!msg->parts.empty() && msg->parts.back().kind == UIMessagePartKind::Text) {
        msg->parts.back().text.append(delta);
        msg->parts.back().streamState = PartStreamState::Streaming;
        return;
    }
    UIMessagePart part;
    part.kind = UIMessagePartKind::Text;
    part.text.assign(delta);
    part.streamState = PartStreamState::Streaming;
    msg->parts.push_back(std::move(part));
}

void ChatTranscript::appendReasoningDelta(std::string_view messageId, std::string_view delta) {
    auto* msg = findMessage(messageId);
    if (!msg) return;
    if (!msg->parts.empty() && msg->parts.back().kind == UIMessagePartKind::Reasoning) {
        msg->parts.back().text.append(delta);
        msg->parts.back().streamState = PartStreamState::Streaming;
        return;
    }
    UIMessagePart part;
    part.kind = UIMessagePartKind::Reasoning;
    part.text.assign(delta);
    part.streamState = PartStreamState::Streaming;
    msg->parts.push_back(std::move(part));
}

void ChatTranscript::indexTools(const UIMessage& message) {
    const auto index = static_cast<std::size_t>(&message - messages_.data());
    if (indexedMessage_ == index) return;
    tools_.clear();
    for (std::size_t i = message.parts.size(); i > 0; --i) {
        const auto& part = message.parts[i - 1];
        if (part.kind == UIMessagePartKind::StepStart) break;
        if (part.toolCallId.empty()) continue;
        if (part.kind == UIMessagePartKind::Tool) tools_[part.toolCallId].fixed = i - 1;
        if (part.kind == UIMessagePartKind::DynamicTool) tools_[part.toolCallId].dynamic = i - 1;
    }
    indexedMessage_ = index;
}

void ChatTranscript::upsertToolPart(std::string_view messageId, UIMessagePart part) {
    auto* msg = findMessage(messageId);
    if (!msg) return;
    if (part.kind != UIMessagePartKind::DynamicTool) part.kind = UIMessagePartKind::Tool;
    if (part.toolCallId.empty()) {
        msg->parts.push_back(std::move(part));
        return;
    }
    indexTools(*msg);
    auto& positions = tools_[part.toolCallId];
    auto& index = part.kind == UIMessagePartKind::Tool ? positions.fixed : positions.dynamic;
    if (index == std::string::npos) {
        msg->parts.push_back(std::move(part));
        index = msg->parts.size() - 1;
    } else {
        msg->parts[index] = std::move(part);
    }
}

bool ChatTranscript::respondToolApproval(std::string_view messageId, std::string_view toolCallId,
                                         bool approved) {
    auto* msg = findMessage(messageId);
    if (!msg || toolCallId.empty()) return false;
    indexTools(*msg);
    const auto found = tools_.find(std::string(toolCallId));
    if (found == tools_.end()) return false;
    for (auto index : {found->second.fixed, found->second.dynamic}) {
        if (index == std::string::npos) continue;
        auto& part = msg->parts[index];
        if (part.toolState != ToolUIPartState::ApprovalRequested) continue;
        part.approvalGranted = approved;
        part.toolState = approved ? ToolUIPartState::ApprovalResponded
                                  : ToolUIPartState::OutputDenied;
        return true;
    }
    return false;
}

void ChatTranscript::addCheckpoint(std::string id, std::string label) {
    checkpoints_.push_back({std::move(id), std::move(label), messages_.size(), usage_});
}

bool ChatTranscript::restoreCheckpoint(std::string_view id) {
    for (std::size_t i = 0; i < checkpoints_.size(); ++i) {
        if (checkpoints_[i].id == id) {
            const auto keep = std::min(checkpoints_[i].messageIndex, messages_.size());
            messages_.resize(keep);
            indexedMessage_ = std::string::npos;
            tools_.clear();
            usage_ = checkpoints_[i].usage;
            checkpoints_.resize(i + 1);
            status_ = ChatStatus::Ready;
            lastError_.clear();
            return true;
        }
    }
    return false;
}

void ChatTranscript::clear() {
    messages_.clear();
    indexedMessage_ = std::string::npos;
    tools_.clear();
    checkpoints_.clear();
    usage_ = {};
    lastError_.clear();
    status_ = ChatStatus::Ready;
}

std::string format_tokens(int value) {
    const int clamped = value < 0 ? 0 : value;
    if (clamped < 1000) return std::to_string(clamped);
    char buf[32];
    const double k = static_cast<double>(clamped) / 1000.0;
    const int n = std::snprintf(buf, sizeof(buf), "%.1f", k);
    std::string s(buf, n > 0 ? static_cast<std::size_t>(n) : 0);
    if (s.size() >= 2 && s.compare(s.size() - 2, 2, ".0") == 0) {
        s.erase(s.size() - 2);
    }
    s.push_back('k');
    return s;
}

std::string extract_hostname(std::string_view url) {
    std::string_view rest = url;
    if (const auto scheme = rest.find("://"); scheme != std::string_view::npos) {
        rest.remove_prefix(scheme + 3);
    }
    if (const auto slash = rest.find('/'); slash != std::string_view::npos) {
        rest = rest.substr(0, slash);
    }
    if (const auto q = rest.find('?'); q != std::string_view::npos) {
        rest = rest.substr(0, q);
    }
    if (const auto hash = rest.find('#'); hash != std::string_view::npos) {
        rest = rest.substr(0, hash);
    }
    if (rest.starts_with("www.")) {
        rest.remove_prefix(4);
    }
    return rest.empty() ? std::string(url) : std::string(rest);
}

std::string_view status_name(ChatStatus status) noexcept {
    switch (status) {
    case ChatStatus::Ready: return "ready";
    case ChatStatus::Submitted: return "submitted";
    case ChatStatus::Streaming: return "streaming";
    case ChatStatus::Error: return "error";
    }
    return "ready";
}

std::string_view tool_state_name(ToolUIPartState state) noexcept {
    switch (state) {
    case ToolUIPartState::InputStreaming: return "input-streaming";
    case ToolUIPartState::InputAvailable: return "input-available";
    case ToolUIPartState::ApprovalRequested: return "approval-requested";
    case ToolUIPartState::ApprovalResponded: return "approval-responded";
    case ToolUIPartState::OutputAvailable: return "output-available";
    case ToolUIPartState::OutputError: return "output-error";
    case ToolUIPartState::OutputDenied: return "output-denied";
    }
    return "input-available";
}

} // namespace shadcn::ai
