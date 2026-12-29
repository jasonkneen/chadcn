// SPDX-License-Identifier: MIT
#include <shadcn/werk_tools.hpp>
#include <shadcn/werk_icons.hpp>

#include <QHBoxLayout>
#include <QTextDocument>
#include <QVBoxLayout>

namespace gallery {
namespace {

using namespace shadcn;

Card* panel(QWidget* page, QVBoxLayout* stack, const QString& title) {
    auto* box = new Card(page);
    box->setAccessibleName(title);
    box->layout()->setContentsMargins(15, 15, 15, 15); // 1px border, 14px padding
    box->content().setContentsMargins(0, 0, 0, 0);
    box->content().setSpacing(12);
    stack->addWidget(box);
    return box;
}

QLabel* caption(QWidget* parent, const QString& text, bool muted = false) {
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    auto font = label->font();
    font.setPixelSize(muted ? 12 : 13);
    label->setFont(font);
    if (muted) label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

Button* action(QWidget* parent, const QString& text) {
    auto* button = new Button(text, parent);
    button->setVariant(Variant::Outline);
    button->setButtonSize(ButtonSize::Xs);
    return button;
}

void terminalDemo(QWidget* page, QVBoxLayout* stack) {
    auto* box = panel(page, stack, QStringLiteral("Local echo terminal"));
    auto* picker = new TerminalThemePicker(box);
    picker->setLightOverrideVisible(false);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);
    auto* find = action(box, QStringLiteral("Find"));
    find->setIcon(werkIcon("search"));
    auto* clear = action(box, QStringLiteral("Clear"));
    actions->addWidget(find);
    actions->addWidget(clear);
    auto* toolbar = new detail::ToolRow;
    // The swatch and theme are one flex item; keep Find/Clear together
    // on their own row if the picker plus both buttons no longer fit.
    picker->setMinimumWidth(190);
    toolbar->addWidget(picker, 1);
    toolbar->addLayout(actions);
    box->content().addLayout(toolbar);

    auto* terminal = new InteractiveTerminal(box);
    box->content().addWidget(terminal);
    auto* help = caption(box, QStringLiteral("Local echo only · Up/Down history · Ctrl+C to interrupt"), true);
    help->setWordWrap(true);
    help->setMinimumHeight(17);
    box->content().addWidget(help);
    terminal->view().setMaximumBlockCount(100);
    terminal->view().setLineWrapMode(QPlainTextEdit::WidgetWidth);
    terminal->setOutput(QStringLiteral(
        "\033[1mPreview session\033[0m  ·  local sample data\n"
        "\033[1;36m[styles]\033[0m  16 tokens loaded\n"
        "\033[1;33m[layout]\033[0m  measuring previews…\n"
        "\033[1;32m[ready]\033[0m   3 previews available"));
    terminal->input().setMaxLength(512);
    terminal->input().setAccessibleName(QStringLiteral("Send a sample line"));
    terminal->input().setPlaceholderText(QStringLiteral("Send a sample line · Up for history"));
    QObject::connect(find, &Button::clicked, terminal, [terminal] {
        auto& search = terminal->search();
        if (search.isHidden()) search.open();
        else search.dismiss();
    });
    QObject::connect(clear, &Button::clicked, terminal, &InteractiveTerminal::clearOutput);
    QObject::connect(picker, &TerminalThemePicker::themeChanged, terminal, &InteractiveTerminal::setThemeName);
    const auto echo = [terminal](const QString& text) {
        if (!terminal->view().document()->isEmpty()) terminal->appendOutput(QStringLiteral("\n"));
        terminal->appendOutput(text);
    };
    QObject::connect(terminal, &InteractiveTerminal::lineSubmitted, terminal, [echo](QString line) {
        for (auto& ch : line)
            if (ch.category() == QChar::Other_Control) ch = QChar::Space;
        if (!line.trimmed().isEmpty()) echo(QStringLiteral("\033[1;36m[received]\033[0m ") + line);
    });
    QObject::connect(terminal, &InteractiveTerminal::interruptRequested, terminal, [echo] {
        echo(QStringLiteral("\033[1;33m^C\033[0m"));
    });
}

void keyboardDemo(QWidget* page, QVBoxLayout* stack) {
    auto* box = panel(page, stack, QStringLiteral("Keyboard shortcuts"));
    auto* map = new KeyboardMap(KeyboardMap::Layout::Compact, box);
    box->content().addWidget(map);
    auto* row = new detail::ToolRow;
    auto* quick = new QHBoxLayout;
    quick->setSpacing(8);
    auto* recorder = new ShortcutRecorder(box);
    quick->addWidget(caption(box, QStringLiteral("Quick open")));
    quick->addWidget(recorder);
    row->addLayout(quick);
    row->addStretch();
    auto* vim = new detail::ToolRow;
    vim->setSpacing(4);
    auto* hint = new VimIndicator(box);
    auto* result = caption(box, {}, true);
    result->hide();
    auto* mode = action(box, QStringLiteral("Mode"));
    const auto pending = [hint] { hint->setPending(QStringLiteral("g"), {{"g", "Top"}, {"e", "End"}}); };
    pending();
    vim->addWidget(hint);
    vim->addWidget(result);
    vim->addWidget(mode);
    row->addLayout(vim);
    box->content().addLayout(row);
    auto* list = new ShortcutList(box);
    list->setClearButtonVisible(false);
    box->content().addWidget(list);
    const QList<ShortcutEntry> entries{
        {"open", "Quick open", QKeySequence(Qt::CTRL | Qt::Key_P), "Workspace", "Open a file by name"},
        {"commands", "Commands", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), "Workspace", "Show all commands"},
        {"find", "Find", QKeySequence(Qt::CTRL | Qt::Key_F), "Editor", "Find in this document"},
        {"save", "Save", QKeySequence(Qt::CTRL | Qt::Key_S), "Editor", "Save the current file"},
        {"search", "Find in terminal", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F), "Terminal", "Search terminal output"},
        {"clear", "Clear scrollback", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K), "Terminal", "Clear terminal output"},
    };
    map->setShortcuts(entries);
    list->setShortcuts(entries);
    recorder->setSequence(entries.first().sequence);
    QObject::connect(map, &KeyboardMap::selectedKeyChanged, list, &ShortcutList::setKeyFilter);
    QObject::connect(map, &KeyboardMap::clearRequested, list, &ShortcutList::clearFilters);
    QObject::connect(map, &KeyboardMap::shortcutPressed, list, [list](const QKeySequence& keys) {
        for (const auto& entry : list->shortcuts()) {
            if (entry.sequence == keys) {
                list->setSelectedId(entry.id);
                return;
            }
        }
        list->setSelectedId({});
    });
    QObject::connect(list, &ShortcutList::previewChanged, map, &KeyboardMap::setPreview);
    QObject::connect(list, &ShortcutList::filtersCleared, map, &KeyboardMap::clearSelection);
    QObject::connect(recorder, &ShortcutRecorder::sequenceChanged, box, [map, list](const QKeySequence& keys) {
        auto updated = list->shortcuts();
        updated.first().sequence = keys;
        list->clearFilters();
        list->setShortcuts(updated);
        map->setShortcuts(updated);
        list->setSelectedId(updated.first().id);
    });
    QObject::connect(mode, &Button::clicked, hint, [hint] {
        hint->setMode(hint->mode() == VimIndicator::Mode::Normal ? VimIndicator::Mode::Insert : VimIndicator::Mode::Normal);
    });
    QObject::connect(hint, &VimIndicator::modeChanged, result, [result, pending](VimIndicator::Mode value) {
        result->setVisible(value == VimIndicator::Mode::Insert);
        result->setText(QStringLiteral("Esc for normal"));
        if (value == VimIndicator::Mode::Normal) pending();
    });
    QObject::connect(hint, &VimIndicator::hintActivated, mode, [mode, result](const QString& key) {
        result->setText(key == QStringLiteral("g") ? QStringLiteral("gg · Top") : QStringLiteral("ge · End"));
        result->show();
        mode->setFocus();
    });
}

void toolsDemo(QWidget* page, QVBoxLayout* stack) {
    auto* portBox = panel(page, stack, QStringLiteral("Ports"));
    auto* ports = new PortList(portBox);
    ports->setSnapshotLabel(QStringLiteral("Sample snapshot"));
    ports->setPorts({
        {4173, "Preview", "::1", "TCP", 418, "preview · test", true},
        {5173, "Preview", "127.0.0.1", "TCP", 417, "preview", true},
        {6006, "Components", "127.0.0.1", "TCP", 583, "gallery"},
    });
    portBox->content().addWidget(ports);
    auto* toolBox = panel(page, stack, QStringLiteral("Tool directory"));
    auto* tools = new ToolList(toolBox);
    tools->setTools({
        {"list_files", "List files in a folder.", "Files"},
        {"read_file", "Read a range of lines.", "Files"},
        {"search_files", "Find files by path or contents.", "Files"},
        {"list_issues", "Browse issues for the current project.", "Issues"},
        {"get_issue", "Show an issue with its full description, labels and activity.", "Issues"},
        {"create_issue", "Create a draft from a title and description.", "Issues"},
        {"list_projects", "List team projects.", "Projects"},
        {"get_project", "Look up a project by name.", "Projects"},
        {"get_status", "View the latest project update.", "Other"},
    });
    toolBox->content().addWidget(tools);
}

} // namespace

QWidget* werkTools(const QString& name, QWidget* parent) {
    if (name != QStringLiteral("werk-terminal") && name != QStringLiteral("werk-keyboard") &&
        name != QStringLiteral("werk-tools")) return nullptr;
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    if (name == QStringLiteral("werk-terminal")) terminalDemo(page, layout);
    else if (name == QStringLiteral("werk-keyboard")) keyboardDemo(page, layout);
    else toolsDemo(page, layout);
    return page;
}

} // namespace gallery
