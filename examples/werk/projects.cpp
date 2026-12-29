// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "git_workspace.hpp"

#include <shadcn/data.hpp>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QUuid>
#include <algorithm>
#include <QDir>
#ifndef Q_OS_WASM
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#endif

namespace werkapp {
namespace {

Action visit(Shell& app, QString id) { return [&app, id] { app.go(id); }; }

Input* field(const QString& label, const QString& value = {}) {
    auto* input = new Input;
    input->setAccessibleName(label);
    input->setPlaceholderText(label);
    input->setText(value);
    input->setMinimumWidth(40);
    return input;
}

Input* filterField(const QString& label, const QString& value = {}) {
    auto* input = field(label, value);
    input->setClearButtonEnabled(true);
    input->addAction(icon("search"), QLineEdit::LeadingPosition);
    return input;
}

Textarea* area(const QString& label, const QString& value, const QString& hint) {
    auto* edit = new Textarea;
    edit->setAccessibleName(label);
    edit->setPlaceholderText(hint);
    edit->setPlainText(value);
    edit->setMinimumHeight(128);
    edit->setTabChangesFocus(true);
    return edit;
}

SettingsSection* section(QVBoxLayout* body, const QString& title, const QString& hint) {
    auto* group = new SettingsSection;
    group->setTitle(title);
    group->setHint(hint);
    body->addWidget(group);
    return group;
}

QHBoxLayout* line(QVBoxLayout* body) {
    auto* host = new QWidget;
    body->addWidget(host);
    return row(host);
}

QWidget* emptyState(const QString& title, const QString& detail, const QString& label, Action act) {
    auto* host = new QWidget;
    auto* body = column(host, 8, 18);
    for (auto* l : {text(title, 14, false, QFont::Medium, true), text(detail, 13, true, QFont::Normal, true)}) {
        l->setAlignment(Qt::AlignCenter);
        body->addWidget(l);
    }
    body->addWidget(button(label, act, Variant::Outline), 0, Qt::AlignHCenter);
    return host;
}

void confirmDelete(QWidget* owner, const QString& title, const QString& detail, Action apply) {
    auto* d = dialog(owner, title, detail);
    d->footer().addWidget(button("Cancel", [d] { d->reject(); }, Variant::Ghost));
    d->footer().addWidget(button("Delete", [d, apply] { d->accept(); apply(); }, Variant::Destructive));
    d->open();
}

// Keep the filter and keyboard focus in place when just the results change.
class Rows final : public QWidget {
public:
    explicit Rows(int gap = 2) : body(column(this, gap)) {}
    std::function<void(QVBoxLayout*)> populate;
    void refresh() {
        while (auto* child = body->takeAt(0)) {
            child->widget()->hide();
            child->widget()->deleteLater();
            delete child;
        }
        populate(body);
    }
private:
    QVBoxLayout* body;
};

class ThreadFilters final : public QWidget {
public:
    ThreadFilters(PanelSubTabs* tabs, Input* search) : layout_(row(this, 8)) {
        layout_->addWidget(tabs);
        layout_->addWidget(search);
    }
    QSize minimumSizeHint() const override { return {0, QWidget::minimumSizeHint().height()}; }
protected:
    void resizeEvent(QResizeEvent* event) override {
        layout_->setDirection(width() < 490 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        layout_->activate();
        QWidget::resizeEvent(event);
    }
private:
    QBoxLayout* layout_;
};

QWidget* workspacePicker(Shell& app) {
    auto p = page("Workspaces", "Choose a workspace or create one to keep your threads and documents together.");
    for (const auto& w : app.workspaces())
        p.body->addWidget(item(w.name, "folder", [&app, id = w.id] { app.selectWorkspace(id); }, w.folder));
    p.body->addWidget(button("New workspace", visit(app, "new-workspace"), Variant::Default, "plus"), 0, Qt::AlignLeft);
    p.body->addStretch();
    return p.root;
}

QWidget* overview(Shell& app, bool recent) {
    const auto workspace = app.workspaceId();
    const QString key = recent ? "recent/" : "overview/" + workspace + "/";
    auto p = page(recent ? "Recent threads" : app.workspaceName());
    if (!recent) {
        auto* projects=action("Projects", "grid", visit(app, "project"));
        projects->setVisible(app.flagEnabled("projects"));
        QObject::connect(&app,&Shell::flagsChanged,projects,[projects,&app] { projects->setVisible(app.flagEnabled("projects")); });
        p.header->actions().addWidget(projects);
        p.header->actions().addWidget(action("Workspace settings", "settings", visit(app, "workspace")));
    }
#ifndef Q_OS_WASM
    if (!recent && app.hasWorkspace() && !app.workspaceReady())
        p.body->addWidget(emptyState("This workspace needs a Git checkout",
                                     "Choose a repository or initialize Git in this folder. Your threads and notes will be kept.",
                                     "Repair workspace", visit(app, "workspace")));
#endif
    auto* start = button("New thread", visit(app, "new-thread"), Variant::Outline, "plus");
    p.header->actions().addWidget(start);

    auto* tabs = new PanelSubTabs;
    tabs->addTab("active", "Active");
    tabs->addTab("archived", "Archived");
    tabs->addTab("all", "All");
    tabs->setCurrentValue(app.preferences.value(key + "tab", "active").toString());
    auto* search = filterField("Filter threads", app.preferences.value(key + "query").toString());
    auto* filters = new ThreadFilters(tabs, search);
    p.body->addWidget(filters);
    p.body->addWidget(divider());
    auto* list = new Rows;
    p.body->addWidget(list);
    list->populate = [=, &app](QVBoxLayout* body) {
        const auto query = search->text().trimmed();
        const auto filter = tabs->currentValue();
        QList<const Thread*> shown;
        int active = 0, archived = 0;
        for (const auto& t : app.threads()) {
            if (!recent && t.workspace != workspace) continue;
            if (t.archived) ++archived; else ++active;
            if ((t.archived && filter == "active") || (!t.archived && filter == "archived")) continue;
            if (t.title.contains(query, Qt::CaseInsensitive)) shown.append(&t);
        }
        tabs->setCount("active", active);
        tabs->setCount("archived", archived);
        tabs->setCount("all", active + archived);
        filters->setVisible(active + archived > 0);
        start->setVisible(active + archived > 0);
        std::stable_sort(shown.begin(), shown.end(), [recent](const Thread* a, const Thread* b) {
            if (!recent && a->archived != b->archived) return !a->archived;
            if (!recent && a->unread != b->unread) return a->unread;
            return a->updated > b->updated;
        });
        for (const auto* t : shown) {
            auto* r = line(body);
            auto* stack = new QVBoxLayout;
            stack->setSpacing(0);
            r->addLayout(stack, 1);
            stack->addWidget(item(t->title, t->archived ? "archive" : t->unread ? "circle-dot" : "messages",
                                  visit(app, t->id), t->age));
            QStringList details;
            if (recent) {
                for (const auto& w : app.workspaces()) if (w.id == t->workspace) details << w.name;
            }
            if (!t->branch.isEmpty()) details << t->branch;
            if (t->archived) details << "Archived";
            else if (t->unread) details << "Unread";
            if (!t->prompt.isEmpty()) details << "Draft";
            if (!details.isEmpty()) {
                auto* caption = text(details.join("   ·   "), 12, true, QFont::Normal, true);
                caption->setContentsMargins(32, 0, 0, 5);
                stack->addWidget(caption);
            }
            r->addWidget(action(t->archived ? "Restore thread" : "Archive thread", t->archived ? "retry" : "archive",
                                [&app, id = t->id, archive = !t->archived] { app.setArchived(id, archive); }));
        }
        if (!shown.isEmpty()) return;
        if (!active && !archived)
            body->addWidget(emptyState("No threads yet", "Start a conversation in this workspace.",
                                       "New thread", visit(app, "new-thread")));
        else if (!query.isEmpty())
            body->addWidget(emptyState("No matching threads", "Try a different title or change the filter.",
                                       "Clear search", [search] { search->clear(); }));
        else
            body->addWidget(emptyState("No " + filter + " threads", "Switch filters to see other threads.",
                                       "Show all threads", [tabs] { tabs->setCurrentValue("all"); }));
    };
    const auto filterChanged = [=, &app] {
        app.preferences[key + "tab"] = tabs->currentValue();
        app.preferences[key + "query"] = search->text();
        app.scheduleSave();
        list->refresh();
    };
    QObject::connect(tabs, &PanelSubTabs::currentChanged, list, filterChanged);
    QObject::connect(search, &Input::textChanged, list, filterChanged);
    QObject::connect(&app, &Shell::threadsChanged, list, &Rows::refresh);
    list->refresh();
    p.body->addStretch();
    return p.root;
}

QWidget* workspaceEditor(Shell& app, bool create) {
    auto p = page(create ? "New workspace" : "Workspace settings",
                  "Each workspace uses the root folder of a Git repository.");
    settingsHeader(p.header);
    auto* name = field("Workspace name", create ? QString() : app.workspaceName());
    name->setObjectName("workspaceName");
    section(p.body, "Name", "Shown in the sidebar and title bar.")->content().addWidget(name);
    auto* folder = field("Workspace folder");
    folder->setObjectName("workspaceFolder");
    if (create) {
        QObject::connect(folder,&Input::textChanged,name,[name,previous=QString{}](const QString& path) mutable {
            const auto base=path.trimmed().isEmpty() ? QString{} : QDir(QDir::cleanPath(path.trimmed())).dirName();
            if (name->text().trimmed().isEmpty() || name->text()==previous) name->setText(base);
            previous=base;
        });
    }
#ifdef Q_OS_WASM
    auto* files = section(p.body, "Documents", {});
    files->content().addWidget(folder);
    folder->setReadOnly(true);
    const auto syncHost = [=, &app] {
        const auto root = app.agents.gitReady() ? app.agents.workspace() : QString{};
        folder->setText(root);
        folder->setVisible(!root.isEmpty());
        files->setHint(root.isEmpty() ? "Connect to a host with a verified Git repository to save a workspace."
                                      : "The host sets the Git folder. Documents are stored in this browser.");
    };
    QObject::connect(&app.agents, &Agents::profilesChanged, folder, syncHost);
    syncHost();
#else
    if (!create) folder->setText(app.workspaceFolder());
    else if (!app.hasWorkspace()) {
        folder->setText(gitworkspace::defaultFolder());
        name->setText(QFileInfo(folder->text()).fileName());
    }
    auto* files = section(p.body, "Folder", {});
    if (create && !app.hasWorkspace() && !app.threads().isEmpty())
        files->content().addWidget(text("Your unassigned threads and notes will use this workspace.", 13, true, QFont::Normal, true));
    auto* path = line(&files->content());
    path->addWidget(folder, 1);
    path->addWidget(button("Browse…", [folder] {
        auto* picker = new QFileDialog(folder, "Choose workspace folder", folder->text());
        picker->setAttribute(Qt::WA_DeleteOnClose);
        picker->setFileMode(QFileDialog::Directory);
        picker->setOption(QFileDialog::ShowDirsOnly);
        QObject::connect(picker, &QFileDialog::fileSelected, folder, &Input::setText);
        picker->open();
    }, Variant::Outline, "folder-open"));
    auto* initialize = new Checkbox("Initialize Git");
    initialize->setObjectName("initializeGit");
    files->content().addWidget(initialize);
    // Consent belongs to exactly one path. Only inspect the entry while typing;
    // saveWorkspace revalidates the worktree with Git before accepting it.
    const auto folderChanged = [=] {
        initialize->setChecked(false);
        const auto value = folder->text().trimmed();
        const QFileInfo root(value);
        const QFileInfo git(QDir(value).filePath(".git"));
        const bool missing = root.isAbsolute() && root.isDir() && !root.isSymLink() &&
                             !git.exists() && !git.isSymLink() && !git.isJunction();
        initialize->setVisible(missing);
        if (missing)
            files->setHint("This folder has no Git repository. Initialize Git to create .git here without staging or committing any files, or choose a checkout.");
        else files->setHint("Choose an existing Git worktree root. Changing folders keeps your threads and notes.");
    };
    QObject::connect(folder, &Input::textChanged, initialize, folderChanged);
    folderChanged();
#endif
    auto* actions = new PageActions;
    auto* save = button(create ? "Create workspace" : "Save changes", {}, Variant::Default);
    save->setObjectName("saveWorkspace");
    const auto reset = [=, &app] {
        name->setText(create ? QString() : app.workspaceName());
#ifndef Q_OS_WASM
        initialize->setChecked(false);
        folder->setText(create ? QString() : app.workspaceFolder());
#endif
        actions->setStatus({});
    };
    actions->actions().addWidget(button("Cancel", [reset, &app] { reset(); app.back(); }, Variant::Ghost));
    actions->actions().addWidget(save);
    p.body->addWidget(actions);
    const auto update = [=, &app] {
        bool ready = !name->text().trimmed().isEmpty() && !folder->text().trimmed().isEmpty();
        bool changed = create || name->text().trimmed() != app.workspaceName() || folder->text() != app.workspaceFolder();
#ifndef Q_OS_WASM
        ready = ready && (initialize->isHidden() || initialize->isChecked());
        changed = changed || initialize->isChecked();
#endif
        save->setEnabled(ready && changed);
        actions->setStatus({});
    };
    QObject::connect(name, &Input::textChanged, save, update);
    QObject::connect(folder, &Input::textChanged, save, update);
    QObject::connect(name, &Input::returnPressed, save, &Button::click);
#ifndef Q_OS_WASM
    QObject::connect(folder, &Input::returnPressed, save, &Button::click);
    QObject::connect(initialize, &Checkbox::toggled, save, update);
#endif
    QObject::connect(save, &Button::clicked, save, [=, &app] {
#ifdef Q_OS_WASM
        const auto root = folder->text();
        const bool consent = false;
#else
        const auto root = folder->text().trimmed();
        const bool consent = !initialize->isHidden() && initialize->isChecked();
#endif
        QPointer<PageActions> form(actions);
        const bool saved = app.saveWorkspace(name->text().trimmed(), root, create, consent);
        if (!form) return; // A successful save can replace the page.
        if (saved) reset();
        else form->setStatus("Could not save the workspace. Check the name and folder.");
    });
    update();
    if (!create) {
        const auto branch = app.workspaceBranch();
        if (!branch.isEmpty()) p.body->addWidget(item("View worktrees", "branch", visit(app, "worktrees"), branch));
#ifndef Q_OS_WASM
        else if (initialize->isHidden()) files->setHint("Check the Git metadata or select another worktree root. Your threads and notes will be kept.");
#endif
    }
    p.body->addStretch();
    return p.root;
}

#ifndef Q_OS_WASM
// Only read the checkout's own metadata. Paths recorded in gitdir are display
// values, never destinations to open or scan outside the workspace.
QString metadataLine(const QString& path) {
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile() || info.size() > 8192) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(file.readLine(8192)).trimmed();
}
#endif

QWidget* worktreesPage(Shell& app) {
    auto p = page("Worktrees", app.workspaceName());
    auto* rows = new Rows;
    p.header->actions().addWidget(action("Refresh worktrees", "retry", [rows] { rows->refresh(); }));
    p.body->addWidget(rows);
    rows->populate = [&app](QVBoxLayout* body) {
        const auto folder = app.workspaceFolder();
        const auto branch = app.workspaceBranch();
        auto* card = new SettingsCard;
        body->addWidget(card);
        if (branch.isEmpty()) {
            card->content().addWidget(emptyState("No checkout information", "No Git worktree metadata is available for this workspace.",
                                                 "Workspace overview", visit(app, "overview")));
            return;
        }
        card->addRow("Current checkout · " + branch, folder);
#ifndef Q_OS_WASM
        const QFileInfo git(QDir(folder).filePath(".git"));
        if (git.isSymLink() || !git.isDir()) return;
        const QDir linked(git.filePath() + "/worktrees");
        if (QFileInfo(linked.path()).isSymLink()) return;
        for (const auto& entry : linked.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            const QDir admin(entry.filePath());
            const auto target = QDir::fromNativeSeparators(metadataLine(admin.filePath("gitdir")));
            if (!target.endsWith("/.git")) continue;
            const auto path = QFileInfo(admin.absoluteFilePath(target)).absolutePath();
            const auto head = metadataLine(admin.filePath("HEAD"));
            const QString prefix = "ref: refs/heads/";
            card->addRow(head.startsWith(prefix) ? head.mid(prefix.size()) : "Linked worktree", path);
        }
#endif
    };
    rows->refresh();
    p.body->addStretch();
    return p.root;
}

// Both collections contain ordinary JSON records. IDs survive renames and are
// independent of list order, workspace paths and display names.
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

void storeRecord(Shell& app, const QString& key, const QString& id, QVariantMap record) {
    auto records = app.preferences.value(key).toList();
    auto it = std::find_if(records.begin(), records.end(), [&id](const QVariant& value) {
        return value.toMap().value("id").toString() == id;
    });
    if (record.isEmpty()) {
        if (it != records.end()) records.erase(it);
    } else {
        record["id"] = id;
        if (it == records.end()) records.append(record);
        else *it = record;
    }
    app.preferences[key] = records;
    app.scheduleSave();
}

void projectForm(Shell& app, Rows* rows, const QString& key, const QVariantMap& project = {}) {
    const auto id = project.value("id").toString();
    auto* d = dialog(rows, id.isEmpty() ? "New project" : "Edit project", app.workspaceName());
    auto* name = field("Project name", project.value("name").toString());
    name->setObjectName("projectName");
    auto* notes = area("Project notes", project.value("notes").toString(), "Add notes, links or references…");
    notes->setObjectName("projectNotes");
    d->content().addWidget(text("Project name", 13, false, QFont::Medium));
    d->content().addWidget(name);
    auto* error = text("This project name is already in use.", 12, true, QFont::Normal, true);
    d->content().addWidget(error);
    d->content().addWidget(text("Project notes", 13, false, QFont::Medium));
    d->content().addWidget(notes);
    d->footer().addWidget(button("Cancel", [d] { d->reject(); }, Variant::Ghost));
    auto* save = button(id.isEmpty() ? "Create project" : "Save changes", [=, &app] {
        auto record = project;
        record["name"] = name->text().trimmed();
        record["notes"] = notes->toPlainText();
        storeRecord(app, key, id.isEmpty() ? newId() : id, record);
        d->accept();
        rows->refresh();
    }, Variant::Default);
    d->footer().addWidget(save);
    const auto validate = [=, &app] {
        const auto title = name->text().trimmed();
        const auto projects = app.preferences.value(key).toList();
        const bool duplicate = std::any_of(projects.begin(), projects.end(), [&](const QVariant& value) {
            const auto other = value.toMap();
            return other.value("id").toString() != id &&
                   other.value("name").toString().compare(title, Qt::CaseInsensitive) == 0;
        });
        error->setVisible(duplicate);
        name->setError(duplicate ? error->text() : QString());
        save->setEnabled(!title.isEmpty() && !duplicate);
    };
    QObject::connect(name, &Input::textChanged, save, validate);
    QObject::connect(name, &Input::returnPressed, save, &Button::click);
    validate();
    d->open();
}

QWidget* groupPage(Shell& app) {
    const auto workspace = app.workspaceId();
    const auto key = "projects/" + workspace;
    auto p = page("Projects", app.workspaceName());
    auto* rows = new Rows(16);
    auto create = [=, &app] { projectForm(app, rows, key); };
    auto* add = button("New project", create, Variant::Outline, "plus");
    p.header->actions().addWidget(add);
    p.body->addWidget(rows);
    rows->populate = [=, &app](QVBoxLayout* body) {
        const auto projects = app.preferences.value(key).toList();
        add->setVisible(!projects.isEmpty());
        if (projects.isEmpty()) {
            body->addWidget(emptyState("No projects yet", "Group related workspace threads and keep notes alongside them.",
                                       "New project", create));
            return;
        }
        for (const auto& value : projects) {
            const auto project = value.toMap();
            const auto id = project.value("id").toString();
            const auto name = project.value("name").toString();
            const auto linked = project.value("threads").toList();
            auto* group = new SettingsGroup;
            group->setTitle(name);
            body->addWidget(group);
            const auto notes = project.value("notes").toString();
            if (!notes.isEmpty()) {
                auto* label = text(notes, 13, true, QFont::Normal, true);
                label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
                group->content().addWidget(label);
            }
            const auto link = [=, &app](const QString& thread, bool include) {
                auto record = project;
                auto ids = linked;
                if (include) ids.append(thread); else ids.removeAll(thread);
                record["threads"] = ids;
                storeRecord(app, key, id, record);
                rows->refresh();
            };
            QList<QPair<QString, Action>> choices;
            for (const auto& t : app.threads()) {
                if (t.workspace != workspace) continue;
                if (linked.contains(t.id)) {
                    auto* r = line(&group->content());
                    r->addWidget(item(t.title, t.archived ? "archive" : "messages", visit(app, t.id), t.age), 1);
                    r->addWidget(action("Unlink thread", "x", [link, thread = t.id] { link(thread, false); }));
                } else if (!t.archived) {
                    choices.append({t.title, [link, thread = t.id] { link(thread, true); }});
                }
            }
            if (!choices.isEmpty()) {
                auto* pick = button("Link thread", {}, Variant::Outline, "plus");
                QObject::connect(pick, &Button::clicked, pick, [pick, choices] { popMenu(pick, choices); });
                group->actions().addWidget(pick);
            }
            group->actions().addWidget(action("Edit project", "settings", [=, &app] { projectForm(app, rows, key, project); }));
            group->actions().addWidget(action("Delete project", "trash", [=, &app] {
                confirmDelete(rows, "Delete “" + name + "”?", "Project notes and links will be removed. Threads are kept.", [=, &app] {
                    storeRecord(app, key, id, {});
                    rows->refresh();
                });
            }));
        }
    };
    QObject::connect(&app, &Shell::threadsChanged, rows, &Rows::refresh);
    rows->refresh();
    p.body->addStretch();
    return p.root;
}

QWidget* botsPage(Shell& app) {
    const auto bots = app.preferences.value("bots").toList();
    auto p = page("Bots", "Open a bot to start a thread with its instructions as an editable draft.");
    if (bots.isEmpty()) {
        p.body->addWidget(emptyState("No bots yet", "Save instructions you want to reuse in new conversations.",
                                     "New bot", visit(app, "bot-new")));
    } else {
        p.header->actions().addWidget(button("New bot", visit(app, "bot-new"), Variant::Outline, "plus"));
        if (!app.hasWorkspace())
            p.body->addWidget(button("New workspace", visit(app, "new-workspace"), Variant::Outline, "folder"), 0, Qt::AlignLeft);
        auto* search = filterField("Filter bots by name or instructions");
        p.body->addWidget(search);
        auto* list = new Rows;
        p.body->addWidget(list);
        list->populate = [=, &app](QVBoxLayout* body) {
            const auto query = search->text().trimmed();
            for (const auto& value : bots) {
                const auto bot = value.toMap();
                const auto id = bot.value("id").toString();
                const auto name = bot.value("name").toString();
                const auto instructions = bot.value("instructions", bot.value("job")).toString();
                if (!name.contains(query, Qt::CaseInsensitive) && !instructions.contains(query, Qt::CaseInsensitive)) continue;
                auto edit = [&app, id] {
                    app.preferences["activeBot"] = id;
                    app.scheduleSave();
                    app.go("bot");
                };
                auto* r = line(body);
                auto* open = item(name, {}, [edit, instructions, model = bot.value("model").toString(), &app] {
                    if (app.hasWorkspace()) app.startThread(instructions, model);
                    else edit();
                }, instructions.simplified());
                open->setObjectName("openBot-" + id);
                open->setIcon(werkBotIcon(bot.value("face").toString(), bot.value("shape").toString()));
                r->addWidget(open, 1);
                if (app.hasWorkspace()) r->addWidget(action("Settings for " + name, "settings", edit));
            }
            if (!body->count())
                body->addWidget(emptyState("No matching bots", "Try a different name or part of the instructions.",
                                           "Clear search", [search] { search->clear(); }));
        };
        QObject::connect(search, &Input::textChanged, list, &Rows::refresh);
        list->refresh();
    }
    p.body->addStretch();
    return p.root;
}

// As in Werk's bot editor, make a fresh choice only when opening a new draft.
// Graphite remains selectable but is reserved for legacy bots by default.
QString leastUsed(const QVariantList& bots, const QString& key, const QStringList& choices) {
    QMap<QString, int> counts;
    for (const auto& entry : bots)
        ++counts[entry.toMap().value(key, key == "shape" ? "orb" : "graphite").toString()];
    QStringList candidates;
    for (const auto& value : choices) {
        if (value == "graphite") continue;
        if (!candidates.isEmpty() && counts.value(value) > counts.value(candidates.first())) continue;
        if (!candidates.isEmpty() && counts.value(value) < counts.value(candidates.first())) candidates.clear();
        candidates.append(value);
    }
    return candidates.at(QRandomGenerator::global()->bounded(int(candidates.size())));
}

QWidget* botEditor(Shell& app, bool create) {
    const auto id = create ? newId() : app.preferences.value("activeBot").toString();
    const auto bots = app.preferences.value("bots").toList();
    QVariantMap bot;
    if (!create) {
        for (const auto& value : bots) {
            if (value.toMap().value("id").toString() == id) { bot = value.toMap(); break; }
        }
        if (bot.isEmpty()) return botsPage(app);
    }
    auto p = page(create ? "New bot" : "Bot settings", "Saved locally. Opening a bot prepares a draft for review.");
    settingsHeader(p.header);
    // A form has gaps between the editors. SettingsCard draws edge-to-edge
    // row dividers, which would touch the avatar and the textarea's border.
    auto& identity = section(p.body, "Name and job", "Describe what it should automate and how it should behave.")->content();
    auto* name = field("Bot name", bot.value("name").toString());
    name->setObjectName("botName");
    name->setPlaceholderText("Name, e.g. Bug monitor");
    name->setMaxLength(60);
    auto* preview = new QLabel;
    preview->setObjectName("botPreview");
    preview->setFixedSize(44, 44);
    name->setMinimumHeight(38);
    auto* heading = line(&identity);
    heading->setSpacing(12);
    heading->addWidget(preview);
    heading->addWidget(name, 1);
    const auto faces = werkBotFaces(), shapes = werkBotShapes();
    auto* face = new SettingsSelect;
    auto* shape = new SettingsSelect;
    face->setObjectName("botFace");
    shape->setObjectName("botShape");
    face->setAccessibleName("Bot color");
    shape->setAccessibleName("Bot shape");
    face->setValue(create ? leastUsed(bots, "face", faces) : bot.value("face", "graphite").toString());
    shape->setValue(create ? leastUsed(bots, "shape", shapes) : bot.value("shape", "orb").toString());
    auto* look = line(&identity);
    look->setSpacing(12);
    auto* colorField = new Field("Color");
    auto* shapeField = new Field("Shape");
    colorField->setControl(face);
    shapeField->setControl(shape);
    look->addWidget(colorField, 1);
    look->addWidget(shapeField, 1);
    const auto refreshLook = [=] {
        const QSignalBlocker blockFace(face), blockShape(shape);
        const auto color = face->value(), silhouette = shape->value();
        const auto title = [](QString value) { if (!value.isEmpty()) value[0] = value[0].toUpper(); return value; };
        QList<SettingsSelect::Option> colors, bodies;
        for (const auto& f : faces) colors.append({f, title(f), werkBotIcon(f, silhouette)});
        for (const auto& s : shapes) bodies.append({s, title(s), werkBotIcon(color, s)});
        face->setOptions(colors);
        shape->setOptions(bodies);
        preview->setPixmap(werkBotIcon(color, silhouette).pixmap(preview->size(), preview->devicePixelRatioF()));
        preview->setAccessibleName(title(color) + " " + title(silhouette));
    };
    QObject::connect(face, &SettingsSelect::valueChanged, preview, refreshLook);
    QObject::connect(shape, &SettingsSelect::valueChanged, preview, refreshLook);
    refreshLook();
    auto* instructions = area("Its job", bot.value("instructions", bot.value("job")).toString(), "What should this bot do?");
    instructions->setObjectName("botInstructions");
    instructions->setMaximumHeight(144);
    auto* job = new Field("Instructions");
    job->setControl(instructions);
    identity.addWidget(job);

    auto& behavior = section(p.body, "How it acts", "Bot preferences are saved with the draft. Set live permissions in the thread.")->addCard();
    auto* model = new SearchSelect;
    model->setObjectName("botModel");
    model->setAccessibleName("Bot model");
    model->setSearchPlaceholder("Find a model…");
    model->setMaximumWidth(260);
    const auto savedModel = bot.value("model").toString();
    model->setValue(savedModel.isEmpty() ? QStringLiteral("") : savedModel);
    const auto refreshModels = [&app, model] {
        QList<SettingsSelect::Option> items{{QStringLiteral(""), "Use default model"}};
        const auto chosen = model->value();
        bool found = chosen.isEmpty();
        for (const auto& m : app.models.enabledModels()) {
            items.append({m.id, m.name, {}, app.models.connection(m.connection).name});
            found |= m.id == chosen;
        }
        if (!found) items.append({chosen, "Unavailable · " + chosen, {}, "Uses the default until this model is available."});
        model->setOptions(items);
    };
    QObject::connect(&app.models, &ModelStore::changed, model, refreshModels);
    refreshModels();
    behavior.addRow("Model", "Used when starting a new draft.").addControl(*model);
    auto* policy = new SettingsSelect;
    policy->setObjectName("botPolicy");
    policy->setAccessibleName("Preferred permissions");
    policy->setValue(bot.value("policy", "ask").toString());
    auto& policyRow = behavior.addRow("Preferred permissions", "Opening a bot never grants tool access.");
    policyRow.addControl(*policy);
    const auto refreshPolicy = [&app, model, policy, &policyRow] {
        auto chosen = app.models.model(model->value());
        if (chosen.id.isEmpty() || !chosen.enabled) chosen = app.models.selected();
        const auto provider = app.agents.profile(chosen.connection);
        policyRow.setVisible(!provider.textOnly() && provider.mode != "agent-managed");
        const bool connected = !provider.permissionModes.isEmpty();
        auto choices = connected ? permissionModes(provider) : ApprovalsPicker::standardOptions();
        policy->setHeading(connected ? provider.name + " · Preference" : "Preferred permissions");
        policy->setOptions(choices);
        if (policy->currentLabel().isEmpty()) {
            // Keep a saved preference when switching models, even when a
            // provider has no corresponding mode. Never grant a substitute.
            const auto current = policy->value();
            const auto other = current == "ask" ? QStringLiteral("default") : QStringLiteral("ask");
            if ((current == "ask" || current == "default") &&
                std::any_of(choices.cbegin(), choices.cend(), [&](const auto& item) { return item.value == other; }))
                policy->setValue(other);
            else policy->setPlaceholderText("Unavailable");
        }
    };
    QObject::connect(model, &SearchSelect::valueChanged, policy, refreshPolicy);
    QObject::connect(&app.agents, &Agents::profilesChanged, policy, refreshPolicy);
    QObject::connect(&app.models, &ModelStore::changed, policy, refreshPolicy);
    refreshPolicy();
    auto* creates = toggle(bot.value("canCreateBots", false).toBool());
    creates->setObjectName("botCanCreateBots");
    creates->setAccessibleName("Makes other bots");
    behavior.addRow("Makes other bots", "Allow this bot to propose new bots for its job.").addControl(*creates);
    auto* muted = toggle(bot.value("muted", false).toBool());
    muted->setObjectName("botMuted");
    muted->setAccessibleName("Mute notifications");
    behavior.addRow("Mute notifications", "Silence banners and finish chimes from this bot.").addControl(*muted);

    auto& scope = section(p.body, "Workspaces", "Choose where this bot appears in the sidebar. Leave all off for every workspace.")->addCard();
    const auto spaces = bot.value("workspaces").toStringList();
    QList<QPair<QString, Switch*>> visibility;
    for (const auto& space : app.workspaces()) {
        auto* shown = toggle(spaces.contains(space.id));
        shown->setAccessibleName("Show in " + space.name);
        shown->setObjectName("botWorkspace-" + space.id);
        scope.addRow(space.name, space.folder).addControl(*shown);
        visibility.append({space.id, shown});
    }
    if (visibility.isEmpty()) scope.addRow("Shows in", "Every workspace");

    auto& apps = section(p.body, "Apps it can use", "Saved preferences only. Starting a draft never grants tool access.")->addCard();
    auto* browser = new SettingsSelect;
    browser->setObjectName("botBrowserAccess");
    browser->setAccessibleName("Browser access");
    browser->setOptions({{"read", "Reads only"}, {"ask", "Asks first"}, {"auto", "Does it all"}});
    browser->setValue(bot.value("access").toMap().value("browser", "auto").toString());
    apps.addRow("Browser", "Opening and reading pages never asks.").addControl(*browser);
    auto* footer = new PageActions;
    footer->actions().addWidget(button("Cancel", visit(app, "bots"), Variant::Ghost));
    auto* save = button(create ? "Create bot" : "Save changes", [=, &app] {
        app.preferences["activeBot"] = id;
        auto record = bot;
        record["name"] = name->text().trimmed();
        record["instructions"] = instructions->toPlainText();
        if (record.contains("job")) record["job"] = record.value("instructions");
        record["face"] = face->value();
        record["shape"] = shape->value();
        record["policy"] = policy->value();
        record["canCreateBots"] = creates->isChecked();
        record["muted"] = muted->isChecked();
        if (model->value().isEmpty()) record.remove("model");
        else record["model"] = model->value();
        auto access = record.value("access").toMap();
        access["browser"] = browser->value();
        record["access"] = access;
        auto shown = spaces;
        for (const auto& [key, control] : visibility) {
            shown.removeAll(key);
            if (control->isChecked()) shown.append(key);
        }
        record["workspaces"] = shown;
        for (const auto* key : {"folders", "mcpServers", "rules", "routines", "triggers"})
            if (!record.contains(key)) record[key] = QVariantList{};
        storeRecord(app, "bots", id, record);
        app.go("bots");
    }, Variant::Default);
    save->setObjectName("saveBot");
    footer->actions().addWidget(save);
    p.body->addWidget(footer);
    const auto update = [=] {
        save->setEnabled(!name->text().trimmed().isEmpty() && instructions->toPlainText().size() <= 20000);
    };
    QObject::connect(name, &Input::textChanged, save, update);
    QObject::connect(instructions, &Textarea::textChanged, save, update);
    update();
    if (!create) {
        auto* remove = button("Delete bot", [=, &app] {
            confirmDelete(p.root, "Delete “" + bot.value("name").toString() + "”?",
                          "This removes the saved instructions. Existing threads are kept.", [&app, id] {
                app.preferences.remove("activeBot");
                storeRecord(app, "bots", id, {});
                app.go("bots");
            });
        }, Variant::Destructive, "trash");
        remove->setObjectName("deleteBot");
        section(p.body, "Delete bot", "Remove this bot from your list.")->content().addWidget(remove, 0, Qt::AlignLeft);
    }
    p.body->addStretch();
    return p.root;
}

} // namespace

QWidget* projectsPage(Shell& app, const QString& id) {
    if (id == "bots") return botsPage(app);
    if (id == "bot" || id == "bot-new") return botEditor(app, id == "bot-new");
    if (id == "new-workspace") return workspaceEditor(app, true);
    if (!app.hasWorkspace() && id != "recent") return workspacePicker(app);
    if (id == "workspace") return workspaceEditor(app, false);
    if (id == "worktrees") return worktreesPage(app);
    if (id == "project") return groupPage(app);
    return overview(app, id == "recent");
}
} // namespace werkapp
