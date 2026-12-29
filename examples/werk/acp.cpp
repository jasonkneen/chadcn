// SPDX-License-Identifier: MIT
#include "acp.hpp"
#include <QTimer>

namespace werkapp {
namespace {
bool modeMatches(const QJsonObject& result, const QString& expected) {
    if (result["mode"].toString()!=expected) return false;
    const auto mode=configOption(result["configOptions"].toArray(),"mode");
    // The host-only opt-in must not masquerade as an agent-confirmed setting.
    if (expected=="agent-managed") return mode.isEmpty();
    // Verify the native ACP response, including separate plan and approval switches.
    for (const QJsonValue choice : result["permissionModes"].toArray()) {
        if (choice["value"].toString()!=expected) continue;
        const auto native=choice["native"].toString();
        const auto collaboration=choice["collaboration"].toString();
        const auto allowAll=choice["allowAll"].toString();
        const auto options=result["configOptions"].toArray();
        const auto approvals=configOption(options,"permissions");
        return !native.isEmpty() && mode["currentValue"]==native &&
            (collaboration.isEmpty() || configOption(options,"collaboration_mode")["currentValue"]==collaboration) &&
            (allowAll.isEmpty() || (approvals["id"]=="allow_all" && approvals["currentValue"]==allowAll));
    }
    return !result.contains("permissionModes") && mode["currentValue"].toString()==expected;
}
QString failure(const QJsonObject& result) {
    if (result.contains("error")) return result["error"].toString("The ACP request failed.");
    if (result["id"].toString().isEmpty()) return "The ACP adapter returned no session.";
    if (result["kind"] != "openai") {
        const auto mode = result["mode"].toString();
        if (mode.isEmpty() || !modeMatches(result,mode))
            return "The ACP adapter did not confirm its permission mode.";
    }
    return {};
}
QString optionValue(const QJsonObject& option) { return option["currentValue"].toString(); }
}

Agents::Agents(ModelStore& store, QObject* parent) : QObject(parent), store_(store) {
    // Starting the bridge only lists installed profiles. No agent process or
    // prompt until an explicit Connect, Test or Send action.
    connect(&store_,&ModelStore::changed,this,[this] {
        if (!store_.connections().isEmpty() && profiles_.isEmpty()) refresh();
    });
}
void Agents::refresh() {
    if (loading_) return;
    loading_=true;
    serviceRequest(this,"agents",{},[this](const QJsonObject& result) {
        loading_=false;
        acceptProfiles(result);
    });
}
void Agents::acceptProfiles(const QJsonObject& result) {
    profiles_.clear();
    workspace_=result["workspace"].toString();
    gitReady_=result["gitReady"].toBool();
    problem_=result["error"].toString();
    for (const QJsonValue entry : result["agents"].toArray()) {
        AgentProfile p{entry["id"].toString(),entry["name"].toString(),entry["problem"].toString(),
            entry["mode"].toString(),entry["kind"].toString("cli"),entry["managed"].toBool(),entry["preset"].toBool(),
            entry["permissionModes"].toArray(),entry["threadModes"].toObject()};
        // Reuse the last catalog until the first live discovery. Stored
        // labels never supply a mode or override the host's confirmation.
        if (entry["permissionHints"].toBool() && !p.textOnly()) {
            const auto saved=store_.connection(p.id).permissionModes;
            if (!saved.isEmpty()) p.permissionModes=saved;
        }
        if (!p.textOnly() && p.mode.isEmpty() && p.problem.isEmpty()) p.problem="Permission mode unavailable. Restart the Werk host.";
        profiles_.append(p);
    }
    if (profiles_.isEmpty() && problem_.isEmpty()) problem_="The host has no providers.";
    emit profilesChanged();
}
void Agents::addProfile(QObject* owner, const QJsonObject& profile, ServiceReply reply) {
    serviceRequest(owner,"werk.addProfile",profile,[this,reply=std::move(reply)](const QJsonObject& result) {
        if (!result.contains("error")) acceptProfiles(result);
        reply(result);
    });
}
void Agents::removeProfile(QObject* owner, const QString& id, ServiceReply reply) {
    serviceRequest(owner,"werk.removeProfile",{{"id",id}},[this,reply=std::move(reply)](const QJsonObject& result) {
        if (!result.contains("error")) acceptProfiles(result);
        reply(result);
    });
}
AgentProfile Agents::profile(const QString& id) const {
    for (const auto& p : profiles_) if (p.id == id) return p;
    return {id,id,problem_.isEmpty() ? QString("Provider unavailable on this host.") : problem_};
}
void Agents::discover(QObject* owner, const QString& id, Discovery callback, const QString& requested,
                      const QString& thread, const QString& workspace) {
    const auto p = profile(id);
    const auto mode = requested.isEmpty() ? p.mode : requested;
    const bool change = !thread.isEmpty() || mode != p.mode;
    if (changingPermissions(id)) return callback("A permission change is already in progress.",{},false);
    if (change) {
        changing_.insert(id);
        emit permissionPendingChanged();
    }
    // A committed profile change outlives a dismissed picker. Even if the
    // caller goes away, update other threads from the host's acknowledgement.
    auto* probe = new QObject(change ? this : owner);
    auto receive = [this,probe,id,mode,change,guard=QPointer(owner),callback=std::move(callback)](const QJsonObject& result) {
        const auto options=result["configOptions"].toArray();
        auto error = change ? result["error"].toString() : failure(result);
        if (error.isEmpty() && !modeMatches(result,mode))
            error="The provider did not confirm the requested permission mode. Refresh providers and retry.";
        if (error.isEmpty() && configOption(options,"model").isEmpty())
            error="This agent does not offer model configuration over ACP.";
        if (change) changing_.remove(id);
        if (change && error.isEmpty()) acceptProfiles(result);
        else if (result["permissionModes"].isArray()) {
            const auto choices=result["permissionModes"].toArray();
            for (auto& profile : profiles_) if (profile.id==id && profile.permissionModes!=choices) {
                profile.permissionModes=choices;
                emit profilesChanged();
                break;
            }
        }
        if (error.isEmpty() && result["permissionModes"].isArray())
            store_.rememberPermissions(id,result["permissionModes"].toArray());
        if (change) emit permissionPendingChanged();
        probe->deleteLater();
        if (guard) callback(error,discoverModels(id,options),result["noPermissionMode"].toBool());
    };
    QJsonObject params;
#ifndef Q_OS_WASM
    if (!workspace.isEmpty() && p.kind=="cli") params["workspace"]=workspace;
#else
    Q_UNUSED(workspace);
#endif
    if (change) {
        params["id"]=id;
        params["mode"]=requested;
        if (!thread.isEmpty()) params["thread"]=thread;
        serviceRequest(probe,"werk.setProfileMode",params,std::move(receive));
    } else {
        params["agent"]=id;
        serviceRequest(probe,"open",params,std::move(receive),[](const QJsonObject&) {});
    }
}

AgentSession::AgentSession(QObject* parent, bool useMcp) : QObject(parent), useMcp_(useMcp) {}
void AgentSession::setWorkspace(const QString& folder) {
#ifndef Q_OS_WASM
    if (folder_ != folder) { reset(); folder_ = folder; }
#else
    Q_UNUSED(folder); // The web host alone chooses its working directory.
#endif
}
void AgentSession::request(const QString& method, QJsonObject params, ServiceReply reply) {
    if (!stream_) return;
    if (!id_.isEmpty()) params.insert("id",id_);
    serviceRequest(stream_,method,params,std::move(reply));
}
void AgentSession::reset() {
    const bool notify=busy_;
    busy_=false; prompting_=false; cancelled_=false;
    id_.clear(); profile_.clear(); mode_.clear(); thread_.clear(); options_={}; prompt_.clear();
    emit commandsChanged({});
    delete stream_.data();
    if (notify) emit finished("Session closed.");
}
void AgentSession::fail(const QString& error) {
    const bool active=busy_;
    busy_=false;
    reset();
    if (active) emit finished(error);
}
void AgentSession::finish(const QString& error) {
    if (!busy_) return;
    busy_=false; prompting_=false; prompt_.clear();
    emit finished(error);
}
void AgentSession::send(const Model& model, const QString& text, const QString& expectedMode, const QString& thread) {
    if (busy_) return;
    if (profile_!=model.connection || thread_!=thread) reset();
#ifdef Q_OS_WASM
    if (!expectedMode.isEmpty() && mode_!=expectedMode) reset();
#endif
    busy_=true; cancelled_=false; step_=0;
    if (model.id.isEmpty() || model.connection.isEmpty() || model.modelId.isEmpty() || !model.enabled)
        return fail("Choose a connected model before sending.");
    target_=model; prompt_=text;
    if (stream_) {
        if (expectedMode.isEmpty() || mode_==expectedMode) return configure();
        // The desktop host re-reads the saved provider/thread policy before
        // applying it. Nothing is sent until the live session confirms it.
        return request("syncPermissions",{{"mode",expectedMode}},[this,expectedMode](const QJsonObject& result) {
            if (result.contains("error")) return fail(result["error"].toString());
            if (!modeMatches(result,expectedMode)) return fail("The agent did not confirm its new permissions.");
            mode_=expectedMode;
            options_=result["configOptions"].toArray();
            configure();
        });
    }
    profile_=model.connection;
    thread_=thread;
    stream_=new QObject(this);
    QJsonObject args{{"agent",profile_},{"useMcp",useMcp_}};
    if (!folder_.isEmpty()) args["workspace"]=folder_;
    if (!thread.isEmpty()) args["thread"]=thread;
    serviceRequest(stream_,"open",args,[this,expectedMode](const QJsonObject& session) {
        if (auto error=failure(session); !error.isEmpty()) return fail(error);
        mode_=session["mode"].toString();
        if (!expectedMode.isEmpty() && mode_!=expectedMode)
            return fail("The host permission mode changed. Refresh providers before sending.");
        id_=session["id"].toString(); options_=session["configOptions"].toArray();
        configure();
    },[this](const QJsonObject& event) { eventReceived(event); });
}
void AgentSession::configure() {
    if (!busy_ || cancelled_) return;
    // A model change can replace the agent's set of effort choices. Wait for
    // the fresh options and check acknowledgements before issuing a prompt.
    const auto model=configOption(options_,"model");
    const auto effort=configOption(options_,"thought_level");
    const bool switchModel=optionValue(model)!=target_.modelId;
    const bool switchEffort=!target_.effort.isEmpty() && optionValue(effort)!=target_.effort;
    if (switchModel || switchEffort) {
        const auto opt=switchModel ? model : effort;
        const QString desired=switchModel ? target_.modelId : target_.effort;
        if (opt["id"].toString().isEmpty() || step_>=2 || (switchModel && step_>0))
            return fail("The agent did not accept this model or effort. Refresh the connection in Models.");
        ++step_;
        request("option",{{"optionId",opt["id"]},{"value",desired}},[this,category=opt["category"].toString(),desired](const QJsonObject& result) {
            if (result.contains("error")) return fail(result["error"].toString());
            options_=result["configOptions"].toArray();
            if (optionValue(configOption(options_,category))!=desired)
                return fail("The ACP adapter did not confirm the requested " + category + ".");
            configure();
        });
        return;
    }
    prompting_=true;
    request("prompt",{{"text",prompt_}},[this](const QJsonObject& result) {
        if (result.contains("error")) fail(result["error"].toString());
    });
}
void AgentSession::eventReceived(const QJsonObject& event) {
    const auto type=event["type"].toString();
    const auto data=event["data"].toObject();
    if (type=="closed") return fail(data["reason"].toString("The ACP session closed."));
    // Agents can announce slash commands at session start or between turns.
    if (type=="update" && data["sessionUpdate"]=="available_commands_update") {
        emit commandsChanged(data["availableCommands"].toArray());
        return;
    }
    if (type=="update" && data["sessionUpdate"]=="config_option_update") options_=data["configOptions"].toArray();
    if (!busy_) return;
    if (type=="turn") {
        if (data["state"]=="failed") return fail(data["message"].toString("Agent request failed."));
        if (data["state"]=="ended") {
            if (data["usage"].isObject()) emit usage(data["usage"].toObject());
            return finish(cancelled_ || data["stopReason"]=="cancelled" ? "Cancelled." : QString{});
        }
    } else if (type=="permission" && !cancelled_) emit permission(data);
    else if (type=="update" && !cancelled_) emit update(data);
}
void AgentSession::answer(const QString& requestId,const QString& optionId) {
    if (!prompting_ || cancelled_) return;
    request("permission",{{"requestId",requestId},{"optionId",optionId}},[this](const QJsonObject& result) {
        if (result.contains("error")) fail(result["error"].toString());
    });
}
void AgentSession::cancel() {
    if (!busy_ || cancelled_) return;
    cancelled_=true;
    if (!prompting_) return fail("Cancelled.");
    request("cancel",{},[this](const QJsonObject& result) {
        if (result.contains("error")) fail(result["error"].toString());
    });
    QTimer::singleShot(3000,stream_,[this] { if (busy_ && cancelled_) fail("Cancelled."); });
}
} // namespace werkapp
