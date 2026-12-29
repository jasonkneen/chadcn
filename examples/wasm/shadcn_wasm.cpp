// SPDX-License-Identifier: MIT
// Pure-C++23 WASM entry point compiled with ftlc-wasm32-wasi.
// Drives themes, easing curves, AI SDK UI ChatTranscript and the Werk gallery in the browser.
#include "werk/catalog.hpp"
#include <shadcn/ai_core.hpp>
#include <shadcn/core.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void printJsonEscaped(std::string_view s) {
    std::cout << '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': std::cout << "\\\""; break;
        case '\\': std::cout << "\\\\"; break;
        case '\b': std::cout << "\\b"; break;
        case '\f': std::cout << "\\f"; break;
        case '\n': std::cout << "\\n"; break;
        case '\r': std::cout << "\\r"; break;
        case '\t': std::cout << "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                std::cout << buf;
            } else {
                std::cout << static_cast<char>(c);
            }
            break;
        }
    }
    std::cout << '"';
}

std::string toCssColor(const shadcn::Rgba& c) {
    const int r = std::clamp(static_cast<int>(std::lround(c.r * 255.0)), 0, 255);
    const int g = std::clamp(static_cast<int>(std::lround(c.g * 255.0)), 0, 255);
    const int b = std::clamp(static_cast<int>(std::lround(c.b * 255.0)), 0, 255);
    char buf[64];
    if (c.a >= 0.999) {
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
    } else {
        std::snprintf(buf, sizeof(buf), "rgba(%d, %d, %d, %.3f)", r, g, b, c.a);
    }
    return std::string(buf);
}

struct RoleSpec {
    shadcn::Role role;
    const char* key;
};

constexpr std::array<RoleSpec, 31> kRoles{{
    {shadcn::Role::Background, "background"},
    {shadcn::Role::Foreground, "foreground"},
    {shadcn::Role::Card, "card"},
    {shadcn::Role::CardForeground, "card-foreground"},
    {shadcn::Role::Popover, "popover"},
    {shadcn::Role::PopoverForeground, "popover-foreground"},
    {shadcn::Role::Primary, "primary"},
    {shadcn::Role::PrimaryForeground, "primary-foreground"},
    {shadcn::Role::Secondary, "secondary"},
    {shadcn::Role::SecondaryForeground, "secondary-foreground"},
    {shadcn::Role::Muted, "muted"},
    {shadcn::Role::MutedForeground, "muted-foreground"},
    {shadcn::Role::Accent, "accent"},
    {shadcn::Role::AccentForeground, "accent-foreground"},
    {shadcn::Role::Destructive, "destructive"},
    {shadcn::Role::Border, "border"},
    {shadcn::Role::Input, "input"},
    {shadcn::Role::Ring, "ring"},
    {shadcn::Role::Chart1, "chart-1"},
    {shadcn::Role::Chart2, "chart-2"},
    {shadcn::Role::Chart3, "chart-3"},
    {shadcn::Role::Chart4, "chart-4"},
    {shadcn::Role::Chart5, "chart-5"},
    {shadcn::Role::Sidebar, "sidebar"},
    {shadcn::Role::SidebarForeground, "sidebar-foreground"},
    {shadcn::Role::SidebarPrimary, "sidebar-primary"},
    {shadcn::Role::SidebarPrimaryForeground, "sidebar-primary-foreground"},
    {shadcn::Role::SidebarAccent, "sidebar-accent"},
    {shadcn::Role::SidebarAccentForeground, "sidebar-accent-foreground"},
    {shadcn::Role::SidebarBorder, "sidebar-border"},
    {shadcn::Role::SidebarRing, "sidebar-ring"},
}};

void printThemeObject(const shadcn::Theme& theme) {
    std::cout << "{\"radius\":" << theme.radius() << ",\"colors\":{";
    for (std::size_t i = 0; i < kRoles.size(); ++i) {
        if (i > 0) std::cout << ',';
        printJsonEscaped(kRoles[i].key);
        std::cout << ':';
        printJsonEscaped(toCssColor(theme.color(kRoles[i].role)));
    }
    std::cout << "}}";
}

int cmdThemes() {
    const auto count = static_cast<std::size_t>(shadcn::ThemePreset::Count);
    std::cout << "{\"compiler\":\"ftlc-wasm32-wasi\",\"version\":";
    printJsonEscaped(shadcn::version);
    std::cout << ",\"themes\":[";
    for (std::size_t i = 0; i < count; ++i) {
        if (i > 0) std::cout << ',';
        const auto preset = static_cast<shadcn::ThemePreset>(i);
        const auto name = shadcn::Theme::presetName(preset);
        std::cout << "{\"name\":";
        printJsonEscaped(name);
        std::cout << ",\"light\":";
        printThemeObject(shadcn::Theme::preset(preset, shadcn::ColorMode::Light));
        std::cout << ",\"dark\":";
        printThemeObject(shadcn::Theme::preset(preset, shadcn::ColorMode::Dark));
        std::cout << '}';
    }
    std::cout << "]}\n";
    return 0;
}

int cmdWerk(std::string_view search) {
    const auto needle = werk::key(search);
    bool first = true;
    std::cout << '[';
    for (const auto& preview : werk::previews) {
        const bool groupMatch = needle.empty() || werk::key(preview.id).find(needle) != std::string::npos ||
            werk::key(preview.title).find(needle) != std::string::npos || werk::key(preview.module).find(needle) != std::string::npos;
        // Tokenize by type name so a query cannot match across unrelated controls.
        std::string_view names = preview.controls;
        std::string matches;
        while (!names.empty()) {
            const auto end = names.find(' ');
            const auto type = names.substr(0, end);
            if (groupMatch || werk::key(type).find(needle) != std::string::npos) {
                if (!matches.empty()) matches += ' ';
                matches.append(type);
            }
            if (end == std::string_view::npos) break;
            names.remove_prefix(end + 1);
        }
        if (matches.empty()) continue;
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"id\":";
        printJsonEscaped(preview.id);
        std::cout << ",\"module\":";
        printJsonEscaped(preview.module);
        std::cout << ",\"title\":";
        printJsonEscaped(preview.title);
        std::cout << ",\"controls\":";
        printJsonEscaped(matches);
        std::cout << '}';
    }
    std::cout << "]\n";
    return 0;
}

int cmdEasing(int argc, char** argv) {
    const double x1 = argc > 2 ? std::strtod(argv[2], nullptr) : 0.4;
    const double y1 = argc > 3 ? std::strtod(argv[3], nullptr) : 0.0;
    const double x2 = argc > 4 ? std::strtod(argv[4], nullptr) : 0.2;
    const double y2 = argc > 5 ? std::strtod(argv[5], nullptr) : 1.0;
    const int steps = argc > 6 ? std::clamp(std::atoi(argv[6]), 4, 128) : 32;
    const auto curve = shadcn::CubicBezier::make(x1, y1, x2, y2);
    if (!curve.has_value()) {
        std::cout << "{\"error\":\"invalid cubic-bezier control points\"}\n";
        return 1;
    }
    std::cout << "{\"x1\":" << x1 << ",\"y1\":" << y1 << ",\"x2\":" << x2 << ",\"y2\":" << y2
              << ",\"samples\":[";
    for (int i = 0; i <= steps; ++i) {
        if (i > 0) std::cout << ',';
        const double t = static_cast<double>(i) / static_cast<double>(steps);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "{\"t\":%.4f,\"y\":%.4f,\"pulse\":%.4f}",
                      t, curve->sample(t), shadcn::pulse_opacity(t * 2.0));
        std::cout << buf;
    }
    std::cout << "]}\n";
    return 0;
}

std::string_view roleName(shadcn::ai::MessageRole role) noexcept {
    switch (role) {
    case shadcn::ai::MessageRole::System: return "system";
    case shadcn::ai::MessageRole::User: return "user";
    case shadcn::ai::MessageRole::Assistant: return "assistant";
    }
    return "assistant";
}

std::string_view partKindName(shadcn::ai::UIMessagePartKind kind) noexcept {
    switch (kind) {
    case shadcn::ai::UIMessagePartKind::Text: return "text";
    case shadcn::ai::UIMessagePartKind::Reasoning: return "reasoning";
    case shadcn::ai::UIMessagePartKind::Tool: return "tool";
    case shadcn::ai::UIMessagePartKind::DynamicTool: return "dynamic-tool";
    case shadcn::ai::UIMessagePartKind::SourceUrl: return "source-url";
    case shadcn::ai::UIMessagePartKind::SourceDocument: return "source-document";
    case shadcn::ai::UIMessagePartKind::File: return "file";
    case shadcn::ai::UIMessagePartKind::ReasoningFile: return "reasoning-file";
    case shadcn::ai::UIMessagePartKind::Data: return "data";
    case shadcn::ai::UIMessagePartKind::StepStart: return "step-start";
    case shadcn::ai::UIMessagePartKind::Custom: return "custom";
    case shadcn::ai::UIMessagePartKind::SteeringMessage: return "steering-message";
    }
    return "text";
}

// [demo:wasm-chat] Transcript model
shadcn::ai::ChatTranscript buildDemoTranscript(std::string_view action, std::string_view arg) {
    shadcn::ai::ChatTranscript chat;
    chat.setUsage({8420, 1260, 980, 128000});

    chat.pushMessage({"u1", shadcn::ai::MessageRole::User, {}});
    chat.appendTextDelta("u1", "Bring shadcn-cpp up to date with the latest AI components and themes.");

    shadcn::ai::UIMessage a1;
    a1.id = "a1";
    a1.role = shadcn::ai::MessageRole::Assistant;
    shadcn::ai::UIMessagePart r1;
    r1.kind = shadcn::ai::UIMessagePartKind::Reasoning;
    r1.streamState = shadcn::ai::PartStreamState::Done;
    r1.text = "Inspecting shadcn-ui/ui @ 7d685c2, vercel/ai-elements @ 3f8282d, and vercel/ai @ 09efe89. Mapping OKLCH themes and UIMessagePart types to pure C++23.";
    a1.parts.push_back(r1);

    shadcn::ai::UIMessagePart src1;
    src1.kind = shadcn::ai::UIMessagePartKind::SourceUrl;
    src1.title = "shadcn/ui AI Elements";
    src1.url = "https://www.ui.shadcn.com/docs/ai-elements";
    a1.parts.push_back(src1);

    shadcn::ai::UIMessagePart tool;
    tool.kind = shadcn::ai::UIMessagePartKind::Tool;
    tool.toolName = "run_command";
    tool.toolCallId = "call_build_wasm";
    tool.toolState = shadcn::ai::ToolUIPartState::ApprovalRequested;
    tool.inputJson = "{\"cmd\":\"bash tools/build-wasm.sh\"}";
    a1.parts.push_back(tool);

    chat.pushMessage(std::move(a1));
    chat.appendTextDelta("a1", "I ported all 24 official themes, CodeBlock, Trace, and every AI Elements widget. Ready to run the ftlc-wasm32-wasi build check.");
    chat.addCheckpoint("cp1", "Initial AI sync");

    if (action == "approve") {
        chat.respondToolApproval("a1", "call_build_wasm", true);
        shadcn::ai::UIMessagePart done = tool;
        done.toolState = shadcn::ai::ToolUIPartState::OutputAvailable;
        done.approvalGranted = true;
        done.outputJson = "{\"exit\":0,\"compiler\":\"ftlc-wasm32-wasi\",\"tests\":\"6/6 passed\"}";
        chat.upsertToolPart("a1", done);
        chat.setStatus(shadcn::ai::ChatStatus::Ready);
        chat.setUsage({9120, 1840, 1120, 128000});
    } else if (action == "deny") {
        chat.respondToolApproval("a1", "call_build_wasm", false);
        shadcn::ai::UIMessagePart denied = tool;
        denied.toolState = shadcn::ai::ToolUIPartState::OutputDenied;
        denied.errorText = "Tool execution denied by user.";
        chat.upsertToolPart("a1", denied);
        chat.setStatus(shadcn::ai::ChatStatus::Ready);
    } else if (action == "send" && !arg.empty()) {
        chat.respondToolApproval("a1", "call_build_wasm", true);
        chat.pushMessage({"u2", shadcn::ai::MessageRole::User, {}});
        chat.appendTextDelta("u2", arg);
        chat.pushMessage({"a2", shadcn::ai::MessageRole::Assistant, {}});
        chat.appendReasoningDelta("a2", "Processed prompt inside ftlc-wasm32-wasi C++23 runtime.");
        chat.appendTextDelta("a2", "WASM C++23 received: ");
        chat.appendTextDelta("a2", arg);
        chat.appendTextDelta("a2", " — rendered via shadcn::ai::ChatTranscript.");
        chat.addCheckpoint("cp2", "After user prompt");
        chat.setStatus(shadcn::ai::ChatStatus::Ready);
        chat.setUsage({10240, 2240, 1480, 128000});
    } else if (action == "restore" && arg == "cp1") {
        chat.restoreCheckpoint("cp1");
    }

    return chat;
}
// [/demo:wasm-chat]

int cmdChat(int argc, char** argv) {
    const std::string_view action = argc > 2 ? argv[2] : "init";
    const std::string_view arg = argc > 3 ? argv[3] : "";
    const auto chat = buildDemoTranscript(action, arg);
    const auto u = chat.usage();

    std::cout << "{\"status\":";
    printJsonEscaped(shadcn::ai::status_name(chat.status()));
    std::cout << ",\"usage\":{\"input\":" << u.input
              << ",\"output\":" << u.output
              << ",\"reasoning\":" << u.reasoning
              << ",\"limit\":" << u.limit
              << ",\"total\":" << u.total()
              << ",\"percent\":" << u.percent()
              << ",\"formattedTotal\":";
    printJsonEscaped(shadcn::ai::format_tokens(u.total()));
    std::cout << ",\"formattedLimit\":";
    printJsonEscaped(shadcn::ai::format_tokens(u.limit));
    std::cout << "},\"messages\":[";

    const auto& msgs = chat.messages();
    for (std::size_t i = 0; i < msgs.size(); ++i) {
        if (i > 0) std::cout << ',';
        const auto& m = msgs[i];
        std::cout << "{\"id\":";
        printJsonEscaped(m.id);
        std::cout << ",\"role\":";
        printJsonEscaped(roleName(m.role));
        std::cout << ",\"parts\":[";
        for (std::size_t j = 0; j < m.parts.size(); ++j) {
            if (j > 0) std::cout << ',';
            const auto& p = m.parts[j];
            std::cout << "{\"kind\":";
            printJsonEscaped(partKindName(p.kind));
            std::cout << ",\"text\":";
            printJsonEscaped(p.text);
            std::cout << ",\"toolName\":";
            printJsonEscaped(p.toolName);
            std::cout << ",\"toolCallId\":";
            printJsonEscaped(p.toolCallId);
            std::cout << ",\"toolState\":";
            printJsonEscaped(shadcn::ai::tool_state_name(p.toolState));
            std::cout << ",\"inputJson\":";
            printJsonEscaped(p.inputJson);
            std::cout << ",\"outputJson\":";
            printJsonEscaped(p.outputJson);
            std::cout << ",\"errorText\":";
            printJsonEscaped(p.errorText);
            std::cout << ",\"title\":";
            printJsonEscaped(p.title);
            std::cout << ",\"url\":";
            printJsonEscaped(p.url);
            std::cout << ",\"hostname\":";
            printJsonEscaped(p.url.empty() ? std::string{} : shadcn::ai::extract_hostname(p.url));
            std::cout << '}';
        }
        std::cout << "]}";
    }
    std::cout << "],\"checkpoints\":[";
    const auto& cps = chat.checkpoints();
    for (std::size_t i = 0; i < cps.size(); ++i) {
        if (i > 0) std::cout << ',';
        std::cout << "{\"id\":";
        printJsonEscaped(cps[i].id);
        std::cout << ",\"label\":";
        printJsonEscaped(cps[i].label);
        std::cout << ",\"messageIndex\":" << cps[i].messageIndex << '}';
    }
    std::cout << "]}\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view cmd = argc > 1 ? argv[1] : "--themes";
    if (cmd == "--themes") return cmdThemes();
    if (cmd == "--easing") return cmdEasing(argc, argv);
    if (cmd == "--chat") return cmdChat(argc, argv);
    if (cmd == "--werk") return cmdWerk(argc > 2 ? argv[2] : "");
    std::cout << "{\"error\":\"unknown command\",\"supported\":[\"--themes\",\"--easing\",\"--chat\",\"--werk\"]}\n";
    return 1;
}
