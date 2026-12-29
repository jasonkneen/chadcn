// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include <shadcn/werk_changes.hpp>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QStandardPaths>
#include <QUrl>
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
#include <QProcess>
#endif

namespace werkapp {
namespace {
QWidget* launcher(Shell& app) {
    auto p=page("New page","Open a tool or edit your own workspace document.",680);
    auto* filter=new Input;
    filter->setPlaceholderText("Find a tool…"); filter->setClearButtonEnabled(true);
    p.body->addWidget(filter);
    auto* card=new SettingsCard;
    for (const auto& d : destinations()) if (d.area==Area::Tab && d.id!="new-artifact") {
        auto* row=item(d.title,d.glyph,[id=d.id,&app]{app.go(id);});
        card->content().addWidget(row);
        QObject::connect(filter,&Input::textChanged,row,[row](const QString& term) {
            row->setVisible(row->text().contains(term.trimmed(),Qt::CaseInsensitive));
        });
    }
    p.body->addWidget(card); p.body->addStretch();
    return p.root;
}

void newFile(Shell& app) {
    if (!app.hasWorkspace()) {app.go("new-workspace"); return;}
    auto* d=dialog(&app,"New file","Enter a path relative to the workspace folder.");
    auto* name=new Input;
    name->setPlaceholderText("File name");
    auto* error=text({},13,true,QFont::Normal,true);
    d->content().addWidget(name); d->content().addWidget(error);
    d->footer().addWidget(button("Create",[=,&app] {
        const auto path=name->text().trimmed();
        if (app.documents.contains(path)) {error->setText("This file already exists.");return;}
        const auto problem=app.saveDocument(path,{},{});
        if (!problem.isEmpty()) {error->setText(problem);return;}
        d->accept(); app.go("file:"+path);
    },Variant::Default));
    d->open();
}

QWidget* explorer(Shell& app) {
    auto* root=new QWidget;
    auto* layout=column(root,0);
    auto* controls=new QWidget;
    auto* actions=row(controls,6,8);
    actions->addWidget(text(app.workspaceName(),14,false,QFont::Medium));
    actions->addStretch();
    actions->addWidget(button(app.hasWorkspace()?"New file":"Create workspace",[&app]{newFile(app);},Variant::Outline,"plus"));
    layout->addWidget(controls);
    layout->addWidget(studioPanel(app,"files"),1);
    return root;
}

QWidget* filePage(Shell& app,const QString& path) {
    auto* view=new FileViewer;
    const auto folder=app.workspaceId();
    QObject::connect(&app,&Shell::appearanceChanged,&view->editor(),&FileEditor::refreshCodeFont);
    QObject::connect(&view->editor(),&FileEditor::lineCommentRequested,view,[=,&app](int line,const QString& text) {
        if (app.workspaceId()!=folder) return;
        // Keep even a minified, single-line file out of the composer. Show exactly what is attached.
        const auto excerpt=text.size()>512 ? text.left(511)+"…" : text;
        auto* d=dialog(view,"Add a comment",path+":"+QString::number(line));
        auto* quote=new QuoteExcerpt;
        quote->setQuote(excerpt.isEmpty()?"(empty line)":excerpt,true);
        quote->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        d->content().addWidget(quote);
        auto* comment=new Textarea;
        comment->setObjectName("lineComment");
        comment->setAccessibleName("Line comment");
        comment->setPlaceholderText("Write a comment…");
        comment->setFixedHeight(84);
        d->content().addWidget(comment);
        d->footer().addWidget(button("Cancel",[d]{d->reject();}));
        auto* add=button("Add to chat",[d]{d->accept();},Variant::Default,"messages");
        add->setObjectName("addCommentToChat");
        add->setEnabled(false);
        d->footer().addWidget(add);
        QObject::connect(comment,&Textarea::textChanged,add,[=] {
            add->setEnabled(!comment->toPlainText().trimmed().isEmpty());
        });
        QObject::connect(d,&QDialog::accepted,view,[=,&app] {
            const auto note=comment->toPlainText().trimmed();
            if (app.workspaceId()==folder && !note.isEmpty()) app.addFileComment(path,line,excerpt,note);
        });
        d->open();
        comment->setFocus();
    });
    auto load=[view,path,&app,folder] {
        if (app.workspaceId()!=folder) return;
        QString problem;
        const auto contents=app.readDocument(path,&problem);
        if (!problem.isEmpty()) { view->setNotice(path,problem); return; }
        view->setText(path,contents,true);
        view->setProperty("diskText",contents);
        const auto draftKey="fileDraft/"+folder+"/"+path;
        const auto draft=app.preferences.value(draftKey).toMap();
        if (draft.contains("content")) {
            view->editor().setPlainText(draft.value("content").toString());
            view->setProperty("diskText",draft.value("base").toString());
            if (draft.value("base").toString()!=contents)
                app.notify("File changed on disk", "Copy your unsaved draft or reload the file.");
        }
    };
    load();
    const auto key="fileDraft/"+folder+"/"+path;
    QObject::connect(&view->editor(),&FileEditor::textChanged,view,[=,&app] {
        if (view->editor().isReadOnly()) return;
        const auto contents=view->editor().toPlainText();
        if (contents==view->editor().savedText()) app.preferences.remove(key);
        else app.preferences[key]=QVariantMap{{"content",contents},{"base",view->property("diskText")}};
        app.scheduleSave();
    });
    QObject::connect(view,&FileViewer::saveRequested,view,[=,&app](const QString&,const QString& value) {
        if (app.workspaceId()!=folder) return;
        const auto old=view->property("diskText").toString();
        auto text=value;
        if (old.contains("\r\n")) text.replace("\n","\r\n");
        const auto error=app.saveDocument(path,text,old);
        if (!error.isEmpty()) {app.notify("Could not save "+path,error);return;}
        view->setProperty("diskText",text);
        view->editor().markSaved(value);
        app.preferences.remove(key); app.scheduleSave();
        app.notify("File saved",path);
    });
    QObject::connect(view,&FileViewer::reloadRequested,view,[=,&app] {
        auto reload=[=,&app] { app.preferences.remove(key); app.scheduleSave(); load(); };
        if (!view->editor().isDirty()) return reload();
        auto* d=new AlertDialog(view);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->setTitle("Discard your edits and reload?"); d->setDescription(path);
        d->actionButton().setText("Reload");
        QObject::connect(d,&QDialog::accepted,view,reload); d->open();
    });
    QObject::connect(&view->fileLink(),&FileLink::actionRequested,view,[&app,path](const QString& action) {
        if (action=="copy") QApplication::clipboard()->setText(path);
        else if (action=="reveal") app.showPanel("files");
    });
    return view;
}

QWidget* document(Shell& app,bool preview) {
    auto* root=new QWidget;
    auto* layout=column(root,0);
    auto* head=new PanelHeader;
    head->setTitle(preview ? "Document preview" : "Document");
    layout->addWidget(head);
    const auto key="document/"+app.workspaceId();
    auto* doc=new DocumentEditor;
    doc->setObjectName(preview ? "documentPreview" : "workspaceDocument");
    doc->setReadOnly(preview);
    doc->setMarkdown(app.preferences.value(key).toString());
    auto* find=new FindBar;
    find->attach(*doc->prose()); find->hide(); layout->addWidget(find);
    head->actions().addWidget(action("Find","search",[find]{find->open();}));
    head->actions().addWidget(action("Comments","messages",[&app]{app.go("comments");}));
    head->actions().addWidget(action("Save Markdown as…","arrow-down",[doc]{
        QFileDialog::saveFileContent(doc->markdown().toUtf8(),"document.md");
    }));
    head->actions().addWidget(button(preview ? "Edit" : "Preview",[&app,preview]{app.go(preview ? "document" : "artifact");}));
    if (preview) {
        QObject::connect(&app,&Shell::preferencesChanged,doc,[=,&app] {
            const auto content=app.preferences.value(key).toString();
            if (doc->markdown()!=content) doc->setMarkdown(content);
        });
    } else {
        doc->prose()->setPlaceholderText("Write your document or type / to insert a block…");
        QObject::connect(doc,&DocumentEditor::markdownChanged,doc,[key,&app](const QString& markdown) {
            app.preferences[key]=markdown; app.scheduleSave(); emit app.preferencesChanged();
        });
        QObject::connect(doc,&DocumentEditor::saveRequested,doc,[key,&app](const QString& markdown) {
            app.preferences[key]=markdown; app.saveState();
        });
        auto insert=[doc,&app](const QImage& img) {
            if (img.isNull()) return;
            QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
            if (!img.save(&buffer,"PNG") || bytes.size()>1024*1024) {
                app.notify("Choose a smaller image", "Embedded images can be up to 1 MiB."); return;
            }
            doc->insertImage("data:image/png;base64,"+QString::fromLatin1(bytes.toBase64()),"Image",img);
        };
        QObject::connect(doc,&DocumentEditor::imagePasted,doc,insert);
        QObject::connect(doc,&DocumentEditor::imageRequested,doc,[doc,insert]{
            QFileDialog::getOpenFileContent("Images (*.png *.jpg *.jpeg *.webp)",[owner=QPointer(doc),insert](const QString&,const QByteArray& data){
                if (owner) insert(QImage::fromData(data));
            });
        });
    }
    layout->addWidget(doc,1);
    return root;
}

QWidget* comments(Shell& app) {
    auto p=page("Comments","Notes on the workspace document. Choose Use in draft to share a comment.");
    const auto key="comments/"+app.workspaceId();
    auto* field=new Textarea;
    field->setFixedHeight(94); field->setPlaceholderText("Add a comment…");
    p.body->addWidget(field);
    auto* list=new QWidget;
    auto* rows=column(list,8);
    auto refresh=[&app,key,rows] {
        while (auto* c=rows->takeAt(0)) { c->widget()->hide(); c->widget()->deleteLater(); delete c; }
        const auto notes=app.preferences.value(key).toStringList();
        for (int i=0;i<notes.size();++i) {
            auto* card=new SettingsCard;
            auto& r=card->addRow(notes.at(i));
            r.addControl(*action("Use in draft","messages",[&app,note=notes.at(i)]{app.startThread(note);}));
            r.addControl(*action("Remove","x",[&app,key,i] {
                auto updated=app.preferences.value(key).toStringList();
                if (i<updated.size()) updated.removeAt(i);
                app.preferences[key]=updated; app.scheduleSave(); emit app.preferencesChanged();
            }));
            rows->addWidget(card);
        }
    };
    auto* submit=button("Add comment",[&app,field,key] {
        auto notes=app.preferences.value(key).toStringList();
        const auto value=field->toPlainText().trimmed(); if (value.isEmpty()) return;
        notes.append(value); app.preferences[key]=notes; field->clear(); app.scheduleSave(); emit app.preferencesChanged();
    },Variant::Default);
    p.body->addWidget(submit,0,Qt::AlignRight);
    p.body->addWidget(list); p.body->addStretch();
    p.header->actions().addWidget(button("Document",[&app]{app.go("document");}));
    QObject::connect(&app,&Shell::preferencesChanged,list,refresh); refresh();
    return p.root;
}

QWidget* imagePage(Shell& app) {
    auto* root=new QWidget;
    auto* layout=column(root,0);
    auto* head=new PanelHeader;
    head->setTitle("Image preview"); layout->addWidget(head);
    auto* image=new ImageViewer;
    layout->addWidget(image,1);
    head->actions().addWidget(button("Open image…",[image,&app]{
        QFileDialog::getOpenFileContent("Images (*.png *.jpg *.jpeg *.webp *.gif)",[owner=QPointer(image),&app](const QString& path,const QByteArray& data) {
            if (!owner || path.isEmpty()) return;
            const auto pixels=QImage::fromData(data);
            if (pixels.isNull()) { app.notify("Cannot read this image"); return; }
            owner->setImage(QFileInfo(path).fileName(),pixels);
        });
    },Variant::Outline,"folder-open"));
    QObject::connect(image,&ImageViewer::copyRequested,image,[](const QImage& pixels){ QApplication::clipboard()->setImage(pixels); });
    QObject::connect(image,&ImageViewer::saveRequested,image,[](const QString& name,const QImage& pixels){
        QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
        if (pixels.save(&buffer,"PNG")) QFileDialog::saveFileContent(bytes,QFileInfo(name).completeBaseName()+".png");
    });
    return root;
}
QWidget* terminal(Shell& app) {
#ifdef Q_OS_MACOS
    if (QApplication::platformName()=="cocoa") return terminalPage(app);
#endif
    auto p=page("Terminal",app.workspaceFolder(),680);
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
    if (app.workspaceFolder().isEmpty()) p.body->addWidget(button("Choose workspace folder",[&app]{app.go("new-workspace");}));
    else p.body->addWidget(button("Open system terminal",[&app]{
        const auto folder=app.workspaceFolder();
        if (!QFileInfo(folder).isDir()) {app.notify("Workspace folder unavailable");return;}
#ifdef Q_OS_MACOS
        const bool started=QProcess::startDetached("/usr/bin/open",{"-a","Terminal",folder});
#elif defined(Q_OS_WIN)
        const bool started=QProcess::startDetached("cmd.exe",{},folder);
#else
        const bool started=QProcess::startDetached("x-terminal-emulator",{},folder);
#endif
        if (!started) app.notify("Could not open a terminal",folder);
    },Variant::Default,"terminal"));
#else
    p.body->addWidget(text("Use the desktop app to open a terminal in the workspace folder.",13,true,QFont::Normal,true));
#endif
    p.body->addStretch(); return p.root;
}
} // namespace

#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
QWidget* Shell::diffPage(const QString& path) {
    auto* page = new QWidget;
    auto* body = column(page, 6, 10);
    auto* controls = row(nullptr);
    auto* title = text(path, 13, false, QFont::Medium);
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    title->setToolTip(path.toHtmlEscaped());
    auto* stats = new DiffStat;
    stats->setCompact(true);
    auto* layout = new DiffLayout;
    auto* editor = button("Open in editor", [this,path] { go("file:" + path); });
    editor->setObjectName("openDiffEditor");
    controls->addWidget(title, 1);
    controls->addWidget(stats);
    controls->addWidget(layout);
    controls->addWidget(editor);
    body->addLayout(controls);
    auto* note = text({}, 12, true, QFont::Normal, true);
    note->setObjectName("diffStatus");
    body->addWidget(note);
    auto* viewer = new DiffViewer;
    viewer->setObjectName("fileDiff");
    viewer->setContextLines(3);
    body->addWidget(viewer, 1);
    connect(layout, &DiffLayout::modeChanged, viewer, &DiffViewer::setMode);
    connect(viewer, &DiffViewer::diffChanged, stats, &DiffStat::setCounts);
    const auto reload = [=,this] {
        const auto change = changeTargets_.value(path);
        QString before, after;
        const auto error = readChange(path, before, after);
        editor->setEnabled(documents.contains(path) && !change.status.contains('D'));
        viewer->setVisible(error.isEmpty());
        stats->setVisible(error.isEmpty());
        layout->setEnabled(error.isEmpty());
        if (!error.isEmpty()) {
            note->setText(error);
            return;
        }
        viewer->setDiff(before, after);
        const auto& status = change.status;
        QString description;
        if (!change.source.isEmpty()) description = change.source + " → " + path + " · ";
        if (status == "??") description += "Untracked file";
        else if (status == "D " || status == " D") description += "Deleted file";
        else if (status == "A ") description += "Staged addition";
        else if (status.endsWith(' ')) description += "HEAD → Staged";
        else description += "HEAD → Working copy";
        if (!viewer->changeCount()) description += " · No text changes";
        note->setText(description);
    };
    controls->addWidget(action("Refresh diff", "retry", reload));
    connect(this, &Shell::diffRequested, page, [path,reload](const QString& target) {
        if (path == target) reload();
    });
    connect(this, &Shell::filesChanged, page, [page,reload] { if (page->isVisible()) reload(); });
    return page;
}
#endif

QWidget* studioPage(Shell& app,const QString& id) {
    if (id=="new-artifact") return launcher(app);
    if (id=="document" || id=="artifact") return document(app,id=="artifact");
    if (id=="comments") return comments(app);
    if (id=="image") return imagePage(app);
    if (id=="explorer") return explorer(app);
    if (id=="changes") return studioPanel(app,"changes");
    if (id=="terminal") return terminal(app);
    return filePage(app,id.mid(5));
}
} // namespace werkapp
