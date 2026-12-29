// SPDX-License-Identifier: MIT
// Mirrors Werk's protocol/settings.ts FEATURE_FLAGS and FeatureFlagsTab.
#pragma once

#include <QString>
#include <array>

namespace werkapp {
struct FeatureFlag {
    const char* id;
    const char* title;
    const char* description;
    bool enabledByDefault;
};

// Werk's HOST_FLAG_DEFAULTS. Saved user choices take precedence. Cloud is
// an account capability, not an entry in the experiments panel.
inline constexpr std::array<FeatureFlag, 5> experiments{{
    {"board", "Board", "Track threads moving through stages (Plan, Build, Review, Ship) in their own worktrees, with optional approval gates and bot triggers.", false},
    {"todos", "Tasks", "Track personal tasks and synced items from Todoist, Linear, Apple Reminders, GitHub, Notion, and Gmail, and hand them off to n8n Werk threads.", false},
    {"voiceControl", "Voice control", "Control n8n Werk hands-free with realtime voice commands (requires an OpenAI, Google, or xAI API key and microphone access).", false},
    {"mods", "Mods", "Build and run local add-ons with custom panels, sidebar pages, commands, status indicators, and automations.", true},
    {"projects", "Projects", "Group worktrees and tasks into named projects with a project overview, Catch-up summaries, and Linear ticket launches.", false}
}};

inline const FeatureFlag* experiment(const QString& id) {
    for (const auto& flag : experiments) if (id == QLatin1String(flag.id)) return &flag;
    return nullptr;
}
} // namespace werkapp
