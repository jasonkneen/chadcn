// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QJsonDocument>
#include <QShortcut>
#include <QTimer>

namespace werkapp {
namespace {
MobileActionSheet* mobileSheet(QWidget* parent, const QString& title) {
    auto* sheet = new MobileActionSheet(parent);
    sheet->setAttribute(Qt::WA_DeleteOnClose);
    sheet->setTitle(title);
    sheet->setTall(true);
    return sheet;
}
void focusSearch(Dialog* modal, Command* command) {
    modal->content().addWidget(command);
    command->setMinimumHeight(180);
    command->setMaximumHeight(400);
    modal->open();
    QTimer::singleShot(0,command,[command] { command->search().setFocus(); });
}
}

void Shell::buildShortcuts() {
    auto shortcut = [this](const QString& keys, Action trigger) {
        auto* key = new QShortcut(QKeySequence(keys),this);
        connect(key,&QShortcut::activated,this,std::move(trigger));
    };
    shortcut("Ctrl+K", [this] { showCommands(); });
    shortcut("Ctrl+P", [this] { quickOpen(); });
    shortcut("Ctrl+F", [this] { go("find"); });
    shortcut("Ctrl+,", [this] { go("settings"); });
    shortcut("Ctrl+N", [this] { go("new-thread"); });
    shortcut("Ctrl+B", [this] { bar_->sidebarButton().click(); });
    shortcut("Ctrl+J", [this] { bar_->panelButton().click(); });
    shortcut("Ctrl+`", [this] { go(location_=="terminal" ? conversationId_ : "terminal"); });
    shortcut("Ctrl+Shift+E", [this] { showPanel("files"); });
    shortcut("Ctrl+Shift+G", [this] { showPanel("changes"); });
    shortcut("Ctrl+T", [this] { go("new-artifact"); });
    shortcut("Alt+Left", [this] { bar_->history().back(); });
    shortcut("Alt+Right", [this] { bar_->history().forward(); });
    shortcut("Esc", [this] {
        if (location_=="onboarding") {
            auto* stepper=root_->currentWidget()->findChild<OnboardingStepper*>();
            if ((!stepper || !stepper->back()) && onboarded_) back();
        } else if (location_=="welcome") { if (hasWorkspace()) back(); }
        else if (lookup(location_).area == Area::Tab) go(conversationId_);
        else if (panelOpen_) bar_->setPanelOpen(false);
        else if (location_ != underlying_) go(underlying_);
    });
}

void Shell::showCommands() {
    auto* modal = dialog(this,"",{},580);
    modal->setCloseButtonVisible(false);
    auto* search = new Command;
    search->search().setPlaceholderText("Search threads, bots, commands…");
    search->setObjectName("commands");
    QList<CommandEntry> entries{
        {"New thread","new-thread","Commands",{}, {},"Ctrl N"},
        {"Quick open","quick-open","Commands",{"files"},{},"Ctrl P"},
        {"Settings","settings","Commands",{"appearance"},{},"Ctrl ,"},
        {"Toggle sidebar","toggle-sidebar","Commands",{},{},"Ctrl B"},
        {"Toggle right panel","toggle-panel","Commands",{},{},"Ctrl J"},
        {dockBottom_ ? "Move panel to right" : "Move panel to bottom","move-panel","Commands"},
        {dark() ? "Use light theme" : "Use dark theme","theme","Commands"}
    };
    for (const auto& theme : themes)
        entries.append({QString("Theme: ")+theme.name,QString("theme:")+theme.id,"Appearance",{"dark","colors"}});
    for (const auto& w : workspaces_) entries.append({w.name,"space:"+w.id,"Workspaces"});
    for (const auto& t : threads_) entries.append({t.title,t.id,"Threads",{t.branch},t.age});
    for (const auto& d : destinations()) {
        if (!destinationEnabled(d) || d.id == "commands" || d.id == "new-thread" || d.id == "quick-open" || !thread(d.id).id.isEmpty()) continue;
        const auto section = groupName(d.area);
        entries.append({d.title,d.id,section,{d.id,section},d.id});
    }
    search->setItems(entries);
    connect(search,&Command::triggered,modal,[this,modal](const QVariant& selection) {
        const auto id = selection.toString();
        connect(modal,&QDialog::finished,this,[this,id] {
            if (id == "theme") setMode(dark() ? "light" : "dark");
            else if (id.startsWith("theme:")) setTheme(id.mid(6));
            else if (id == "toggle-sidebar") bar_->sidebarButton().click();
            else if (id == "toggle-panel") bar_->panelButton().click();
            else if (id == "move-panel") setDockBottom(!dockBottom_);
            else if (id.startsWith("space:")) selectWorkspace(id.mid(6));
            else go(id);
        });
        modal->accept();
    });
    focusSearch(modal,search);
}
void Shell::quickOpen() {
    auto* modal = dialog(this,"",{},540);
    modal->setCloseButtonVisible(false);
    auto* search = new QuickOpen;
    refreshFiles();
    search->setFiles(documents.keys());
    auto recent=preferences.value("recentFiles/"+workspaceId_).toStringList();
    recent.removeIf([this](const QString& name) { return !documents.contains(name); });
    search->setRecentFiles(recent);
    QList<CommandEntry> spaces;
    for (const auto& w : workspaces_) spaces.append({w.name,w.id});
    search->setWorkspaces(spaces);
    QList<CommandEntry> branches;
    QSet<QString> seen;
    for (const auto& t : threads_) {
        if (t.workspace!=workspaceId_ || t.archived || t.branch.isEmpty() || seen.contains(t.branch)) continue;
        seen.insert(t.branch);
        branches.append({t.branch,t.id});
    }
    search->setBranches(branches);
    connect(search,&QuickOpen::fileRequested,modal,[this,modal](const QString& path) { modal->accept(); go("file:"+path); });
    connect(search,&QuickOpen::workspaceRequested,modal,[this,modal](const QVariant& id) { modal->accept(); selectWorkspace(id.toString()); });
    connect(search,&QuickOpen::branchRequested,modal,[this,modal](const QVariant& id) { modal->accept(); go(id.toString()); });
    connect(search,&QuickOpen::dismissed,modal,&Dialog::reject);
    focusSearch(modal,search);
}

void Shell::showDialog(const QString& id) {
    if (id == "commands") return showCommands();
    if (id == "quick-open") return quickOpen();
    if (id == "find") {
        QWidget* view = pages_->currentWidget() == panes_ ? panes_->page(panes_->currentId()) : pages_->currentWidget();
        if (!view) return;
        auto* find = view->findChild<FindBar*>();
        if (find) { find->open(); return; }
        auto* edit = view->findChild<QPlainTextEdit*>();
        auto* rich = view->findChild<QTextEdit*>();
        if (edit || rich) {
            auto* modal = dialog(this,"Find in page",{},460);
            find = new FindBar;
            if (edit) find->attach(*edit); else find->attach(*rich);
            modal->content().addWidget(find);
            connect(find,&FindBar::dismissed,modal,&Dialog::reject);
            modal->open(); find->open();
        } else showCommands();
        return;
    }
    const auto current = thread(threadId_);
    if (id == "export") {
        if (current.id.isEmpty()) { notify("Open a thread to export it"); return; }
        auto* modal=dialog(this,"Export thread",current.title,540);
        auto* summary=new Textarea;
        summary->setReadOnly(true);
        QStringList lines{current.title};
        for (const auto& t : current.turns) {
            lines << "You: " + t.prompt;
            if (!t.reply.isEmpty()) lines << "Assistant: " + t.reply;
            if (!t.error.isEmpty()) lines << "Error: " + t.error;
        }
        if (!current.prompt.isEmpty()) lines << "Draft: " + current.prompt;
        summary->setPlainText(lines.join("\n\n"));
        summary->setMinimumHeight(154);
        modal->content().addWidget(summary);
        modal->footer().addWidget(button("Copy",[this,summary]{
            QApplication::clipboard()->setText(summary->toPlainText()); notify("Transcript copied");
        }));
        modal->footer().addWidget(button("Save transcript…",[this,current]{
            QFileDialog::saveFileContent(exportThread(current.id),"thread.json");
        },Variant::Default));
        modal->open();
        return;
    }
    if (id!="import") return;
    auto* modal=dialog(this,"Import thread","Choose a Werk transcript or paste text for a new draft. Nothing is sent to an agent.",510);
    auto* draft=new Textarea;
    draft->setObjectName("importText");
    draft->setMinimumHeight(146);
    draft->setPlaceholderText("Paste a transcript or notes…");
    modal->content().addWidget(draft);
    auto* error=text({},13,true,QFont::Normal,true);
    error->hide();
    modal->content().addWidget(error);
    modal->footer().addWidget(button("Choose file…",[draft] {
        QFileDialog::getOpenFileContent("Transcripts (*.json *.txt *.md)",[field=QPointer(draft)](const QString& name,const QByteArray& bytes){
            if (field && !name.isEmpty()) field->setPlainText(QString::fromUtf8(bytes));
        });
    }));
    auto* submit=button("Import",[this,modal,draft,error]{
        const auto problem=importThread(draft->toPlainText());
        if (problem.isEmpty()) modal->accept();
        else { error->setText(problem); error->show(); }
    },Variant::Default);
    submit->setEnabled(false);
    connect(draft,&Textarea::textChanged,submit,[=]{ submit->setEnabled(!draft->toPlainText().trimmed().isEmpty()); });
    modal->footer().addWidget(submit);
    modal->open();
}

QWidget* Shell::mobilePage(const QString& id) {
    if (id == "workspaces") {
        auto* mobile = new MobileWorkspaceSwitcher;
        QList<NavigationItem> rows;
        for (const auto& w : workspaces_) rows.append({w.id,w.name,icon("folder"),-1,{},w.folder});
        mobile->setWorkspaces(rows);
        mobile->setCurrentValue(workspaceId_);
        connect(mobile,&MobileWorkspaceSwitcher::activated,mobile,[this](const QString& key) {
            activateWorkspace(key); go("overview");
        });
        connect(mobile,&MobileWorkspaceSwitcher::addRequested,mobile,[this] { go("new-workspace"); });
        connect(mobile,&MobileWorkspaceSwitcher::newThreadRequested,mobile,[this](const QString& key) {
            activateWorkspace(key); go("new-thread");
        });
        return mobile;
    }
    auto* body = new QWidget;
    auto* list = column(body,3,12);
    auto section = [list](const QString& label) {
        auto* name = text(label,13,true,QFont::Medium);
        name->setContentsMargins(10,12,0,6);
        list->addWidget(name);
        return name;
    };
    auto add = [this,list](const QString& key, const QString& label = {}, const QString& detail = {}) {
        auto* line = new MobileListRow;
        const auto d = lookup(key);
        line->setTitle(label.isEmpty() ? d.title : label); line->setIcon(icon(d.glyph));
        line->setDescription(detail);
        connect(line,&MobileListRow::clicked,line,[this,key] { go(key); });
        list->addWidget(line);
        return line;
    };
    if (id == "more") {
        add("commands","Search threads, bots, commands…");
        section("Workspace");
        if (flagEnabled("todos")) add("tasks","Tasks");
        add("memory","Memory","Facts & preferences");
        add("scratchpad","Scratchpad","Shared ledgers & pads"); add("usage","Usage & spend","Tokens & cost across models");
        section("Preferences");
        add("settings","Settings"); add("models"); add("import");
    } else {
        auto* tabs = new PanelSubTabs;
        tabs->setCompact(true);
        tabs->addTab("all","All"); tabs->addTab("unread","Unread"); tabs->addTab("archived","Archived");
        list->addWidget(tabs);
        auto* recent=section("Recent");
        int active=0, unread=0, archived=0;
        for (const auto& t : threads_) {
            QString workspace;
            for (const auto& w : workspaces_) if (w.id==t.workspace) workspace=w.name;
            auto* r=add(t.id,t.title,workspace);
            r->setDetail(t.age);
            r->setVisible(!t.archived);
            if (t.archived) ++archived;
            else {
                ++active;
                if (t.unread) { r->setAttention("Unread"); ++unread; }
            }
            connect(tabs,&PanelSubTabs::activated,r,[r,archived=t.archived,unread=t.unread](const QString& key) {
                r->setVisible(archived ? key=="archived" : key=="all" || (key=="unread" && unread));
            });
        }
        tabs->setCount("unread",unread);
        auto label=[=](const QString& key) {
            const int count=key=="archived" ? archived : key=="unread" ? unread : active;
            recent->setText(count==0 ? "No threads here yet" : key=="archived" ? "Archived" : "Recent");
        };
        connect(tabs,&PanelSubTabs::activated,body,label);
        label("all");
        list->addWidget(button("New thread",[this] { go("new-thread"); },Variant::Default,"pencil"));
    }
    list->addStretch();
    return werkapp::scroll(body);
}
void Shell::sheet() {
    auto* menu = mobileSheet(this,"Panel tools");
    for (const auto& d : destinations()) if (d.area == Area::Panel) menu->addAction(d.id,d.title,icon(d.glyph));
    if (panelOpen_) menu->addAction("close","Hide panel",icon("x"));
    connect(menu,&MobileActionSheet::triggered,this,[this](const QString& key) {
        if (key == "close") bar_->setPanelOpen(false); else go(key);
    });
    menu->open();
}
void Shell::showMobileMenu() {
    const auto area = lookup(location_).area;
    auto* menu = mobileSheet(this,groupName(area));
    if (area == Area::Settings || area == Area::Memory || area == Area::Tasks || area == Area::Scratchpad || area == Area::Bots) {
        for (const auto& d : destinations()) if (d.area == area) menu->addAction(d.id,d.title,icon(d.glyph));
    } else {
        for (const QString& id : {"new-thread","overview","board","changes","context","terminal","browser","settings"}) {
            const auto d = lookup(id);
            if (destinationEnabled(d)) menu->addAction(id,d.title,icon(d.glyph));
        }
    }
    connect(menu,&MobileActionSheet::triggered,this,&Shell::go);
    menu->open();
}
} // namespace werkapp
