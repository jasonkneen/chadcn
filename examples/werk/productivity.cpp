// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include <QSignalBlocker>
#include <QUuid>
#include <algorithm>

namespace werkapp {
namespace {
using Status = WerkTask::Status;
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

// A workspace owns one ordered list. The board is a projection of that list,
// not a second set of records. Moving a card updates the same task as the list.
QVariantMap serialize(const WerkTask& task) {
    QVariantList steps;
    for (const auto& step : task.checklist)
        steps.append(QVariantMap{{"id",step.id},{"text",step.text},{"done",step.done}});
    return {{"id",task.id},{"title",task.title},{"notes",task.notes},{"status",int(task.status)},
            {"stage",task.stageId},{"date",task.plannedFor.toString(Qt::ISODate)},
            {"steps",steps},{"assignee",task.assignee},{"thread",task.threadId},{"dismissed",task.dismissed}};
}
WerkTask deserialize(const QVariantMap& row) {
    WerkTask t;
    t.id=row.value("id").toString(); t.title=row.value("title").toString();
    t.notes=row.value("notes").toString(); t.stageId=row.value("stage").toString();
    t.assignee=row.value("assignee").toString(); t.threadId=row.value("thread").toString();
    t.dismissed=row.value("dismissed").toBool();
    t.plannedFor=QDate::fromString(row.value("date").toString(),Qt::ISODate);
    t.status=Status(std::clamp(row.value("status").toInt(),0,int(Status::Done)));
    for (const auto& v : row.value("steps").toList()) {
        const auto step=v.toMap();
        t.checklist.append({step.value("id").toString(),step.value("text").toString(),step.value("done").toBool()});
    }
    return t;
}

class Tasks final : public QObject {
public:
    Shell& app;
    QString key;
    QList<WerkTask> all;
    QTimer changed;
    Tasks(Shell& owner, const QString& name) : QObject(&owner), app(owner), key(name) {
        changed.setSingleShot(true);
        for (const auto& v : app.preferences.value(key).toList()) {
            auto task=deserialize(v.toMap());
            if (!task.id.isEmpty() && !task.title.isEmpty()) all.append(task);
        }
    }
    void publish() {
        QVariantList rows;
        for (const auto& t : std::as_const(all)) rows.append(serialize(t));
        app.preferences[key]=rows;
        app.scheduleSave();
        changed.start(0);
    }
    void save(WerkTask t) {
        if (t.status==Status::Done) t.stageId="done";
        else if (t.stageId=="done" || t.stageId.isEmpty()) t.stageId="todo";
        for (auto& old : all) if (old.id==t.id) { old=t; publish(); return; }
        all.append(t);
        publish();
    }
    void openThread(WerkTask task) {
        if (!app.thread(task.threadId).id.isEmpty()) return app.go(task.threadId);
        app.startThread((task.title+"\n\n"+task.notes).trimmed());
        task.threadId=app.activeThread();
        if (!task.threadId.isEmpty()) save(task);
    }
};
Tasks& tasksFor(Shell& app) {
    const auto key="tasks/"+app.workspaceId();
    for (auto* child : app.children()) if (auto* tasks=dynamic_cast<Tasks*>(child); tasks && tasks->key==key) return *tasks;
    return *new Tasks(app,key);
}

class TaskSheet final : public Sheet {
public:
    explicit TaskSheet(QWidget* owner) : Sheet(Side::Right,owner) {
        setAttribute(Qt::WA_DeleteOnClose);
        setContentWidth(420); setCloseButtonVisible(false);
        content().addWidget(editor,1);
        connect(editor,&TaskDetailPanel::closeRequested,this,&QDialog::accept);
    }
    void reject() override { editor->requestClose(); }
    TaskDetailPanel* editor=new TaskDetailPanel;
};
void editTask(Tasks& data,WerkTask task) {
    auto* sheet=new TaskSheet(&data.app);
    auto* editor=sheet->editor;
    task.workspace=data.app.workspaceName();
    if (!task.workspace.isEmpty()) editor->setWorkspaces({task.workspace});
    editor->setTask(task);
    QObject::connect(editor,&TaskDetailPanel::saveRequested,sheet,[=,&data](const WerkTask& t) {
        data.save(t); editor->finishSave();
        if (t.dismissed) sheet->accept();
    });
    QObject::connect(editor,&TaskDetailPanel::deleteRequested,sheet,[=,&data](const QString& id) {
        auto* d=new AlertDialog(sheet);
        d->setAttribute(Qt::WA_DeleteOnClose); d->setTitle("Delete task?"); d->setDescription(editor->task().title);
        d->actionButton().setText("Delete");
        QObject::connect(d,&QDialog::accepted,sheet,[=,&data] {
            data.all.removeIf([&](const WerkTask& t){return t.id==id;}); data.publish(); sheet->accept();
        });
        d->open();
    });
    auto open=[=,&data] { const auto selected=editor->draft(); sheet->accept(); data.openThread(selected); };
    QObject::connect(editor,&TaskDetailPanel::openThreadRequested,sheet,open);
    QObject::connect(editor,&TaskDetailPanel::startThreadRequested,sheet,open);
    sheet->open();
}
void newTask(Tasks& data,const QString& view) {
    auto* d=dialog(&data.app,"New task",data.app.workspaceName());
    auto* title=new Input;
    title->setObjectName("taskTitle"); title->setPlaceholderText("What needs doing?");
    auto* notes=new Textarea;
    notes->setPlaceholderText("Notes or context…"); notes->setFixedHeight(96);
    auto* date=new DatePicker;
    const auto today=QDate::currentDate();
    if (view=="tasks" || view=="week") date->setDate(today);
    else if (view=="tomorrow") date->setDate(today.addDays(1));
    else if (view=="last-week") date->setDate(today.addDays(-1));
    d->content().addWidget(title); d->content().addWidget(notes);
    auto* fields=new SettingsCard;
    fields->addRow("Planned for").addControl(*date); d->content().addWidget(fields);
    auto* add=button("Add task",[=,&data] {
        if (title->text().trimmed().isEmpty()) return;
        WerkTask task{newId(),title->text().trimmed(),"todo"};
        task.plannedFor=date->date(); task.notes=notes->toPlainText().trimmed();
        data.save(task); d->accept();
    },Variant::Default);
    add->setObjectName("saveTask"); add->setEnabled(false);
    QObject::connect(title,&Input::textChanged,add,[add](const QString& s){add->setEnabled(!s.trimmed().isEmpty());});
    QObject::connect(title,&Input::returnPressed,add,&Button::click);
    d->footer().addWidget(button("Cancel",[d]{d->reject();},Variant::Ghost)); d->footer().addWidget(add);
    d->open(); title->setFocus();
}

QWidget* board(Tasks& data) {
    auto* root=new QWidget;
    auto* layout=column(root,12,14);
    auto* header=new PageHeader;
    header->setTitle("Board"); header->setDescription(data.app.workspaceName());
    auto* cards=new KanbanBoard;
    cards->setStages({{"todo","To do"},{"progress","In progress"},{"review","Review"},{"done","Done",false,true}});
    header->actions().addWidget(button("New task",[&data]{newTask(data,"board");},Variant::Default,"plus"));
    layout->addWidget(header); layout->addWidget(cards,1);
    auto refresh=[cards,&data] {
        QList<WerkTask> rows;
        for (const auto& t : std::as_const(data.all)) if (!t.dismissed && !t.stageId.isEmpty()) rows << t;
        if (cards->tasks()==rows) return;
        QSignalBlocker block(cards); cards->setTasks(rows);
    };
    QObject::connect(&data.changed,&QTimer::timeout,cards,refresh);
    QObject::connect(cards,&KanbanBoard::taskActivated,cards,[cards,&data](const QString& id){
        if (auto* card=cards->card(id)) editTask(data,card->task());
    });
    QObject::connect(cards,&KanbanBoard::taskRemoved,cards,[&data](const QString& id){
        for (auto& t : data.all) if (t.id==id) t.stageId.clear();
    });
    QObject::connect(cards,&KanbanBoard::tasksChanged,cards,[cards,&data] {
        data.all.removeIf([cards](const WerkTask& t){return cards->card(t.id)!=nullptr;});
        data.all.append(cards->tasks()); data.publish();
    });
    refresh();
    return root;
}

void clearRows(QVBoxLayout* rows) {
    while (auto* child=rows->takeAt(0)) {
        if (auto* w=child->widget()) { w->hide(); w->deleteLater(); }
        delete child;
    }
}
bool inView(const WerkTask& t,const QString& view) {
    const auto today=QDate::currentDate();
    const auto day=t.plannedFor;
    if (view=="tasks") return day==today || t.status==Status::Waiting;
    if (view=="tomorrow") return day==today.addDays(1);
    if (view=="week") return day>=today && day<today.addDays(7);
    if (view=="last-week") return day>=today.addDays(-7) && day<today;
    if (view=="nodate") return !day.isValid();
    return true;
}
QWidget* taskList(Tasks& data,const Destination& dest) {
    auto p=page(dest.title,data.app.workspaceName());
    settingsHeader(p.header);
    auto* add=button("New task",[&data,id=dest.id]{newTask(data,id);},Variant::Default,"plus");
    add->setObjectName("newTask"); p.header->actions().addWidget(add);
    auto* search=new Input;
    search->setPlaceholderText("Search tasks…"); search->setClearButtonEnabled(true);
    p.body->addWidget(search);
    auto* tabs=new PanelSubTabs;
    tabs->addTab("open","Open"); tabs->addTab("done","Completed"); tabs->addTab("dismissed","Dismissed");
    tabs->setCompact(true); p.body->addWidget(tabs);
    auto* list=new QWidget;
    auto* rows=column(list,6);
    p.body->addWidget(list); p.body->addStretch();
    auto render=[=,&data] {
        clearRows(rows);
        const auto filter=tabs->currentValue();
        for (const auto& task : std::as_const(data.all)) {
            if (!inView(task,dest.id) || !(task.title+" "+task.notes).contains(search->text(),Qt::CaseInsensitive)) continue;
            const bool done=task.status==Status::Done;
            if (filter!=(task.dismissed ? "dismissed" : done ? "done" : "open")) continue;
            auto* card=new SettingsCard;
            auto* entry=new QWidget;
            auto* fields=row(entry,4,6);
            auto* check=new Checkbox;
            check->setChecked(done); check->setAccessibleName("Complete "+task.title);
            QObject::connect(check,&Checkbox::clicked,check,[&data,t=task](bool checked) mutable {
                t.status=checked ? Status::Done : Status::InStage; data.save(t);
            });
            fields->addWidget(check);
            fields->addWidget(item(task.title,{},[&data,task]{editTask(data,task);},task.plannedFor.toString("MMM d")),1);
            if (task.dismissed) fields->addWidget(button("Restore",[&data,t=task]() mutable {t.dismissed=false;data.save(t);},Variant::Ghost));
            else if (task.stageId.isEmpty()) fields->addWidget(button("Add to board",[&data,task]{data.save(task);},Variant::Ghost));
            else fields->addWidget(action("Open thread or create draft","messages",[&data,task]{data.openThread(task);}));
            card->content().addWidget(entry); rows->addWidget(card);
        }
        if (!rows->count()) rows->addWidget(text("No matching tasks",13,true));
    };
    QObject::connect(&data.changed,&QTimer::timeout,list,render);
    QObject::connect(search,&Input::textChanged,list,render);
    QObject::connect(tabs,&PanelSubTabs::currentChanged,list,render);
    render(); return p.root;
}

QWidget* memory(Shell& app,const QString& id) {
    const QString key=id=="memory-workspace" ? id+"/"+app.workspaceId() : id;
    const auto title=id=="memory-personal" ? QString("Personal") : id=="memory-apps" ? QString("Apps") : app.workspaceName();
    auto p=page(title,"Local notes. Start a draft to share a note with a model.");
    settingsHeader(p.header);
    auto* list=new QWidget;
    auto* rows=column(list,8);
    p.body->addWidget(list); p.body->addStretch();
    auto edit=[&app,key](const QString& noteId) {
        auto* d=dialog(&app,noteId.isEmpty() ? "Add memory" : "Edit memory");
        auto* field=new Textarea;
        field->setObjectName("memoryText"); field->setMinimumHeight(110);
        field->setPlainText(app.preferences.value(key).toMap().value(noteId).toString());
        d->content().addWidget(field);
        auto save=[=,&app](bool remove) {
            auto notes=app.preferences.value(key).toMap();
            if (remove) notes.remove(noteId);
            else {
                if (field->toPlainText().trimmed().isEmpty()) return;
                notes.insert(noteId.isEmpty() ? newId() : noteId,field->toPlainText().trimmed());
            }
            app.preferences[key]=notes; app.scheduleSave(); emit app.preferencesChanged(); d->accept();
        };
        if (!noteId.isEmpty()) d->footer().addWidget(button("Delete",[save]{save(true);},Variant::Destructive));
        d->footer().addWidget(button("Save",[save]{save(false);},Variant::Default));
        d->open();
    };
    p.header->actions().addWidget(button("Add memory",[edit]{edit({});},Variant::Default,"plus"));
    auto render=[=,&app] {
        clearRows(rows);
        const auto notes=app.preferences.value(key).toMap();
        if (notes.isEmpty()) rows->addWidget(text("No notes saved yet.",13,true));
        for (auto it=notes.cbegin();it!=notes.cend();++it) {
            auto* card=new SettingsCard;
            auto& r=card->addRow(it.value().toString());
            r.addControl(*action("Edit","pencil",[edit,id=it.key()]{edit(id);}));
            r.addControl(*action("Use in new draft","messages",[&app,note=it.value().toString()]{app.startThread(note);}));
            rows->addWidget(card);
        }
    };
    QObject::connect(&app,&Shell::preferencesChanged,list,render);
    render(); return p.root;
}
QWidget* scratchpad(Shell& app,const QString& id) {
    if (id=="pad") {
        auto p=page("Notes",app.workspaceName());
        const auto key="scratchpad/"+app.workspaceId();
        auto* editor=new Textarea;
        editor->setObjectName("padText"); editor->setPlaceholderText("Write a note…");
        editor->setPlainText(app.preferences.value(key).toString()); editor->setMinimumHeight(230);
        p.body->addWidget(editor,1);
        QObject::connect(editor,&Textarea::textChanged,editor,[=,&app] {
            app.preferences[key]=editor->toPlainText(); app.scheduleSave();
        });
        p.header->actions().addWidget(button("Use in draft",[&app,editor] {app.startThread(editor->toPlainText());},Variant::Outline,"messages"));
        return p.root;
    }
    auto p=page(id=="ledger" ? "Threads" : "Activity",app.workspaceName());
    p.header->actions().addWidget(button("Open notes",[&app] { app.go("pad"); },Variant::Outline,"notebook"));
    auto* list=new QWidget;
    auto* rows=column(list,6); p.body->addWidget(list); p.body->addStretch();
    auto render=[=,&app] {
        clearRows(rows);
        for (const auto& thread : app.threads()) if (thread.workspace==app.workspaceId()) {
            if (id=="ledger") rows->addWidget(item(thread.title,"messages",[&app,key=thread.id]{app.go(key);},thread.age));
            else for (auto it=thread.turns.crbegin();it!=thread.turns.crend();++it) {
                rows->addWidget(item(it->prompt.simplified(),"messages",[&app,key=thread.id]{app.go(key);},
                                     it->created.toLocalTime().toString("MMM d · hh:mm")));
            }
        }
        if (!rows->count()) rows->addWidget(text("No thread activity yet.",13,true));
    };
    QObject::connect(&app,&Shell::threadsChanged,list,render);
    render(); return p.root;
}
} // namespace

QWidget* productivityPage(Shell& app,const QString& id) {
    if (id=="board") return board(tasksFor(app));
    if (id=="memory") {
        auto p=page("Overview","Keep personal, app or workspace notes on this device.");
        settingsHeader(p.header);
        for (const auto& d : destinations()) if (d.area==Area::Memory && d.id!=id) {
            if (d.id=="memory-workspace" && !app.hasWorkspace()) continue;
            p.body->addWidget(item(d.id=="memory-workspace" ? app.workspaceName() : d.title,d.glyph,[&app,key=d.id]{app.go(key);}));
        }
        p.body->addStretch(); return p.root;
    }
    for (const auto& d : destinations()) if (d.id==id) {
        if (d.area==Area::Tasks) return taskList(tasksFor(app),d);
        if (d.area==Area::Memory) return memory(app,id);
    }
    return scratchpad(app,id);
}
} // namespace werkapp
