// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QWidget>

class QBoxLayout;
class QFormLayout;
class QStackedWidget;

namespace shadcn {

class Button;
class Canvas;
class CodeEditor;
class DiffViewer;
class EditorTabs;
class Input;
class ProjectTree;
class PromptInput;
class Select;

/// Edits the primary selection in a borrowed Canvas. The graph owns all history.
class PropertyInspector : public QWidget {
    Q_OBJECT
public:
    explicit PropertyInspector(QWidget* parent = nullptr);
    explicit PropertyInspector(Canvas& canvas, QWidget* parent = nullptr);
    void setCanvas(Canvas* canvas);
    [[nodiscard]] Canvas* canvas() const;
    [[nodiscard]] QString selectedNode() const { return selected_; }
    [[nodiscard]] QJsonObject state() const { return state_; }
    [[nodiscard]] Input& nameEditor() const { return *name_; }
    [[nodiscard]] CodeEditor& stateViewer() const { return *viewer_; }
    bool setName(const QString& name);
    /// Existing scalar fields only. Never coerce types or accept non-finite numbers.
    bool setPropertyValue(const QString& key, const QJsonValue& value);

signals:
    void selectedNodeChanged(const QString& id);
    void nameChanged(const QString& id, const QString& name);
    void propertyChanged(const QString& id, const QString& key, const QJsonValue& value);

private:
    void refresh();
    void rebuildFields(const QJsonObject& data);
    QPointer<Canvas> canvas_;
    QString selected_;
    QJsonObject state_;
    Select* picker_;
    Input* name_;
    QFormLayout* fields_;
    CodeEditor* viewer_;
};

/// In-memory project, one editing session per open tab. Save advances the local
/// review baseline; the host decides what to do with saves and submitted prompts.
class CodeWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit CodeWorkspace(QWidget* parent = nullptr);
    void setFiles(const QMap<QString, QString>& files, const QString& initial = {});
    [[nodiscard]] QString currentFile() const;
    [[nodiscard]] QString content(const QString& path) const { return drafts_.value(path); }
    [[nodiscard]] bool isModified(const QString& path) const;
    [[nodiscard]] ProjectTree& fileTree() const { return *tree_; }
    [[nodiscard]] EditorTabs& tabs() const { return *tabs_; }
    [[nodiscard]] CodeEditor* editor() const;
    [[nodiscard]] PromptInput& prompt() const { return *prompt_; }
    [[nodiscard]] DiffViewer& review() const { return *diff_; }
    [[nodiscard]] bool reviewVisible() const;

public slots:
    bool openFile(const QString& path);
    void closeCurrentFile(); // Keeps unsaved drafts available for reopening.
    void saveCurrentFile();
    void revertCurrentFile();
    void setReviewVisible(bool visible);

signals:
    void currentFileChanged(const QString& path);
    void contentChanged(const QString& path, const QString& text);
    void fileSaved(const QString& path, const QString& text);
    void fileReverted(const QString& path);
    void promptSubmitted(const QString& path, const QString& prompt, const QString& source);
    void reviewVisibleChanged(bool visible);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateTree();
    void activateTab();
    void refreshActions();
    void arrange();
    QMap<QString, QString> saved_, drafts_;
    ProjectTree* tree_;
    EditorTabs* tabs_;
    QStackedWidget* editors_;
    PromptInput* prompt_;
    DiffViewer* diff_;
    QBoxLayout* panels_;
    Button *filesButton_, *reviewButton_, *save_, *revert_, *close_;
};

} // namespace shadcn
