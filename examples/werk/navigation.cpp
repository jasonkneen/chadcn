// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "feature_flags.hpp"
#include <QApplication>
#include <QFileInfo>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>

namespace werkapp {
// One catalog for command search, deep links, sidebar, sheets and tab metadata.
const QList<Destination>& destinations() {
    static const QList<Destination> screens{
        {"new-thread","New thread","pencil",Area::Thread},
        {"recent","Recent threads","clock",Area::Workspace},
        {"overview","Overview","grid",Area::Workspace},
        {"board","Board","board",Area::Workspace},
        {"project","Projects","folder",Area::Workspace},
        {"workspace","Workspace settings","settings",Area::Workspace},
        {"worktrees","Manage worktrees","branch",Area::Workspace},
        {"new-workspace","New workspace","plus",Area::Workspace},
        {"usage","Usage","circle-dot",Area::Workspace},
        {"bots","Bots","bot",Area::Bots},
        {"bot","Edit bot","settings",Area::Bots},
        {"bot-new","New bot","plus",Area::Bots},
        {"tasks","Today","calendar",Area::Tasks},
        {"tomorrow","Tomorrow","calendar",Area::Tasks},
        {"week","This week","calendar",Area::Tasks},
        {"last-week","Last week","clock",Area::Tasks},
        {"nodate","No date","minus",Area::Tasks},
        {"all-tasks","All","list-todo",Area::Tasks},
        {"memory","Overview","grid",Area::Memory},
        {"memory-personal","Personal","circle",Area::Memory},
        {"memory-apps","Apps","grid",Area::Memory},
        {"memory-workspace","Workspace","folder",Area::Memory},
        {"scratchpad","Activity","clock",Area::Scratchpad},
        {"ledger","Threads","shield",Area::Scratchpad},
        {"pad","Notes","file",Area::Scratchpad},
        {"new-artifact","New page","plus",Area::Tab},
        {"document","Document","notebook",Area::Tab},
        {"comments","Comments","messages",Area::Tab},
        {"artifact","Document preview","monitor",Area::Tab},
        {"image","Image preview","eye",Area::Tab},
        {"explorer","Explorer","folder",Area::Tab},
        {"browser","Browser","globe",Area::Tab},
        {"terminal","Terminal","terminal",Area::Tab},
        {"changes","Changes","branch",Area::Tab},
        {"context","Context","circle-dot",Area::Tab},
        {"panel-changes","Source Control","branch",Area::Panel},
        {"panel-files","Explorer","folder",Area::Panel},
        {"panel-agents","Agents","clock",Area::Panel},
        {"panel-scripts","Scripts","terminal",Area::Panel},
        {"panel-folders","Folders","folder-open",Area::Panel},
        {"settings","Editor","monitor",Area::Settings},
        {"accessibility","Accessibility","eye",Area::Settings},
        {"terminal-settings","Terminal","terminal",Area::Settings},
        {"shortcuts","Shortcuts","code",Area::Settings},
        {"models","Models","sparkles",Area::Settings},
        {"agent","Agent","shield",Area::Settings},
        {"mcp","MCP","plug",Area::Settings},
        {"skills","Skills","sparkles",Area::Settings},
        {"mods","Mods","package",Area::Settings},
        {"cloud","Account & Cloud","cloud",Area::Settings},
        {"updates","Updates","arrow-down",Area::Settings},
        {"flags","Feature flags","wrench",Area::Settings},
        {"advanced","Advanced","settings",Area::Settings},
        {"inbox","Inbox","messages",Area::Mobile},
        {"workspaces","Workspaces","folder",Area::Mobile},
        {"more","More","ellipsis",Area::Mobile},
        {"commands","Command palette","search",Area::Other},
        {"quick-open","Quick open","file",Area::Other},
        {"find","Find in page","search",Area::Other},
        {"import","Import thread","arrow-down",Area::Other},
        {"export","Export thread","arrow-up",Area::Other},
        {"onboarding","Onboarding","sparkles",Area::Start},
        {"welcome","Welcome","logo",Area::Start},
    };
    return screens;
}
Destination Shell::lookup(const QString& id) const {
    for (const auto& t : threads_) if (t.id == id) return {id,t.title,"messages",Area::Thread};
    if (id.startsWith("file:") && documents.contains(id.mid(5)))
        return {id,QFileInfo(id.mid(5)).fileName(),"file",Area::Tab};
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
    // Deleted files are absent from the editor index but still have a diff.
    if (id.startsWith("diff:") && changeTargets_.contains(id.mid(5)) && hasWorkspace())
        return {id,QFileInfo(id.mid(5)).fileName()+" · Diff","branch",Area::Tab};
#endif
    for (const auto& d : destinations()) if (d.id == id) return d;
    for (const auto& d : destinations()) if (d.id=="new-thread") return d;
    Q_UNREACHABLE();
}
QString Shell::groupName(Area area) const {
    switch (area) {
    case Area::Settings: return "Settings";
    case Area::Tasks: return "Tasks";
    case Area::Bots: return "Bots";
    case Area::Memory: return "Memory";
    case Area::Scratchpad: return "Scratchpad";
    case Area::Workspace: return workspaceName();
    case Area::Thread: return "Threads";
    case Area::Panel: return "Panel tools";
    case Area::Tab: return "Tabs";
    case Area::Start: return "Get started";
    case Area::Mobile: return "Mobile";
    case Area::Other: return "Commands";
    }
    Q_UNREACHABLE();
}

bool Shell::flagEnabled(const QString& id) const {
    const auto* flag=experiment(id);
    return flag && preferences.value("featureFlags").toMap().value(id,flag->enabledByDefault).toBool();
}
void Shell::setFlag(const QString& id,bool enabled) {
    if (!experiment(id) || flagEnabled(id)==enabled) return;
    auto flags=preferences.value("featureFlags").toMap();
    flags[id]=enabled;
    preferences["featureFlags"]=flags;
    saveState();
    sidebarSection_.clear();
    forgetPage("more");
    buildRail();
    if (!destinationEnabled(lookup(location_))) go("flags"); else updateNavigation();
    emit flagsChanged();
}
bool Shell::destinationEnabled(const Destination& d) const {
    if (d.id=="board") return flagEnabled("board");
    if (d.id=="project") return flagEnabled("projects");
    if (d.area==Area::Tasks) return flagEnabled("todos");
    return true;
}

void Shell::buildRail() {
    if (!rail_->header().count()) {
        // The phone strip has four equal cells. Stack icons over captions so
        // “Workspaces” fits even at the minimum window width.
        for (const auto& tab : mobileNav_->items()) {
            auto* cell = mobileNav_->button(tab.id);
            auto* line = qobject_cast<QBoxLayout*>(cell->layout());
            if (!line) continue;
            line->setDirection(QBoxLayout::TopToBottom);
            line->setContentsMargins(2,0,2,0);
            line->setSpacing(2);
            cell->setFixedHeight(48);
            for (auto* child : cell->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
                line->setAlignment(child,Qt::AlignHCenter);
                if (auto* label = qobject_cast<QLabel*>(child)) type(label,11,QFont::Medium);
            }
        }
        auto* mark = action("Werk · Search commands", "logo", [this] { showCommands(); });
        mark->setIconSize({24,24});
        mark->setFixedSize(36,36);
        rail_->header().addWidget(mark,0,Qt::AlignHCenter);
        rail_->header().addSpacing(8);
        rail_->footer().addWidget(action("Usage","circle-dot",[this] { go("usage"); }),0,Qt::AlignHCenter);
        connect(rail_,&AppRail::activated,this,[this](const QString& id) {
            for (const auto& w : workspaces_) if (w.id == id) return selectWorkspace(id);
            const auto active = lookup(location_).area;
            if (active == lookup(id).area && (active == Area::Tasks || active == Area::Memory ||
                active == Area::Scratchpad || active == Area::Bots || active == Area::Settings)) go(underlying_);
            else go(id);
        });
        connect(rail_,&AppRail::labelsVisibleChanged,this,[this](bool visible) {
            rail_->setFixedWidth(visible ? 79 : 56);
            layoutFrame();
        });
    }
    QList<NavigationItem> items{{"bots","Bots",icon("bot")},{"recent","Threads",icon("messages")}};
    for (const auto& w : workspaces_) {
        items.append({w.id,w.name,icon("folder")});
    }
    items.append({"new-workspace","New workspace",icon("plus"),-1,{},"New"});
    if (flagEnabled("todos")) items.append({"tasks","Tasks",icon("list-todo")});
    items.append({"memory","Memory",icon("brain")});
    items.append({"scratchpad","Scratchpad",icon("notebook")});
    items.append({"settings","Settings",icon("settings")});
    // Keep Settings in the strip's single selection even though it lives in the footer.
    if (auto* previous = rail_->button("settings")) rail_->footer().removeWidget(previous);
    rail_->setItems(items);
    auto* settings = rail_->button("settings");
    settings->setObjectName("settingsButton");
    auto* strip = qobject_cast<QBoxLayout*>(settings->parentWidget()->layout());
    if (strip) {
        strip->removeWidget(settings);
        rail_->footer().insertWidget(1,settings,0,Qt::AlignHCenter);
        for (const auto& entry : items)
            if (entry.id != "settings") strip->setAlignment(rail_->button(entry.id),Qt::AlignHCenter);
        // Push the utilities to the foot but let them scroll on short windows.
        // setItems re-adds the buttons after any existing spacer.
        if (strip->itemAt(0)->spacerItem()) delete strip->takeAt(0);
        strip->setAlignment(Qt::Alignment{});
        strip->insertStretch(strip->indexOf(rail_->button(flagEnabled("todos") ? "tasks" : "memory")));
    }
    rail_->setFixedWidth(railNames() ? 79 : 56);
}

void Shell::selectSidebarRow() {
    const auto area = lookup(location_).area;
    const bool inThread = area == Area::Thread || area == Area::Tab;
    auto* list = sidebarScroll_->widget();
    auto* current = list->findChild<QAbstractButton*>("nav-"+location_);
    if (!current && inThread) current = list->findChild<QAbstractButton*>("thread-"+conversationId_);
    for (auto* b : list->findChildren<QAbstractButton*>()) {
        if (!b->objectName().startsWith("nav-") && !b->objectName().startsWith("thread-")) continue;
        b->setCheckable(true);
        b->setChecked(b == current);
        if (b == current && b->objectName().startsWith("thread-")) b->setIcon({});
    }
    if (auto* usage = sidebarScroll_->parentWidget()->findChild<UsageCard*>()) usage->setActive(location_=="usage");
    // Preserve a user's scroll position when the selected row is already in view.
    if (current && current->isVisibleTo(list)) sidebarScroll_->ensureWidgetVisible(current,0,0);
}

void Shell::rebuildSidebar() {
    const auto area = lookup(location_).area;
    const bool specialized = area == Area::Settings || area == Area::Tasks || area == Area::Memory ||
        area == Area::Scratchpad || area == Area::Bots;
    const bool context = location_ == "context";
    const bool home = location_ == "recent" || area == Area::Mobile;
    const bool general = location_ == "workspace";
    const bool simple = specialized || context || general;
    const QString heading = specialized ? groupName(area) : home ? "Recent" : context ? "Context" :
        hasWorkspace() ? workspaceName() : "Threads";
    // Keep the same widgets, scroll offset, collapsed branches and keyboard focus
    // while navigating within one column. Data mutations invalidate this key.
    const auto sectionKey = (specialized ? QStringLiteral("rail:") + heading :
                             simple ? location_ : home ? QStringLiteral("recent") : QStringLiteral("threads"))
                            + ':' + workspaceId_;
    if (sectionKey == sidebarSection_) {
        selectSidebarRow();
        return;
    }
    sidebarSection_ = sectionKey;
    auto* outer = static_cast<QVBoxLayout*>(sidebar_->layout());
    if (auto* old = outer->takeAt(0)) {
        old->widget()->hide(); old->widget()->deleteLater(); delete old;
    }
    auto* body = new QWidget;
    auto* layout = column(body,0);
    outer->addWidget(body);
    auto* head = new QWidget;
    auto* top = row(head,3);
    top->setContentsMargins(simple || home ? 16 : 8,4,8,4);
    head->setFixedHeight(44);
    if (!simple && !home && hasWorkspace())
        top->addWidget(action("Workspace settings","folder",
                              [this] { go("workspace"); }));
    auto* label = text(heading,14,false,QFont::Medium);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    label->setToolTip(heading.toHtmlEscaped());
    top->addWidget(label,1);
    if (!simple) {
        top->addWidget(action("Search threads", "search", [this] { showCommands(); }));
        top->addWidget(action("New thread", "pencil", [this] { go("new-thread"); }));
    }
    layout->addWidget(head);
    if (simple) {
        auto* backRow = new QWidget;
        auto* backLayout = column(backRow,0);
        backLayout->setContentsMargins(8,0,8,8);
        backLayout->addWidget(item("Back","chevron-left",[this] {
            go(lookup(location_).area == Area::Tab ? conversationId_ : underlying_);
        }));
        layout->addWidget(backRow);
    }
    auto* listWidget = new QWidget;
    auto* list = column(listWidget,2);
    list->setContentsMargins(8,2,8,12);
    sidebarScroll_ = werkapp::scroll(listWidget,true);
    sidebarScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(sidebarScroll_,1);
    auto section = [list](const QString& name) {
        auto* caption = text(name.toUpper(),12,true,QFont::Medium);
        caption->setContentsMargins(9,13,0,5);
        list->addWidget(caption);
    };
    auto link = [this,list](const QString& id, const QString& detail = {}, const QString& label = {}) {
        const auto d = lookup(id);
        auto* b = item(label.isEmpty() ? d.title : label,d.glyph,[this,id] { go(id); },detail,id==location_);
        type(b,13,QFont::Medium);
        b->setObjectName("nav-"+id);
        list->addWidget(b);
    };
    if (area == Area::Bots) {
        link("bots",{},"Overview");
        link("bot-new");
        link("panel-agents");
    } else if (specialized) {
        for (const auto& d : destinations()) if (d.area == area) {
            if (d.id == "tasks" || d.id == "memory") section(groupName(area));
            if (d.id == "memory-personal") section("Remembered");
            if (d.id == "scratchpad") section("Ledgers");
            if (d.id == "pad") section("Pads");
            if (d.id=="memory-workspace" && !hasWorkspace()) continue;
            link(d.id,{},d.id=="memory-workspace" ? workspaceName() : QString{});
        }
    } else if (context) {
        section("Messages");
        const auto t=thread(threadId_);
        link("context",{},t.title);
        link("usage");
    } else if (general) {
        link("workspace",{},"General"); link("worktrees"); link("mcp");
    } else {
        if (!home && !hasWorkspace()) link("new-workspace");
        if (!home && hasWorkspace()) {
            link("overview");
            if (flagEnabled("board")) link("board");
            auto* controls = new QWidget;
            auto* strip = row(controls,4);
            strip->setContentsMargins(7,10,1,4);
            strip->addWidget(text("Local",12,true,QFont::Medium));
            strip->addStretch();
#ifndef Q_OS_WASM
            strip->addWidget(action("Open terminal","terminal",[this] { go("terminal"); }));
#endif
            auto* more = action("Thread and worktree actions","ellipsis");
            connect(more,&PanelAction::clicked,body,[this,more] {
                popMenu(more,{{"New thread",[this] { go("new-thread"); }},
                    {"Manage worktrees…",[this] { go("worktrees"); }},
                    {"Import thread…",[this] { go("import"); }}, {"Export thread…",[this] { go("export"); }},
                    {"Workspace settings",[this] { go("workspace"); }}});
            });
            strip->addWidget(more);
            list->addWidget(controls);
        }
        QStringList groups;
        if (home && !threads_.isEmpty()) groups << "Recent";
        else for (const auto& t : threads_) {
            if (t.workspace == workspaceId_ && !t.archived && !groups.contains(t.branch)) groups << t.branch;
        }
        if (groups.isEmpty()) link("new-thread");
        for (const auto& group : groups) {
            auto* branch = item(group.isEmpty() ? "Threads" : group,home ? "clock" : "branch",{},"⌄");
            type(branch,12,QFont::Medium);
            list->addWidget(branch);
            auto* groupWidget = new QWidget;
            auto* groupList = column(groupWidget,1);
            groupList->setContentsMargins(7,0,0,3);
            list->addWidget(groupWidget);
            connect(branch,&QAbstractButton::clicked,groupWidget,[groupWidget,open=true]() mutable {
                open = !open;
                reveal(groupWidget,open);
            });
            for (const auto& t : threads_) {
                if (t.archived || (!home && (t.workspace != workspaceId_ || t.branch != group))) continue;
                const bool active = t.id == conversationId_ && (area == Area::Thread || area == Area::Tab);
                auto* entry = item(t.title, t.unread ? "circle-dot" : "",[this,id=t.id] { go(id); },t.age,active);
                entry->setObjectName("thread-" + t.id);
                entry->setProperty("reserveIcon",true);
                type(entry,13);
                auto* menu = new ContextMenu(entry);
                menu->addItem("Open",[this,id=t.id] { go(id); });
                menu->addItem("Rename",[this,id=t.id] { go(id); path_->beginRename(); });
                menu->addItem("Archive",[this,id=t.id] { setArchived(id,true); });
                menu->attach(*entry);
                groupList->addWidget(entry);
            }
        }
        if (!home && hasWorkspace()) {
            bool headingAdded = false;
            const auto bots = preferences.value("bots").toList();
            for (const auto& entry : bots) {
                const auto bot = entry.toMap();
                const auto spaces = bot.value("workspaces").toStringList();
                if (!spaces.isEmpty() && !spaces.contains(workspaceId_)) continue;
                if (!headingAdded) { section("Bots"); headingAdded = true; }
                auto* open = item(bot.value("name").toString(), {}, [this,bot] {
                    startThread(bot.value("instructions", bot.value("job")).toString(), bot.value("model").toString());
                });
                open->setObjectName("sidebarBot-" + bot.value("id").toString());
                open->setIcon(werkBotIcon(bot.value("face").toString(), bot.value("shape").toString()));
                list->addWidget(open);
            }
        }
        if (!home && hasWorkspace() && flagEnabled("projects")) {
            section("Projects");
            link("project");
        }
    }
    list->addStretch(1);
    if (!simple || area == Area::Bots) {
        auto* foot = new QWidget;
        auto* footer=column(foot,0,8);
        QMap<QDate,SpendBucket> byDay;
        for (const auto& t : threads_) for (const auto& turn : t.turns) {
            if (!turn.hasCost || !turn.created.isValid()) continue;
            const auto date=turn.created.toLocalTime().date();
            auto& bucket=byDay[date];
            bucket.key=date.toString(Qt::ISODate); bucket.label=date.toString("MMM d");
            bucket.cost+=turn.cost; ++bucket.calls;
            bucket.tokens+=turn.inputTokens+turn.outputTokens;
        }
        if (!byDay.isEmpty()) {
            auto* usage = new UsageCard;
            usage->setDays(byDay.values());
            usage->setActive(location_=="usage");
            connect(usage,&UsageCard::openRequested,body,[this] { go(location_ == "usage" ? underlying_ : "usage"); });
            footer->addWidget(usage);
        } else footer->addWidget(item("Usage","circle-dot",[this]{go("usage");}));
        layout->addWidget(divider());
        layout->addWidget(foot);
    }
    // Adding a child to an already visible sidebar normally queues its show
    // for the next event loop. Lay out the replacement in this navigation.
    outer->activate();
    body->show();
    layout->activate();
    selectSidebarRow();
}

void Shell::buildPanel() {
    panel_ = new QWidget;
    panel_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    panelBox_ = column(panel_,0);
    panelBox_->setSizeConstraint(QLayout::SetNoConstraint);
    panelTools_ = new QWidget;
    toolsBox_ = row(panelTools_,1,4);
    panels_ = new QStackedWidget;
    panels_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    for (const auto& d : destinations()) if (d.area == Area::Panel) {
        const auto id = d.id.mid(6);
        auto* tool = action(d.title,d.glyph,[this,id] { showPanel(id); });
        tool->setCheckable(true);
        tool->setFixedSize(26,26);
        toolButtons_.insert(id,tool);
        toolsBox_->addWidget(tool);
    }
    toolsBox_->addStretch();
    auto* options = action("Panel options","ellipsis");
    options->setFixedSize(24,24);
    auto menu = [this,options] {
        popMenu(options, {{toolsOnSide_ ? "Tabs at the top" : "Tabs on the side",[this] { switchPanelTools(); }},
                          {dockBottom_ ? "Panel on the right" : "Panel at the bottom",[this] { setDockBottom(!dockBottom_); }},
                          {"Hide panel",[this] { bar_->setPanelOpen(false); }}});
    };
    connect(options,&Button::clicked,this,menu);
    toolsBox_->addWidget(options);
    panelTools_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(panelTools_,&QWidget::customContextMenuRequested,this,menu);
    panelBox_->addWidget(panelTools_);
    panelBox_->addWidget(panels_,1);
    panel_->setObjectName("werkInspector");
}
void Shell::switchPanelTools() {
    toolsOnSide_ = !toolsOnSide_;
    toolsBox_->setDirection(toolsOnSide_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    panelBox_->setDirection(toolsOnSide_ ? QBoxLayout::RightToLeft : QBoxLayout::TopToBottom);
}
void Shell::setDockBottom(bool value) { dockBottom_ = value; layoutFrame(); }
void Shell::showPanel(const QString& id) {
    if (!toolButtons_.contains(id)) return;
    if (!panelAvailable()) go(conversationId_);
    loadPanel(id);
    bar_->setPanelOpen(true);
    layoutFrame(true);
}
void Shell::loadPanel(const QString& id) {
    panelId_=id;
    for (auto it = toolButtons_.cbegin(); it != toolButtons_.cend(); ++it) {
        it.value()->setChecked(it.key() == panelId_);
        static_cast<PanelAction*>(it.value())->setVariant(it.key() == panelId_ ? Variant::Secondary : Variant::Ghost);
    }
    if (!panelPages_.contains(panelId_)) {
        auto* view = studioPanel(*this,panelId_);
        view->setObjectName("panel-" + panelId_);
        panels_->addWidget(view);
        panelPages_[panelId_] = view;
    }
    panels_->setCurrentWidget(panelPages_[panelId_]);
}
} // namespace werkapp
