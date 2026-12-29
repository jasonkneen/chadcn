// SPDX-License-Identifier: MIT
// A native chat window for the coding agents on this machine. It starts Claude Code or Codex
// through its Agent Client Protocol adapter, or `agent acp` directly, and draws the stream with the library's widgets.
//
//   npm install --prefix tools/acp-bridge --omit=optional
//   shadcn_agent_chat [--agent claude|codex|agent] [--cwd <folder>]
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QProcess>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <functional>
#include <utility>
#include <shadcn/shadcn.hpp>

using namespace shadcn;

// [demo:app-agent-chat] Agent chat
/// One agent session: JSON-RPC, one message per line, over the agent's standard streams.
class AgentClient : public QObject {
public:
    using Reply = std::function<void(const QJsonObject& result, const QString& error)>;
    std::function<void(const QJsonObject& update)> onUpdate;
    std::function<void(const QJsonValue& id, const QJsonObject& request)> onPermission;
    std::function<void(const QString& reason)> onStopped;

    AgentClient(const QString& agent, const QString& folder, QObject* parent) : QObject(parent), folder_(folder), claude_(agent == "claude") {
        const bool direct = agent == "agent";  // Speaks the protocol itself and has no ask-first mode.
        if (!direct) {
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert(claude_ ? "CLAUDE_CODE_EXECUTABLE" : "CODEX_PATH", QStandardPaths::findExecutable(agent));
            // Ask before anything that changes files or runs a command.
            environment.insert("INITIAL_AGENT_MODE", "read-only");
            mode_ = claude_ ? "default" : "read-only";
            process_.setProcessEnvironment(environment);
        }
        process_.setWorkingDirectory(folder);
        process_.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
            while (process_.canReadLine()) receive(QJsonDocument::fromJson(process_.readLine()).object());
        });
        connect(&process_, &QProcess::errorOccurred, this, [this] { onStopped(process_.errorString()); });
        connect(&process_, &QProcess::finished, this, [this] { onStopped("The agent stopped."); });
        if (direct) process_.start(agent, {"acp"});
        else process_.start("node", {QString(SHADCN_ACP_ADAPTERS "/%1-%2/dist/index.js").arg(claude_ ? "claude-agent" : "codex", "acp")});
    }

    ~AgentClient() override {
        process_.disconnect(this);
        process_.terminate();
        if (!process_.waitForFinished(2000)) process_.kill();
    }

    void open(std::function<void(const QJsonArray& options, const QString& error)> done) {
        const QJsonObject capabilities{{"_meta", QJsonObject{{"terminal_output", true}}}};
        call("initialize", {{"protocolVersion", 1}, {"clientCapabilities", capabilities}}, [=, this](const QJsonObject& about, const QString& error) {
            if (!error.isEmpty()) return done({}, error);
            steers_ = about["_meta"]["steering"]["supported"].toBool();
            QJsonObject session{{"cwd", folder_}, {"mcpServers", QJsonArray{}}};
            if (claude_) {
                // Without personal plugins, MCP servers and hooks, which add tens of thousands of
                // tokens to every turn. The plan is drawn from TaskCreate and TaskUpdate.
                const QJsonArray tools{"Bash", "Read", "Write", "Edit", "Glob", "Grep", "WebFetch", "WebSearch", "TaskCreate", "TaskUpdate", "TaskList"};
                const QJsonObject thinking{{"type", "adaptive"}, {"display", "summarized"}};
                const QJsonObject options{{"thinking", thinking}, {"settingSources", QJsonArray{}}, {"strictMcpConfig", true}, {"tools", tools}};
                session["_meta"] = QJsonObject{{"claudeCode", QJsonObject{{"options", options}}}};
            }
            call("session/new", session, [=, this](const QJsonObject& result, const QString& failure) {
                session_ = result["sessionId"].toString();
                if (!failure.isEmpty()) return done({}, failure);
                if (mode_.isEmpty()) return done(result["configOptions"].toArray(), {});
                setOption("mode", mode_, [=](const QJsonObject& reply, const QString& problem) {
                    done(reply["configOptions"].toArray(), problem);
                });
            });
        });
    }

    void prompt(const QString& text, Reply done) {
        const QJsonObject block{{"type", "text"}, {"text", text}};
        call("session/prompt", {{"sessionId", session_}, {"prompt", QJsonArray{block}}}, std::move(done));
    }

    /// Whether the agent takes messages into a turn that is already running.
    bool steers() const { return steers_; }

    /// Adds a message to the running turn. False means it was not taken, and is still the caller's to send.
    void steer(const QString& text, std::function<void(bool taken)> done) {
        const QJsonObject block{{"type", "text"}, {"text", text}};
        const QJsonObject meta{{"steering", QJsonObject{{"idleBehavior", "promptRequired"}}}};
        call("_session/steering", {{"sessionId", session_}, {"prompt", QJsonArray{block}}, {"_meta", meta}},
             [=](const QJsonObject& result, const QString&) { done(result["outcome"] == "injected"); });
    }

    void setOption(const QString& id, const QString& value, Reply done) {
        call("session/set_config_option", {{"sessionId", session_}, {"configId", id}, {"value", value}}, std::move(done));
    }

    /// Without an option, the request is answered as cancelled.
    void answer(const QJsonValue& id, const QString& option = {}) {
        QJsonObject outcome{{"outcome", "cancelled"}};
        if (!option.isEmpty()) outcome = {{"outcome", "selected"}, {"optionId", option}};
        send({{"id", id}, {"result", QJsonObject{{"outcome", outcome}}}});
    }

    void cancel() { send({{"method", "session/cancel"}, {"params", QJsonObject{{"sessionId", session_}}}}); }

private:
    void call(const QString& method, const QJsonObject& params, Reply done) {
        replies_.insert(++lastId_, std::move(done));
        send({{"id", lastId_}, {"method", method}, {"params", params}});
    }

    void send(QJsonObject message) {
        message.insert("jsonrpc", "2.0");
        process_.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    }

    void receive(const QJsonObject& message) {
        const QString method = message["method"].toString();
        const QJsonObject params = message["params"].toObject();
        if (method == "session/update") onUpdate(params["update"].toObject());
        else if (method == "session/request_permission") onPermission(message["id"], params);
        else if (method.isEmpty()) {
            if (const Reply reply = replies_.take(message["id"].toInt()))
                reply(message["result"].toObject(), message["error"].toObject()["message"].toString());
        }
    }

    QProcess process_;
    QString folder_, mode_, session_;
    bool claude_, steers_ = false;
    QHash<int, Reply> replies_;
    int lastId_ = 0;
};

/// The window: turns each session update into the widget that shows it.
class ChatWindow : public QWidget {
public:
    ChatWindow(const QString& agent, const QString& folder) : folder_(folder) {
        setWindowTitle("Agent chat");
        resize(860, 760);
        agent_ = new Select(this);
        agent_->addItem("Claude Code", "claude");
        agent_->addItem("Codex", "codex");
        agent_->addItem("Agent", "agent");
        agent_->setCurrentIndex(agent_->findData(agent));
        agent_->setAccessibleName("Agent");
        auto* fresh = new Button("New chat", this);
        fresh->setVariant(Variant::Outline);
        auto* bar = new QHBoxLayout;
        bar->addWidget(agent_);
        about_ = new QLabel(this);
        bar->addWidget(about_, 1);
        bar->addWidget(fresh);
        layout_ = new QVBoxLayout(this);
        layout_->setContentsMargins(20, 16, 20, 20);
        layout_->setSpacing(12);
        layout_->addLayout(bar);
        connect(fresh, &Button::clicked, this, [this] { start(); });
        connect(agent_, &Select::currentIndexChanged, this, [this] { start(); });
        start();
    }

private:
    void start() {
        delete client_;
        delete chat_;
        resetTurn();
        chat_ = new Chat(this);
        layout_->addWidget(chat_, 1);
        chat_->suggestions().setSuggestions({"What is in this folder?", "Plan, then write hello.cpp and run it"});
        chat_->setStatus(ai::ChatStatus::Submitted);
        chat_->setQueueing(true);

        const QString agent = agent_->currentData().toString();
        about_->setText(agent == "agent" ? folder_ + " (runs tools without asking)" : folder_);
        client_ = new AgentClient(agent, folder_, this);
        client_->onUpdate = [this](const QJsonObject& update) { apply(update); };
        client_->onPermission = [this](const QJsonValue& id, const QJsonObject& request) { ask(id, request); };
        client_->onStopped = [this](const QString& reason) {
            endTurn();
            fail(reason);
        };
        client_->open([this](const QJsonArray& options, const QString& error) {
            if (!error.isEmpty()) return fail(error);
            showOptions(options);
            if (client_->steers()) chat_->queue().setSendAction("Steer", "Add this to what the agent is doing now");
            else chat_->queue().setSendAction("Send now", "Stop the agent and send this");
            chat_->setStatus(ai::ChatStatus::Ready);
        });

        connect(chat_, &Chat::messageSubmitted, this, [this](const QString& text) { send(text); });
        connect(chat_, &Chat::steerRequested, this, [this](const QString& text) { steer(text); });
        connect(&chat_->promptInput(), &PromptInput::stopRequested, this, [this] { stop(); });
        connect(&chat_->modelSelector(), &ModelSelector::modelChanged, this, [this](const QString& id) { choose("model", id); });
        connect(&chat_->modelSelector(), &ModelSelector::effortChanged, this, [this](const QString& id) { choose("thought_level", efforts_.value(id, id)); });
    }

    void send(const QString& text) {
        resetTurn();
        prompt_ = text;
        chat_->setStatus(ai::ChatStatus::Streaming);
        client_->prompt(text, [this](const QJsonObject&, const QString& error) {
            endTurn();
            error.isEmpty() ? chat_->setStatus(ai::ChatStatus::Ready) : fail(error);
        });
    }

    void steer(const QString& text) {
        if (!client_->steers()) {
            chat_->submitNext({text, {}});
            return stop();
        }
        client_->steer(text, [this, text](bool taken) {
            if (!taken) return chat_->submitNext({text, {}});
            // What the agent does next belongs below this message.
            finishThinking();
            message_ = nullptr;
            chat_->addUserMessage(text);
        });
    }

    void stop() {
        for (const auto& refuse : std::exchange(refusals_, {})) refuse();
        client_->cancel();
    }

    /// Its copy and retry buttons appear when the turn is over.
    void beginReply() {
        message_ = &chat_->addAssistantMessage();
        message_->setActionsVisible(false);
        message_->setFeedbackVisible(false);
        connect(message_, &AssistantMessage::regenerateRequested, this, [this, prompt = prompt_] {
            if (chat_->status() == ai::ChatStatus::Streaming) return;
            chat_->addUserMessage(prompt);
            send(prompt);
        });
    }

    void apply(const QJsonObject& update) {
        const QString kind = update["sessionUpdate"].toString();
        const QString text = update["content"].toObject()["text"].toString();
        if (kind == "agent_thought_chunk") {
            if (!thinking_) {
                thinking_ = new Reasoning(this);
                thinking_->setStreaming(true);
                addStep(*thinking_);
            }
            thinking_->appendReasoningText(text);
        } else if (kind == "agent_message_chunk") {
            finishThinking();
            if (!message_) beginReply();
            message_->appendText(text);
            wrote_ = true;
        } else if (kind == "tool_call" || kind == "tool_call_update") {
            finishThinking();
            showTool(update);
        } else if (kind == "plan") {
            finishThinking();
            showPlan(update["entries"].toArray());
        } else if (kind == "usage_update") {
            chat_->contextUsage().setUsage(update["used"].toInt(), 0, 0, update["size"].toInt());
        } else if (kind == "config_option_update") {
            showOptions(update["configOptions"].toArray());
        }
    }

    /// Steps sit above a reply's text, so a step that follows text begins a new reply.
    void addStep(QWidget& step) {
        if (!message_ || wrote_) beginReply();
        wrote_ = false;
        message_->addTraceWidget(step);
    }

    void showTool(const QJsonObject& update) {
        ToolCall*& tool = tools_[update["toolCallId"].toString()];
        if (!tool) {
            tool = new ToolCall("Tool", this);
            addStep(*tool);
        }
        if (const QString title = update["title"].toString(); !title.isEmpty()) tool->setToolName(title.section('\n', 0, 0));
        if (const QJsonObject input = update["rawInput"].toObject(); !input.isEmpty())
            tool->setInput(QJsonDocument(input).toJson());
        for (const QJsonValue& item : update["content"].toArray()) {
            if (item["type"] == "diff") tool->setOutput(item["newText"].toString(), "cpp");
            else if (item["type"] == "content") tool->setOutput(item["content"]["text"].toString());
        }
        if (const QString output = update["_meta"]["terminal_output"]["data"].toString(); !output.isEmpty()) tool->setOutput(output);
        static const QHash<QString, ToolCallState> states{{"pending", ToolCallState::Pending}, {"in_progress", ToolCallState::Running},
                                                          {"completed", ToolCallState::Completed}, {"failed", ToolCallState::Error}};
        if (const auto state = states.constFind(update["status"].toString()); state != states.cend()) tool->setState(*state);
    }

    void showPlan(const QJsonArray& entries) {
        QStringList steps;
        for (const QJsonValue& entry : entries) steps.append(entry["content"].toString());
        if (!plan_ || steps != steps_) {
            auto* plan = new AgentPlan("Plan", this);
            for (const QString& step : steps) plan->addStep(step);
            plan->setOpen(true);
            if (plan_) delete plan_->parentWidget()->layout()->replaceWidget(plan_, plan);
            else addStep(*plan);
            delete plan_;
            plan_ = plan;
            steps_ = steps;
        }
        for (int i = 0; i < entries.size(); ++i) {
            const QString status = entries[i]["status"].toString();
            plan_->setStepStatus(i, status == "completed" ? TraceStatus::Idle : status == "in_progress" ? TraceStatus::Running : TraceStatus::Pending);
        }
    }

    void ask(const QJsonValue& id, const QJsonObject& request) {
        finishThinking();
        const QJsonObject call = request["toolCall"].toObject();
        showTool(call);
        auto* confirm = new Confirmation(this);
        confirm->setTitle(QString("Allow %1 to do this?").arg(agent_->currentText()));
        confirm->setCommandPreview(call["title"].toString());
        const auto reply = [=, this](const QString& kind) {
            for (const QJsonValue& option : request["options"].toArray())
                if (option["kind"] == kind) return client_->answer(id, option["optionId"].toString());
        };
        connect(confirm, &Confirmation::approved, this, [=] { reply("allow_once"); });
        connect(confirm, &Confirmation::denied, this, [=] { reply("reject_once"); });
        refusals_.append([=, this] {
            if (confirm->state() != ConfirmationState::Pending) return;
            confirm->setState(ConfirmationState::Denied);
            client_->answer(id);
        });
        addStep(*confirm);
    }

    void showOptions(const QJsonArray& options) {
        ModelSelector& selector = chat_->modelSelector();
        const QSignalBlocker quiet(selector);
        for (const QJsonValue& option : options) {
            const QString category = option["category"].toString();
            optionIds_[category] = option["id"].toString();
            QList<ModelOption> models;
            for (const QJsonValue& choice : option["options"].toArray())
                models.append({choice["value"].toString(), choice["name"].toString(), agent_->currentText()});
            if (category == "model") {
                selector.setModels(models);
                selector.setCurrentModel(option["currentValue"].toString());
            } else if (category == "thought_level") {
                // The provider's default is an empty value, so show that one by its name.
                efforts_.clear();
                QString current = option["currentValue"].toString();
                QStringList shown;
                for (const QJsonValue& choice : option["options"].toArray()) {
                    const QString value = choice["value"].toString();
                    shown.append(value.isEmpty() ? choice["name"].toString() : value);
                    efforts_.insert(shown.last(), value);
                    if (value == option["currentValue"].toString()) current = shown.last();
                }
                selector.setEfforts(shown);
                selector.setCurrentEffort(current);
            }
        }
    }

    void choose(const QString& category, const QString& value) {
        client_->setOption(optionIds_[category], value, [this](const QJsonObject& result, const QString& error) {
            error.isEmpty() ? showOptions(result["configOptions"].toArray()) : fail(error);
        });
    }

    void finishThinking() {
        if (!thinking_) return;
        thinking_->setStreaming(false);
        thinking_ = nullptr;
    }

    /// Nothing is left running, whether the agent finished, failed or was stopped.
    void endTurn() {
        finishThinking();
        for (auto* tool : std::as_const(tools_)) {
            if (tool->state() != ToolCallState::Running && tool->state() != ToolCallState::Pending) continue;
            tool->setSummary("Stopped");
            tool->setState(ToolCallState::Error);
        }
        if (message_) message_->setActionsVisible(true);
    }

    void fail(const QString& reason) {
        auto& note = chat_->addAssistantMessage();
        note.setText(reason);
        note.setActionsVisible(false);
        chat_->setStatus(ai::ChatStatus::Error);
    }

    void resetTurn() {
        message_ = nullptr;
        thinking_ = nullptr;
        plan_ = nullptr;
        steps_.clear();
        tools_.clear();
        refusals_.clear();
        wrote_ = false;
    }

    QString folder_;
    QVBoxLayout* layout_;
    Select* agent_;
    QLabel* about_;
    Chat* chat_ = nullptr;
    AgentClient* client_ = nullptr;
    AssistantMessage* message_ = nullptr;
    QString prompt_;
    Reasoning* thinking_ = nullptr;
    AgentPlan* plan_ = nullptr;
    QStringList steps_;
    QHash<QString, ToolCall*> tools_;
    QHash<QString, QString> optionIds_, efforts_;
    QList<std::function<void()>> refusals_;  // answers each open approval with no
    bool wrote_ = false;
};
// [/demo:app-agent-chat]

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QCommandLineParser args;
    args.addHelpOption();
    args.addOptions({{"agent", "claude, codex or agent.", "name", "claude"}, {"cwd", "Folder the agent works in.", "folder", QDir::currentPath()},
                     {"dark", "Use the dark theme."}});
    args.process(app);
    shadcn::install(app, Theme::neutral(args.isSet("dark") ? ColorMode::Dark : ColorMode::Light));
    ChatWindow window(args.value("agent"), QDir(args.value("cwd")).absolutePath());
    window.show();
    return app.exec();
}
