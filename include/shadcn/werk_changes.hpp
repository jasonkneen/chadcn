// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/widgets.hpp>

#include <QAbstractButton>
#include <QDateTime>
#include <QList>
#include <QPlainTextEdit>
#include <QStringList>
#include <QUrl>

class QStandardItemModel;
class QSyntaxHighlighter;
class QTableView;

namespace shadcn {

class ListView;
class Popover;
class ToggleGroup;
class TreeView;

/// Plain text editing, also usable read-only for file excerpts. Line numbers are
/// one-based absolute file lines, including for navigation and highlights.
class CodeEditor : public QPlainTextEdit {
    Q_OBJECT
public:
    enum class Language { Auto, PlainText, Cpp, JavaScript, Json, Python };
    Q_ENUM(Language)
    explicit CodeEditor(QWidget* parent = nullptr);
    void setFilePath(const QString& path);
    [[nodiscard]] QString filePath() const { return path_; }
    void setLanguage(Language language);
    [[nodiscard]] Language language() const { return language_; }
    [[nodiscard]] Language effectiveLanguage() const;
    void setStartLine(int line);
    [[nodiscard]] int startLine() const { return start_; }
    [[nodiscard]] int currentLine() const;
    void setLineNumbersVisible(bool visible);
    [[nodiscard]] bool lineNumbersVisible() const { return numbers_; }
    /// An inclusive range, or (0, 0) to clear it.
    void highlightLines(int first, int last);
    bool goToLine(int line);
signals:
    void currentLineChanged(int line);
    void lineActivated(int line);
protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    void updateGutter();
    void updateHighlight();
    void updateTheme();
    void cursorMoved();
    QWidget* gutter_;
    QSyntaxHighlighter* highlighter_;
    QString path_;
    Language language_ = Language::Auto;
    int start_ = 1, current_ = 1, first_ = 0, last_ = 0;
    bool numbers_ = true;
};

/// The mutually exclusive inline / split view selector.
class DiffLayout : public QWidget {
    Q_OBJECT
public:
    enum class Mode { Unified, SideBySide };
    Q_ENUM(Mode)
    explicit DiffLayout(QWidget* parent = nullptr);
    [[nodiscard]] Mode mode() const { return mode_; }
    void setMode(Mode mode);
signals:
    void modeChanged(shadcn::DiffLayout::Mode mode);
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    ToggleGroup* group_;
    Mode mode_ = Mode::Unified;
};

/// A virtualised line comparison. The canonical lines stay in unified order
/// even when the view pairs replacements or folds long stretches of context.
class DiffViewer : public QWidget {
    Q_OBJECT
public:
    enum class Kind { Context, Removed, Added };
    Q_ENUM(Kind)
    struct Line {
        Kind kind;
        int oldLine, newLine; // zero means absent on that side
        QString text;
        bool noFinalNewline;
    };
    explicit DiffViewer(QWidget* parent = nullptr);
    void setDiff(const QString& original, const QString& modified);
    [[nodiscard]] const QList<Line>& lines() const;
    [[nodiscard]] int additions() const;
    [[nodiscard]] int deletions() const;
    [[nodiscard]] int changeCount() const;
    [[nodiscard]] DiffLayout::Mode mode() const;
    void setMode(DiffLayout::Mode mode);
    void setLineNumbersVisible(bool visible);
    [[nodiscard]] bool lineNumbersVisible() const;
    /// Unchanged lines to show around each change; -1 shows everything.
    void setContextLines(int count);
    [[nodiscard]] int contextLines() const;
    [[nodiscard]] QTableView& view() const { return *view_; }
    /// Wraps through the changes, including in a folded diff (F7 / Shift+F7).
    void nextChange();
    void previousChange();
signals:
    void diffChanged(int additions, int deletions);
    void modeChanged(shadcn::DiffLayout::Mode mode);
    void lineActivated(int oldLine, int newLine);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
private:
    class Model;
    class Delegate;
    void configureColumns();
    void updateRows();
    void activate(const QModelIndex& index);
    void navigate(bool forward);
    Model* model_;
    QTableView* view_;
};

/// A clickable five-block magnitude meter. The optional counts omit zero sides.
class DiffMeter : public QAbstractButton {
    Q_OBJECT
public:
    explicit DiffMeter(QWidget* parent = nullptr);
    void setCounts(int additions, int deletions);
    [[nodiscard]] int additions() const { return added_; }
    [[nodiscard]] int deletions() const { return removed_; }
    [[nodiscard]] int litBlocks() const;
    void setShowCounts(bool show);
    [[nodiscard]] bool showCounts() const { return showCounts_; }
    void setDetail(const QString& detail);
    QSize sizeHint() const override;
signals:
    void countsChanged(int additions, int deletions);
protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
private:
    void updateLabel();
    int added_ = 0, removed_ = 0;
    QString detail_;
    bool showCounts_ = false;
};

/// Exact counts and a five-square ratio, not a magnitude. Compact mode reveals
/// the counts on keyboard focus as well as on hover.
class DiffStat : public QWidget {
    Q_OBJECT
public:
    explicit DiffStat(QWidget* parent = nullptr);
    void setCounts(int additions, int deletions);
    [[nodiscard]] int additions() const { return added_; }
    [[nodiscard]] int deletions() const { return removed_; }
    void setCompact(bool compact);
    [[nodiscard]] bool isCompact() const { return compact_; }
    void setSquaresVisible(bool visible);
    [[nodiscard]] bool squaresVisible() const { return squares_; }
    QSize sizeHint() const override;
signals:
    void countsChanged(int additions, int deletions);
protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;
private:
    [[nodiscard]] bool showCounts() const;
    int added_ = 0, removed_ = 0;
    bool compact_ = false, squares_ = true;
};

/// Newest first. A matching base ref takes precedence over the ahead count.
class CommitTimeline : public QWidget {
    Q_OBJECT
public:
    struct Commit {
        QString hash, subject, author;
        QDateTime time;
        QStringList refs;
    };
    explicit CommitTimeline(QWidget* parent = nullptr);
    void setCommits(const QList<Commit>& commits, const QString& base = {}, int ahead = 0);
    [[nodiscard]] const QList<Commit>& commits() const { return commits_; }
    void setFilter(const QString& query);
    [[nodiscard]] QString filter() const;
    [[nodiscard]] int visibleCommitCount() const { return matches_; }
    [[nodiscard]] TreeView& tree() const { return *tree_; }
signals:
    void filterChanged(const QString& query);
    void commitActivated(const QString& hash);
    void refreshRequested();
private:
    void rebuild();
    void updateHeight();
    QList<Commit> commits_;
    QString base_;
    int split_ = 0, matches_ = 0;
    bool localOpen_ = true, baseOpen_ = true;
    Input* search_;
    TreeView* tree_;
    QStandardItemModel* model_;
    QLabel* empty_;
};

/// Controlled summary. The host supplies fresh counts after acting on requests.
/// A commit requested while the agent runs is queued until running and busy
/// are both false, and dropped if nothing remains to commit.
class ChangesBar : public QWidget {
    Q_OBJECT
public:
    explicit ChangesBar(QWidget* parent = nullptr);
    void setChanges(int files, int additions, int deletions);
    [[nodiscard]] int fileCount() const { return files_; }
    void setUnpushed(int commits);
    [[nodiscard]] int unpushed() const { return unpushed_; }
    void setBusy(bool busy);
    void setRunning(bool running);
    [[nodiscard]] bool hasQueuedCommit() const;
    [[nodiscard]] Input& messageInput() const { return *message_; }
    [[nodiscard]] DiffMeter& meter() const { return *meter_; }
    /// Optional leading control on the summary row (for example a BranchPicker).
    void setLeadingWidget(QWidget* widget);
    void setReviewExpanded(bool expanded);
    void startCommit();
    void submitCommit();
    void cancelCommit();
signals:
    void reviewRequested();
    void commitRequested(const QString& message);
    void agentCommitRequested();
    void pushRequested();
    void queuedChanged(bool queued);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    void refresh();
    void requestCommit(bool agent);
    void flushQueue();
    int files_ = 0, unpushed_ = 0;
    bool running_ = false, busy_ = false, editing_ = false, queuedAgent_ = false;
    QString queuedMessage_;
    Button *review_, *commit_, *push_, *submit_, *agent_, *cancel_;
    DiffMeter* meter_;
    QWidget* leading_;
    Input* message_;
    QLabel* queued_;
};

/// One whole-file comparison, or a browsable set of tool-call edits for which
/// the absolute line numbers are unknown. Stats cover all edits.
class ChangeCard : public Card {
    Q_OBJECT
public:
    struct Edit { QString original, modified; };
    explicit ChangeCard(QWidget* parent = nullptr);
    void setChange(const QString& path, const QString& original, const QString& modified);
    void setEdits(const QString& path, const QList<Edit>& edits);
    [[nodiscard]] QString filePath() const { return path_; }
    [[nodiscard]] int editCount() const;
    [[nodiscard]] int currentEdit() const { return index_; }
    void setCurrentEdit(int index);
    [[nodiscard]] DiffViewer& viewer() const { return *viewer_; }
    [[nodiscard]] const DiffStat& stat() const { return *stat_; }
    void setExpanded(bool expanded);
    [[nodiscard]] bool isExpanded() const;
    void setViewed(bool viewed);
    [[nodiscard]] bool isViewed() const;
signals:
    void openRequested(const QString& path);
    void expandedChanged(bool expanded);
    void viewedChanged(bool viewed);
    void currentEditChanged(int index);
private:
    void load(const QString& path, const QList<Edit>& edits, bool snippets);
    QString path_;
    QList<Edit> edits_;
    int index_ = -1;
    Button *fold_, *open_, *prev_, *next_;
    Checkbox* viewed_;
    QLabel* position_;
    DiffStat* stat_;
    DiffViewer* viewer_;
};

/// Resolves one text file locally. Ours/Theirs refer to marker order, not to
/// which side belongs to the user (rebase swaps the labels). No file I/O.
class ConflictResolver : public QWidget {
    Q_OBJECT
public:
    enum class Choice { Ours, Theirs, Both };
    Q_ENUM(Choice)
    enum class Operation { Merge, Rebase, Stash };
    Q_ENUM(Operation)
    explicit ConflictResolver(QWidget* parent = nullptr);
    void setConflict(const QString& path, const QString& text, Operation operation = Operation::Merge);
    [[nodiscard]] QString filePath() const { return path_; }
    [[nodiscard]] QString result() const;
    [[nodiscard]] int conflictCount() const;
    [[nodiscard]] int currentConflict() const { return current_; }
    [[nodiscard]] bool hasMalformedMarkers() const { return malformed_; }
    [[nodiscard]] bool canResolve() const;
    [[nodiscard]] CodeEditor& editor() const { return *editor_; }
    void setLocked(bool locked);
    void setCurrentConflict(int index);
    bool choose(Choice choice);
    bool chooseAll(Choice choice);
    void reset();
    void markResolved();
signals:
    void resultChanged();
    void conflictCountChanged(int remaining);
    void resolveRequested(const QString& path, const QString& result);
private:
    struct Block {
        int first, oursEnd, divider, last;
    };
    void scan();
    void refresh();
    bool apply(Choice choice, bool all);
    QString path_, original_;
    QList<Block> blocks_;
    int current_ = -1;
    bool locked_ = false, malformed_ = false, crlf_ = false;
    CodeEditor* editor_;
    QLabel *file_, *status_;
    Button *prev_, *next_, *ours_, *theirs_, *both_, *undo_, *reset_, *resolve_;
    Checkbox* all_;
};

/// CI runs with optional duration (seconds), failure actions and link requests.
class ChecksList : public QWidget {
    Q_OBJECT
public:
    enum class Status { Passed, Failed, Pending, Skipped, Cancelled };
    Q_ENUM(Status)
    struct Check {
        QString name;
        Status status = Status::Pending;
        QString workflow;
        int seconds = -1;
        QUrl link;
    };
    explicit ChecksList(QWidget* parent = nullptr);
    void setChecks(const QList<Check>& checks);
    [[nodiscard]] const QList<Check>& checks() const { return checks_; }
    [[nodiscard]] QString summary() const;
    [[nodiscard]] bool hasFailures() const;
    void setCollapsed(bool collapsed);
    [[nodiscard]] bool isCollapsed() const;
    void setFixEnabled(bool enabled);
signals:
    void checksChanged();
    void collapsedChanged(bool collapsed);
    void fixRequested(int index);
    void openRequested(int index, const QUrl& link);
private:
    void rebuild();
    QList<Check> checks_;
    bool fixEnabled_ = true;
    Button* heading_;
    QLabel* summary_;
    QWidget* rows_;
};

class PullRequestCard : public Card {
    Q_OBJECT
public:
    enum class State { Open, Draft, Merged, Closed };
    Q_ENUM(State)
    enum class Review { None, Required, Approved, ChangesRequested };
    Q_ENUM(Review)
    struct PullRequest {
        int number = 0;
        QString title, author, branch, base, body;
        QUrl url;
        State state = State::Open;
        Review review = Review::None;
        QList<ChecksList::Check> checks;
        QString threadId;
    };
    explicit PullRequestCard(QWidget* parent = nullptr);
    void setPullRequest(const PullRequest& request);
    [[nodiscard]] const PullRequest& pullRequest() const { return request_; }
    [[nodiscard]] bool needsAttention() const;
    [[nodiscard]] ChecksList& checksList() const { return *checks_; }
    void setExpanded(bool expanded);
    [[nodiscard]] bool isExpanded() const;
signals:
    void expandedChanged(bool expanded);
    void openRequested(const QUrl& url);
    void threadRequested(const QString& threadId);
private:
    void updateSummary();
    PullRequest request_;
    Button *fold_, *open_, *thread_;
    QLabel *summary_, *author_, *meta_, *body_;
    Badge* state_;
    QWidget* details_;
    ChecksList* checks_;
};

/// Searchable local branches. Requests do not change currentBranch until the
/// host acknowledges the operation via setCurrentBranch or setBranches.
class BranchPicker : public QWidget {
    Q_OBJECT
public:
    struct Branch {
        QString name;
        bool isDefault = false;
        QString heldBy;
    };
    enum class SwitchAction { Checkout, StashFirst, CommitFirst, MoveHere };
    Q_ENUM(SwitchAction)
    explicit BranchPicker(QWidget* parent = nullptr);
    void setBranches(const QList<Branch>& branches, const QString& current);
    [[nodiscard]] const QList<Branch>& branches() const { return branches_; }
    void setCurrentBranch(const QString& current);
    [[nodiscard]] QString currentBranch() const { return current_; }
    void setDirtyCount(int files);
    void setBusy(bool busy);
    void open();
    void closePopup();
    [[nodiscard]] Input& searchInput() const { return *search_; }
    [[nodiscard]] ListView& results() const { return *results_; }
    [[nodiscard]] static bool validBranchName(const QString& name);
signals:
    void opened();
    void currentBranchChanged(const QString& name);
    void switchRequested(const QString& branch, shadcn::BranchPicker::SwitchAction action);
    void createRequested(const QString& name);
    /// An empty branch requests the general "New worktree" action.
    void worktreeRequested(const QString& branch);
    void goToWorktreeRequested(const QString& name);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    void populate();
    void activate(int row, bool worktree);
    QList<Branch> branches_;
    QString current_;
    int dirty_ = 0, pending_ = -1;
    bool busy_ = false;
    Button* trigger_;
    Popover* popup_;
    Input* search_;
    QLabel* note_;
    ListView* results_;
    QStandardItemModel* model_;
};

} // namespace shadcn
