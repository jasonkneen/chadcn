// SPDX-License-Identifier: MIT
#pragma once
#include "models.hpp"
#include <QPointer>
#include <QSet>
#include <functional>

namespace werkapp {
using ServiceReply = std::function<void(const QJsonObject&)>;
// Bridge requests are scoped to the owner. Destroying the owner releases the
// stream and closes its agent, including sessions that are still starting up.
void serviceRequest(QObject* owner, const QString& method, const QJsonObject& args,
                    ServiceReply reply, ServiceReply event = {});

class Agents final : public QObject {
    Q_OBJECT
public:
    explicit Agents(ModelStore& store, QObject* parent = nullptr);
    const QList<AgentProfile>& profiles() const { return profiles_; }
    QString workspace() const { return workspace_; }
    bool gitReady() const { return gitReady_; }
    QString problem() const { return problem_; }
    void refresh();
    // Only the native application can register executable paths or destinations.
    // The web host exposes the resulting providers by ID, never a launch API.
    void addProfile(QObject* owner, const QJsonObject& profile, ServiceReply reply);
    void removeProfile(QObject* owner, const QString& id, ServiceReply reply);
    // Probe uses session/new only, never a prompt. Scope it to the dialog.
    using Discovery = std::function<void(const QString& error, const QList<Model>& models, bool noPermissionMode)>;
    void discover(QObject* owner, const QString& profile, Discovery reply, const QString& mode = {},
                  const QString& thread = {}, const QString& workspace = {});
    bool changingPermissions(const QString& id) const { return changing_.contains(id); }
    AgentProfile profile(const QString& id) const;
signals:
    void profilesChanged();
    void permissionPendingChanged();
private:
    void acceptProfiles(const QJsonObject& result);
    ModelStore& store_;
    QList<AgentProfile> profiles_;
    QSet<QString> changing_;
    QString workspace_, problem_;
    bool loading_ = false, gitReady_ = false;
};

// One live ACP session per conversation. Switches config before prompting and
// never silently falls back to a different model on a rejected configuration.
class AgentSession final : public QObject {
    Q_OBJECT
public:
    explicit AgentSession(QObject* parent, bool useMcp = true);
    void setWorkspace(const QString& folder);
    void send(const Model& model, const QString& text, const QString& expectedMode = {}, const QString& thread = {});
    void answer(const QString& requestId, const QString& optionId);
    void cancel();
    void reset();
    bool running() const { return busy_; }
    QString profile() const { return profile_; }
    QString permissionMode() const { return mode_; }
signals:
    void update(const QJsonObject& data);
    void permission(const QJsonObject& data);
    void commandsChanged(const QJsonArray& commands);
    void usage(const QJsonObject& usage);
    void finished(const QString& error);
private:
    void configure();
    void eventReceived(const QJsonObject& event);
    void finish(const QString& error = {});
    void fail(const QString& error);
    void request(const QString& method, QJsonObject params, ServiceReply reply);
    Model target_;
    QPointer<QObject> stream_;
    QString profile_, mode_, thread_, id_, prompt_, folder_;
    QJsonArray options_;
    const bool useMcp_;
    bool busy_ = false, prompting_ = false, cancelled_ = false;
    int step_ = 0;
};
} // namespace werkapp
