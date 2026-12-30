// SPDX-License-Identifier: MIT
#include "host.hpp"
#include "composer_settings.hpp"
#include <shadcn/agent_composer.hpp>

#include <QBuffer>
#include <QMap>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <utility>
#ifdef Q_OS_WASM
#include <emscripten/val.h>
#include <string>
#else
#include <QNetworkProxy>
#endif

namespace gallery {
namespace {
using shadcn::AgentComposer;
const QString unavailable = QStringLiteral("API unavailable. Start node tools/serve-composer.mjs <project>");

bool loopback(const QUrl& url) {
    const auto host = url.host();
    return url.isValid() && (url.scheme() == "http" || url.scheme() == "https") && url.userInfo().isEmpty()
        && (host == "127.0.0.1" || host == "localhost" || host == "::1");
}

QUrl apiOrigin() {
#ifdef Q_OS_WASM
    const auto origin = emscripten::val::global("location")["origin"].as<std::string>();
    return QUrl(QString::fromStdString(origin), QUrl::StrictMode);
#else
    return QUrl(QStringLiteral("http://127.0.0.1:3333"));
#endif
}

bool validId(const QString& id) {
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]+\\z"));
    return pattern.match(id).hasMatch();
}

class ComposerHost final : public QObject {
public:
    explicit ComposerHost(AgentComposer* view) : QObject(view), page(view), settings(new ComposerSettings(view)) {
#ifndef Q_OS_WASM
        network.setProxy(QNetworkProxy::NoProxy);
#endif
        page->setModels({"Configure model"});
        page->setWorkspace("workspace");
        page->setRoles({"Explorer", "Builder", "Reviewer"});
        connect(page, &AgentComposer::settingsRequested, this, &ComposerHost::openSettings);
        connect(page, &AgentComposer::pickerRequested, this, &ComposerHost::loadChoices);
        connect(page, &AgentComposer::choiceRequested, this, &ComposerHost::choose);
        connect(page, &AgentComposer::submitted, this, &ComposerHost::submit);
        connect(page, &AgentComposer::stopRequested, this, &ComposerHost::cancel);
        connect(page, &AgentComposer::approvalRequested, this, &ComposerHost::decideCommand);
        connect(page, &AgentComposer::fileRequested, this, [this](const QString& path) { preview(path, false); });
        connect(page, &AgentComposer::changePreviewRequested, this, [this](const QString& path) { preview(path, true); });
        connect(page, &AgentComposer::changeDecisionRequested, this, [this](const QString& path, bool apply) {
            decideChanges(apply, {{"paths", QJsonArray{path}}});
        });
        connect(page, &AgentComposer::changesRequested, this, [this](bool apply) { decideChanges(apply, {}); });
        connect(page, &AgentComposer::imageRequested, this, [view] {
            QFileDialog::getOpenFileContent("Images (*.png *.jpg *.jpeg *.webp)",
                [guard = QPointer<AgentComposer>(view)](const QString& name, const QByteArray& bytes) {
                    if (!guard || name.isEmpty()) return;
                    const auto image = QImage::fromData(bytes);
                    if (image.isNull()) return guard->notify("Cannot read this image.");
                    guard->addReference(image.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                });
        });
        settings->save = [this](const QJsonObject& data) { saveConfig(data, false); };
        settings->clearKey = [this] { saveConfig({{"clearKey", true}}, true); };
        settings->test = [this](const QJsonObject& data) { testModel(data); };
        connect(settings, &QDialog::finished, this, [this] { settings->setConfig(config); });
        connect(&demoTimer, &QTimer::timeout, this, [this] {
            const auto event = demoEvents.takeFirst();
            if (demoEvents.isEmpty()) demoTimer.stop();
            page->acceptEvent(event);
        });
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, &ComposerHost::poll);
        load();
    }

private:
    // Null body means GET; an object (including {}) means POST. Only fixed API routes reach here.
    void request(const QString& path, const QJsonValue& body, std::function<void(const QJsonObject&)> done) {
        if (!loopback(origin)) return done({{"error", unavailable}});
        const auto url = origin.resolved(QUrl(path));
        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        req.setMaximumRedirectsAllowed(0);
        QNetworkReply* reply;
        if (body.isObject()) {
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            reply = network.post(req, QJsonDocument(body.toObject()).toJson(QJsonDocument::Compact));
        } else reply = network.get(req);
        QTimer::singleShot(16000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
        connect(reply, &QNetworkReply::finished, this, [reply, url, done = std::move(done)] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto json = QJsonDocument::fromJson(reply->readAll()).object();
            if (reply->url() != url || status < 200 || (status >= 300 && status < 400) || json.isEmpty())
                return done({{"error", unavailable}});
            if (status >= 400 || reply->error() != QNetworkReply::NoError)
                return done({{"error", json["error"].toString(unavailable)}});
            done(json);
        });
    }

    bool active() const { return starting || !runId.isEmpty() || demoTimer.isActive(); }

    // Demo events stay inside the gallery. They never go through the API transport.
    void startDemo(const QString& prompt, const QStringList& roles) {
        const auto task = prompt.simplified().left(90);
        const auto focus = task.contains("dark", Qt::CaseInsensitive) ? tr("light and dark theme contrast")
            : task.contains("test", Qt::CaseInsensitive) ? tr("a failing case and a regression test")
            : tr("keyboard navigation and narrow layouts");
        page->acceptEvent({{"type", "started"}, {"prompt", prompt}});
        QStringList summary;
        for (const auto& role : roles) {
            const auto text = role == "Explorer" ? tr("Demo plan for “%1” — start with the main view and identify the controls it needs.").arg(task)
                : role == "Builder" ? tr("Proposed approach: compose the view with chadcn controls and shared theme tokens. Check %1.").arg(focus)
                : tr("Review checklist for “%1” — verify %2 before shipping.").arg(task, focus);
            summary.append(text);
            demoEvents.append(QJsonObject{{"type", "agent_start"}, {"role", role}, {"text", "Simulating…"}});
            demoEvents.append(QJsonObject{{"type", "agent_done"}, {"role", role}, {"text", text}});
        }
        demoEvents.append(QJsonObject{{"type", "complete"}, {"answer", summary.join("\n")}});
        demoTimer.start(420);
    }
    void useDemo() {
        demo = true;
        page->setWorkspace("Demo workspace");
        page->setModels({"Simulated agent"});
        page->acceptEvent({{"type", "connection"}, {"connected", false}, {"simulated", true}});
    }
    bool configured() const { return config["hasKey"].toBool() || loopback(QUrl(config["baseUrl"].toString())); }
    void busy(bool value) {
        configuring = value;
        settings->setBusy(value);
    }
    void disconnected() {
        config = {};
        busy(false);
#ifdef Q_OS_WASM
        useDemo();
        settings->setMessage(tr("Demo mode. Start the local Composer server to connect a model."));
        return;
#endif
        settings->setMessage(unavailable, true);
        page->acceptEvent({{"type", "connection"}, {"connected", false}});
        page->notify(unavailable);
    }
    void load() {
        if (configuring) return;
        busy(true);
        request("/api/health", {}, [this](const QJsonObject& health) {
            if (!health["ok"].toBool() || health["version"] != "1.0.0") return disconnected();
            request("/api/config", {}, [this](const QJsonObject& result) {
                if (!setConfig(result)) return disconnected();
                loadChoices("skills");
                loadChoices("branch");
                history(true);
                files();
                changes();
                if (!configured() && !demo && !settings->isVisible()) openSettings();
            });
        });
    }
    bool setConfig(const QJsonObject& result) {
        const auto model = result["model"].toString();
        const auto workspace = result["workspace"].toString();
        if (model.isEmpty() || workspace.isEmpty() || !result["baseUrl"].isString() || !result["hasKey"].isBool())
            return false;
        if (workspace != config["workspace"].toString()) page->setWorkspace(workspace);
        // Never retain the submitted form or credentials, only the server's public settings.
        config = {{"model", model}, {"workspace", workspace}, {"baseUrl", result["baseUrl"]}, {"hasKey", result["hasKey"]}};
        settings->setConfig(config);
        settings->setMessage({});
        busy(false);
#ifdef Q_OS_WASM
        if (!configured()) { useDemo(); return true; }
#endif
        demo = false;
        page->setModels({model}, model);
        page->acceptEvent({{"type", "connection"}, {"connected", configured()}});
        return true;
    }
    void openSettings() {
        if (demo && active()) return page->notify(tr("Stop the simulation before connecting."));
        if (demo && config.isEmpty()) {
            page->notify(tr("Demo mode. Start the local Composer server and reload to connect."));
            return;
        }
        settings->setConfig(config);
        settings->setMessage({});
        settings->open();
        if (config.isEmpty()) load();
    }
    bool beginSettingsAction() {
        if (configuring) return false;
        if (config.isEmpty()) { load(); return false; }
        if (active() || deciding) {
            settings->setMessage("Wait for the current operation to finish.", true);
            return false;
        }
        busy(true);
        return true;
    }
    void saveConfig(const QJsonObject& data, bool clearing) {
        if (!beginSettingsAction()) return;
        request("/api/config", data, [this, clearing](const QJsonObject& result) {
            if (!result["ok"].toBool()) {
                busy(false);
                return settings->setMessage(result["error"].toString(unavailable), true);
            }
            if (!setConfig(result)) return disconnected();
            if (clearing) return settings->setMessage("Key cleared.");
            settings->accept();
            files();
            changes();
            page->notify("Model and workspace saved.");
        });
    }
    void testModel(const QJsonObject& data) {
        if (!beginSettingsAction()) return;
        settings->setMessage("Testing the model endpoint…");
        request("/api/models/check", data, [this](const QJsonObject& result) {
            busy(false);
            if (!result["connected"].toBool()) return settings->setMessage(result["error"].toString(unavailable), true);
            settings->setMessage(QStringLiteral("Connected. %1 model(s) available. %2").arg(result["models"].toArray().size())
                .arg(result["modelFound"].toBool() ? "Selected model found." : "Check the model ID."));
        });
    }

    void loadChoices(const QString& kind) {
        if (demo && config.isEmpty()) {
            const QString name = kind == "model" ? "Simulated agent" : kind == "branch" ? "main" : "Demo workspace";
            QJsonArray items;
            if (kind == "skills") {
                for (const auto* id : {"chadcn-controls", "chadcn-gallery", "chadcn-upstream-sync"})
                    items.append(QJsonObject{{"id", id}, {"label", id}});
            } else items.append(QJsonObject{{"id", name}, {"label", name}, {"checked", true}});
            page->acceptEvent({{"type", "choices"}, {"kind", kind}, {"items", items}});
            return;
        }
        if (kind == "folders") return files();
        const QMap<QString, QString> paths{{"repo", "/api/workspaces"}, {"branch", "/api/branches"},
                                           {"skills", "/api/skills"}, {"model", "/api/models"}};
        if (!paths.contains(kind)) return;
        const auto source = config["workspace"].toString();
        request(paths.value(kind), {}, [this, kind, source](const QJsonObject& result) {
            if (source != config["workspace"].toString()) return;
            QJsonArray items;
            auto error = result["error"].toString();
            if (kind == "repo") {
                for (const auto& candidate : result["candidates"].toArray()) {
                    const auto entry = candidate.toObject();
                    items.append(QJsonObject{{"id", entry.value("path")}, {"label", entry.value("name")},
                                             {"checked", entry.value("path") == result.value("current")}});
                }
            } else if (kind == "branch") {
                const auto current = result["current"].toString("no git");
                page->acceptEvent({{"type", "branch"}, {"name", current}});
                for (const auto& name : result["branches"].toArray())
                    items.append(QJsonObject{{"id", name}, {"label", name}, {"checked", name.toString() == current}});
                if (error.isEmpty() && !result["repo"].toBool()) error = tr("Not a Git workspace");
            } else if (kind == "skills") {
                items = result["skills"].toArray();
            } else {
                QStringList models{config["model"].toString()};
                for (const auto& name : result["models"].toArray()) models.append(name.toString());
                models.removeAll(QString{});
                models.removeDuplicates();
                page->setModels(models, config["model"].toString());
                for (const auto& model : std::as_const(models))
                    items.append(QJsonObject{{"id", model}, {"label", model}, {"checked", model == config["model"].toString()}});
            }
            page->acceptEvent({{"type", "choices"}, {"kind", kind}, {"items", items}, {"error", error}});
        });
    }
    void choose(const QString& kind, const QString& value) {
        if (demo && config.isEmpty()) return;
        if (value.isEmpty() || (kind != "repo" && kind != "model" && kind != "branch")) return;
        if (active() || configuring || deciding) return page->notify(tr("Wait for the current operation to finish."));
        const QString field = kind == "repo" ? "workspace" : kind;
        if (kind != "branch" && config[field].toString() == value) return;
        busy(true);
        request(kind == "branch" ? "/api/branch" : "/api/config", QJsonObject{{field, value}},
                [this, kind](const QJsonObject& result) {
            busy(false);
            if (!result["ok"].toBool()) return page->notify(result["error"].toString(unavailable));
            if (kind != "branch" && !setConfig(result)) return disconnected();
            if (kind != "model") {
                files();
                changes();
                loadChoices("branch");
            }
        });
    }
    void history(bool resume) {
        request("/api/history", {}, [this, resume](const QJsonObject& result) {
            if (!result["sessions"].isArray()) return page->notify(result["error"].toString(unavailable));
            page->acceptEvent({{"type", "history"}, {"sessions", result["sessions"]}});
            const auto id = result["activeRun"].toString();
            if (resume && !active() && validId(id)) watch(id);
        });
    }
    void files() {
        request("/api/files", {}, [this, workspace = config["workspace"].toString()](const QJsonObject& result) {
            if (workspace != config["workspace"].toString()) return;
            if (!result["files"].isArray()) return page->notify(result["error"].toString(unavailable));
            QStringList paths;
            for (const auto& entry : result["files"].toArray()) {
                const auto path = entry.toString();
                if (!path.isEmpty()) paths.append(path);
            }
            page->setWorkspace(workspace, paths);
        });
    }
    void changes() {
        request("/api/changes", {}, [this, revision = ++changeRevision](const QJsonObject& result) {
            if (revision != changeRevision) return;
            deciding = false;
            if (!result["changes"].isArray()) return decisionError(result["error"].toString(unavailable));
            page->acceptEvent({{"type", "changes"}, {"changes", result["changes"]}});
        });
    }
    void preview(const QString& path, bool staged) {
        const QString route = staged ? "/api/changes/file?path=" : "/api/file?path=";
        request(route + QString::fromLatin1(QUrl::toPercentEncoding(path)), {},
                [this, path, staged, revision = changeRevision](const QJsonObject& result) {
            if (revision != changeRevision) return;
            if (result["path"] != path || !result.contains("content")) return page->notify(result["error"].toString(unavailable));
            if (staged) page->acceptEvent({{"type", "change_preview"}, {"path", path},
                                           {"original", result["original"]}, {"content", result["content"]}});
            else page->acceptEvent({{"type", "file"}, {"path", path},
                                    {"text", result["content"].toString("(file staged for deletion)")}});
        });
    }
    void decisionError(const QString& message, const QString& id = {}) {
        QJsonObject event{{"type", "decision_error"}, {"message", message}};
        if (!id.isEmpty()) event.insert("id", id);
        page->acceptEvent(event);
    }
    void decideChanges(bool apply, const QJsonObject& selection) {
        if (deciding) return;
        if (active() || configuring) return decisionError("Wait for the current operation to finish.");
        if (config.isEmpty()) return decisionError(unavailable);
        deciding = true;
        ++changeRevision;
        request(apply ? "/api/changes/apply" : "/api/changes/discard", selection, [this, apply](const QJsonObject& result) {
            if (!result[apply ? "applied" : "changes"].isArray()) {
                deciding = false;
                return decisionError(result["error"].toString(unavailable));
            }
            changes();
            if (apply) files();
            page->notify(apply ? QStringLiteral("%1 file(s) written.").arg(result["applied"].toArray().size())
                               : QStringLiteral("Proposed changes discarded."));
        });
    }

    void rejected(const QString& prompt, const QString& message) {
        if (page->editor().toPlainText().isEmpty()) page->editor().setPlainText(prompt);
        page->acceptEvent({{"type", "error"}, {"message", message}});
    }
    void submit(const QString& prompt, const QString&, const QString& mode, const QStringList& roles) {
        if (active() || configuring || deciding) return rejected(prompt, "Wait for the current operation to finish.");
        if (demo) return startDemo(prompt, roles);
        if (config.isEmpty()) {
            rejected(prompt, unavailable);
            return load();
        }
        if (!configured()) {
            rejected(prompt, "Connect an API key or local model first.");
            return openSettings();
        }
        QJsonArray images;
        for (const auto& image : page->selectedReferences()) {
            if (images.size() == 4) break;
            QBuffer buffer;
            if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
                return rejected(prompt, "Cannot encode the selected image.");
            images.append("data:image/png;base64," + QString::fromLatin1(buffer.data().toBase64()));
        }
        starting = true;
        stopping = false;
        auto payload = page->runOptions();
        payload.insert("prompt", prompt);
        payload.insert("images", images);
        payload.insert("agentCount", int(roles.size()));
        payload.insert("mode", mode);
        request("/api/run", payload,
                [this, prompt](const QJsonObject& result) {
            starting = false;
            const auto id = result["runId"].toString();
            if (!validId(id)) return rejected(prompt, result["error"].toString(unavailable));
            watch(id);
        });
    }
    void watch(const QString& id) {
        runId = id;
        lastSeq = failures = 0;
        page->showInspector();
        if (stopping) cancel();
        poll();
    }
    void cancel() {
        if (demoTimer.isActive()) {
            demoTimer.stop();
            demoEvents.clear();
            page->acceptEvent({{"type", "cancelled"}});
            return;
        }
        if (!active()) return;
        stopping = true;
        if (starting) return; // Wait for the server-assigned ID, not a guessed active run.
        request("/api/runs/" + runId + "/cancel", QJsonObject{}, [this, id = runId](const QJsonObject& result) {
            if (id != runId || result["ok"].toBool()) return;
            stopping = false;
            page->notify(result["error"].toString(unavailable));
        });
    }
    void decideCommand(const QString& id, bool approved) {
        if (runId.isEmpty() || stopping || !validId(id) || id != approval) return decisionError("Approval expired.", id);
        if (answering) return;
        answering = true;
        request("/api/approvals/" + id, QJsonObject{{"approve", approved}}, [this, id](const QJsonObject& result) {
            if (id != approval || result["ok"].toBool()) return; // Resolution arrives in the event log.
            answering = false;
            decisionError(result["error"].toString(unavailable), id);
        });
    }
    void finish() {
        timer.stop();
        runId.clear();
        approval.clear();
        answering = stopping = false;
    }
    void poll() {
        if (runId.isEmpty()) return;
        // The state endpoint returns a rolling log. Keep just one request in flight, including during approvals.
        request("/api/runs/" + runId + "/state", {}, [this, id = runId](const QJsonObject& result) {
            if (runId != id) return;
            if (!result["events"].isArray()) {
                if (++failures < 3) return timer.start(500 * failures);
                finish();
                page->acceptEvent({{"type", "error"}, {"message", result["error"].toString(unavailable)}});
                if (result["error"] == unavailable) disconnected();
                return;
            }
            failures = 0;
            for (const auto& value : result["events"].toArray()) {
                const auto event = value.toObject();
                const int seq = event["seq"].toInt();
                if (seq <= lastSeq) continue;
                lastSeq = seq;
                const auto type = event["type"].toString();
                if (type == "approval" || type == "approval_resolved") {
                    approval = type == "approval" ? event["id"].toString() : QString{};
                    answering = false;
                }
                if (type == "changes" || type == "complete") ++changeRevision;
                page->acceptEvent(event);
                if (type == "complete" || type == "error" || type == "cancelled") {
                    finish();
                    history(false);
                    files();
                    changes();
                    return;
                }
            }
            if (result["status"] == "running") return timer.start(approval.isEmpty() ? 300 : 900);
            finish();
            page->acceptEvent({{"type", "error"}, {"message", "Missing final Agent Composer event."}});
        });
    }

    AgentComposer* page;
    ComposerSettings* settings;
    const QUrl origin = apiOrigin();
    QNetworkAccessManager network;
    QTimer timer, demoTimer;
    QList<QJsonObject> demoEvents;
    bool demo = false;
    QJsonObject config;
    QString runId, approval;
    int lastSeq = 0, failures = 0, changeRevision = 0;
    bool starting = false, stopping = false, answering = false, configuring = false, deciding = false;
};
} // namespace

QWidget* agentComposerPage(QWidget* parent) {
    auto* page = new shadcn::AgentComposer(parent);
    page->setObjectName("agentComposer");
    page->setProperty("galleryFullBleed", true);
    page->setProperty("rememberComposerLayout", true);
    new ComposerHost(page);
    return page;
}
} // namespace gallery
