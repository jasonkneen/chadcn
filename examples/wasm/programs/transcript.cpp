// Builds a chat transcript with the model behind the native chat widgets.
#include <print>
#include <shadcn/ai_core.hpp>

using namespace shadcn::ai;

int main() {
    ChatTranscript chat;
    chat.pushMessage({.id = "u1", .role = MessageRole::User, .parts = {{.text = "How warm is it in Oslo?"}}});
    chat.pushMessage({.id = "a1", .role = MessageRole::Assistant, .parts = {}});
    chat.setStatus(ChatStatus::Streaming);

    UIMessagePart lookup;
    lookup.kind = UIMessagePartKind::Tool;
    lookup.toolName = "weather";
    lookup.toolCallId = "call-1";
    lookup.inputJson = R"({"city": "Oslo"})";
    lookup.toolState = ToolUIPartState::ApprovalRequested;
    chat.upsertToolPart("a1", lookup);
    chat.respondToolApproval("a1", "call-1", true);

    for (const auto* word : {"It ", "is ", "4 ", "degrees ", "and ", "clear."}) chat.appendTextDelta("a1", word);
    chat.setStatus(ChatStatus::Ready);

    for (const UIMessage& message : chat.messages()) {
        std::println("{}", message.role == MessageRole::User ? "You" : "Assistant");
        for (const UIMessagePart& part : message.parts) {
            if (part.kind == UIMessagePartKind::Tool)
                std::println("  [{}] {} {}", tool_state_name(part.toolState), part.toolName, part.inputJson);
            else
                std::println("  {}", part.text);
        }
    }
    std::println("\nStatus: {}", status_name(chat.status()));
}
