// SPDX-License-Identifier: MIT
// Design source: vercel/ai @ f403178 (packages/ai/src/ui/ui-messages.ts, chat.ts).
// Pure C++23 (no Qt dependency) so shadcn::core compiles cleanly with ftlc and standard toolchains.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace shadcn::ai {

/// Mirrors Vercel AI SDK `ChatStatus`.
enum class ChatStatus { Ready, Submitted, Streaming, Error };

/// Mirrors Vercel AI SDK `UIMessage["role"]`.
enum class MessageRole { System, User, Assistant };

/// Mirrors Vercel AI SDK text/reasoning streaming state.
enum class PartStreamState { Streaming, Done };

/// Mirrors Vercel AI SDK `UIToolInvocation["state"]` (all 7 states).
enum class ToolUIPartState {
    InputStreaming,
    InputAvailable,
    ApprovalRequested,
    ApprovalResponded,
    OutputAvailable,
    OutputError,
    OutputDenied,
};

/// Mirrors Vercel AI SDK `UIMessagePart["type"]` union.
enum class UIMessagePartKind {
    Text,
    Reasoning,
    Tool,
    DynamicTool,
    SourceUrl,
    SourceDocument,
    File,
    ReasoningFile,
    Data,
    StepStart,
    Custom,
    SteeringMessage,
};

/// Token window accounting matching shadcn/ui Context pattern.
struct TokenUsage {
    int input = 0;
    int output = 0;
    int reasoning = 0;
    int limit = 128000;

    [[nodiscard]] int total() const noexcept;
    [[nodiscard]] int percent() const noexcept;
};

/// Flat value representation of a Vercel AI SDK `UIMessagePart`.
struct UIMessagePart {
    std::string id;
    std::string text;
    std::string toolName;
    std::string toolCallId;
    std::string inputJson;
    std::string outputJson;
    std::string errorText;
    std::string url;
    std::string title;
    std::string mediaType;
    std::string filename;
    std::string dataType;
    std::string dataPayload;
    std::string customKind;
    UIMessagePartKind kind = UIMessagePartKind::Text;
    PartStreamState streamState = PartStreamState::Done;
    ToolUIPartState toolState = ToolUIPartState::InputAvailable;
    bool approvalGranted = false;
};

/// Mirrors Vercel AI SDK `UIMessage`.
struct UIMessage {
    std::string id;
    MessageRole role = MessageRole::User;
    std::vector<UIMessagePart> parts;

    [[nodiscard]] std::string plainText() const;
};

/// Message boundary and usage at creation. Restore truncates later messages
/// and restores usage, retaining edits to messages before the boundary.
struct CheckpointRecord {
    std::string id;
    std::string label;
    std::size_t messageIndex = 0;
    TokenUsage usage{};
};

/// Pure-C++23 transcript state container modeled after Vercel AI SDK `AbstractChat`.
class ChatTranscript {
public:
    void setStatus(ChatStatus status) noexcept { status_ = status; }
    [[nodiscard]] ChatStatus status() const noexcept { return status_; }

    void setError(std::string message);
    void clearError() noexcept;
    [[nodiscard]] const std::string& lastError() const noexcept { return lastError_; }

    void pushMessage(UIMessage message);
    void appendTextDelta(std::string_view messageId, std::string_view delta);
    void appendReasoningDelta(std::string_view messageId, std::string_view delta);
    void upsertToolPart(std::string_view messageId, UIMessagePart part);
    bool respondToolApproval(std::string_view messageId, std::string_view toolCallId,
                             bool approved);

    void addCheckpoint(std::string id, std::string label);
    bool restoreCheckpoint(std::string_view id);

    void clear();

    [[nodiscard]] const std::vector<UIMessage>& messages() const noexcept { return messages_; }
    [[nodiscard]] const std::vector<CheckpointRecord>& checkpoints() const noexcept {
        return checkpoints_;
    }

    void setUsage(TokenUsage usage) noexcept { usage_ = usage; }
    [[nodiscard]] TokenUsage usage() const noexcept { return usage_; }

private:
    UIMessage* findMessage(std::string_view messageId) noexcept;

    // Cache offsets for the active message. No pointers survive vector reallocations.
    struct ToolPositions {
        std::size_t fixed = std::string::npos;
        std::size_t dynamic = std::string::npos;
    };
    void indexTools(const UIMessage& message);
    std::size_t indexedMessage_ = std::string::npos;
    std::unordered_map<std::string, ToolPositions> tools_;

    ChatStatus status_ = ChatStatus::Ready;
    std::vector<UIMessage> messages_;
    std::vector<CheckpointRecord> checkpoints_;
    std::string lastError_;
    TokenUsage usage_;
};

/// Format token count concisely (e.g. 950 -> "950", 128000 -> "128k", 10660 -> "10.7k").
[[nodiscard]] std::string format_tokens(int value);

/// Extract host without leading "www." from a URL string.
[[nodiscard]] std::string extract_hostname(std::string_view url);

/// Canonical Vercel AI SDK string names.
[[nodiscard]] std::string_view status_name(ChatStatus status) noexcept;
[[nodiscard]] std::string_view tool_state_name(ToolUIPartState state) noexcept;

} // namespace shadcn::ai
