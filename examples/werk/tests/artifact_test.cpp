// SPDX-License-Identifier: MIT
// Isolated ACP fixture, real FTL compiler and WASI worker. No live account.
#include "../shell.hpp"
#include "../cpp_artifact.hpp"
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
#include <shadcn/gpu.hpp>
#endif
#include <shadcn/inline_artifact.hpp>
#include <shadcn/sketch_canvas.hpp>
#include <QMouseEvent>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>

using namespace werkapp;
namespace {
#define CHECK(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << #expr; return 1; } } while (false)

template<class Predicate> bool until(Predicate ready) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready()) {
        if (elapsed.elapsed()>45000) return false;
        QEventLoop loop;
        QTimer::singleShot(10,&loop,&QEventLoop::quit);
        loop.exec();
    }
    return true;
}

bool present(Shell& shell) {
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    if (QApplication::platformName() == "cocoa" && !gpu::attachControls(shell)) return false;
#endif
    shell.show();
    return true;
}

int exercise() {
    CHECK(cppFences("```cpp\nint main() {}").isEmpty());
    CHECK(cppFences("````markdown\n```cpp\nexample\n```\n````").isEmpty());
    const auto fences=cppFences("```C++\r\nfirst\r\n```\r\n~~~cxx second.cpp\nsecond\n~~~");
    CHECK(fences.size()==2 && fences.first().source=="first" && fences.last().name=="second.cpp");
    const auto request=cppArtifactRequest("print the sum");
    CHECK(request.contains("#include <shadcn/artifact.hpp>") && request.contains("render(card("));
    QString id, editedOutput;
    {
        Shell shell("new-thread",{},true);
        CHECK(present(shell));
        CHECK(shell.workspaceReady());
        Model model;
        model.name="Fixture"; model.modelId="relay-mini";
        CHECK(shell.models.connectAgent("codex","Test",{model}).isEmpty());
        CHECK(until([&]{return shell.agents.profile("codex").mode=="read-only";}));
        auto* prompt=shell.findChild<PromptInput*>("werkPrompt");
        CHECK(prompt);
        prompt->setText("/cpp print the sum");
        prompt->sendButton().click();
        CHECK(until([&]{
            auto* rendered=shell.findChild<InlineArtifact*>("werkCppArtifact");
            return rendered && rendered->isVisible();
        }));
        id=shell.activeThread();
        auto* timeline=shell.findChild<QWidget*>("screen-"+id);
        CHECK(timeline && timeline->isVisible());
        auto* card=timeline->findChild<InlineArtifact*>();
        CHECK(card && card->isVisible());
        auto* session=timeline->findChild<AgentSession*>();
        prompt=timeline->findChild<PromptInput*>("werkPrompt");
        CHECK(session && session->running() && prompt && prompt->isBusy());
        CHECK(card->title()=="sum.cpp" && card->source().contains("<shadcn/artifact.hpp>"));
        CHECK(until([&]{return !card->isRunning();}));
        const auto run=card->result();
        if (run.exitCode!=0 || run.output.isEmpty()) qWarning()<<run.error<<run.diagnostics;
        CHECK(run.output.contains("Totals") && run.output.contains("42") && run.exitCode==0 && run.compileMs>=0);
        CHECK(until([&]{
            auto* preview=card->findChild<JsxPreview*>();
            return preview && preview->isVisible();
        }));
        CHECK(session->running() && timeline->findChildren<InlineArtifact*>().size()==1);
        const auto prose=timeline->findChildren<AssistantMessage*>("werkReply");
        CHECK(prose.size()==2 && prose.first()->text()=="Here is the sum.");
        CHECK(prose.last()->text().trimmed()=="Edit the numbers to try another sum.");
        CHECK(shell.thread(id).turns.first().artifacts.value("0")["result"]["stdout"].toString()==run.output);
        qInfo()<<"FTL rendered the shadcn-cpp view before end_turn in"<<run.compileMs<<"ms";

        // Editing must not run code or change the agent's original reply.
        card->editor().setPlainText("int main( {");
        CHECK(!card->isRunning() && card->result().output.isEmpty());
        card->runButton().click();
        CHECK(until([&]{return !card->isRunning();}));
        CHECK(card->result().exitCode<0 && !card->result().diagnostics.isEmpty());
        card->editor().setPlainText("#include <shadcn/artifact.hpp>\nint main(){ using namespace shadcn::artifact; "
                                    "render(card(\"Edited\", \"\", row(badge(\"Done\") + progress(100)))); }");
        card->runButton().click();
        CHECK(until([&]{return !card->isRunning();}));
        editedOutput=card->result().output;
        CHECK(editedOutput.contains("Done") && card->findChild<JsxPreview*>());
        prompt->sendButton().click(); // stop the deliberately open stream
        CHECK(until([&]{return !session->running();}));
        CHECK(timeline->findChildren<InlineArtifact*>().size()==1 && timeline->findChild<InlineArtifact*>()==card);
        CHECK(!card->isRunning() && card->result().output==editedOutput);
        CHECK(shell.thread(id).turns.first().reply.contains("19 + 23"));
        const auto saved=shell.thread(id).turns.first().artifacts.value("0").toObject();
        CHECK(saved["source"].toString()==card->source() && saved["result"]["stdout"].toString()==editedOutput);

        shell.preferences["autoRenderCpp"]=false;
        prompt->setText("manual blocks");
        prompt->sendButton().click();
        CHECK(until([&]{return !session->running() && timeline->findChildren<InlineArtifact*>().size()==3;}));
        const auto cards=timeline->findChildren<InlineArtifact*>();
        auto* tool=timeline->findChild<ToolCall*>();
        CHECK(tool && tool->toolName()=="Between cards");
        CHECK(cards[1]->title()=="main.cpp" && cards[2]->title()=="main-2.cpp");
        // Qt lays out late children on a posted event, after the stream ends.
        CHECK(until([&]{return cards[1]->isVisible() && tool->isVisible() && cards[2]->isVisible();}));
        CHECK(cards[1]->mapTo(timeline,QPoint()).y()<tool->mapTo(timeline,QPoint()).y());
        CHECK(tool->mapTo(timeline,QPoint()).y()<cards[2]->mapTo(timeline,QPoint()).y());
        CHECK(!cards[1]->isRunning() && !cards[2]->isRunning() && shell.thread(id).turns.last().artifacts.isEmpty());
        cards[2]->runButton().click();
        CHECK(until([&]{return !cards[2]->isRunning();}));
        CHECK(cards[2]->result().output=="manual");
        CHECK(shell.thread(id).turns.last().artifacts.keys()==QStringList{"1"});
        shell.preferences["autoRenderCpp"]=true;
        shell.saveState();
    }
    Shell restored(id,{},true);
    CHECK(present(restored));
    auto* timeline=restored.findChild<QWidget*>("screen-"+id);
    CHECK(timeline);
    restored.setMode("dark");
    QApplication::processEvents();
    const auto cards=timeline->findChildren<InlineArtifact*>();
    CHECK(cards.size()==3);
    for (auto* card : cards) CHECK(!card->isRunning());
    CHECK(cards[0]->source().contains("Done") && cards[0]->result().output==editedOutput);
    CHECK(cards[0]->findChild<JsxPreview*>());
    CHECK(cards[1]->result().compileMs<0 && cards[2]->result().output=="manual");
    CHECK(restored.importThread(QString::fromUtf8(restored.exportThread(id))).isEmpty());
    QApplication::processEvents();
    auto* imported=restored.findChild<QWidget*>("screen-"+restored.activeThread());
    CHECK(imported && imported!=timeline && imported->findChildren<InlineArtifact*>().size()==3);
    for (auto* card : imported->findChildren<InlineArtifact*>()) CHECK(!card->isRunning());
    CHECK(restored.thread(restored.activeThread()).turns.last().artifacts.keys()==QStringList{"1"});
    qInfo()<<"PASS: streaming artifacts, FTL previews, manual reruns, tool order, restore and import";
    // This is a real FTL run, not a screenshot of either control.
    auto* graphCard=imported->findChildren<InlineArtifact*>().first();
    graphCard->editor().setPlainText(R"cpp(#include <shadcn/artifact.hpp>
int main() {
    using namespace shadcn::artifact;
    render(card("Workflow", "", canvas(node("a", "Input", 0, 0) + node("b", "Output", 300, 0) + edge("a", "b")) + sketch()));
})cpp");
    graphCard->run();
    CHECK(until([&]{return !graphCard->isRunning();}));
    if (graphCard->result().exitCode!=0) qWarning()<<graphCard->result().diagnostics<<graphCard->result().error;
    CHECK(graphCard->result().exitCode==0);
    auto* canvas=graphCard->findChild<Canvas*>();
    auto* pad=graphCard->findChild<SketchCanvas*>();
    CHECK(canvas && pad && canvas->nodeCount()==2 && canvas->edgeCount()==1);
    CHECK(canvas->setNodePosition("b",QPointF(340,60)));
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    if (QApplication::platformName() == "cocoa") {
        CHECK(until([&]{return gpu::controlStatistics(restored).surfaces > 0;}));
        const auto stats = gpu::controlStatistics(restored);
        CHECK(stats.backend == gpu::Backend::Metal && stats.fallbacks == 0 && stats.rasterTiles == 0);
        CHECK(gpu::statistics(*canvas).backend == gpu::Backend::Metal);
    }
#endif
    auto* surface=pad->findChild<QWidget*>("sketchSurface");
    CHECK(surface && until([&]{return surface->isVisible() && surface->width()>100;}));
    const auto draw=[surface](QEvent::Type type,QPointF pos) {
        QMouseEvent e(type,pos,surface->mapToGlobal(pos),Qt::LeftButton,
            type==QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(surface,&e);
    };
    draw(QEvent::MouseButtonPress,{15,30}); draw(QEvent::MouseButtonRelease,{70,90});
    CHECK(pad->strokeCount()==1);
    pad->undo(); CHECK(pad->isEmpty()); pad->redo(); CHECK(!pad->isEmpty());
    auto* capture=pad->findChild<Button*>("captureSketch");
    CHECK(capture && capture->isEnabled()); capture->click();
    CHECK(imported->findChild<QWidget*>("artifactContextChip"));
    const auto controls=graphCard->controlState();
    CHECK(!controls.isEmpty());
    InlineArtifact restoredCard;
    restoredCard.setResult(graphCard->result());
    restoredCard.restoreControlState(controls);
    CHECK(restoredCard.findChild<SketchCanvas*>()->strokeCount()==1);
    const auto* moved=restoredCard.findChild<Canvas*>()->graph().node("b");
    CHECK(moved && moved->position==QPointF(340,60));
    qInfo()<<"PASS: FTL graph, edits, drawing, explicit add to chat, state restoration";
    return 0;
}
}

int main(int argc,char** argv) {
    const bool metal = argc == 2 && qstrcmp(argv[1], "--metal") == 0;
    if (!metal) qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    if (metal) CHECK(gpu::install());
#else
    CHECK(!metal);
#endif
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    const QDir root(QDir(sandbox.path()).canonicalPath());
    qputenv("WERK_WIDGET_DIR",sandbox.filePath("widgets").toUtf8());
    qputenv("WERK_MODEL_SETTINGS",root.filePath("models.json").toUtf8());
    qputenv("WERK_STATE_FILE",root.filePath("state.json").toUtf8());
    qputenv("WERK_ACP_CONFIG",root.filePath("profiles.json").toUtf8());
    qunsetenv("WERK_ACP_CWD"); // Werk prepares the isolated default next to state.json.
    qunsetenv("WERK_ACP_PROFILES");
    qputenv("ACP_BRIDGE_SCRIPTS",QJsonDocument(QJsonObject{{"codex",WERK_FIXTURE}}).toJson(QJsonDocument::Compact));
    QTimer::singleShot(0,&app,[&]{app.exit(exercise());});
    return app.exec();
}
