// SPDX-License-Identifier: MIT
#include "../shell.hpp"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

using namespace werkapp;
#define CHECK(condition) do { if (!(condition)) { qCritical() << "failed at" << __LINE__ << #condition; return 1; } } while(false)
static void settle() {
    for (int i=0; i<10; ++i) {
        QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QApplication::processEvents();
    }
}
int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QTemporaryDir sandbox;
    CHECK(sandbox.isValid());
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
    qputenv("WERK_MODEL_SETTINGS",sandbox.filePath("models.json").toUtf8());
    qputenv("WERK_STATE_FILE",sandbox.filePath("state.json").toUtf8());
    qputenv("WERK_ACP_CONFIG",sandbox.filePath("profiles.json").toUtf8());
    qunsetenv("WERK_ACP_CWD");
    qunsetenv("WERK_ACP_PROFILES");
    const auto path=sandbox.filePath("project");
    CHECK(QDir().mkpath(path));
    QString threadId;
    {
        Shell shell({}, {}, true);
        shell.show(); settle();
        CHECK(shell.current()=="onboarding" && !shell.onboardingComplete());
        CHECK(shell.workspaceReady() && shell.workspaces().size()==1 && shell.threads().isEmpty() && shell.documents.isEmpty());
        CHECK(QFileInfo(QDir(shell.workspaceFolder()).filePath(".git/HEAD")).isFile());
        CHECK(shell.models.enabledModels().isEmpty());
        CHECK(shell.preferences.value("bots").toList().isEmpty());
        CHECK(werkBotFaces().size()==16 && werkBotShapes().size()==6);
        for (const auto& face : werkBotFaces()) for (const auto& shape : werkBotShapes()) {
            const auto image=werkBotIcon(face,shape).pixmap(32,32).toImage();
            CHECK(!image.isNull() && image.pixelColor(16,16).alpha()>0);
        }
        CHECK(shell.flagEnabled("mods") && !shell.flagEnabled("voiceControl"));
        CHECK(!shell.flagEnabled("board") && !shell.flagEnabled("todos") && !shell.flagEnabled("projects"));
        auto* flow=shell.findChild<OnboardingStepper*>("setupSteps");
        using Step=OnboardingStepper::Step;
        CHECK(flow && flow->currentStep()==Step::Welcome);
        auto* begin=shell.findChild<QAbstractButton*>("setupStart");
        CHECK(begin && begin->isVisible()); begin->click(); settle();
        CHECK(flow->currentStep()==Step::Appearance);
        CHECK(flow->next() && flow->currentStep()==Step::Provider);
        CHECK(!flow->next()); CHECK(flow->skip()); settle();
        CHECK(shell.onboardingComplete() && shell.current()=="welcome");
        auto* create=shell.findChild<QAbstractButton*>("createWorkspace");
        CHECK(create && create->isVisible()); create->click(); settle();
        CHECK(shell.current()=="new-workspace");
        auto* title=shell.findChild<Input*>("workspaceName");
        auto* folder=shell.findChild<Input*>("workspaceFolder");
        auto* save=shell.findChild<QAbstractButton*>("saveWorkspace");
        CHECK(title && folder && save && !save->isEnabled());
        folder->setText(path);
        CHECK(title->text()=="project");
        title->setText("My workspace"); folder->setText(path+"/");
        CHECK(title->text()=="My workspace");
        auto* init=shell.findChild<Checkbox*>("initializeGit");
        CHECK(init && init->isVisible() && !init->isChecked() && !save->isEnabled());
        init->setChecked(true);
        CHECK(save->isEnabled()); save->click(); settle();
        CHECK(QFileInfo(path+"/.git/HEAD").exists());
        CHECK(shell.workspaceName()=="My workspace" && shell.current()=="overview");
        CHECK(shell.documents.isEmpty());
        CHECK(!shell.saveDocument("../outside.txt","not allowed",{}).isEmpty());
        CHECK(!QFile::exists(sandbox.filePath("outside.txt")));
        CHECK(shell.saveDocument("notes.md","first",{}).isEmpty());
        QString error;
        CHECK(shell.readDocument("notes.md",&error)=="first" && error.isEmpty());
        CHECK(!shell.saveDocument("notes.md","new","stale").isEmpty());
        CHECK(shell.saveDocument("notes.md","second","first").isEmpty());
        shell.go("file:notes.md"); settle();
        auto* file=shell.findChild<FileViewer*>();
        CHECK(file && file->editor().toPlainText()=="second");
        shell.go("flags"); settle();
        for (const QString& key : {"board", "todos", "voiceControl", "mods", "projects"}) {
            auto* control = shell.findChild<Switch*>("flag-" + key);
            CHECK(control && control->isEnabled() && control->isChecked()==shell.flagEnabled(key));
            control->click();
            CHECK(shell.flagEnabled(key)==(key!="mods"));
        }
        CHECK(!shell.findChild<Switch*>("flag-cloud"));
        shell.go("agent"); settle();
        auto* depth = shell.findChild<SettingsSelect*>("botTeamMaxDepth");
        CHECK(depth && depth->options().size()==10 && depth->value()=="4");
        depth->setValue("6");
        shell.go("bot-new"); settle();
        auto* face = shell.findChild<SettingsSelect*>("botFace");
        auto* shape = shell.findChild<SettingsSelect*>("botShape");
        auto* model = shell.findChild<SearchSelect*>("botModel");
        auto* policy = shell.findChild<SettingsSelect*>("botPolicy");
        auto* browser = shell.findChild<SettingsSelect*>("botBrowserAccess");
        auto* creates = shell.findChild<Switch*>("botCanCreateBots");
        auto* muted = shell.findChild<Switch*>("botMuted");
        auto* name = shell.findChild<Input*>("botName");
        auto* saveBot = shell.findChild<QAbstractButton*>("saveBot");
        CHECK(face && shape && model && policy && browser && creates && muted && name && saveBot);
        auto* preview = shell.findChild<QLabel*>("botPreview");
        auto* instructions = shell.findChild<Textarea*>("botInstructions");
        CHECK(preview && instructions);
        const auto box = [&](QWidget* w) { return QRect(w->mapTo(&shell, QPoint{}), w->size()); };
        const auto original = shell.size();
        for (int width : {1280, 390, 320}) {
            shell.resize(width, 810);
            settle();
            CHECK(box(preview).right() + 8 < box(name).left());
            CHECK(box(preview).bottom() + 12 < box(face).top());
            CHECK(box(face).top() == box(shape).top() && box(face).right() + 8 < box(shape).left());
            CHECK(box(instructions).top() > box(shape).bottom() + 12);
            CHECK(box(instructions).left() == box(face).left() && box(instructions).right() == box(shape).right());
            CHECK(box(instructions).right() < shell.width() && instructions->height() >= 128);
        }
        shell.resize(original);
        settle();
        CHECK(face->options().size()==16 && face->value()!="graphite" && werkBotFaces().contains(face->value()));
        CHECK(shape->options().size()==6 && werkBotShapes().contains(shape->value()));
        CHECK(policy->value()=="ask" && model->value().isEmpty() && browser->value()=="auto");
        CHECK(policy->options().size()>=3 && policy->options().first().label=="Plan");
        CHECK(policy->options().at(1).label=="Accept writes" && policy->options().at(2).label=="YOLO");
        CHECK(!creates->isChecked() && !muted->isChecked());
        CHECK(!saveBot->isEnabled() && shell.preferences.value("bots").toList().isEmpty());
        name->setText("My bot");
        instructions->setPlainText("Review reports");
        face->setValue("iris"); shape->setValue("kitty"); policy->setValue("read-only"); muted->click();
        CHECK(preview->accessibleName() == "Iris Kitty");
        CHECK(saveBot->isEnabled()); saveBot->click(); settle();
        CHECK(shell.current()=="bots" && shell.preferences.value("bots").toList().size()==1);
        CHECK(shell.threads().isEmpty());
        shell.go("bot-new"); settle();
        CHECK(shell.findChild<SettingsSelect*>("botFace")->value()!="iris");
        CHECK(shell.findChild<SettingsSelect*>("botShape")->value()!="kitty");
        shell.go("board"); settle();
        auto* board=shell.findChild<KanbanBoard*>();
        CHECK(board && board->tasks().isEmpty());
        CHECK(board->addTask({"only-task","A task"}));
        CHECK(board->moveTask("only-task","progress",0));
        shell.go("pad"); settle();
        auto* pad=shell.findChild<Textarea*>("padText"); CHECK(pad); pad->setPlainText("My notes");
        shell.startThread("An unsent draft"); settle();
        threadId=shell.activeThread();
        CHECK(!threadId.isEmpty() && shell.thread(threadId).turns.isEmpty());
        CHECK(shell.thread(threadId).prompt=="An unsent draft");
        shell.saveState();
    }
    {
        Shell shell({}, {}, true); shell.show(); settle();
        CHECK(shell.current()==threadId && shell.threads().size()==1 && shell.workspaceName()=="My workspace");
        CHECK(shell.documents.contains("notes.md"));
        CHECK(!shell.flagEnabled("mods") && shell.flagEnabled("voiceControl"));
        CHECK(shell.flagEnabled("board") && shell.flagEnabled("todos") && shell.flagEnabled("projects"));
        auto* draft=shell.findChild<PromptInput*>("werkPrompt");
        CHECK(draft && draft->text()=="An unsent draft");
        CHECK(shell.findChildren<AssistantMessage*>().isEmpty());
        CHECK(shell.preferences.value("botTeamMaxDepth").toInt()==6);
        const auto bots = shell.preferences.value("bots").toList();
        CHECK(bots.size()==1);
        auto saved = bots.first().toMap();
        CHECK(saved.value("face")=="iris" && saved.value("shape")=="kitty");
        CHECK(saved.value("policy")=="read-only" && saved.value("muted").toBool());
        CHECK(saved.value("routines").toList().isEmpty() && saved.value("triggers").toList().isEmpty());
        saved["customMetadata"] = "keep me";
        shell.preferences["bots"] = QVariantList{saved};
        shell.go("bot"); settle();
        auto* edit = shell.findChild<Input*>("botName");
        CHECK(edit && edit->text()=="My bot");
        CHECK(shell.findChild<Textarea*>("botInstructions")->toPlainText()=="Review reports");
        edit->setText("Renamed");
        shell.findChild<QAbstractButton*>("saveBot")->click(); settle();
        const auto updated = shell.preferences.value("bots").toList().first().toMap();
        CHECK(updated.value("customMetadata")=="keep me" && updated.value("name")=="Renamed");
        for (auto* session : shell.findChildren<AgentSession*>()) CHECK(!session->running() && session->profile().isEmpty());
        shell.go("board"); settle();
        auto* board=shell.findChild<KanbanBoard*>();
        CHECK(board && board->tasks().size()==1 && board->tasks().first().stageId=="progress");
        shell.go("pad"); settle();
        CHECK(shell.findChild<Textarea*>("padText")->toPlainText()=="My notes");
        shell.go("onboarding"); settle();
        CHECK(shell.findChild<OnboardingStepper*>()->currentStep()==OnboardingStepper::Step::Welcome);
    }
    qInfo()<<"PASS: first run, real folder edits, stale save refusal, board, notes, draft restoration, no replay";
}
