// SPDX-License-Identifier: MIT
// The first port of Werk's settings-store and thread-model rules. This layer
// deals only in provider metadata; authentication stays with the ACP programs.
#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QMap>
#include <optional>

namespace werkapp {

struct Model {
    QString id;                  // Stable selection key, not the display name.
    QString connection;          // ACP profile id
    QString modelId;             // Opaque value advertised by this adapter
    QString name;
    int contextWindow = 200000;
    int contextLimit = 0;
    QStringList efforts;
    QString effort;
    bool tools = true, vision = false, structuredOutput = false, custom = false;
    bool enabled = true;
    std::optional<double> inputPrice, outputPrice;
    int limit() const { return contextLimit > 0 ? contextLimit : contextWindow; }
};
struct Connection {
    QString id, name;
    QList<Model> models;
    QJsonArray permissionModes; // Last advertised menu, never an authorization.
};
struct Favorite {
    QString id, effort;
    int contextLimit = 0;
};
struct AgentProfile {
    QString id, name, problem;
    QString mode;
    QString kind = "cli"; // cli, acp-ws, openai
    bool managed = false, preset = false;
    QJsonArray permissionModes;
    QJsonObject threadModes;
    QString modeFor(const QString& thread) const { return threadModes[thread].toString(mode); }
    bool textOnly() const { return kind == "openai"; }
    bool editableMode() const { return !textOnly() && (managed || preset); }
};

QString formatWindow(int tokens);
QList<int> contextOptions(int window, int current = 0);
bool modelMatches(const QString& query, const QString& fields);
QJsonObject configOption(const QJsonArray& options, const QString& category);
QList<QJsonObject> configChoices(const QJsonObject& option);
QList<Model> discoverModels(const QString& profile, const QJsonArray& options);

class ModelStore final : public QObject {
    Q_OBJECT
public:
    explicit ModelStore(QObject* parent = nullptr);
    const QList<Connection>& connections() const { return connections_; }
    Connection connection(const QString& id) const;
    QList<Model> enabledModels() const;
    Model model(const QString& id) const;
    Model selected(const QString& threadId = {}) const;
    Model taskModel(const QString& role, const QString& threadId = {}) const;
    QString defaultId(const QString& role = "defaultModelId") const;
    const QList<Favorite>& favorites() const { return favorites_; }
    bool isFavorite(const QString& id) const;
    // An empty error denotes success. Mutations are validated as a unit.
    QString connectAgent(const QString& profile, const QString& name, const QList<Model>& catalog,
                         const QJsonArray& permissionModes = {});
    void rememberPermissions(const QString& profile, const QJsonArray& choices);
    QString renameAgent(const QString& profile, const QString& name);
    QString disconnectAgent(const QString& profile);
    QString addModels(const QString& profile, const QList<Model>& additions);
    QString updateModel(const Model& value);
    QString removeModel(const QString& id);
    QString setFavorite(const Favorite& favorite, bool pinned);
    QString setDefault(const QString& role, const QString& id);
    QString selectModel(const QString& threadId, const QString& id, const QString& effort = {});
    void restorePick(const QString& threadId, Favorite pick);
    Favorite pick(const QString& threadId) const { return picks_.value(threadId); }
    QJsonObject snapshot() const;
    QString restore(const QJsonObject& snapshot);
    void load();
signals:
    void changed();
    void storageError(const QString& message);
private:
    QList<Connection> connections_;
    QList<Favorite> favorites_;
    QMap<QString,QString> defaults_;
    QMap<QString,Favorite> picks_;
    void publish();
    bool restoring_ = false;
    bool storageReady_ = false;
};
} // namespace werkapp
