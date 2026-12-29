// SPDX-License-Identifier: MIT
// Adapted from n8n Werk's find, command palette, explorer and composer controls.
#pragma once

#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <QMap>
#include <QTextCursor>
#include <QTreeWidget>

namespace shadcn {

/// Find in a text editor or Prose. The host's other highlights are preserved.
class FindBar : public QWidget {
    Q_OBJECT
public:
    explicit FindBar(QWidget* parent = nullptr);
    ~FindBar() override;
    void attach(QPlainTextEdit& editor);
    void attach(QTextEdit& editor);
    void detach();
    [[nodiscard]] Input& search() const { return *query_; }
    void setCaseSensitive(bool enabled);
    [[nodiscard]] bool caseSensitive() const;
    [[nodiscard]] int matchCount() const { return static_cast<int>(matches_.size()); }
    /// One-based index; zero when there are no matches.
    [[nodiscard]] int currentMatch() const { return current_ + 1; }
public slots:
    void open();
    void next();
    void previous();
    void dismiss();
signals:
    void resultChanged(int active, int count);
    void dismissed();
protected:
    bool eventFilter(QObject*, QEvent*) override;
    void hideEvent(QHideEvent*) override;
    void showEvent(QShowEvent*) override;
private:
    void bind(QWidget& editor, QTextDocument& document);
    void refresh();
    void selectMatch(int index);
    void highlight(bool enabled);
    Input* query_;
    QLabel* counter_;
    Toggle* matchCase_;
    Button* previous_;
    Button* next_;
    QPointer<QWidget> editor_;
    QPointer<QTextDocument> document_;
    QList<QTextCursor> matches_;
    int current_ = -1;
};

/// A file palette with newest-first recent paths and optional workspace/branch actions.
class QuickOpen : public Command {
    Q_OBJECT
public:
    explicit QuickOpen(QWidget* parent = nullptr);
    void setFiles(const QStringList& paths);
    void setRecentFiles(const QStringList& oldestFirst);
    void setWorkspaces(const QList<CommandEntry>& workspaces);
    void setBranches(const QList<CommandEntry>& branches);
signals:
    void fileRequested(const QString& path);
    void workspaceRequested(const QVariant& id);
    void branchRequested(const QVariant& id);
    void dismissed();
protected:
    bool eventFilter(QObject*, QEvent*) override;
private:
    enum class Mode { Files, Workspaces, Branches };
    void switchTo(Mode mode);
    void refresh();
    void fitRows();
    Mode mode_ = Mode::Files;
    QStringList files_, recent_;
    QList<CommandEntry> workspaces_, branches_;
};

struct ContentQuery {
    QString text;
    bool caseSensitive = false;
    bool wholeWord = false;
    bool regex = false;
    QString include = {};
    QString exclude = {};
};

struct ContentMatch {
    QString path;
    int line = 1;    // one-based
    int column = 1;  // one-based, in UTF-16 code units
    QString preview = {};
    int length = 0; // UTF-16 units; zero defaults to the literal query length
};

/// Debounced, grouped search. Use setDocuments for small buffers or respond to
/// searchRequested with setResults for an external index. Stale replies are ignored.
class ContentSearch : public QWidget {
    Q_OBJECT
public:
    explicit ContentSearch(QWidget* parent = nullptr);
    [[nodiscard]] Input& search() const { return *query_; }
    [[nodiscard]] QTreeWidget& results() const { return *results_; }
    void setQuery(const ContentQuery& query);
    [[nodiscard]] ContentQuery query() const;
    void setDocuments(const QMap<QString, QString>& documents);
    /// Search just these paths, in the order displayed by the file picker.
    void setOrderedDocuments(const QMap<QString, QString>& documents, const QStringList& paths);
    void useExternalSearch();
    void setResults(quint64 request, const QList<ContentMatch>& matches, const QString& error = {});
    [[nodiscard]] int matchCount() const { return count_; }
    [[nodiscard]] QString status() const { return status_->text(); }
public slots:
    void searchNow();
signals:
    void searchRequested(quint64 request, const shadcn::ContentQuery& query);
    void openRequested(const QString& path, int line, int column);
    void dismissed();
protected:
    bool eventFilter(QObject*, QEvent*) override;
private:
    void schedule();
    void searchBuffers(const ContentQuery& query);
    void openItem(QTreeWidgetItem* item);
    void fitResults();
    Input* query_;
    Toggle* matchCase_;
    Toggle* wholeWord_;
    Toggle* regex_;
    Toggle* filters_;
    Input* include_;
    Input* exclude_;
    QLabel* status_;
    QTreeWidget* results_;
    QTimer timer_;
    quint64 request_ = 0;
    int count_ = 0;
    bool local_ = false;
    QMap<QString, QString> documents_;
    QStringList paths_;
};

struct CompletionEntry {
    QString id;
    QString label;
    QString group = {};
    QString description = {};
    QString metadata = {};
    /// Text after @ or /. Defaults to the label, independent of the stable id.
    QString insertion = {};
    /// Optional literal replacement for the entire token. Use a non-null empty
    /// string for actions that consume the query without inserting a command.
    QString replacement = {};
};

/// Non-activating autocomplete popover. Arrow, Tab, Enter and Esc stay in the editor.
class CompletionPicker : public Popover {
    Q_OBJECT
public:
    void attach(QPlainTextEdit& editor);
    void detach();
    void setEntries(const QList<CompletionEntry>& entries);
    [[nodiscard]] QString query() const { return query_; }
    [[nodiscard]] QString currentId() const;
    [[nodiscard]] QChar prefix() const { return prefix_; }
public slots:
    void acceptCurrent();
    void dismiss();
signals:
    void picked(const QString& id);
    void queryChanged(const QString& query);
protected:
    explicit CompletionPicker(QChar prefix, QWidget* parent);
    bool takesFocus() const override { return false; }
    bool eventFilter(QObject*, QEvent*) override;
private:
    void followCursor();
    void rebuild();
    void updateDescription();
    int currentIndex() const;
    QPointer<QPlainTextEdit> editor_;
    QChar prefix_;
    QString query_;
    int tokenStart_ = -1;
    int dismissedAt_ = -1;
    Command* command_;
    QLabel* description_;
    QList<CompletionEntry> entries_;
};

class MentionPicker : public CompletionPicker {
    Q_OBJECT
public:
    explicit MentionPicker(QWidget* parent = nullptr);
};

class SkillPicker : public CompletionPicker {
    Q_OBJECT
public:
    explicit SkillPicker(QWidget* parent = nullptr);
};

} // namespace shadcn
