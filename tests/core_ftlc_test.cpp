// SPDX-License-Identifier: MIT
// Pure-C++23 verification suite compiled and executed directly with ftlc.
#include <shadcn/ai_core.hpp>
#include <shadcn/core.hpp>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
int g_failures = 0;

void check(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}
} // namespace

#define CHECK(cond) check((cond), #cond, __LINE__)

int main() {
    // Core theme + color + easing checks
    const auto light = shadcn::Theme::neutral(shadcn::ColorMode::Light);
    const auto dark = shadcn::Theme::neutral(shadcn::ColorMode::Dark);
    CHECK(light.mode() == shadcn::ColorMode::Light);
    CHECK(dark.mode() == shadcn::ColorMode::Dark);
    CHECK(light.color(shadcn::Role::Background).r > 0.9);
    CHECK(dark.color(shadcn::Role::Background).r < 0.2);

    const auto srgb = shadcn::to_srgb({0.5, 0.0, 0.0, 1.0});
    CHECK(srgb.has_value());
    CHECK(srgb->r > 0.0 && srgb->r < 1.0);

    const auto curve = shadcn::CubicBezier::make(0.4, 0.0, 0.2, 1.0);
    CHECK(curve.has_value());
    CHECK(std::abs(curve->sample(0.0) - 0.0) < 1e-6);
    CHECK(std::abs(curve->sample(1.0) - 1.0) < 1e-6);

    const auto frac = shadcn::progress_fraction(25.0, 0.0, 100.0);
    CHECK(frac.has_value());
    CHECK(std::abs(*frac - 0.25) < 1e-6);
    CHECK(!shadcn::progress_fraction(150.0, 0.0, 100.0).has_value());

    // All 24 official shadcn/ui theme presets in Light and Dark
    const auto presetCount = static_cast<std::size_t>(shadcn::ThemePreset::Count);
    CHECK(presetCount == 24);
    for (std::size_t i = 0; i < presetCount; ++i) {
        const auto p = static_cast<shadcn::ThemePreset>(i);
        CHECK(!shadcn::Theme::presetName(p).empty());
        const auto l = shadcn::Theme::preset(p, shadcn::ColorMode::Light);
        const auto d = shadcn::Theme::preset(p, shadcn::ColorMode::Dark);
        CHECK(l.mode() == shadcn::ColorMode::Light);
        CHECK(d.mode() == shadcn::ColorMode::Dark);
        const auto lp = l.color(shadcn::Role::Primary);
        const auto dp = d.color(shadcn::Role::Primary);
        CHECK(std::isfinite(lp.r) && std::isfinite(lp.g) && std::isfinite(lp.b));
        CHECK(std::isfinite(dp.r) && std::isfinite(dp.g) && std::isfinite(dp.b));
    }
    const auto neutralLightPrimary = shadcn::Theme::preset(shadcn::ThemePreset::Neutral, shadcn::ColorMode::Light).color(shadcn::Role::Primary);
    CHECK(shadcn::Theme::preset(shadcn::ThemePreset::Blue, shadcn::ColorMode::Light).color(shadcn::Role::Primary) != neutralLightPrimary);
    CHECK(shadcn::Theme::preset(shadcn::ThemePreset::Rose, shadcn::ColorMode::Light).color(shadcn::Role::Primary) != neutralLightPrimary);
    CHECK(shadcn::Theme::preset(shadcn::ThemePreset::Green, shadcn::ColorMode::Light).color(shadcn::Role::Primary) != neutralLightPrimary);
    CHECK(shadcn::Theme::preset(shadcn::ThemePreset::Violet, shadcn::ColorMode::Light).color(shadcn::Role::Primary) != neutralLightPrimary);

    // AI SDK UI core checks
    CHECK(shadcn::ai::format_tokens(0) == "0");
    CHECK(shadcn::ai::format_tokens(950) == "950");
    CHECK(shadcn::ai::format_tokens(128000) == "128k");
    CHECK(shadcn::ai::format_tokens(10660) == "10.7k");

    CHECK(shadcn::ai::extract_hostname("https://www.ui.shadcn.com/docs/ai-elements") ==
          "ui.shadcn.com");
    CHECK(shadcn::ai::extract_hostname("https://ai-sdk.dev/docs?tab=ui") == "ai-sdk.dev");

    CHECK(shadcn::ai::status_name(shadcn::ai::ChatStatus::Streaming) == "streaming");
    CHECK(shadcn::ai::tool_state_name(shadcn::ai::ToolUIPartState::ApprovalRequested) ==
          "approval-requested");
    CHECK(shadcn::ai::tool_state_name(shadcn::ai::ToolUIPartState::OutputDenied) ==
          "output-denied");

    shadcn::ai::ChatTranscript chat;
    CHECK(chat.status() == shadcn::ai::ChatStatus::Ready);
    chat.setUsage({8420, 1260, 980, 128000});
    CHECK(chat.usage().total() == 10660);
    CHECK(chat.usage().percent() == 8);

    chat.pushMessage({"u1", shadcn::ai::MessageRole::User, {}});
    chat.appendTextDelta("u1", "Build a button");
    chat.pushMessage({"a1", shadcn::ai::MessageRole::Assistant, {}});
    chat.setStatus(shadcn::ai::ChatStatus::Streaming);
    chat.appendReasoningDelta("a1", "Plan ");
    chat.appendReasoningDelta("a1", "edit.");
    chat.appendTextDelta("a1", "Done ");
    chat.appendTextDelta("a1", "now.");

    shadcn::ai::UIMessagePart tool;
    tool.kind = shadcn::ai::UIMessagePartKind::Tool;
    tool.toolName = "run_command";
    tool.toolCallId = "call_1";
    tool.toolState = shadcn::ai::ToolUIPartState::ApprovalRequested;
    tool.inputJson = "{\"cmd\":\"ctest\"}";
    chat.upsertToolPart("a1", tool);
    CHECK(chat.respondToolApproval("a1", "call_1", true));
    CHECK(chat.messages()[1].parts[2].toolState == shadcn::ai::ToolUIPartState::ApprovalResponded);
    CHECK(chat.messages()[1].parts[2].approvalGranted);
    CHECK(chat.messages()[1].plainText() == "Done now.");

    CHECK(!chat.respondToolApproval("a1", "call_1", false));
    tool.kind = shadcn::ai::UIMessagePartKind::Text;
    tool.toolState = shadcn::ai::ToolUIPartState::OutputAvailable;
    chat.upsertToolPart("a1", tool);
    chat.upsertToolPart("a1", tool);
    CHECK(chat.messages()[1].parts.size() == 3);
    CHECK(chat.messages()[1].parts.back().kind == shadcn::ai::UIMessagePartKind::Tool);
    CHECK(!chat.respondToolApproval("a1", "call_1", true));
    tool.kind = shadcn::ai::UIMessagePartKind::DynamicTool;
    tool.toolState = shadcn::ai::ToolUIPartState::ApprovalRequested;
    chat.upsertToolPart("a1", tool);
    CHECK(chat.respondToolApproval("a1", "call_1", false));
    CHECK(!chat.respondToolApproval("a1", "call_1", true));
    CHECK(chat.messages()[1].parts.size() == 4);
    CHECK(chat.messages()[1].parts[2].toolState == shadcn::ai::ToolUIPartState::OutputAvailable);
    shadcn::ai::ChatTranscript steps;
    shadcn::ai::UIMessagePart boundary;
    boundary.kind = shadcn::ai::UIMessagePartKind::StepStart;
    steps.pushMessage({"a2", shadcn::ai::MessageRole::Assistant, {tool, boundary}});
    CHECK(!steps.respondToolApproval("a2", "call_1", true));
    steps.upsertToolPart("a2", tool);
    steps.upsertToolPart("a2", tool);
    CHECK(steps.messages()[0].parts.size() == 3);
    CHECK(steps.respondToolApproval("a2", "call_1", true));
    CHECK(steps.messages()[0].parts[0].toolState == shadcn::ai::ToolUIPartState::ApprovalRequested);
    steps.addCheckpoint("before", "Before replay");
    steps.pushMessage({"stream", shadcn::ai::MessageRole::Assistant, {}});
    for (int i = 0; i < 1024; ++i) {
        tool.toolCallId = std::to_string(i);
        steps.upsertToolPart("stream", tool);
    }
    for (int i = 0; i < 1024; ++i) {
        CHECK(steps.respondToolApproval("stream", std::to_string(i), false));
    }
    CHECK(steps.restoreCheckpoint("before"));
    steps.pushMessage({"new", shadcn::ai::MessageRole::Assistant, {}});
    CHECK(!steps.respondToolApproval("new", "1023", true));
    tool.toolCallId.clear();
    chat.upsertToolPart("a1", tool);
    CHECK(!chat.respondToolApproval("a1", "", true));
    chat.addCheckpoint("cp1", "After first reply");
    chat.setUsage({.input = 123});
    chat.pushMessage({"u2", shadcn::ai::MessageRole::User, {}});
    chat.appendTextDelta("u2", "Follow up");
    CHECK(chat.messages().size() == 3);
    CHECK(chat.restoreCheckpoint("cp1"));
    CHECK(chat.usage().total() == 10660);
    CHECK(chat.messages().size() == 2);
    CHECK(chat.status() == shadcn::ai::ChatStatus::Ready);

    chat.setError("Network timeout");
    CHECK(chat.status() == shadcn::ai::ChatStatus::Error);
    CHECK(chat.lastError() == "Network timeout");
    chat.clearError();
    CHECK(chat.status() == shadcn::ai::ChatStatus::Ready);

    chat.clear();
    CHECK(chat.usage().total() == 0);
    const auto maximum = std::numeric_limits<int>::max();
    const shadcn::ai::TokenUsage full{maximum, maximum, maximum, 1};
    CHECK(full.total() == maximum);
    CHECK(full.percent() == 100);
    const shadcn::ai::TokenUsage negative{-1, -2, -3, 0};
    CHECK(negative.total() == 0);
    CHECK(negative.percent() == 0);

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ftlc core suite passed (shadcn::core + shadcn::ai_core)\n";
    return 0;
}
