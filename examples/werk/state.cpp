// SPDX-License-Identifier: MIT
// User-owned state. Provider credentials and native workspace file contents
// are never copied here. Only the desktop process writes native state.
#include "shell.hpp"
#include "git_workspace.hpp"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
#else
#include <QLockFile>
#endif

namespace werkapp {
namespace {
QString uniqueId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString when(const QDateTime& dt) {
    if (!dt.isValid()) return {};
    const auto seconds = dt.secsTo(QDateTime::currentDateTimeUtc());
    if (seconds < 60) return "now";
    if (seconds < 3600) return QString::number(seconds/60) + "m";
    if (seconds < 86400) return QString::number(seconds/3600) + "h";
    return QString::number(seconds/86400) + "d";
}
QDateTime timestamp(const QJsonValue& value) { return QDateTime::fromString(value.toString(),Qt::ISODateWithMs); }
QJsonObject toJson(const Turn& turn) {
    QJsonObject result{{"prompt",turn.prompt},{"reply",turn.reply},{"error",turn.error},{"model",turn.modelId},
                       {"created",turn.created.toUTC().toString(Qt::ISODateWithMs)},
                       {"inputTokens",turn.inputTokens},{"outputTokens",turn.outputTokens}};
    if (turn.hasCost) result["cost"]=turn.cost;
    if (!turn.artifacts.isEmpty()) result["artifacts"]=turn.artifacts;
    if (!turn.fileComments.isEmpty()) result["fileComments"]=QJsonArray::fromVariantList(turn.fileComments);
    return result;
}
QJsonObject toJson(const Thread& t) {
    QJsonArray turns;
    for (const auto& turn : t.turns) turns.append(toJson(turn));
    return {{"id",t.id},{"title",t.title},{"workspace",t.workspace},{"branch",t.branch},
            {"archived",t.archived},{"unread",t.unread},{"draft",t.prompt},{"turns",turns},
            {"updated",t.updated.toUTC().toString(Qt::ISODateWithMs)},
            {"model",t.modelId},{"effort",t.effort},{"contextLimit",t.contextLimit}};
}
Thread fromJson(const QJsonObject& obj) {
    Thread t;
    t.id=obj["id"].toString(); t.workspace=obj["workspace"].toString(); t.title=obj["title"].toString();
    t.branch=obj["branch"].toString(); t.prompt=obj["draft"].toString(); t.updated=timestamp(obj["updated"]);
    t.unread=obj["unread"].toBool(); t.archived=obj["archived"].toBool(); t.age=when(t.updated);
    t.modelId=obj["model"].toString(); t.effort=obj["effort"].toString(); t.contextLimit=obj["contextLimit"].toInt();
    for (const QJsonValue turn : obj["turns"].toArray()) {
        t.turns.append({turn["prompt"].toString(),turn["reply"].toString(),turn["error"].toString(),turn["model"].toString(),
                        timestamp(turn["created"]),turn["inputTokens"].toInteger(),turn["outputTokens"].toInteger(),
                        turn["cost"].toDouble(),turn["cost"].isDouble(),turn["artifacts"].toObject(),
                        turn["fileComments"].toArray().toVariantList()});
    }
    return t;
}
#ifndef Q_OS_WASM
constexpr qint64 maxStateBytes=64*1024*1024;
QString statePath() {
    const auto path=qEnvironmentVariable("WERK_STATE_FILE");
    if (!path.isEmpty()) return path;
    const auto modelPath=qEnvironmentVariable("WERK_MODEL_SETTINGS");
    if (!modelPath.isEmpty()) return modelPath+".state.json";
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/workspace-state.json";
}
// Before workspaces were required these keys used an empty workspace ID.
// Move only known workspace-scoped values; never overwrite an existing draft.
QString scopedKey(const QString& key,const QString& from,const QString& to) {
    for (const QString& prefix : {"new-thread:","tasks/","projects/","scratchpad/","document/",
                                  "comments/","memory-workspace/","recentFiles/"})
        if (key==prefix+from) return prefix+to;
    for (const QString& prefix : {"fileDraft/","overview/"})
        if (key.startsWith(prefix+from+'/')) return prefix+to+key.mid(prefix.size()+from.size());
    return {};
}
QSet<QString> unassigned(const QList<Workspace>& spaces,const QList<Thread>& threads,const QVariantMap& preferences) {
    QSet<QString> ids,missing;
    for (const auto& w : spaces) ids.insert(w.id);
    for (const auto& t : threads) if (!ids.contains(t.workspace)) missing.insert(t.workspace);
    for (auto it=preferences.cbegin();it!=preferences.cend();++it) {
        if (scopedKey(it.key(),{},{}).isEmpty()) continue;
        missing.insert(QString{});
        break;
    }
    return missing;
}
void attachToWorkspace(QList<Thread>& threads,QVariantMap& preferences,const QSet<QString>& missing,
                       const QString& id,const QString& folder) {
    QString branch;
    bool readBranch=false;
    for (auto& t : threads) {
        if (!missing.contains(t.workspace) && (t.workspace!=id || !t.branch.isEmpty())) continue;
        if (!readBranch) { branch=gitworkspace::branch(folder); readBranch=true; }
        t.workspace=id;
        t.branch=branch;
    }
    for (const auto& old : missing) {
        for (const auto& key : preferences.keys()) {
            const auto target=scopedKey(key,old,id);
            if (!target.isEmpty() && !preferences.contains(target)) preferences.insert(target,preferences.take(key));
        }
    }
}
// A stale second application instance must not clobber a newer window's work.
bool writeState(const QByteArray& bytes, const QString& revision) {
    const auto path=statePath();
    if (bytes.size()>maxStateBytes || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QLockFile lock(path+".lock");
    if (!lock.tryLock()) return false;
    QFile current(path);
    if (current.exists()) {
        if (!current.open(QIODevice::ReadOnly) || current.size()>maxStateBytes) return false;
        const auto latest=QJsonDocument::fromJson(current.readAll());
        if (!latest.isObject() || latest.object()["revision"].toString()!=revision) return false;
    } else if (!revision.isEmpty()) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner|QFile::WriteOwner)
        && file.write(bytes)==bytes.size() && file.commit();
}
#endif
}

void Shell::loadState() {
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(300);
    connect(&saveTimer_,&QTimer::timeout,this,&Shell::saveState);
    connect(qApp,&QCoreApplication::aboutToQuit,this,&Shell::saveState);
    QByteArray bytes;
#ifdef Q_OS_WASM
    bytes=QByteArray::fromStdString(emscripten::val::module_property("loadWerkState")().as<std::string>());
#else
    QFile file(statePath());
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly) || file.size()>maxStateBytes) {
            stateError_="Could not read saved data. Saving is disabled to preserve it.";
            return;
        }
        bytes=file.readAll();
    }
#endif
    if (!bytes.isEmpty()) {
        const auto data=QJsonDocument::fromJson(bytes).object();
        stateError_="Invalid workspace data. The existing file has not been changed.";
        if (data["version"].toInt()!=1 || !data["workspaces"].isArray() || !data["threads"].isArray()
            || !data["preferences"].isObject() || data["revision"].toString().isEmpty()) return;
        QList<Workspace> workspaces;
        QList<Thread> threads;
        QSet<QString> ids;
        auto records=data["workspaces"].toArray();
#ifndef Q_OS_WASM
        // Inactive legacy folders may be on unplugged drives. Preserve their
        // position, ID and data, and defer Git checks until selection.
        QVariantMap verified;
        if (data.contains("pendingWorkspaces")) {
            if (!data["pendingWorkspaces"].isArray()) return;
            for (const QJsonValue w : records) verified.insert(w["id"].toString(),w["folder"].toString());
            for (const QJsonValue w : data["pendingWorkspaces"].toArray()) {
                const auto index=w["index"].toInt(-1);
                if (index<0 || index>records.size()) return;
                records.insert(index,w);
            }
        }
        setProperty(gitworkspace::verifiedRoots,verified);
#endif
        for (const QJsonValue v : std::as_const(records)) {
            Workspace w{v["id"].toString(),v["name"].toString(),v["folder"].toString()};
            if (!w.id.startsWith("space-") || ids.contains(w.id) || w.name.trimmed().isEmpty()) return;
            ids.insert(w.id);
            workspaces.append(w);
        }
        const auto active=data["workspace"].toString();
        const auto validScope=[&](const QString& id) {
#ifdef Q_OS_WASM
            return id.isEmpty() || ids.contains(id);
#else
            // Missing workspace records can be recovered into the default.
            return id.isEmpty() || id.startsWith("space-");
#endif
        };
        if (!validScope(active)) return;
        for (const QJsonValue v : data["threads"].toArray()) {
            auto t=fromJson(v.toObject());
            if (!t.id.startsWith("thread-") || ids.contains(t.id) || !v["turns"].isArray() || !validScope(t.workspace)) return;
            ids.insert(t.id);
            threads.append(t);
        }
        revision_=data["revision"].toString();
        workspaces_=workspaces; threads_=threads; workspaceId_=active;
        preferences=data["preferences"].toObject().toVariantMap();
        onboarded_=data["onboardingComplete"].toBool();
        lastThread_=data["thread"].toString();
        for (const auto& t : threads_)
            if (!t.modelId.isEmpty()) models.restorePick(t.id,{t.modelId,t.effort,t.contextLimit});
#ifdef Q_OS_WASM
        const auto documentsBySpace=data["documents"].toObject();
        for (auto it=documentsBySpace.begin();it!=documentsBySpace.end();++it) {
            const auto files=it.value().toObject();
            for (auto f=files.begin();f!=files.end();++f) localDocuments_[it.key()][f.key()]=f.value().toString();
        }
#endif
        stateError_.clear();
    }
    stateReady_=true;
    connect(&models,&ModelStore::changed,this,&Shell::scheduleSave);
}

void Shell::ensureDefaultWorkspace() {
#ifndef Q_OS_WASM
    if (!stateReady_) return; // Never migrate over an unreadable state file.
    auto missing=unassigned(workspaces_,threads_,preferences);
    const auto known=[this](const QString& id) {
        return std::any_of(workspaces_.cbegin(),workspaces_.cend(),[&](const auto& w){return w.id==id;});
    };
    if (hasWorkspace() && !known(workspaceId_)) {
        missing.insert(workspaceId_);
        workspaceId_.clear();
    }
    if (!hasWorkspace()) {
        const auto last=thread(lastThread_).workspace;
        if (known(last)) workspaceId_=last;
        else if (missing.isEmpty() && !workspaces_.isEmpty()) workspaceId_=workspaces_.first().id;
    }
    const auto path=gitworkspace::defaultFolder();
    if (hasWorkspace() && missing.isEmpty() && workspaceFolder()!=path) return;
    const auto error=gitworkspace::prepareDefault();
    if (!error.isEmpty()) {
        notify("Choose a Git workspace",error);
        return;
    }
    QString id;
    for (const auto& w : std::as_const(workspaces_)) if (w.folder==path) { id=w.id; break; }
    if (id.isEmpty()) {
        id="space-"+uniqueId();
        const auto name=qEnvironmentVariableIsEmpty("WERK_ACP_CWD") ? QString("Default workspace") : QFileInfo(path).fileName();
        workspaces_.append({id,name.isEmpty() ? QString("Default workspace") : name,path});
    }
    if (!hasWorkspace()) workspaceId_=id; // Do not clear the restored lastThread_.
    gitworkspace::recordRoot(*this,id,path);
    attachToWorkspace(threads_,preferences,missing,id,path);
    scheduleSave();
#endif
}

Shell::~Shell() {
    if (saveTimer_.isActive()) saveState();
    stateReady_=false;
}
void Shell::scheduleSave() {
    if (stateReady_ && !saveTimer_.isActive()) saveTimer_.start();
}
void Shell::saveState() {
    if (!stateReady_ || saving_) return;
    QScopedValueRollback guard(saving_,true);
    saveTimer_.stop();
    QJsonArray spaces,threads;
#ifndef Q_OS_WASM
    const auto verified=property(gitworkspace::verifiedRoots).toMap();
    QJsonArray pending;
#endif
    for (const auto& w : std::as_const(workspaces_)) {
        QJsonObject record{{"id",w.id},{"name",w.name},{"folder",w.folder}};
#ifndef Q_OS_WASM
        if (w.folder.isEmpty() || verified.value(w.id).toString()!=w.folder) {
            record["index"]=int(spaces.size()+pending.size());
            pending.append(record);
            continue;
        }
#endif
        spaces.append(record);
    }
    for (auto& t : threads_) {
        const auto pick=models.pick(t.id);
        // A temporarily unavailable provider must not erase the stored pick on migration.
        if (!pick.id.isEmpty()) { t.modelId=pick.id; t.effort=pick.effort; t.contextLimit=pick.contextLimit; }
        threads.append(toJson(t));
    }
    const auto next=uniqueId();
    QJsonObject obj{{"version",1},{"revision",next},{"workspaces",spaces},{"threads",threads},
        {"preferences",QJsonObject::fromVariantMap(preferences)},{"onboardingComplete",onboarded_},
        {"workspace",workspaceId_},{"thread",lastThread_}};
#ifdef Q_OS_WASM
    QJsonObject all;
    for (auto i=localDocuments_.cbegin();i!=localDocuments_.cend();++i) {
        QJsonObject files;
        for (auto f=i->cbegin();f!=i->cend();++f) files[f.key()]=f.value();
        all[i.key()]=files;
    }
    obj["documents"]=all;
    const auto json=QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString();
    const bool written=emscripten::val::module_property("saveWerkState")(json,revision_.toStdString()).as<bool>();
#else
    obj["pendingWorkspaces"]=pending;
    const bool written=writeState(QJsonDocument(obj).toJson(QJsonDocument::Compact),revision_);
#endif
    if (written) { revision_=next; stateError_.clear(); }
    else if (stateError_.isEmpty()) {
        stateError_="Check free space and whether another window changed the saved data. Your changes are in memory only.";
        notify("Could not save Werk",stateError_);
    }
}

QString Shell::home() const {
    if (!onboarded_) return "onboarding";
    const auto last=thread(lastThread_);
    if (!last.id.isEmpty() && !last.archived && last.workspace==workspaceId_) return last.id;
    if (workspaces_.isEmpty() && threads_.isEmpty()) return "welcome";
    return hasWorkspace() ? "overview" : "new-thread";
}
QString Shell::startupPage(const QString& initial) const {
    if (initial.isEmpty()) return home();
    if (initial=="chat") return thread(lastThread_).id.isEmpty() ? "new-thread" : lastThread_;
    return initial;
}
void Shell::finishOnboarding() {
    const bool firstRun=!onboarded_ && threads_.isEmpty();
    if (!hasWorkspace()) {
        ensureDefaultWorkspace();
        if (hasWorkspace()) { buildRail(); refreshFiles(); emit workspaceChanged(); }
    }
    onboarded_=true;
    bar_->history().clear();
    saveState();
    go(firstRun ? QString("welcome") : home());
}
QByteArray Shell::exportThread(const QString& id) const {
    const auto t=thread(id);
    if (t.id.isEmpty()) return {};
    auto data=toJson(t);
    data.remove("workspace");
    data.remove("id");
    data["format"]="werk-thread-1";
    return QJsonDocument(data).toJson();
}
QString Shell::importThread(const QString& text) {
    const auto content=text.trimmed();
    if (content.isEmpty() || content.size()>4'000'000) return "Select a non-empty transcript up to 4 million characters.";
    if (!workspaceReady()) return "Choose a verified Git workspace before importing a thread.";
    if (!content.startsWith('{')) { startThread(content); return {}; }
    const auto obj=QJsonDocument::fromJson(content.toUtf8()).object();
    if (obj["format"]!="werk-thread-1" || !obj["turns"].isArray()) return "Not a Werk transcript. Choose a thread exported from Werk or paste plain text.";
    auto t=fromJson(obj);
    if (t.title.trimmed().isEmpty() || (t.turns.isEmpty() && t.prompt.trimmed().isEmpty())) return "The transcript is empty.";
    // Never adopt another host's identity, filesystem location or agent choice.
    t.id="thread-"+uniqueId(); t.workspace=workspaceId_; t.branch=workspaceBranch();
    t.modelId.clear(); t.effort.clear(); t.contextLimit=0;
    t.archived=t.unread=false;
    t.updated=QDateTime::currentDateTimeUtc(); t.age=when(t.updated);
    for (auto& turn : t.turns) {
        if (turn.prompt.trimmed().isEmpty()) return "Missing prompt in transcript.";
        // Imported usage is not usage billed to the current workspace.
        turn.inputTokens=turn.outputTokens=0; turn.cost=0; turn.hasCost=false;
    }
    threads_.prepend(t);
    resetOverview();
    go(t.id);
    scheduleSave();
    return {};
}
void Shell::setDraft(const QString& id,const QString& draft) {
    for (auto& t : threads_) if (t.id==id) { t.prompt=draft; scheduleSave(); return; }
}
void Shell::setTurns(const QString& id,const QList<Turn>& turns) {
    for (auto& t : threads_) if (t.id==id) {
        const bool newTurn=turns.size()!=t.turns.size();
        t.turns=turns;
        t.updated=QDateTime::currentDateTimeUtc();
        t.age=when(t.updated);
        if (newTurn) { t.prompt.clear(); resetOverview(); }
        if (id!=threadId_) t.unread=true;
        scheduleSave();
        emit threadsChanged();
        return;
    }
}
void Shell::newThread(const QString& prompt,const Model& model,bool send) {
    if (!workspaceReady()) {
        if (!prompt.trimmed().isEmpty()) {
            const auto key="new-thread:"+workspaceId_;
            if (!preferences.contains(key)) preferences[key]=prompt;
            scheduleSave();
        }
        notify("Choose a Git workspace", "Select a checkout or initialize Git before starting a thread.");
        return go(hasWorkspace() ? "workspace" : "new-workspace");
    }
    const auto message=prompt.trimmed();
    if (message.isEmpty()) return go("new-thread");
    Thread t;
    t.id="thread-"+uniqueId();
    t.workspace=workspaceId_; t.branch=workspaceBranch(); t.title=message.simplified().left(64);
    t.updated=QDateTime::currentDateTimeUtc(); t.age=when(t.updated);
    t.prompt=send ? QString{} : prompt;
    if (!model.id.isEmpty()) {
        const auto error=models.selectModel(t.id,model.id,model.effort);
        if (!error.isEmpty()) { notify("Cannot start thread",error); return; }
    }
    threads_.prepend(t);
    const auto prefix="fileComments/"+workspaceId_+"/";
    if (send && preferences.contains(prefix+"new-thread"))
        preferences[prefix+t.id]=preferences.take(prefix+"new-thread");
    resetOverview();
    go(t.id);
    if (send && location_==t.id) submitFirst(conversations_->currentWidget(),message);
    scheduleSave();
}
void Shell::startThread(const QString& prompt, const QString& modelId) {
    auto model = modelId.isEmpty() ? Model{} : models.model(modelId);
    if (model.id.isEmpty() || !model.enabled) model = models.selected();
    newThread(prompt, model, false);
}
void Shell::sendNewThread(const QString& prompt,const Model& model) { newThread(prompt,model,!model.id.isEmpty()); }

bool Shell::saveWorkspace(const QString& name,const QString& folder,bool create,bool initialize) {
    if (name.trimmed().isEmpty()) { notify("Enter a workspace name"); return false; }
    if (!create && !hasWorkspace()) return false;
#ifdef Q_OS_WASM
    const auto path=agents.workspace();
    if (initialize || !agents.gitReady() || path.isEmpty() || folder!=path) {
        notify("Choose the host’s verified Git workspace");
        return false;
    }
#else
    const auto input=QDir::fromNativeSeparators(folder);
    if (input.contains(QChar::Null) || input.split('/').contains("..")) {
        notify("Select the actual workspace folder without parent path segments"); return false;
    }
    const auto path=gitworkspace::cleanFolder(input);
    const auto error=gitworkspace::check(path,initialize);
    if (!error.isEmpty()) { notify("Cannot save workspace",error); return false; }
#endif
    const auto id=create ? "space-"+uniqueId() : workspaceId_;
#ifndef Q_OS_WASM
    const bool adopt=!hasWorkspace() || path==gitworkspace::defaultFolder();
    const auto missing=adopt ? unassigned(workspaces_,threads_,preferences) : QSet<QString>{};
    attachToWorkspace(threads_,preferences,missing,id,path);
#endif
    if (create) {
        workspaces_.append({id,name.trimmed(),path});
        activateWorkspace(id);
    } else {
        for (auto& w : workspaces_) if (w.id==id) { w.name=name.trimmed(); w.folder=path; }
        resetWorkspaceViews();
        refreshFiles();
        emit workspaceChanged();
    }
    resetOverview();
    buildRail();
    saveState();
    go("overview");
    return true;
}
} // namespace werkapp
