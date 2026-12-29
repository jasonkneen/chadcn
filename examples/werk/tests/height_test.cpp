// SPDX-License-Identifier: MIT
#include "../shell.hpp"
#include <QApplication>
#include <QGraphicsView>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextDocument>

using namespace werkapp;
#define CHECK(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << shell.current() << shell.size() << #expr; return 1; } } while (false)

static void settle() {
    for (int i=0; i<10; ++i) QApplication::processEvents();
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    qputenv("WERK_MODEL_SETTINGS",sandbox.filePath("models.json").toUtf8());
    qunsetenv("WERK_ACP_CWD");
    Shell shell("new-thread",{},true);
    shell.show();
    const auto data=QStringLiteral(R"({"format":"werk-thread-1","title":"Height check","turns":[{"prompt":"Question","reply":"A short response."},{"prompt":"Follow-up","reply":"A longer response with several words which will wrap at a narrow width."}]})");
    CHECK(shell.importThread(data).isEmpty());
    const auto id=shell.activeThread();
    settle();
    auto* chat=shell.findChild<QWidget*>("screen-"+id);
    auto* scroll=chat->findChild<ScrollArea*>("pageViewport");
    auto* page=scroll->widget();
    const auto replies=chat->findChildren<AssistantMessage*>();
    CHECK(replies.size()==2);
    auto* marker=chat->findChild<Checkpoint*>("nextSessionMarker");
    CHECK(marker && marker->isVisible());
    CHECK(marker->contentsMargins().top()>=12);
    bool hasIcon = false, hasCaption = false;
    for (auto* label : marker->findChildren<QLabel*>()) {
        if (!label->isVisible()) continue;
        if (!label->pixmap().isNull()) hasIcon = true;
        if (label->text()==marker->label()) {
            hasCaption = true;
            CHECK(label->font().pixelSize()<replies.first()->font().pixelSize());
            CHECK(label->palette().color(QPalette::WindowText).alpha()<255);
        }
    }
    CHECK(hasIcon && hasCaption);
    for (auto* button : marker->findChildren<Button*>()) CHECK(button->isHidden());
    // Expanding a reply and then shrinking it must also update the scroll range.
    const auto original=replies.last()->text();
    shell.go("image");
    settle();
    auto* chart=shell.findChild<QWidget*>("screen-image")->findChild<ImageViewer*>();
    CHECK(chart);
    QImage testImage(1280,680,QImage::Format_RGB32); testImage.fill(Qt::blue);
    chart->setImage("image.png",testImage);
    auto* view=chart->findChild<QGraphicsView*>();
    auto* preview=view->viewport();
    for (int width : {1380,390,1380}) {
        for (int height : {860,1350,560}) {
            shell.resize(width,height);
            shell.go(id);
            settle();
            for (auto* reply : replies) CHECK(reply->height()==reply->heightForWidth(reply->width()));
            auto* intro=replies.first()->findChild<QLabel*>();
            for (auto* label : replies.first()->findChildren<QLabel*>()) if (label->isVisible()) intro=label;
            CHECK(intro && intro->height()==replies.first()->height());
            const int natural=page->heightForWidth(page->width());
            CHECK(scroll->verticalScrollBar()->maximum()==std::max(0,natural-scroll->viewport()->height()));
            if (height==860) {
                replies.last()->appendText(QString("\n\nAn additional paragraph in a streamed response.").repeated(20));
                settle();
                CHECK(scroll->verticalScrollBar()->maximum()>0);
                replies.last()->setMarkdown(original);
                settle();
                CHECK(page->height()==std::max(natural,scroll->viewport()->height()));
            }
            shell.go("image");
            settle();
            const auto image=chart->image().size();
            CHECK(chart->zoom()*image.width()<=preview->width()+1);
            CHECK(chart->zoom()*image.height()<=preview->height()+1);
        }
    }
    chart->setZoom(2);
    settle();
    CHECK(view->horizontalScrollBar()->isVisible() && view->verticalScrollBar()->isVisible());
    chart->fitToView();
    settle();
    CHECK(!view->horizontalScrollBar()->isVisible() && !view->verticalScrollBar()->isVisible());
    shell.go(id);
    shell.resize(1380,1200);
    settle();
    auto* bubble=chat->findChild<EditableUserMessage*>();
    CHECK(bubble && bubble->height()==bubble->heightForWidth(bubble->width()));
    // Check actual formatted runs: a QLabel can have the right font while
    // its cached HTML still forces the previous size on every paragraph.
    const auto matches=[](QWidget* owner,const QString& word,const QString& family,int pixels) {
        for (auto* label : owner->findChildren<QLabel*>()) {
            if (label->textFormat()!=Qt::RichText) continue;
            QTextDocument doc;
            doc.setDefaultFont(label->font());
            doc.setHtml(label->text());
            const auto cursor=doc.find(word);
            if (cursor.isNull()) continue;
            const auto font=cursor.charFormat().font().resolve(doc.defaultFont());
            if (font.pixelSize()==pixels && font.family()==family) return true;
            qWarning()<<word<<"expected"<<family<<pixels<<"got"<<font.family()<<font.pixelSize()
                      <<"owner"<<owner->font()<<"label"<<label->font()<<"body"<<label->text().section("<body",1).left(160);
        }
        return false;
    };
    auto* answer=replies.last();
    answer->setMarkdown("## Heading\n\nParagraph with **emphasis**.\n\n- A list and `path.cpp`\n- **Modified** files\n\n```js\nlet a = 1;\n```");
    settle();
    CHECK(matches(answer,"list","Geist",13));
    CHECK(matches(answer,"Modified","Geist",13));
    auto* code=answer->findChild<CodeBlockContent*>();
    CHECK(code);
    auto* thought=new Reasoning(chat);
    thought->setReasoningText("Thinking about `source.hpp`");
    auto* tool=new ToolCall("Tool",chat);
    tool->setPartState(ai::ToolUIPartState::OutputAvailable);
    shell.go("settings");
    shell.setTypography("Inter",18,"JetBrains Mono",16);
    shell.go(id); settle();
    CHECK(matches(answer,"Paragraph","Inter",18));
    CHECK(matches(answer,"emphasis","Inter",18));
    CHECK(matches(answer,"list","Inter",17));
    CHECK(matches(answer,"Modified","Inter",17));
    CHECK(matches(thought,"Thinking","Inter",18));
    CHECK(tool->findChild<TraceTitle*>()->font().pixelSize()==18);
    CHECK(tool->findChild<TraceDescription*>()->font().pixelSize()==18);
    for (auto* label : bubble->findChildren<QLabel*>())
        if (label->text()=="Question") CHECK(label->font().pixelSize()==18);
    CHECK(matches(answer,"Heading","Inter",31));
    CHECK(matches(answer,"path.cpp","JetBrains Mono",15));
    CHECK(matches(thought,"source.hpp","JetBrains Mono",16));
    CHECK(code->font().pixelSize()==16 && code->font().family()=="JetBrains Mono");
    CHECK(chat->findChild<PromptInput*>()->editor().font().pixelSize()==18);
    auto* model=chat->findChild<Button*>("composerModel");
    auto* workspace=chat->findChild<WorkspaceLine*>();
    CHECK(model && workspace);
    // A compact button size can reduce its painted label even at the right QFont.
    const auto regular=[](Button* button) {
        return button->font().pixelSize()==18 && button->font().family()=="Inter" &&
               button_metrics(button->buttonSize()).fontSize==14;
    };
    CHECK(regular(model));
    for (auto* button : workspace->findChildren<Button*>(QString{},Qt::FindDirectChildrenOnly))
        if (!button->text().isEmpty()) CHECK(regular(button));
    shell.setTypography("Inter",18,"JetBrains Mono",21); settle();
    CHECK(matches(answer,"path.cpp","JetBrains Mono",15));
    CHECK(matches(thought,"source.hpp","JetBrains Mono",21));
    CHECK(code==answer->findChild<CodeBlockContent*>() && code->font().pixelSize()==21);
    answer->appendText("\n\nStreamed with `next.cpp`."); settle();
    CHECK(matches(answer,"Streamed","Inter",18));
    CHECK(matches(answer,"next.cpp","JetBrains Mono",21));
    CHECK(answer->height()==answer->heightForWidth(answer->width()));
    qInfo() << "PASS: checkpoint spacing, compact lists, live Markdown, inline and fenced code, reasoning and composer typography";

    auto* input=chat->findChild<PromptInput*>("werkPrompt");
    auto* slash=chat->findChild<SkillPicker*>("werkSlashCommands");
    CHECK(input && slash);
    auto& editor=input->editor();
    editor.setFocus(); settle();
    const auto press=[&editor](int key) {
        QKeyEvent event(QEvent::KeyPress,key,Qt::NoModifier);
        QApplication::sendEvent(&editor,&event);
        settle();
    };
    editor.insertPlainText("/"); settle();
    CHECK(slash->isVisible() && editor.hasFocus());
    press(Qt::Key_Escape);
    CHECK(!slash->isVisible() && input->text()=="/" && shell.current()==id);
    editor.clear(); editor.insertPlainText("/cpp"); settle();
    CHECK(slash->isVisible() && slash->currentId()=="cpp");
    press(Qt::Key_Return);
    CHECK(!slash->isVisible() && input->text()=="/cpp " && shell.current()==id);
    shell.preferences["skills"]=QVariantMap{{"summarize","Summarize these notes."}};
    emit shell.preferencesChanged();
    editor.clear(); editor.insertPlainText("Please /summar"); settle();
    CHECK(slash->isVisible() && slash->currentId()=="skill:summarize");
    press(Qt::Key_Tab);
    CHECK(!slash->isVisible() && input->text()=="Please Summarize these notes.");
    editor.clear(); editor.insertPlainText("/usage"); settle();
    CHECK(slash->isVisible() && slash->currentId()=="open:usage");
    press(Qt::Key_Return);
    CHECK(shell.current()=="usage" && input->text().isEmpty());
    CHECK(shell.thread(id).turns.size()==2);
    qInfo() << "PASS: slash commands, skills, dismissal and selection without submission";
}
