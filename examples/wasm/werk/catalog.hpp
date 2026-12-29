// SPDX-License-Identifier: MIT
// Qt-free browser catalog. Each slug also selects a native C++ example.
#pragma once

#include <array>
#include <string>
#include <string_view>

namespace werk {
struct Preview {
    std::string_view id;
    std::string_view module;
    std::string_view title;
    std::string_view controls;
};

inline constexpr std::array<Preview, 29> previews{{
    {"werk-controls", "controls", "Run controls", "SplitMenu StatusDot ChipSelect SearchSelect SettingsSelect CopyButton InfoHint LinkChip CostTag KeyHint"},
    {"werk-notices", "controls", "Notices", "Notice"},
    {"werk-shell", "layout", "App shell", "AppRail PanelHeader PanelAction PanelSubTabs PageHeader PageActions NavigationHistory WindowBar WorkspaceSwitcher"},
    {"werk-settings", "layout", "Settings", "SettingsGroup SettingsRow SettingsSection SettingsCard"},
    {"werk-mobile", "layout", "Mobile navigation", "MobileNavigation MobileActionSheet MobileListRow MobileWorkspaceSwitcher"},
    {"werk-find", "search", "Find in page", "FindBar"},
    {"werk-quick-open", "search", "Quick open", "QuickOpen"},
    {"werk-content-search", "search", "Search in files", "ContentSearch"},
    {"werk-panes", "files", "Tabs & split panes", "DocumentTabStrip TabPath NewTabMenu PaneManager"},
    {"werk-files", "files", "File explorer", "ProjectTree FileLink FileThemeIcon LinkMenu FileViewer FileEditor FileDropZone"},
    {"werk-image-viewer", "files", "Image viewer", "ImageViewer ImageMenu"},
    {"werk-editor", "editor", "Document editor", "DocumentEditor BlockGutter FloatingFormattingToolbar SlashMenu OutlineMinimap MentionChip MarkdownImage"},
    {"werk-comments", "editor", "Comments", "CommentPin CommentEditor CommentThread CommentTray QuoteExcerpt CommentLayer"},
    {"werk-review-thread", "editor", "Review thread", "ReviewThread FindingNotes"},
    {"werk-diff", "changes", "Code & diffs", "CodeEditor DiffViewer DiffMeter DiffStat DiffLayout"},
    {"werk-git", "changes", "Source control", "BranchPicker CommitTimeline ChangesBar ChangeCard ChecksList PullRequestCard"},
    {"werk-conflicts", "changes", "Merge conflicts", "ConflictResolver"},
    {"werk-composer", "composer", "Prompt composer", "ComposerTab ComposerControls WorkspaceLine MentionPicker SkillPicker"},
    {"werk-models", "composer", "Models & permissions", "ApprovalsPicker NetworkPicker ModelCapabilityBadges ModelAuthBadge"},
    {"werk-voice", "composer", "Voice session", "VoiceHUD"},
    {"werk-conversation", "conversation", "Conversation", "EditableUserMessage ProposalCard PendingCard ActivityGroup TopicRail ThreadReportCard"},
    {"werk-activity", "conversation", "Agent activity", "MemoryChips JobBar AgentSessionPanel ActivityLine SyncProgressBar"},
    {"werk-usage", "conversation", "Usage & spend", "SpendChart UsageCard UsageFilters ContextBreakdown"},
    {"werk-terminal", "tools", "Terminal", "InteractiveTerminal TerminalSearch TerminalThemePicker"},
    {"werk-keyboard", "tools", "Keyboard & shortcuts", "KeyboardMap ShortcutRecorder ShortcutList VimIndicator VimKeyHint"},
    {"werk-tools", "tools", "Ports & tools", "PortList ToolList"},
    {"werk-board", "tasks", "Kanban board", "KanbanBoard TaskCard TaskDetailPanel TaskDrawer UnsavedChangesDialog"},
    {"werk-schedule", "tasks", "Schedule", "SchedulePicker"},
    {"werk-onboarding", "tasks", "Onboarding", "OnboardingStepper"},
}};

// Match a C++ type whether entered as "DiffViewer", "diff viewer" or "diff-viewer".
inline std::string key(std::string_view text) {
    std::string result;
    for (const auto c : text) {
        if (c >= 'A' && c <= 'Z') result += static_cast<char>(c - 'A' + 'a');
        else if (c != ' ' && c != '-' && c != '_') result += c;
    }
    return result;
}
} // namespace werk
