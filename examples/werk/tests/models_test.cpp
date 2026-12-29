// SPDX-License-Identifier: MIT
// Native integration smoke: shared store, Qt dialogs, real bridge over pipes,
// an isolated ACP fixture. This never launches Claude Code or Codex.
#include "../shell.hpp"
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QListWidget>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTimer>

using namespace werkapp;
namespace {
#define CHECK(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << #expr; return 1; } } while (false)
void settle() {
    for (int i=0; i<8; ++i) {
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QApplication::processEvents();
    }
}
template<class F> bool until(F predicate) {
    QElapsedTimer timer; timer.start();
    do {
        settle();
        if (predicate()) return true;
        QEventLoop loop;
        QTimer::singleShot(10,&loop,&QEventLoop::quit);
        loop.exec();
    } while (timer.elapsed()<6000);
    return false;
}
bool choose(SettingsSelect* picker, const QString& label) {
    if (!picker || !picker->isVisible() || !picker->isEnabled()) return false;
    picker->showPopup();
    auto* options=picker->findChild<QListWidget*>();
    if (!options || !until([&]{return options->isVisible();})) return false;
    const auto match=options->findItems(label,Qt::MatchExactly);
    if (match.size()!=1) return false;
    options->setCurrentItem(match.first());
    QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    QApplication::sendEvent(options,&enter);
    return !picker->isOpen();
}
int exercise() {
    CHECK(contextOptions(1050000,300000)==QList<int>({200000,300000,400000,600000,800000,1050000}));
    CHECK(modelMatches("gpt5.1 codex","GPT-5.1/Codex"));
    CHECK(!modelMatches("tiny","Relay"));
    Shell shell("models",{"n8n","light"},true);
    shell.resize(1380,860); shell.show();
    auto action = [&](const QString& id) -> QAbstractButton* {
        for (auto* b : shell.findChildren<QAbstractButton*>(id)) if (b->isVisible()) return b;
        return nullptr;
    };
    CHECK(until([&]{return action("connect-codex");}));
    CHECK(action("connect-codex")->isEnabled());
    for (const QString& id : {"gemini","opencode","qwen","copilot","goose"}) CHECK(action("connect-"+id));
    CHECK(shell.models.enabledModels().isEmpty());
    // Register a real stdio provider through the desktop form; no user profiles
    // or live services participate. Saving alone never launches the executable.
    CHECK(action("addProvider"));
    action("addProvider")->click();
    CHECK(until([&]{return action("saveProvider");}));
    shell.findChild<Input*>("providerName")->setText("Fixture CLI");
    shell.findChild<SettingsSelect*>("providerMode")->setValue("plan");
    shell.findChild<Input*>("providerCommand")->setText(WERK_TEST_NODE);
    shell.findChild<Textarea*>("providerArguments")->setPlainText(WERK_FIXTURE);
    action("saveProvider")->click();
    CHECK(until([&]{return action("connectSubmit");}));
    CHECK(shell.models.enabledModels().isEmpty());
    action("connectSubmit")->click();
    CHECK(until([&]{return action("customModel");}));
    CHECK(shell.models.enabledModels().size()==2);
    const auto fixtureId=shell.models.connections().first().id;
    CHECK(fixtureId.startsWith("custom-"));
    CHECK(shell.agents.profile(fixtureId).mode=="plan");
    CHECK(shell.models.connection(fixtureId).permissionModes.size()==3);
    ModelStore menuRestore;
    menuRestore.load();
    CHECK(menuRestore.connection(fixtureId).permissionModes==shell.agents.profile(fixtureId).permissionModes);
    auto* savedMode=shell.findChild<SettingsSelect*>("savedProviderMode");
    CHECK(savedMode && savedMode->currentLabel()=="Plan");
    CHECK(choose(savedMode,"Read only"));
    CHECK(until([&]{return shell.agents.profile(fixtureId).mode=="read-only";}));
    CHECK(shell.models.disconnectAgent(fixtureId).isEmpty());
    bool removed=false;
    shell.agents.removeProfile(&shell,fixtureId,[&](const QJsonObject& r){removed=r["profileId"].toString()==fixtureId;});
    CHECK(until([&]{return removed && action("connect-codex");}));

    // A model-only ACP server cannot confirm Auto. No connection or change
    // to the stored mode until the user explicitly opts into agent settings.
    action("addProvider")->click();
    CHECK(until([&]{return action("saveProvider");}));
    shell.findChild<Input*>("providerName")->setText("Model-only CLI");
    shell.findChild<SettingsSelect*>("providerMode")->setValue("auto");
    shell.findChild<Input*>("providerCommand")->setText(WERK_TEST_NODE);
    shell.findChild<Textarea*>("providerArguments")->setPlainText(QStringLiteral(WERK_FIXTURE "\n--no-modes"));
    action("saveProvider")->click();
    CHECK(until([&]{return action("connectSubmit");}));
    const auto modelOnly=shell.agents.profiles().last().id;
    CHECK(shell.agents.profile(modelOnly).mode=="auto");
    action("connectSubmit")->click();
    CHECK(until([&]{return action("connectSubmit") && action("connectSubmit")->text()=="Use agent settings";}));
    CHECK(shell.agents.profile(modelOnly).mode=="auto" && shell.models.connections().isEmpty());
    action("connectSubmit")->click();
    CHECK(until([&]{return action("customModel");}));
    CHECK(shell.agents.profile(modelOnly).mode=="agent-managed");
    CHECK(shell.models.enabledModels().size()==2);
    AgentSession local(&shell);
    QString answer;
    QObject::connect(&local,&AgentSession::update,&shell,[&](const QJsonObject& update) {
        answer+=update["content"]["text"].toString();
    });
    local.send(shell.models.model(modelOnly+"/relay-pro"),"hello","agent-managed");
    CHECK(until([&]{return !local.running();}));
    CHECK(answer=="Received relay-pro · low: hello");
    local.reset();
    CHECK(shell.models.disconnectAgent(modelOnly).isEmpty());
    removed=false;
    shell.agents.removeProfile(&shell,modelOnly,[&](const QJsonObject& r){removed=r["profileId"].toString()==modelOnly;});
    CHECK(until([&]{return removed && action("connect-codex");}));
    qInfo() << "PASS: no implicit Auto fallback; confirmed agent-managed discovery and prompt";
    // Exercise the same picker users activate, then open a fresh Claude
    // fixture session. The fixture accepts only Claude's native identifiers.
    CHECK(action("connect-claude"));
    action("connect-claude")->click();
    CHECK(until([&]{return action("connectSubmit");}));
    auto* claudeMode=qobject_cast<SettingsSelect*>(action("connectionMode"));
    CHECK(claudeMode && claudeMode->currentLabel()=="Ask first");
    CHECK(choose(claudeMode,"YOLO"));
    CHECK(claudeMode->value()=="yolo");
    bool refreshed=false;
    auto refreshConnection=QObject::connect(&shell.agents,&Agents::profilesChanged,&shell,[&]{refreshed=true;});
    shell.agents.refresh();
    CHECK(until([&]{return refreshed;}) && claudeMode->currentLabel()=="YOLO");
    QObject::disconnect(refreshConnection);
    action("connectSubmit")->click();
    CHECK(until([&]{return action("savedProviderMode");}));
    CHECK(shell.agents.profile("claude").mode=="yolo");
    CHECK(shell.agents.profile("codex").mode=="read-only");
    auto* claudeSaved=qobject_cast<SettingsSelect*>(action("savedProviderMode"));
    CHECK(claudeSaved && claudeSaved->currentLabel()=="YOLO");
    const auto claude=shell.models.model("claude/relay-mini");
    CHECK(!claude.id.isEmpty());
    AgentSession probeSession(&shell);
    QString wire;
    QObject::connect(&probeSession,&AgentSession::update,&shell,[&](const QJsonObject& update) {
        wire+=update["content"]["text"].toString();
    });
    probeSession.send(claude,"report-mode","yolo");
    CHECK(until([&]{return !probeSession.running();}) && wire=="bypassPermissions");
    probeSession.reset();
    CHECK(shell.models.setDefault("defaultModelId",claude.id).isEmpty());
    shell.go("new-thread"); settle();
    auto* defaultPicker=qobject_cast<ApprovalsPicker*>(action("composerPermissions"));
    CHECK(defaultPicker && defaultPicker->currentLabel()=="YOLO");
    CHECK(choose(defaultPicker,"Accept writes"));
    CHECK(until([&]{return shell.agents.profile("claude").mode=="accept-writes";}));
    CHECK(defaultPicker->currentLabel()=="Accept writes");
    shell.resize(390,810); settle();
    CHECK(defaultPicker->isVisible() && !defaultPicker->iconOnly());
    shell.resize(1380,860); settle();
    wire.clear();
    probeSession.send(claude,"report-mode","accept-writes");
    CHECK(until([&]{return !probeSession.running();}) && wire=="acceptEdits");
    probeSession.reset();
    CHECK(shell.models.disconnectAgent("claude").isEmpty());
    shell.go("models");
    CHECK(until([&]{return action("connect-codex");}));
    qInfo()<<"PASS: Claude YOLO and Accept writes persist and reach fresh sessions with native IDs";

    action("connect-codex")->click();
    CHECK(until([&]{return action("connectSubmit");}));
    action("connectSubmit")->click();
    CHECK(until([&]{return action("customModel");}));
    CHECK(shell.models.enabledModels().size()==2);
    const auto pro = shell.models.model("codex/relay-pro");
    CHECK(pro.name=="Relay Pro" && pro.contextWindow==1050000);
    action("customModel")->click();
    CHECK(until([&]{return action("modelSubmit");}));
    auto* submit=action("modelSubmit");
    CHECK(!submit->isEnabled());
    auto* name=shell.findChild<Input*>("customName");
    auto* id=shell.findChild<Input*>("customId");
    CHECK(name && id);
    name->setText("Test model"); id->setText("relay-manual");
    CHECK(submit->isEnabled()); submit->click(); settle();
    CHECK(shell.models.enabledModels().size()==3);
    CHECK(shell.models.addModels("codex",{shell.models.enabledModels().last()}).contains("already"));
    CHECK(shell.models.setDefault("defaultModelId",pro.id).isEmpty());
    CHECK(shell.models.setFavorite({pro.id,"high",400000},true).isEmpty());
    CHECK(shell.models.selected().limit()==400000);
    CHECK(shell.models.taskModel("decisionModelId").effort=="low");
    CHECK(shell.models.taskModel("themeModelId").id==pro.id);
    const auto themeModel=QStringLiteral("codex/relay-mini");
    CHECK(shell.models.setDefault("themeModelId",themeModel).isEmpty());
    CHECK(shell.models.taskModel("themeModelId").id==themeModel && shell.models.selected().id==pro.id);
    ModelStore restored;
    restored.load();
    CHECK(restored.snapshot()==shell.models.snapshot());
    CHECK(restored.taskModel("themeModelId").id==themeModel);
    CHECK(restored.selectModel("pinned",pro.id,"high").isEmpty());
    CHECK(restored.setFavorite({pro.id,"low",200000},true).isEmpty());
    CHECK(restored.selected("pinned").limit()==400000);
    CHECK(restored.disconnectAgent("codex").isEmpty());
    CHECK(restored.selected().id.isEmpty() && restored.favorites().isEmpty());
    QTemporaryDir project;
    CHECK(project.isValid() && shell.saveWorkspace("Test folder",project.path(),true,true));
    const auto beforeThreads=shell.threads().size();
    editTheme(shell,true); settle();
    auto* form=shell.findChild<QDialog*>("themeEditor");
    CHECK(form && form->isVisible());
    auto* request=form->findChild<Input*>("themePrompt");
    auto* apply=form->findChild<Button*>("requestThemeChange");
    auto* css=form->findChild<Textarea*>("themeCss");
    auto* status=form->findChild<QLabel*>("themeRequestStatus");
    CHECK(request && apply && css && status && !apply->isEnabled());
    const auto original=css->toPlainText();
    request->setText("warmer accent");
    apply->click();
    CHECK(until([&]{return !request->isReadOnly();}));
    if (!css->toPlainText().contains("#ff7733")) qWarning()<<status->text();
    CHECK(css->toPlainText()==":root { --color-primary: #ff7733; }\n");
    css->undo(); CHECK(css->toPlainText()==original);
    request->setText("return invalid CSS"); apply->click();
    CHECK(until([&]{return status->text().contains("invalid theme CSS");}));
    CHECK(css->toPlainText()==original);
    request->setText("wait for cancellation"); apply->click();
    CHECK(apply->text()=="Stop"); apply->click(); settle();
    CHECK(!request->isReadOnly() && css->toPlainText()==original);
    CHECK(shell.threads().size()==beforeThreads && shell.userThemes.items().isEmpty());
    form->reject(); settle();
    qInfo()<<"PASS: theme model selection, streamed edits, undo, invalid CSS and cancellation";
    shell.go("new-thread"); settle();
    auto* composer=shell.findChild<QWidget*>("screen-new-thread:"+shell.workspaceId());
    CHECK(composer);
    auto* input=composer->findChild<PromptInput*>("werkPrompt");
    CHECK(input && input->isVisible());
    input->setText("hello"); input->sendButton().click();
    CHECK(until([&]{return shell.findChild<AssistantMessage*>("werkReply");}));
    auto* reply=shell.findChild<AssistantMessage*>("werkReply");
    CHECK(until([&]{return reply->text()=="Received relay-pro · high: hello";}));
    auto* session=shell.findChild<QWidget*>("screen-"+shell.current())->findChild<AgentSession*>();
    CHECK(session && !session->running() && session->permissionMode()=="read-only");
    CHECK(composer->findChild<ApprovalsPicker*>("composerPermissions")->value()=="read-only");
    const auto saved=shell.thread(shell.activeThread());
    CHECK(saved.turns.size()==1 && saved.turns.first().reply==reply->text());
    CHECK(saved.turns.first().inputTokens==18 && saved.turns.first().outputTokens==9);
    shell.saveState();
    bool asked=false;
    QObject::connect(session,&AgentSession::permission,&shell,[&](const QJsonObject& req) {
        asked=true; session->answer(req["requestId"].toString(),"no");
    });
    QString error;
    QObject::connect(session,&AgentSession::finished,&shell,[&](const QString& value){error=value;});
    session->send(pro,"permission");
    CHECK(until([&]{return asked && !session->running();}));
    CHECK(error.isEmpty() && session->profile()=="codex");
    session->send(pro,"wait"); session->cancel();
    CHECK(until([&]{return !session->running();})); CHECK(error=="Cancelled.");
    auto invalid=pro; invalid.modelId="reject";
    session->send(invalid,"must not be sent");
    CHECK(until([&]{return !session->running();})); CHECK(error.contains("Unsupported model"));
    // Existing conversations override only this thread and provider.
    auto* permissions=qobject_cast<ApprovalsPicker*>(action("composerPermissions"));
    const auto thread=shell.current();
    CHECK(thread.startsWith("thread-") && permissions && permissions->currentLabel()=="Read only");
    CHECK(choose(permissions,"Plan"));
    CHECK(until([&]{return shell.agents.profile("codex").modeFor(thread)=="plan";}));
    CHECK(shell.agents.profile("codex").mode=="read-only");
    CHECK(shell.agents.profile("claude").modeFor(thread)=="accept-writes");
    CHECK(shell.agents.profile("codex").modeFor("thread-other")=="read-only");
    wire.clear();
    probeSession.send(pro,"report-mode","plan",thread);
    CHECK(until([&]{return !probeSession.running();}) && wire=="read-only/plan");
    CHECK(choose(permissions,"YOLO"));
    CHECK(until([&]{return shell.agents.profile("codex").modeFor(thread)=="yolo";}));
    wire.clear();
    probeSession.send(pro,"report-change","yolo",thread);
    CHECK(until([&]{return !probeSession.running();}) && wire=="read-only/plan -> agent-full-access/default");
    probeSession.reset();
    CHECK(choose(permissions,"Use provider default"));
    CHECK(until([&]{return !shell.agents.profile("codex").threadModes.contains(thread);}));
    CHECK(permissions->currentLabel()=="Read only");
    CHECK(choose(permissions,"Read only"));
    CHECK(until([&]{return shell.agents.profile("codex").threadModes.contains(thread);}));
    CHECK(choose(permissions,"Use provider default"));
    CHECK(until([&]{return !shell.agents.profile("codex").threadModes.contains(thread);}));
    qInfo()<<"PASS: Codex planning, YOLO, thread isolation and following the provider default";

    for (int w : {300,390,720,1380}) {
        shell.resize(w, w<720 ? 760 : 860);
        for (const auto& key : {"inbox","models","chat"}) {
            shell.go(key); settle();
            const auto capture=shell.grab();
            CHECK(!capture.isNull() && shell.width()==w);
            auto* nav=shell.findChild<MobileNavigation*>();
            CHECK(nav && nav->isVisible()==(shell.current()=="inbox"));
            if (shell.current()=="models") {
                auto* page=shell.findChild<QWidget*>("screen-models")->findChild<ScrollArea*>();
                CHECK(page && !page->horizontalScrollBar()->isVisible());
            }
        }
    }
    qInfo() << "PASS: provider discovery, custom model, defaults, persistence, live stream, permission, cancel, rejection, responsive layouts";
    return 0;
}
}
int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    qputenv("WERK_MODEL_SETTINGS",sandbox.filePath("models.json").toUtf8());
    qputenv("N8N_WERK_HOME",sandbox.path().toUtf8());
    qunsetenv("WERK_ACP_CWD");
    qputenv("WERK_MCP_CONFIG",sandbox.filePath("mcp.json").toUtf8());
    qunsetenv("WERK_ACP_PROFILES");
    qputenv("WERK_ACP_CONFIG",sandbox.filePath("profiles.json").toUtf8());
    qputenv("ACP_BRIDGE_SCRIPTS",QJsonDocument(QJsonObject{{"codex",WERK_FIXTURE},{"claude",WERK_FIXTURE}}).toJson(QJsonDocument::Compact));
    QTimer::singleShot(0,&app,[&]{app.exit(exercise());});
    return app.exec();
}
