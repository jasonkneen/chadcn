// SPDX-License-Identifier: MIT
#include <shadcn/workbench.hpp>

#include <shadcn/ai.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_editor.hpp>
#include <shadcn/werk_files.hpp>
#include <shadcn/werk_icons.hpp>

#include <QFormLayout>
#include <QJsonDocument>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>

#include <cmath>

namespace shadcn {
namespace {

bool scalar(const QJsonValue& value) {
    return value.isString() || value.isBool() || (value.isDouble() && std::isfinite(value.toDouble()));
}

QJsonValue number(const QString& text) {
    bool ok = false;
    const auto integer = text.toLongLong(&ok);
    if (ok) return integer;
    const auto decimal = text.toDouble(&ok);
    return ok && std::isfinite(decimal) ? QJsonValue(decimal) : QJsonValue();
}

void addField(QFormLayout* form, const QString& title, QWidget* editor) {
    auto* label = new Label(title, form->parentWidget());
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setMaximumWidth(108);
    label->setBuddy(editor);
    editor->setAccessibleName(title);
    form->addRow(label, editor);
}

Button* action(QWidget* parent, const QString& icon, const QString& text, bool iconOnly = false) {
    auto* button = new Button(iconOnly ? QString{} : text, parent);
    button->setButtonSize(iconOnly ? ButtonSize::IconSm : ButtonSize::Sm);
    button->setVariant(Variant::Ghost);
    button->setIcon(werkIcon(icon));
    button->setIconSize({14, 14});
    button->setAccessibleName(text);
    button->setToolTip(text);
    return button;
}

} // namespace

PropertyInspector::PropertyInspector(QWidget* parent)
    : QWidget(parent), picker_(new Select(this)), name_(new Input(this)),
      fields_(new QFormLayout), viewer_(new CodeEditor(this)) {
    setAccessibleName(tr("Node properties"));
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(8);
    picker_->setAccessibleName(tr("Inspect node"));
    picker_->setPlaceholderText(tr("Select a node"));
    picker_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    picker_->setIconSize({16, 16});
    column->addWidget(picker_);
    auto* scroll = new ScrollArea(this);
    auto* form = new QWidget;
    form->setLayout(fields_);
    fields_->setContentsMargins(3, 3, 5, 3);
    fields_->setVerticalSpacing(8);
    fields_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    fields_->setRowWrapPolicy(QFormLayout::WrapLongRows);
    addField(fields_, tr("Name"), name_);
    scroll->setWidgetResizable(true);
    scroll->setWidget(form);
    scroll->setMinimumHeight(110);
    column->addWidget(scroll, 1);
    column->addWidget(new Separator(Qt::Horizontal, this));
    auto* title = new Label(tr("State · JSON"), this);
    title->setBuddy(viewer_);
    column->addWidget(title);
    viewer_->setReadOnly(true);
    viewer_->setLanguage(CodeEditor::Language::Json);
    viewer_->setLineNumbersVisible(false);
    viewer_->setAccessibleName(tr("Node state JSON"));
    viewer_->setMinimumHeight(100);
    column->addWidget(viewer_, 1);

    connect(picker_, &Select::activated, this, [this](int index) {
        if (canvas_) canvas_->setSelectedNode(picker_->itemData(index).toString());
    });
    connect(name_, &Input::textEdited, this, [this](const QString& text) {
        name_->setInvalid(!setName(text));
    });
    connect(name_, &Input::editingFinished, this, [this] { if (name_->isInvalid()) refresh(); });
    refresh();
}

PropertyInspector::PropertyInspector(Canvas& canvas, QWidget* parent) : PropertyInspector(parent) {
    setCanvas(&canvas);
}

Canvas* PropertyInspector::canvas() const { return canvas_.data(); }

void PropertyInspector::setCanvas(Canvas* canvas) {
    if (canvas_ == canvas) return;
    if (canvas_) disconnect(canvas_, nullptr, this, nullptr);
    canvas_ = canvas;
    if (canvas) {
        connect(canvas, &Canvas::selectionChanged, this, &PropertyInspector::refresh);
        connect(canvas, &Canvas::graphChanged, this, &PropertyInspector::refresh);
        connect(canvas, &QObject::destroyed, this, [this] {
            canvas_ = nullptr;
            refresh();
        });
    }
    refresh();
}

bool PropertyInspector::setName(const QString& name) {
    const auto* node = canvas_ ? canvas_->graph().node(selected_) : nullptr;
    if (!node || name.trimmed().isEmpty()) return false;
    if (node->title == name) return true;
    auto next = *node;
    next.title = name;
    if (!canvas_->updateNode(next)) return false;
    emit nameChanged(next.id, next.title);
    return true;
}

bool PropertyInspector::setPropertyValue(const QString& key, const QJsonValue& value) {
    const auto id = selected_;
    const auto* node = canvas_ ? canvas_->graph().node(id) : nullptr;
    if (!node || !scalar(value) || node->data.value(key).type() != value.type()) return false;
    auto data = node->data;
    if (data.value(key) == value) return true;
    data.insert(key, value);
    if (!canvas_->setNodeData(id, data)) return false;
    emit propertyChanged(id, key, value);
    return true;
}

void PropertyInspector::rebuildFields(const QJsonObject& data) {
    // The sender may still be handling an edit when the host replaces the graph.
    while (fields_->rowCount() > 1) {
        const auto row = fields_->takeRow(1);
        for (auto* item : {row.labelItem, row.fieldItem}) {
            auto* widget = item->widget();
            disconnect(widget, nullptr, this, nullptr);
            widget->hide();
            widget->deleteLater();
            delete item;
        }
    }
    for (auto it = data.begin(); it != data.end(); ++it) {
        if (!scalar(it.value())) continue;
        const auto key = it.key();
        if (it.value().isBool()) {
            auto* toggle = new Switch(fields_->parentWidget());
            addField(fields_, key, toggle);
            connect(toggle, &Switch::clicked, this, [this, key](bool on) {
                if (!setPropertyValue(key, on)) refresh();
            });
        } else {
            auto* input = new Input(fields_->parentWidget());
            const bool numeric = it.value().isDouble();
            if (numeric) {
                input->setInputMethodHints(Qt::ImhFormattedNumbersOnly);
                input->setToolTip(tr("Enter a finite number"));
            }
            addField(fields_, key, input);
            connect(input, &Input::textEdited, this, [this, key, input, numeric](const QString& text) {
                input->setInvalid(!setPropertyValue(key, numeric ? number(text) : QJsonValue(text)));
            });
            connect(input, &Input::editingFinished, this, [this, input] { if (input->isInvalid()) refresh(); });
        }
    }
}

void PropertyInspector::refresh() {
    const auto previous = selected_;
    selected_ = canvas_ ? canvas_->selectedNode() : QString{};
    const auto* node = canvas_ ? canvas_->graph().node(selected_) : nullptr;
    const int count = canvas_ ? canvas_->nodeCount() : 0;
    while (picker_->count() > count) picker_->removeItem(picker_->count() - 1);
    for (int i = 0; i < count; ++i) {
        const auto& n = canvas_->graph().nodes.at(i);
        if (picker_->count() == i) picker_->addItem(QString{});
        if (picker_->itemData(i) != n.id || picker_->itemText(i) != n.title) {
            picker_->setItemData(i, n.id);
            picker_->setItemIcon(i, n.icon.isEmpty() ? QIcon{} : werkIcon(n.icon));
            picker_->setItemText(i, n.title);
        }
    }
    picker_->setCurrentIndex(picker_->findData(selected_));
    picker_->setEnabled(count != 0);
    name_->setEnabled(node != nullptr);
    name_->setInvalid(false);
    const auto title = node ? node->title : QString{};
    if (name_->text() != title) name_->setText(title);

    const auto data = node ? node->data : QJsonObject{};
    const auto old = state_.value("data").toObject();
    bool rebuild = previous != selected_ || old.keys() != data.keys();
    for (auto it = data.begin(); !rebuild && it != data.end(); ++it)
        rebuild = old.value(it.key()).type() != it.value().type();
    if (rebuild) rebuildFields(data);
    int row = 1;
    for (auto it = data.begin(); it != data.end(); ++it) {
        const auto value = it.value();
        if (!scalar(value)) continue;
        auto* field = fields_->itemAt(row++, QFormLayout::FieldRole)->widget();
        if (auto* toggle = qobject_cast<Switch*>(field)) {
            toggle->setChecked(value.toBool());
        } else if (auto* input = qobject_cast<Input*>(field)) {
            input->setInvalid(false);
            // Keep the insertion point and unfinished decimals such as "0.".
            if ((value.isDouble() && number(input->text()) != value) ||
                (value.isString() && input->text() != value.toString()))
                input->setText(value.toVariant().toString());
        }
    }
    const auto next = node ? QJsonObject{{"id", node->id}, {"title", node->title},
                                         {"kind", node->kind}, {"data", data}} : QJsonObject{};
    if (state_ != next) {
        state_ = next;
        viewer_->setPlainText(node ? QString::fromUtf8(QJsonDocument(state_).toJson()) : QString{});
    }
    if (previous != selected_) emit selectedNodeChanged(selected_);
}

CodeWorkspace::CodeWorkspace(QWidget* parent)
    : QWidget(parent), tree_(new ProjectTree(this)), tabs_(new EditorTabs(this)),
      editors_(new QStackedWidget(this)), prompt_(new PromptInput(this)), diff_(new DiffViewer(this)),
      panels_(new QHBoxLayout), filesButton_(action(this, "panel-left", tr("Files"))),
      reviewButton_(action(this, "split-horizontal", tr("Review"))), save_(action(this, "check", tr("Save"))),
      revert_(action(this, "retry", tr("Revert file"), true)), close_(action(this, "x", tr("Close tab"), true)) {
    setAccessibleName(tr("Code workspace"));
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(8);
    auto* tools = new QHBoxLayout;
    tools->setSpacing(4);
    filesButton_->setCheckable(true);
    filesButton_->setChecked(true);
    reviewButton_->setCheckable(true);
    save_->setVariant(Variant::Default);
    tools->addWidget(filesButton_);
    tools->addWidget(reviewButton_);
    tools->addStretch();
    tools->addWidget(revert_);
    tools->addWidget(save_);
    column->addLayout(tools);
    column->addWidget(new Separator(Qt::Horizontal, this));
    column->addLayout(panels_, 1);
    tree_->setDragDropMode(QAbstractItemView::NoDragDrop);
    tree_->setContextMenuPolicy(Qt::PreventContextMenu);
    panels_->addWidget(tree_, 2);
    auto* centre = new QWidget(this);
    auto* source = new QVBoxLayout(centre);
    source->setContentsMargins(0, 0, 0, 0);
    centre->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    centre->setMinimumHeight(148);
    auto* bar = new QHBoxLayout;
    tabs_->setAccessibleName(tr("Open files"));
    tabs_->setUsesScrollButtons(true);
    tabs_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    bar->addWidget(tabs_, 1);
    bar->addWidget(close_);
    source->addLayout(bar);
    source->addWidget(editors_, 1);
    panels_->addWidget(centre, 5);
    panels_->addWidget(diff_, 3);
    diff_->setContextLines(2);
    prompt_->attachButton().hide(); // The active buffer is always included.
    prompt_->setPlaceholder(tr("Ask about the current file…"));
    prompt_->editor().setAccessibleName(tr("Workspace prompt"));
    prompt_->setHistoryLimit(20);
    column->addWidget(prompt_);

    connect(tree_, &ProjectTree::fileActivated, this, &CodeWorkspace::openFile);
    connect(tabs_, &EditorTabs::currentChanged, this, &CodeWorkspace::activateTab);
    connect(filesButton_, &Button::toggled, this, &CodeWorkspace::arrange);
    connect(reviewButton_, &Button::toggled, this, [this](bool on) {
        arrange();
        refreshActions();
        emit reviewVisibleChanged(on);
    });
    connect(close_, &Button::clicked, this, &CodeWorkspace::closeCurrentFile);
    connect(save_, &Button::clicked, this, &CodeWorkspace::saveCurrentFile);
    connect(revert_, &Button::clicked, this, &CodeWorkspace::revertCurrentFile);
    connect(diff_, &DiffViewer::lineActivated, this, [this](int before, int after) {
        if (auto* file = editor()) {
            file->goToLine(after ? after : before);
            file->setFocus();
        }
    });
    connect(prompt_, &PromptInput::submitted, this, [this](const QString& text) {
        const auto path = currentFile();
        if (!path.isEmpty()) emit promptSubmitted(path, text, content(path));
    });
    const auto shortcut = [this](const QKeySequence& key, auto callback) {
        auto* binding = new QShortcut(key, this);
        binding->setContext(Qt::WidgetWithChildrenShortcut);
        connect(binding, &QShortcut::activated, this, callback);
    };
    shortcut(QKeySequence::Save, &CodeWorkspace::saveCurrentFile);
    shortcut(QKeySequence::Close, &CodeWorkspace::closeCurrentFile);
    shortcut(QKeySequence::NextChild, [this] {
        if (tabs_->count()) tabs_->setCurrentIndex((tabs_->currentIndex() + 1) % tabs_->count());
    });
    shortcut(QKeySequence::PreviousChild, [this] {
        if (tabs_->count()) tabs_->setCurrentIndex((tabs_->currentIndex() + tabs_->count() - 1) % tabs_->count());
    });
    arrange();
    refreshActions();
}

void CodeWorkspace::setFiles(const QMap<QString, QString>& files, const QString& initial) {
    const QSignalBlocker block(tabs_);
    while (auto* file = editor()) {
        file->disconnect(this);
        editors_->removeWidget(file);
        file->deleteLater();
        tabs_->removeTab(tabs_->currentIndex());
    }
    saved_ = drafts_ = files;
    updateTree();
    tree_->expandAll();
    if (openFile(initial)) return;
    for (auto it = files.begin(); it != files.end(); ++it)
        if (openFile(it.key())) return;
    activateTab();
}

QString CodeWorkspace::currentFile() const { return tabs_->tabData(tabs_->currentIndex()).toString(); }
CodeEditor* CodeWorkspace::editor() const { return qobject_cast<CodeEditor*>(editors_->currentWidget()); }
bool CodeWorkspace::isModified(const QString& path) const { return content(path) != saved_.value(path); }
bool CodeWorkspace::reviewVisible() const { return reviewButton_->isChecked(); }
void CodeWorkspace::setReviewVisible(bool visible) { reviewButton_->setChecked(visible); }

bool CodeWorkspace::openFile(const QString& path) {
    const auto entry = tree_->indexForPath(path);
    if (!entry.isValid() || entry.data(ProjectTree::DirectoryRole).toBool()) return false;
    for (int i = 0; i < tabs_->count(); ++i) {
        if (tabs_->tabData(i) == path) {
            tabs_->setCurrentIndex(i);
            return true;
        }
    }
    auto* file = new CodeEditor(editors_);
    file->setFilePath(path);
    file->setPlainText(content(path));
    connect(file, &CodeEditor::textChanged, this, [this, file, path] {
        const auto text = file->toPlainText();
        if (text == content(path)) return;
        const bool dirty = isModified(path);
        drafts_[path] = text;
        if (dirty != isModified(path)) updateTree();
        if (file == editor()) refreshActions();
        emit contentChanged(path, text);
    });
    {
        // QTabBar selects its first tab before addTab returns.
        const QSignalBlocker block(tabs_);
        const auto index = tabs_->addTab(QString{});
        tabs_->setTabData(index, path);
        tabs_->setTabToolTip(index, Qt::mightBeRichText(path) ? path.toHtmlEscaped() : path);
        tabs_->setCurrentIndex(index);
        editors_->addWidget(file);
    }
    activateTab();
    return true;
}

void CodeWorkspace::activateTab() {
    const auto path = currentFile();
    if (path.isEmpty()) {
        filesButton_->setChecked(true);
        tree_->clearSelection();
    } else {
        editors_->setCurrentIndex(tabs_->currentIndex());
        tree_->reveal(path);
    }
    refreshActions();
    emit currentFileChanged(path);
}

void CodeWorkspace::closeCurrentFile() {
    auto* file = editor();
    if (!file) return;
    file->disconnect(this);
    editors_->removeWidget(file);
    file->deleteLater();
    {
        const QSignalBlocker block(tabs_);
        tabs_->removeTab(tabs_->currentIndex());
    }
    activateTab();
}

void CodeWorkspace::saveCurrentFile() {
    const auto path = currentFile();
    if (!isModified(path)) return;
    saved_[path] = content(path);
    updateTree();
    refreshActions();
    emit fileSaved(path, content(path));
}

void CodeWorkspace::revertCurrentFile() {
    const auto path = currentFile();
    if (!editor() || !isModified(path)) return;
    editor()->selectAll();
    editor()->insertPlainText(saved_.value(path));
    emit fileReverted(path);
}

void CodeWorkspace::updateTree() {
    QList<ProjectTree::Entry> entries;
    for (auto it = drafts_.cbegin(); it != drafts_.cend(); ++it)
        entries.append({it.key(), false, isModified(it.key()) ? ProjectTree::Status::Modified
                                                             : ProjectTree::Status::Unchanged});
    tree_->setEntries(entries);
}

void CodeWorkspace::refreshActions() {
    const auto path = currentFile();
    const bool dirty = isModified(path);
    save_->setEnabled(dirty);
    revert_->setEnabled(dirty);
    close_->setEnabled(!path.isEmpty());
    prompt_->setEnabled(!path.isEmpty());
    if (!path.isEmpty()) {
        const auto name = tabs_->fontMetrics().elidedText(path.section('/', -1), Qt::ElideMiddle, 132);
        tabs_->setTabText(tabs_->currentIndex(), dirty ? name + tr(" •") : name);
    }
    if (reviewVisible()) diff_->setDiff(saved_.value(path), content(path));
}

void CodeWorkspace::arrange() {
    const bool stack = width() < (reviewVisible() ? 780 : 540);
    panels_->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    tree_->setMaximumHeight(stack ? 110 : QWIDGETSIZE_MAX);
    tree_->setVisible(filesButton_->isChecked());
    diff_->setVisible(reviewVisible());
    for (auto* button : {filesButton_, reviewButton_})
        button->setVariant(button->isChecked() ? Variant::Secondary : Variant::Ghost);
}

void CodeWorkspace::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const auto previous = panels_->direction();
    arrange();
    // Qt laid out this resize using the previous orientation. Reflow now so
    // the tree and review pane don't overlap for a frame at the breakpoint.
    if (previous != panels_->direction()) layout()->activate();
}

} // namespace shadcn
