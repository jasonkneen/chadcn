// SPDX-License-Identifier: MIT
// Werk inspectors. The shell owns navigation, the workspace index and persistence.
#include "shell.hpp"
#include "brands.hpp"

#include <shadcn/navigation.hpp>
#include <QApplication>
#include <QClipboard>
#include <QJsonDocument>
#include <QSet>
#include <QShortcut>
#include <QScrollBar>
#include <QTimer>

#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#endif

namespace werkapp {
namespace {

// A long path or command must not set the minimum width of the dock.
void flexible(QWidget* widget) {
    auto policy = widget->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Ignored);
    widget->setSizePolicy(policy);
    widget->setMinimumWidth(0);
}

QLabel* paragraph(const QString& value, bool muted = true) {
    auto* label = text(value, 12, muted, QFont::Normal, true);
    flexible(label);
    return label;
}

QAbstractButton* link(const QString& title, const QString& glyph, Action open,
                      const QString& detail = {}, bool selected = false) {
    auto* target = item(title, glyph, std::move(open), detail, selected);
    flexible(target);
    if (!detail.isEmpty()) target->setToolTip("<qt>" + title.toHtmlEscaped() + "<br>" + detail.toHtmlEscaped() + "</qt>");
    if (selected) target->setAutoExclusive(true);
    return target;
}

class Panel : public QWidget {
public:
    Panel(Shell& shell, const QString& title) : app(shell), root(column(this, 0)) {
        flexible(this);
        setAccessibleName(title);
        header->setTitle(title);
        flexible(header);
        root->addWidget(header);
    }

protected:
    Shell& app;
    QVBoxLayout* root;
    PanelHeader* header = new PanelHeader;

    void tool(const QString& label, const QString& glyph, Action run) {
        header->actions().addWidget(action(label, glyph, std::move(run)));
    }

    QVBoxLayout* body() {
        auto* content = new QWidget;
        flexible(content);
        auto* list = column(content, 6, 10);
        list->setAlignment(Qt::AlignTop);
        if (!viewport) {
            viewport = werkapp::scroll(content,true);
            viewport->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            root->addWidget(viewport, 1);
        } else {
            // Lay out the replacement at its final width before showing it.
            // Never expose a transient empty, narrow or unscrolled frame.
            if (pendingBody) pendingBody->deleteLater();
            pendingBody=content;
            content->setParent(this);
            content->hide();
            QTimer::singleShot(0,content,[this,content] {
                if (pendingBody!=content) return;
                pendingBody=nullptr;
                const int y=viewport->verticalScrollBar()->value();
                const auto size=viewport->viewport()->size();
                content->resize(size.width(),std::max(size.height(),content->heightForWidth(size.width())));
                content->layout()->activate();
                auto* old=viewport->takeWidget();
                viewport->setWidget(content);
                content->setAutoFillBackground(false);
                content->show();
                viewport->verticalScrollBar()->setValue(y);
                old->deleteLater();
            });
        }
        return list;
    }

    virtual void reload() = 0;
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        reload();
    }

private:
    ScrollArea* viewport = nullptr;
    QPointer<QWidget> pendingBody;
};

class Explorer final : public Panel {
public:
    explicit Explorer(Shell& shell) : Panel(shell, "Files") {
        tool("Collapse all", "chevron-up", [this] { tree->collapseAll(); });
        tool("Refresh files", "retry", [this] { app.refreshFiles(); });
        search->setAccessibleName("Search file paths");
        search->setPlaceholderText("Search paths…");
        search->setClearButtonEnabled(true);
        flexible(search);
        header->content().addWidget(search);
        auto* shortcut = new QShortcut(QKeySequence("Ctrl+Shift+F"), this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, search, [this] { search->setFocus(); search->selectAll(); });
        connect(search, &Input::textChanged, this, &Explorer::reload);
        connect(search, &Input::returnPressed, this, [this] {
            if (!firstMatch.isEmpty()) open(firstMatch);
        });

        // ProjectTree's default menu and drop targets offer filesystem edits.
        // This view only navigates the shell's index.
        tree->setContextMenuPolicy(Qt::NoContextMenu);
        tree->setDragDropMode(QAbstractItemView::NoDragDrop);
        flexible(tree);
        root->addWidget(tree, 1);
        empty->setContentsMargins(10, 10, 10, 10);
        root->addWidget(empty, 1, Qt::AlignTop);
        connect(tree, &ProjectTree::fileActivated, this, &Explorer::open);
        connect(tree, &ProjectTree::actionRequested, this, [this](const QString& what, const QString& path) {
            if (what == "refresh") app.refreshFiles();
#if QT_CONFIG(clipboard)
            else if (what == "copy") QApplication::clipboard()->setText(path);
#endif
        });
        connect(&app, &Shell::filesChanged, this, &Explorer::reload);
    }

private:
    ProjectTree* tree = new ProjectTree;
    Input* search = new Input;
    QLabel* empty = paragraph({});
    QString firstMatch;
    QStringList lastPaths;
    QString lastQuery;
    bool populated = false;

    void open(const QString& path) {
        if (app.documents.contains(path)) app.go("file:" + path);
    }

    void reload() override {
        const auto query = search->text().trimmed();
        const auto paths=app.documents.keys();
        if (populated && query==lastQuery && paths==lastPaths) {
            if (query.isEmpty() && app.current().startsWith("file:")) tree->reveal(app.current().mid(5));
            return;
        }
        populated=true; lastQuery=query; lastPaths=paths;
        const auto y=tree->verticalScrollBar()->value();
        QList<ProjectTree::Entry> entries;
        for (const auto& path : paths) {
            if (path.contains(query, Qt::CaseInsensitive)) entries.append({path, false});
        }
        tree->setEntries(entries);
        tree->verticalScrollBar()->setValue(y);
        tree->setVisible(!entries.isEmpty());
        empty->setVisible(entries.isEmpty());
        firstMatch.clear();
        if (entries.isEmpty()) {
            empty->setText(!app.hasWorkspace() ? "Select a workspace to browse files." :
                           app.documents.isEmpty() ? "No files indexed in this workspace." : "No matching paths.");
        } else if (!query.isEmpty()) {
            firstMatch = entries.first().path;
            tree->expandAll();
            tree->reveal(firstMatch);
        } else if (app.current().startsWith("file:")) {
            tree->reveal(app.current().mid(5));
        }
    }
};

class Changes final : public Panel {
public:
    explicit Changes(Shell& shell) : Panel(shell, "Changes") {
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
        tool("Refresh changes", "retry", [this] { reload(); });
        connect(&app, &Shell::filesChanged, this, [this] { if (isVisible()) reload(); });
        connect(&git, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) message("Git could not be started.");
        });
        connect(&git, &QProcess::finished, this, &Changes::finished);
#endif
    }

private:
    QByteArray displayed;
    QString lastMessage;
    void message(const QString& value) {
        if (value==lastMessage) return;
        displayed.clear(); lastMessage=value;
        body()->addWidget(paragraph(value));
    }

#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
    QProcess git;
    bool checkingFilters = false;
    bool pending = false;

    void start(const QStringList& args) {
        const QStringList options{"--no-pager", "--no-optional-locks", "--git-dir=.git", "--work-tree=.",
                                  "-c", "core.hooksPath=" + QProcess::nullDevice(), "-c", "core.fsmonitor=false",
                                  "-c", "core.untrackedCache=false"};
        git.start(git.program(), options + args);
    }

    void reload() override {
        if (git.state() != QProcess::NotRunning) {
            pending = true;
            return;
        }
        pending = false;
        const auto folder = app.workspaceFolder();
        if (folder.isEmpty() || !QDir::isAbsolutePath(folder) || !QDir(folder).exists())
            return message("Open a local workspace folder to view changes.");
        const QFileInfo metadata(QDir(folder).filePath(".git"));
        if (metadata.isSymLink() || (!metadata.isFile() && !metadata.isDir()))
            return message("This workspace is not a Git checkout.");
        const auto program = QStandardPaths::findExecutable("git");
        if (program.isEmpty()) return message("Git is not installed or is not on the system path.");

        // Do not inherit a different repository, index, config or tracing target.
        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto& key : env.keys()) if (key.startsWith("GIT_", Qt::CaseInsensitive)) env.remove(key);
        env.insert("GIT_CONFIG_NOSYSTEM", "1");
        env.insert("GIT_CONFIG_GLOBAL", QProcess::nullDevice());
        env.insert("GIT_TERMINAL_PROMPT", "0");
        env.insert("GIT_NO_LAZY_FETCH", "1");
        env.insert("GIT_ALLOW_PROTOCOL", "");
        git.setProcessEnvironment(env);
        git.setWorkingDirectory(folder);
        git.setProgram(program);
        git.setStandardInputFile(QProcess::nullDevice());
        git.setStandardErrorFile(QProcess::nullDevice());
        if (displayed.isEmpty() && lastMessage.isEmpty()) message("Reading Git status…");
        // Even status can run a repository-defined clean/process filter.
        checkingFilters = true;
        start({"config", "--includes", "--name-only", "--get-regexp", "^filter\\..*\\.(clean|process)$"});
    }

    void finished(int code, QProcess::ExitStatus exit) {
        if (!isVisible()) return;
        if (pending || git.workingDirectory() != app.workspaceFolder()) return reload();
        if (exit != QProcess::NormalExit) return message("Git stopped before status was available.");
        if (checkingFilters) {
            if (code == 0) return message("Status is disabled because this checkout configures external Git filters.");
            if (code != 1) return message("Could not check this repository’s Git configuration.");
            checkingFilters = false;
            start({"status", "--porcelain=v1", "-z", "--ignore-submodules=all", "--untracked-files=all", "--", "."});
            return;
        }
        if (code != 0) return message("Could not read Git status for this workspace.");
        const auto bytes=git.readAllStandardOutput();
        const auto branch=app.workspaceBranch();
        const auto snapshot=branch.toUtf8()+'\0'+bytes;
        if (snapshot==displayed) return;
        displayed=snapshot; lastMessage.clear();
        auto* list = body();
        const auto open = [this] { app.go("changes"); };
        list->addWidget(link("View changes", "branch", open, branch));
        list->addWidget(divider());
        const auto records = bytes.split('\0');
        if (records.first().isEmpty()) list->addWidget(paragraph("No changes in this workspace."));
        for (qsizetype i = 0; i < records.size(); ++i) {
            const auto& record = records.at(i);
            if (record.size() < 4) continue;
            const auto status = record.left(2);
            const auto path = QString::fromUtf8(record.mid(3));
            // Porcelain -z gives the destination first. Never use the display
            // label as a filesystem path, especially for a renamed file.
            QString source;
            if ((status.contains('R') || status.contains('C')) && i + 1 < records.size())
                source = QString::fromUtf8(records.at(++i));
            const auto label = source.isEmpty() ? path : source + " → " + path;
            QString detail;
            if (status == "??") detail = "Untracked";
            else if (status.contains('U') || status == "AA" || status == "DD") detail = "Conflict";
            else {
                if (status[0] != ' ') detail = "Staged " + QString::fromLatin1(status.left(1));
                if (status[1] != ' ') {
                    if (!detail.isEmpty()) detail += " · ";
                    detail += QString::fromLatin1(status.right(1));
                }
            }
            auto* entry = link(label, "file", [this,path,source,status] {
                app.openChange(path, source, status);
            }, detail);
            entry->setObjectName("change-" + path);
            list->addWidget(entry);
        }
    }
#else
    void reload() override { message("Git status requires a desktop build with process support."); }
#endif
};

class Providers final : public Panel {
public:
    explicit Providers(Shell& shell) : Panel(shell, "Agents") {
        tool("Refresh providers", "retry", [this] { app.agents.refresh(); });
        tool("Model settings", "settings", [this] { app.go("models"); });
        connect(&app.models, &ModelStore::changed, this, &Providers::reload);
        connect(&app.agents, &Agents::profilesChanged, this, &Providers::reload);
        connect(&app, &Shell::threadsChanged, this, &Providers::reload, Qt::QueuedConnection);
    }

private:
    QSet<AgentSession*> running;

    void sessionChanged() {
        // Streaming updates need not rebuild the list for every token.
        auto* session = qobject_cast<AgentSession*>(sender());
        if (session && session->running() != running.contains(session)) reload();
    }

    void reload() override {
        if (!isVisible()) return;
        running.clear();
        QSet<QString> busyProviders, busyPages;
        for (auto* session : app.findChildren<AgentSession*>()) {
            connect(session, &AgentSession::update, this, &Providers::sessionChanged, Qt::UniqueConnection);
            connect(session, &AgentSession::permission, this, &Providers::sessionChanged, Qt::UniqueConnection);
            connect(session, &AgentSession::finished, this, &Providers::sessionChanged, Qt::UniqueConnection);
            if (!session->running()) continue;
            running.insert(session);
            busyProviders.insert(session->profile());
            if (session->parent()) busyPages.insert(session->parent()->objectName());
        }

        auto* list = body();
        const auto settings = [this] { app.go("models"); };
        list->addWidget(text("Connected providers", 12, true, QFont::Medium));
        if (app.models.connections().isEmpty()) {
            list->addWidget(paragraph("No providers connected."));
            list->addWidget(link("Connect a provider", "plus", settings));
        }
        if (!app.agents.problem().isEmpty()) list->addWidget(paragraph(app.agents.problem()));
        for (const auto& connection : app.models.connections()) {
            const auto profile = app.agents.profile(connection.id);
            QString detail;
            if (busyProviders.contains(connection.id)) detail = "Running";
            else if (profile.textOnly()) detail = "Text only";
            else if (!profile.mode.isEmpty()) detail = permissionLabel(profile);
            auto* provider=link(connection.name, "plug", settings, detail);
            const auto logo=providerIcon(connection.id,connection.name);
            if (!logo.isNull()) provider->setIcon(logo);
            list->addWidget(provider);
            if (!app.agents.profiles().isEmpty() && !profile.problem.isEmpty())
                list->addWidget(paragraph(profile.problem));
        }

        list->addWidget(divider());
        list->addWidget(text("Workspace threads", 12, true, QFont::Medium));
        if (!app.hasWorkspace()) {
            list->addWidget(paragraph("Select a workspace to view threads."));
            return;
        }
        bool found = false;
        for (const auto& thread : app.threads()) {
            if (thread.workspace != app.workspaceId() || thread.archived) continue;
            found = true;
            const auto id = thread.id;
            const auto detail = busyPages.contains("screen-" + id) ? QString("Running") : app.models.model(thread.modelId).name;
            list->addWidget(link(thread.title.isEmpty() ? id : thread.title, "messages", [this, id] { app.go(id); },
                                 detail, app.activeThread() == id));
        }
        if (!found) list->addWidget(paragraph("No open threads in this workspace."));
        list->addWidget(link("New thread", "plus", [this] { app.go("new-thread"); }));
    }
};

class Scripts final : public Panel {
public:
    explicit Scripts(Shell& shell) : Panel(shell, "Scripts") {
        tool("Refresh scripts", "retry", [this] {
            if (app.documents.contains("package.json")) reload();
            else app.refreshFiles();
        });
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
        if (!app.workspaceFolder().isEmpty()) tool("Open terminal", "terminal", [this] { app.go("terminal"); });
#endif
        connect(&app, &Shell::filesChanged, this, [this] { if (isVisible()) reload(); });
    }

private:
    void reload() override {
        auto* list = body();
        const QString manifest = "package.json";
        if (!app.documents.contains(manifest)) {
            list->addWidget(paragraph("No package.json indexed at the workspace root."));
            return;
        }
        list->addWidget(link(manifest, "package", [this, manifest] { app.go("file:" + manifest); }));
        QString error;
        const auto source = app.readDocument(manifest, &error);
        if (!error.isEmpty()) {
            list->addWidget(paragraph(error));
            return;
        }
        const auto document = QJsonDocument::fromJson(source.toUtf8());
        if (!document.isObject()) {
            list->addWidget(paragraph("The package manifest is not a valid JSON object."));
            return;
        }
        const auto scripts = document.object().value("scripts").toObject();
        bool found = false;
        for (auto it = scripts.begin(); it != scripts.end(); ++it) {
            const auto command = it.value().toString();
            if (it.key().trimmed().isEmpty() || command.trimmed().isEmpty()) continue;
            found = true;
            list->addWidget(divider());
            auto* line = new QHBoxLayout;
            line->addWidget(paragraph(it.key(), false), 1);
#if QT_CONFIG(clipboard)
            auto* copy = new CopyButton(command);
            copy->setLabel("Copy command");
            line->addWidget(copy);
#endif
            list->addLayout(line);
            auto* value = paragraph(command);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            list->addWidget(value);
        }
        if (!found) list->addWidget(paragraph("No scripts defined in package.json."));
    }
};

class Folders final : public Panel {
public:
    explicit Folders(Shell& shell) : Panel(shell, "Workspaces") {
        connect(&app, &Shell::workspaceChanged, this, &Folders::reload);
    }

private:
    void reload() override {
        auto* list = body();
        if (app.workspaces().isEmpty()) list->addWidget(paragraph("No workspaces yet."));
        for (const auto& workspace : app.workspaces()) {
            // Selecting a different workspace can destroy this panel.
            list->addWidget(link(workspace.name, "folder", [&shell = app, id = workspace.id] {
                shell.selectWorkspace(id);
                if (shell.workspaceId() == id) shell.showPanel("files");
            }, workspace.folder, workspace.id == app.workspaceId()));
        }
        list->addWidget(divider());
        if (app.hasWorkspace()) list->addWidget(link("Workspace settings", "settings", [this] { app.go("workspace"); }));
        list->addWidget(link("New workspace", "plus", [this] { app.go("new-workspace"); }));
    }
};

} // namespace

QWidget* studioPanel(Shell& app, const QString& id) {
    if (id == "files") return new Explorer(app);
    if (id == "changes") return new Changes(app);
    if (id == "agents") return new Providers(app);
    if (id == "scripts") return new Scripts(app);
    if (id == "folders") return new Folders(app);
    return new QWidget;
}
} // namespace werkapp
