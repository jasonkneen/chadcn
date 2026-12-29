// SPDX-License-Identifier: MIT
// Adapted from Werk's settings-store.ts, thread-model.ts and model-format.ts.
#include "models.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
#endif

namespace werkapp {
namespace {
const QStringList roles{"defaultModelId", "smallModelId", "subagentModelId", "observerModelId", "decisionModelId", "themeModelId"};
constexpr int maxTokens = 100'000'000;
bool validContext(int n) { return n >= 1000 && n <= maxTokens; }
bool validText(const QString& s, int max = 200) {
    return !s.trimmed().isEmpty() && s.size() <= max && !s.contains(QChar::Null);
}
bool validProfile(const QString& s) {
    static const QRegularExpression shape("^[a-z][a-z0-9_-]{0,62}$");
    return shape.match(s).hasMatch();
}
QString check(const Model& m) {
    if (!validText(m.id, 320) || !validProfile(m.connection) || !validText(m.name) || !validText(m.modelId))
        return "A connection, name and model ID are required.";
    if (!validContext(m.contextWindow) || (m.contextLimit && (!validContext(m.contextLimit) || m.contextLimit > m.contextWindow)))
        return "Choose a context limit within the model’s context window.";
    if (m.efforts.size() > 20 || (!m.effort.isEmpty() && !m.efforts.contains(m.effort))) return "Unsupported reasoning effort.";
    for (const auto& effort : m.efforts) if (!validText(effort,40)) return "Invalid reasoning level.";
    if (m.inputPrice.has_value() != m.outputPrice.has_value()) return "Enter both prices or neither.";
    for (auto price : {m.inputPrice,m.outputPrice}) if (price && (!std::isfinite(*price) || *price < 0))
        return "Model prices must be non-negative.";
    return {};
}
void normalize(Favorite& fav, const Model& m) {
    if (!m.efforts.contains(fav.effort)) fav.effort.clear();
    // A favorite may explicitly lift a lower default cap to the full window.
    if (fav.contextLimit) fav.contextLimit = std::clamp(fav.contextLimit,1000,m.contextWindow);
}
QJsonObject json(const Favorite& f) {
    return {{"modelId",f.id},{"effort",f.effort},{"contextLimit",f.contextLimit}};
}
Favorite selection(const QJsonValue& f) {
    return {f["modelId"].toString(),f["effort"].toString(),f["contextLimit"].toInt()};
}
QJsonObject json(const Model& m) {
    QJsonObject result{{"id",m.id},{"modelId",m.modelId},{"name",m.name},{"credentialId",m.connection},
        {"contextWindow",m.contextWindow},{"contextLimit",m.contextLimit},{"effort",m.effort},
        {"levels",QJsonArray::fromStringList(m.efforts)},{"enabled",m.enabled},{"custom",m.custom},
        {"capabilities",QJsonObject{{"tools",m.tools},{"vision",m.vision},{"structuredOutput",m.structuredOutput}}}};
    if (m.inputPrice && m.outputPrice)
        result["price"] = QJsonObject{{"input",*m.inputPrice},{"output",*m.outputPrice}};
    return result;
}
Model readModel(const QJsonObject& data) {
    Model m;
    m.id=data["id"].toString(); m.modelId=data["modelId"].toString(); m.name=data["name"].toString();
    m.connection=data["credentialId"].toString(); m.contextWindow=data["contextWindow"].toInt();
    m.contextLimit=data["contextLimit"].toInt(); m.effort=data["effort"].toString();
    for (const auto& v : data["levels"].toArray()) m.efforts.append(v.toString());
    m.enabled=data["enabled"].toBool(true); m.custom=data["custom"].toBool();
    const auto caps=data["capabilities"].toObject();
    m.tools=caps["tools"].toBool(true); m.vision=caps["vision"].toBool(); m.structuredOutput=caps["structuredOutput"].toBool();
    if (data["price"].isObject()) {
        m.inputPrice=data["price"]["input"].toDouble(-1); m.outputPrice=data["price"]["output"].toDouble(-1);
    }
    return m;
}
#ifndef Q_OS_WASM
QString settingsPath() {
    const auto override = qEnvironmentVariable("WERK_MODEL_SETTINGS");
    if (!override.isEmpty()) return override;
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/shadcn-acp-models.json";
}
#endif
} // namespace

QString formatWindow(int n) {
    if (n >= 1'000'000) return QString::number(qRound(n / 10000.) / 100.) + "M";
    return QString::number(qRound(n / 1000.)) + "K";
}
QList<int> contextOptions(int window, int current) {
    QList<int> result;
    if (!validContext(window)) return result;
    for (int n=200000; n<window; n+=200000) {
        if (n>200000 && window-n<100000) break;
        result.append(n);
    }
    result.append(window);
    if (validContext(current) && current<window && !result.contains(current)) {
        result.append(current); std::sort(result.begin(),result.end());
    }
    return result;
}
bool modelMatches(const QString& query, const QString& fields) {
    static const QRegularExpression separators("[\\s_:/-]+");
    const auto tokens=query.toLower().split(separators,Qt::SkipEmptyParts);
    const auto words=fields.toLower().replace(separators," ");
    const auto dotted=QString(words).replace('.', ' ');
    const auto compact=QString(words).remove(' ');
    for (const auto& token : tokens) if (!words.contains(token) && !compact.contains(token) &&
        !dotted.contains(QString(token).replace('.',' '))) return false;
    return true;
}
QJsonObject configOption(const QJsonArray& options, const QString& category) {
    for (const QJsonValue opt : options) if (opt["category"].toString()==category) return opt.toObject();
    return {};
}
QList<QJsonObject> configChoices(const QJsonObject& option) {
    QList<QJsonObject> choices;
    for (const QJsonValue choice : option["options"].toArray()) {
        if (choice["options"].isArray()) {
            for (const auto& nested : choice["options"].toArray()) if (nested.isObject()) choices << nested.toObject();
        } else if (choice.isObject()) choices << choice.toObject();
    }
    return choices;
}
QList<Model> discoverModels(const QString& profile, const QJsonArray& options) {
    const auto models=configOption(options,"model");
    const auto reasoning=configOption(options,"thought_level");
    QStringList efforts;
    for (const auto& e : configChoices(reasoning)) {
        const auto id=e["value"].toString();
        if (validText(id,40) && !efforts.contains(id)) efforts << id;
    }
    QList<Model> result;
    QSet<QString> ids;
    for (const auto& entry : configChoices(models)) {
        Model m;
        m.connection=profile;
        m.modelId=entry["value"].toString();
        m.id=profile + "/" + m.modelId;
        if (ids.contains(m.id) || !validText(m.modelId)) continue;
        m.name=entry["name"].toString().trimmed();
        if (m.name.isEmpty()) m.name=m.modelId;
        const auto meta=entry["_meta"].toObject();
        const int size=entry["contextWindow"].toInt(meta["contextWindow"].toInt(meta["contextWindowSize"].toInt()));
        if (validContext(size)) m.contextWindow=size;
        else if (profile=="codex") m.contextWindow=400000;
        else if (profile!="claude") m.contextWindow=128000;
        const auto caps=entry["capabilities"].toObject();
        m.tools=caps["tools"].toBool(true); m.vision=caps["vision"].toBool();
        m.structuredOutput=caps["structuredOutput"].toBool();
        m.efforts=efforts;
        const auto current=reasoning["currentValue"].toString();
        m.effort=efforts.contains(current) ? current : efforts.value(0);
        if (!check(m).isEmpty()) continue;
        ids.insert(m.id);
        if (models["currentValue"]==m.modelId) result.prepend(m); else result.append(m);
    }
    return result;
}

ModelStore::ModelStore(QObject* parent) : QObject(parent) {}
Connection ModelStore::connection(const QString& id) const {
    for (const auto& c : connections_) if (c.id == id) return c;
    return {};
}
QList<Model> ModelStore::enabledModels() const {
    QList<Model> result;
    for (const auto& c : connections_) for (const auto& m : c.models) if (m.enabled) result << m;
    return result;
}
Model ModelStore::model(const QString& id) const {
    for (const auto& c : connections_) for (const auto& m : c.models) if (m.id==id) return m;
    return {};
}
bool ModelStore::isFavorite(const QString& id) const {
    return std::any_of(favorites_.cbegin(),favorites_.cend(),[&](const Favorite& f){return f.id==id;});
}
QString ModelStore::defaultId(const QString& role) const { return defaults_.value(role); }
Model ModelStore::selected(const QString& thread) const {
    const auto pick=picks_.value(thread);
    auto m=model(pick.id);
    if (m.id.isEmpty() || !m.enabled) m=model(defaultId());
    if (m.id.isEmpty() || !m.enabled) m=enabledModels().value(0);
    for (const auto& f : favorites_) if (f.id == m.id) {
        if (m.efforts.contains(f.effort)) m.effort=f.effort;
        if (f.contextLimit) m.contextLimit=f.contextLimit;
    }
    if (m.id==pick.id) {
        if (m.efforts.contains(pick.effort)) m.effort=pick.effort;
        if (pick.contextLimit) m.contextLimit=pick.contextLimit;
    }
    return m;
}
Model ModelStore::taskModel(const QString& role, const QString& thread) const {
    if (role=="defaultModelId" || !roles.contains(role)) return selected(thread);
    auto m=model(defaultId(role));
    if (m.id.isEmpty() || !m.enabled) {
        if (role=="observerModelId" || role=="decisionModelId") return taskModel("smallModelId",thread);
        m=selected(thread);
        if (role=="smallModelId") {
            // Never route a side task to another provider’s connection.
            const auto family=m.connection=="claude" ? "haiku" : m.connection=="codex" ? "nano" : "";
            for (const auto& candidate : connection(m.connection).models) {
                if (*family && candidate.enabled && candidate.modelId.contains(family,Qt::CaseInsensitive)) { m=candidate; break; }
            }
        }
    }
    if (role=="smallModelId" || role=="decisionModelId") m.effort=m.efforts.value(0);
    return m;
}
QString ModelStore::connectAgent(const QString& profile,const QString& name,const QList<Model>& catalog,
                                 const QJsonArray& permissionModes) {
    if (!validProfile(profile) || !validText(name)) return "Choose a valid ACP connection.";
    Connection next{profile,name.trimmed(),{},permissionModes};
    const auto previous=connection(profile);
    QSet<QString> ids;
    for (auto model : catalog) {
        model.connection=profile;
        model.id=profile+"/"+model.modelId;
        model.custom=false;
        if (ids.contains(model.id)) return "The adapter returned a duplicate model ID.";
        ids.insert(model.id);
        for (const auto& old : previous.models) if (old.modelId==model.modelId) {
            model.id=old.id;
            model.enabled=old.enabled;
            if (model.efforts.contains(old.effort)) model.effort=old.effort;
            model.contextLimit=std::min(old.contextLimit,model.contextWindow);
        }
        if (auto error=check(model); !error.isEmpty()) return error;
        next.models << model;
    }
    for (const auto& old : previous.models) if (old.custom && !ids.contains(profile+"/"+old.modelId)) next.models << old;
    for (auto& c : connections_) if (c.id==profile) { c=next; publish(); return {}; }
    connections_ << next;
    publish(); return {};
}
void ModelStore::rememberPermissions(const QString& profile, const QJsonArray& choices) {
    for (auto& c : connections_) if (c.id == profile && c.permissionModes != choices) {
        c.permissionModes = choices;
        publish();
        return;
    }
}
QString ModelStore::renameAgent(const QString& profile,const QString& name) {
    if (!validText(name)) return "Enter a connection name.";
    for (auto& c : connections_) if (c.id==profile) { c.name=name.trimmed(); publish(); return {}; }
    return "Connection not found.";
}
QString ModelStore::disconnectAgent(const QString& profile) {
    if (!connections_.removeIf([&](const Connection& c){return c.id==profile;})) return "Connection not found.";
    publish(); return {};
}
QString ModelStore::addModels(const QString& profile,const QList<Model>& additions) {
    if (additions.isEmpty() || additions.size()>200) return "Choose between 1 and 200 models.";
    for (auto& c : connections_) if (c.id==profile) {
        auto next=c.models;
        for (auto m : additions) {
            m.connection=profile; m.custom=true; m.enabled=true;
            m.modelId=m.modelId.trimmed(); m.name=m.name.trimmed();
            m.id="custom/"+QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (m.effort.isEmpty()) m.effort=m.efforts.value(0);
            if (auto error=check(m); !error.isEmpty()) return error;
            for (const auto& n : next) if (n.modelId==m.modelId) return "This connection already has that model ID.";
            next << m;
        }
        c.models=next; publish(); return {};
    }
    return "Connect a provider first.";
}
QString ModelStore::updateModel(const Model& value) {
    auto m=value;
    m.modelId=m.modelId.trimmed(); m.name=m.name.trimmed();
    if (auto error=check(m); !error.isEmpty()) return error;
    for (auto& c : connections_) if (c.id==m.connection) {
        for (const auto& n : std::as_const(c.models)) if (n.id!=m.id && n.modelId==m.modelId)
            return "This connection already has that model ID.";
        for (auto& n : c.models) if (n.id==m.id) {
            if (n.custom!=m.custom || (!n.custom && n.modelId!=m.modelId)) return "Catalog model IDs are read-only.";
            n=m; publish(); return {};
        }
    }
    return "Model not found.";
}
QString ModelStore::removeModel(const QString& id) {
    for (auto& c : connections_) if (c.models.removeIf([&](const Model& m){return m.id==id && m.custom;})) {
        publish(); return {};
    }
    return "Only custom models can be removed. Disable catalog models instead.";
}
QString ModelStore::setFavorite(const Favorite& f,bool pinned) {
    const auto m=model(f.id);
    if (m.id.isEmpty() || !m.enabled) return "Choose an enabled model.";
    if (pinned) {
        if (!isFavorite(f.id) && favorites_.size()>=50) return "Up to 50 favorites are allowed.";
        if (!isFavorite(f.id)) favorites_ << f;
        else for (auto& old : favorites_) if (old.id==f.id) old=f;
    } else favorites_.removeIf([&](const Favorite& old){return old.id==f.id;});
    publish(); return {};
}
QString ModelStore::setDefault(const QString& role,const QString& id) {
    if (!roles.contains(role)) return "Unknown model role.";
    const auto m=model(id);
    if (!id.isEmpty() && (m.id.isEmpty() || !m.enabled)) return "Choose an enabled model.";
    defaults_.insert(role,id);
    if (role=="defaultModelId") picks_.remove({});
    publish(); return {};
}
QString ModelStore::selectModel(const QString& thread,const QString& id,const QString& effort) {
    const auto m=model(id);
    if (!m.enabled || m.id.isEmpty()) return "Choose an enabled model.";
    if (!effort.isEmpty() && !m.efforts.contains(effort)) return "Unsupported reasoning effort.";
    if (thread.isEmpty()) defaults_["defaultModelId"]=id;
    // Match thread-defaults.ts: freeze the window (even at full size) and
    // effort at the time a thread starts or explicitly switches models.
    auto choice=Favorite{id,effort,thread.isEmpty() ? 0 : m.limit()};
    if (!thread.isEmpty()) {
        if (picks_.value(thread).id==id) choice.contextLimit=selected(thread).limit();
        else for (const auto& fav : favorites_) if (fav.id==id) {
            if (fav.contextLimit) choice.contextLimit=fav.contextLimit;
            if (choice.effort.isEmpty()) choice.effort=fav.effort;
        }
        if (choice.effort.isEmpty()) choice.effort=m.effort;
    }
    picks_[thread]=choice;
    publish(); return {};
}
void ModelStore::restorePick(const QString& threadId, Favorite pick) {
    if (threadId.isEmpty()) return;
    const auto m = model(pick.id);
    if (!m.enabled || m.id.isEmpty()) { picks_.remove(threadId); return; }
    normalize(pick,m);
    picks_[threadId] = pick;
}
QJsonObject ModelStore::snapshot() const {
    QJsonArray credentials, models, favorites;
    for (const auto& c : connections_) {
        QJsonObject entry{{"id",c.id},{"name",c.name},{"adapter","acp"}};
        if (!c.permissionModes.isEmpty()) entry["permissionModes"]=c.permissionModes;
        credentials << entry;
        for (const auto& m : c.models) models << json(m);
    }
    for (const auto& f : favorites_) favorites << json(f);
    QJsonObject result{{"version",1},{"credentials",credentials},{"models",models},{"favoriteModels",favorites}};
    for (const auto& role : roles) result.insert(role,defaults_.value(role));
    // Per-thread choices are stored atomically with the thread, not the catalog.
    if (picks_.contains({})) result["defaultSelection"]=json(picks_.value({}));
    return result;
}
QString ModelStore::restore(const QJsonObject& root) {
    if (root["version"].toInt()!=1 || !root["credentials"].isArray() || !root["models"].isArray())
        return "Unrecognized model settings format.";
    QList<Connection> next;
    QSet<QString> profiles, ids;
    for (const QJsonValue v : root["credentials"].toArray()) {
        const auto id=v["id"].toString(), name=v["name"].toString();
        if (!validProfile(id) || !validText(name) || profiles.contains(id)) return "Invalid connection in model settings.";
        profiles << id; next << Connection{id,name,{},v["permissionModes"].toArray()};
    }
    for (const auto& v : root["models"].toArray()) {
        const auto m=readModel(v.toObject());
        if (auto err=check(m); !err.isEmpty()) return err;
        if (ids.contains(m.id) || !profiles.contains(m.connection)) return "Invalid model reference.";
        ids << m.id;
        for (auto& c : next) if (c.id==m.connection) {
            for (const auto& prev : std::as_const(c.models)) if (prev.modelId==m.modelId) return "Duplicate model ID.";
            c.models << m;
        }
    }
    connections_=next; favorites_.clear(); picks_.clear();
    for (const auto& v : root["favoriteModels"].toArray()) {
        const auto f=selection(v);
        if (!isFavorite(f.id) && favorites_.size()<50) favorites_ << f;
    }
    for (const auto& role : roles) defaults_[role]=root[role].toString();
    if (root["defaultSelection"].isObject()) picks_[{}]=selection(root["defaultSelection"]);
    restoring_=true; publish(); restoring_=false;
    return {};
}
void ModelStore::publish() {
    const auto enabled=enabledModels();
    QMap<QString,Model> index;
    for (const auto& m : enabled) index[m.id]=m;
    for (auto& id : defaults_) if (!index.contains(id)) id.clear();
    if (defaults_.value("defaultModelId").isEmpty()) defaults_["defaultModelId"]=enabled.value(0).id;
    favorites_.removeIf([&](const Favorite& f){return !index.contains(f.id);});
    for (auto& f : favorites_) normalize(f,index.value(f.id));
    for (auto it=picks_.begin(); it!=picks_.end();) {
        if (!index.contains(it->id)) it=picks_.erase(it);
        else { normalize(it.value(),index.value(it->id)); ++it; }
    }
    if (!restoring_ && storageReady_) {
        const auto data=QJsonDocument(snapshot()).toJson(QJsonDocument::Compact);
#ifdef Q_OS_WASM
        const bool saved=emscripten::val::module_property("saveWerkModels")(data.toStdString()).as<bool>();
#else
        QSaveFile file(settingsPath());
        const bool saved=QDir().mkpath(QFileInfo(settingsPath()).absolutePath()) && file.open(QIODevice::WriteOnly)
            && file.write(data)==data.size() && file.commit();
#endif
        if (!saved) emit storageError("Model preferences could not be saved. Changes are in memory only.");
    }
    emit changed();
}
void ModelStore::load() {
    QByteArray data;
#ifdef Q_OS_WASM
    data=QByteArray::fromStdString(emscripten::val::module_property("loadWerkModels")().as<std::string>());
#else
    QFile file(settingsPath());
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly) || file.size()>8000000) {
            emit storageError("Model preferences are unreadable or too large. Saving disabled."); return;
        }
        data=file.readAll();
    }
#endif
    if (!data.isEmpty()) {
        const auto error=restore(QJsonDocument::fromJson(data).object());
        if (!error.isEmpty()) { emit storageError(error+" Saving disabled."); return; }
    }
    storageReady_=true;
}
} // namespace werkapp
