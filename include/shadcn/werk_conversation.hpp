// SPDX-License-Identifier: MIT
// Design source: n8n Werk desktop renderer, transcript and usage controls.
#pragma once

#include <shadcn/ai.hpp>

#include <QAction>
#include <QDateTime>

namespace shadcn {

/// A fold of tool calls and resolved approvals. Detail rows are built only while open.
class ActivityGroup : public TraceCollapsible {
    Q_OBJECT
public:
    struct Entry {
        QString id;
        QString title;
        TraceStatus status = TraceStatus::Idle;
        QString detail;
        QString summary; // Short phrase for the fold; defaults to title.
        TraceGlyph glyph = TraceGlyph::Wrench;
    };

    explicit ActivityGroup(QWidget* parent = nullptr);
    void setEntries(QList<Entry> entries);
    [[nodiscard]] QList<Entry> entries() const { return entries_; }
    void setTail(const QString& note);
    [[nodiscard]] QString tail() const { return tail_; }
    [[nodiscard]] int failedCount() const;
    [[nodiscard]] bool isRunning() const;

signals:
    void entryActivated(const QString& id);

private:
    void updateSummary();
    void updateRows();
    QList<Entry> entries_;
    QString tail_;
    Trace* rows_ = nullptr;
};

/// An outgoing bubble with inline editing. The host rewinds later turns on rewindRequested.
class EditableUserMessage : public QWidget {
    Q_OBJECT
public:
    explicit EditableUserMessage(const QString& text = {}, QWidget* parent = nullptr);
    void setText(const QString& text);
    [[nodiscard]] QString text() const;
    void setEditable(bool editable);
    [[nodiscard]] bool isEditable() const noexcept { return editable_; }
    [[nodiscard]] bool isEditing() const noexcept { return editing_; }
    [[nodiscard]] bool canSave() const;
    [[nodiscard]] Textarea& editor() { return *editor_; }

public slots:
    void beginEdit();
    void cancel();
    void save();

signals:
    void editingChanged(bool editing);
    void rewindRequested(const QString& text);

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void changeEvent(QEvent*) override;

private:
    void setEditing(bool editing);
    bool editable_ = true;
    bool editing_ = false;
    bool composing_ = false;
    QLabel* bubble_;
    Button* edit_;
    QWidget* form_;
    Textarea* editor_;
    Button* save_;
};

/// An application change. Editing revises a local draft; approval never executes the change.
class ProposalCard : public QFrame {
    Q_OBJECT
public:
    explicit ProposalCard(QWidget* parent = nullptr);
    void setProposal(const QString& id, const QString& domain, const QString& title,
                     const QString& value, bool editable = true);
    [[nodiscard]] QString proposalId() const { return id_; }
    [[nodiscard]] QString value() const;
    [[nodiscard]] Textarea& editor() { return *editor_; }
    [[nodiscard]] Input& note() { return *note_; }
    void setState(ConfirmationState state);
    [[nodiscard]] ConfirmationState state() const noexcept { return state_; }
    /// An approved proposal can show a live target or its historical value and tool result.
    void setLive(bool live);
    [[nodiscard]] bool isLive() const noexcept { return live_; }
    void setResult(TraceStatus status, const QString& summary);

public slots:
    void approve();
    void reject();

signals:
    void answered(const QString& id, bool approved, const QString& value, const QString& note);
    void targetRequested(const QString& id);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void refresh();
    void answer(bool approved);
    QString id_;
    QString original_;
    bool editable_ = true;
    bool live_ = true;
    TraceStatus result_ = TraceStatus::Idle;
    QString summary_;
    ConfirmationState state_ = ConfirmationState::Pending;
    QLabel* title_;
    Button* domain_;
    Textarea* editor_;
    QLabel* preview_;
    Input* note_;
    Button* approve_;
    Button* reject_;
    Button* target_;
    TraceLine* outcome_;
};

/// Routes one waiting item to the appropriate form. A new request clears the previous reply.
class PendingCard : public QWidget {
    Q_OBJECT
public:
    enum class Kind { Approval, Proposal, Questions };
    Q_ENUM(Kind)
    explicit PendingCard(QWidget* parent = nullptr);
    void setApproval(const QString& id, const QString& title, const QString& preview,
                     const QString& reason = {}, const QStringList& suggestedRules = {});
    ProposalCard& setProposal(const QString& id, const QString& domain, const QString& title,
                              const QString& value, bool editable = true);
    /// Populate the returned questionnaire with addQuestion/addChoice. Blank answers skip a step.
    Questionnaire& setQuestions(const QString& id);
    [[nodiscard]] QString requestId() const { return id_; }
    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    [[nodiscard]] ConfirmationState state() const noexcept { return state_; }
    [[nodiscard]] QHash<int, QStringList> answers() const { return answers_; }
    [[nodiscard]] QHash<int, QString> textAnswers() const { return textAnswers_; }
    [[nodiscard]] QStringList allowedRules() const { return rules_; }
    [[nodiscard]] QString proposalValue() const { return proposalValue_; }

signals:
    /// Inspect answers(), allowedRules() or proposalValue() for the kind-specific payload.
    void answered(const QString& id, bool approved, const QString& note);

private:
    void reset(const QString& id, Kind kind);
    void finish(bool approved, const QString& note = {});
    QString id_;
    Kind kind_ = Kind::Approval;
    ConfirmationState state_ = ConfirmationState::Pending;
    QHash<int, QStringList> answers_;
    QHash<int, QString> textAnswers_;
    QStringList rules_;
    QString proposalValue_;
    QVBoxLayout* layout_;
    QWidget* form_ = nullptr;
};

/// A compact stack of running commands, keyed by job ID. The host supplies job snapshots.
class JobBar : public QWidget {
    Q_OBJECT
public:
    struct Job {
        QString id;
        QString command;
        QString description;
        QString latest;
        QDateTime startedAt;
        bool waiting = false;
        bool revealable = true;
        bool stopping = false;
    };

    explicit JobBar(QWidget* parent = nullptr);
    void setJobs(QList<Job> jobs);
    [[nodiscard]] QList<Job> jobs() const { return jobs_; }
    void removeJob(const QString& id);
    void requestStop(const QString& id);

signals:
    void showRequested(const QString& id);
    void stopRequested(const QString& id);

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void updateTimes();
    QVBoxLayout* layout_;
    QList<Job> jobs_;
    QList<QLabel*> times_;
    QList<Button*> stops_;
    QTimer clock_;
};

/// Summarizes a turn's chronological memory updates. A save alone needs no chip.
class MemoryChips : public QWidget {
    Q_OBJECT
public:
    enum class Phase { Observing, Observed, Resumed, Failed };
    Q_ENUM(Phase)
    struct Event {
        QString id;
        Phase phase = Phase::Observed;
        int tokensBefore = -1; // Unknown counts are distinct from zero.
        int tokensAfter = -1;
        bool contextFull = false;
        QString error;
        bool retrying = false;
    };

    explicit MemoryChips(QWidget* parent = nullptr);
    void setEvents(QList<Event> events);
    [[nodiscard]] QList<Event> events() const { return events_; }
    [[nodiscard]] int refreshCount() const noexcept { return refreshes_; }
    [[nodiscard]] QString summary() const;
    [[nodiscard]] QString details() const;
    [[nodiscard]] bool canRetry() const;
    void setInActivity(bool inActivity);

signals:
    void retryRequested(const QString& id);

private:
    void refresh();
    QList<Event> events_;
    int refreshes_ = 0;
    bool inActivity_ = false;
    Button* chip_;
    Button* retry_;
    Popover* popup_;
    QLabel* details_;
};

/// Chronological topic links plus a newest-first searchable jump list.
class TopicRail : public QWidget {
    Q_OBJECT
public:
    struct Topic {
        QString id;
        QString label;
        int turnIndex = 0;
        QDateTime createdAt;
    };

    explicit TopicRail(QWidget* parent = nullptr);
    void setTopics(QList<Topic> topics);
    [[nodiscard]] QList<Topic> topics() const { return topics_; }
    [[nodiscard]] QString activeId() const { return activeId_; }
    /// Scroll-spy input from the transcript. Does not request another jump.
    void setCurrentTurn(int turnIndex);
    [[nodiscard]] Command& search() { return *search_; }
    QSize sizeHint() const override;
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;

public slots:
    void openSearch();
    void jumpToTopic(const QString& id);

signals:
    void activeChanged(const QString& id);
    void jumpRequested(int turnIndex);

protected:
    void resizeEvent(QResizeEvent*) override;
    void paintEvent(QPaintEvent*) override;

private:
    void arrange();
    void setActive(const QString& id);
    QList<Topic> topics_;
    QString activeId_;
    QList<QAbstractButton*> ticks_;
    Button* filter_;
    Popover* popup_;
    Command* search_;
};

/// A thread link and a line-limited report. Expanding the report does not open the thread.
class ThreadReportCard : public QFrame {
    Q_OBJECT
public:
    explicit ThreadReportCard(QWidget* parent = nullptr);
    void setReport(const QString& threadId, const QString& title, const QString& text,
                   bool failed = false);
    [[nodiscard]] QString threadId() const { return id_; }
    [[nodiscard]] QString text() const;
    [[nodiscard]] bool failed() const noexcept { return failed_; }
    void setPreviewLines(int lines);
    [[nodiscard]] int previewLines() const noexcept { return lines_; }
    void setExpanded(bool expanded);
    [[nodiscard]] bool isExpanded() const noexcept { return expanded_; }

signals:
    void openRequested(const QString& threadId);
    void expandedChanged(bool expanded);

protected:
    void resizeEvent(QResizeEvent*) override;
    void changeEvent(QEvent*) override;
    void paintEvent(QPaintEvent*) override;

private:
    void updatePreview();
    QString id_;
    bool failed_ = false;
    bool expanded_ = false;
    int lines_ = 5;
    TraceLine* thread_;
    QAbstractButton* open_;
    QLabel* report_;
    Button* more_;
};

/// Local session browser. Agent and ID together identify a session, even across checkouts.
class AgentSessionPanel : public QWidget {
    Q_OBJECT
public:
    enum class Scope { Checkout, All };
    Q_ENUM(Scope)
    struct Session {
        QString agent;
        QString id;
        QString title;
        QDateTime updatedAt;
        QString directory;
        bool inCheckout = true;
        QString transcript; // Optional plain text for local body search.
        bool resumable = true;
        bool importable = false;
    };

    explicit AgentSessionPanel(QWidget* parent = nullptr);
    void setSessions(QList<Session> sessions);
    [[nodiscard]] QList<Session> sessions() const { return sessions_; }
    void setScope(Scope scope);
    [[nodiscard]] Scope scope() const noexcept { return scope_; }
    void setAgentFilter(const QString& agent);
    [[nodiscard]] QString agentFilter() const;
    void setQuery(const QString& query);
    [[nodiscard]] QString query() const;
    [[nodiscard]] QList<Session> visibleSessions() const;
    [[nodiscard]] Session currentSession() const;
    void setLoading(bool loading);
    void setError(const QString& error);

signals:
    void refreshRequested();
    void filterChanged();
    void transcriptRequested(const QString& agent, const QString& id);
    void resumeRequested(const QString& agent, const QString& id);
    void importRequested(const QString& agent, const QString& id);
    void revealRequested(const QString& agent, const QString& id);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void rebuild();
    void updateActions();
    QList<Session> sessions_;
    Scope scope_ = Scope::Checkout;
    QAction* allSessions_;
    ToggleGroup* agents_;
    Button* reload_;
    QLabel* error_;
    Command* list_;
    Button* open_;
    Button* resume_;
    Button* import_;
    Button* reveal_;
    QAction* copy_;
};

/// Costs in USD attributed to distinct active tasks or bots within a single time bucket.
struct UnitSpend {
    double totalCost = 0;
    int count = 0;
    int calls = 0;
};

struct SpendBucket {
    QString key;
    QString label;
    double cost = 0;
    qint64 tokens = 0;
    int calls = 0;
    qint64 cachedTokens = 0;
    double planCost = 0;
    UnitSpend tasks;
    UnitSpend bots;
    QString axisLabel;
    bool current = false;
};

/// Inspect daily or hourly columns by click, drag or keyboard. Empty selection means all.
class SpendChart : public QWidget {
    Q_OBJECT
public:
    enum class Metric { Spend, TaskAverage, BotAverage };
    Q_ENUM(Metric)
    enum class Granularity { Day, Hour };
    Q_ENUM(Granularity)
    explicit SpendChart(QWidget* parent = nullptr);
    /// Rejects invalid amounts, empty keys and duplicate keys without changing the chart.
    bool setBuckets(QList<SpendBucket> buckets);
    [[nodiscard]] QList<SpendBucket> buckets() const { return buckets_; }
    void setMetric(Metric metric);
    [[nodiscard]] Metric chartMetric() const noexcept { return metric_; }
    void setGranularity(Granularity granularity);
    [[nodiscard]] Granularity granularity() const noexcept { return granularity_; }
    [[nodiscard]] QString selection() const;
    [[nodiscard]] double value(int index) const;
    /// Weighted average over active units, or total spend in spend mode.
    [[nodiscard]] double rangeValue() const;
    [[nodiscard]] QString inspection() const;

public slots:
    void setSelection(const QString& key);
    void clearSelection();

signals:
    void metricChanged(shadcn::SpendChart::Metric metric);
    void selectionChanged(const QString& key);

private:
    class Plot;
    void updatePlot();
    void updateInspection();
    void selectIndex(int index);
    QList<SpendBucket> buckets_;
    Metric metric_ = Metric::Spend;
    Granularity granularity_ = Granularity::Day;
    int selected_ = -1;
    ToggleGroup* metrics_;
    Plot* plot_;
    QLabel* period_;
    QLabel* tasks_;
    QLabel* bots_;
    QLabel* inspection_;
    Button* clear_;
};

/// Period summary. The last supplied day is today; recentCost covers the last five days.
class UsageCard : public QAbstractButton {
    Q_OBJECT
public:
    explicit UsageCard(QWidget* parent = nullptr);
    void setDays(const QList<SpendBucket>& days);
    void setActive(bool active);
    [[nodiscard]] bool isActive() const noexcept { return active_; }
    [[nodiscard]] double todayCost() const;
    [[nodiscard]] double recentCost() const;
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return width <= 300 ? 70 : 48; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void openRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QList<SpendBucket> days_;
    double total_ = 0;
    bool active_ = false;
};

/// Four independent facets. An empty ID is the wildcard, not a display label.
class UsageFilters : public QWidget {
    Q_OBJECT
public:
    enum class Facet { Workspace, Bot, Model, Kind };
    Q_ENUM(Facet)
    struct Option {
        QString id;
        QString label;
        double cost = -1; // Omit the amount for options with no usage in the current range.
    };

    explicit UsageFilters(QWidget* parent = nullptr);
    void setOptions(Facet facet, const QList<Option>& options);
    void setFilter(Facet facet, const QString& id);
    [[nodiscard]] QString filter(Facet facet) const;
    [[nodiscard]] bool hasFilters() const;
    [[nodiscard]] Button& resetButton() { return *reset_; }
    [[nodiscard]] bool matches(const QString& workspace, const QString& bot,
                               const QString& model, const QString& kind) const;

public slots:
    void reset();

signals:
    void filtersChanged();

private:
    QList<Select*> fields_;
    Button* reset_;
};

/// Context window composition. Slice shares are relative to used tokens, not the limit.
class ContextBreakdown : public QFrame {
    Q_OBJECT
public:
    enum class Level { Normal, Warning, Critical };
    Q_ENUM(Level)
    struct Slice {
        QString label;
        int tokens = 0;
        QString hint;
        Role colour = Role::Chart1;
    };

    explicit ContextBreakdown(QWidget* parent = nullptr);
    /// Input includes tools, instructions and conversation. Empty slices fall back to conversation.
    void setUsage(int input, int output, int reasoning, int limit, QList<Slice> slices = {});
    [[nodiscard]] QList<Slice> slices() const { return slices_; }
    [[nodiscard]] int usedTokens() const;
    [[nodiscard]] int freeTokens() const;
    [[nodiscard]] int percent() const;
    [[nodiscard]] Level level() const;
    void setNewChatEnabled(bool enabled);
    [[nodiscard]] Button& newChatButton() { return *newChat_; }

signals:
    void detailsRequested();
    void newChatRequested();
    void sliceActivated(int index);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    int limit_ = 0;
    QList<Slice> slices_;
    ContextUsage* usage_;
    Progress* track_;
    QLabel* free_;
    QHBoxLayout* rows_;
    Button* newChat_;
    bool newChatEnabled_ = true;
};

/// Compact running/waiting status. Steps are available by hover, focus and activation.
class ActivityLine : public QWidget {
    Q_OBJECT
public:
    explicit ActivityLine(QWidget* parent = nullptr);
    void setActivity(const QString& text, const QString& title, const QStringList& lines = {},
                     const QString& note = {});
    void setWaiting(bool waiting);
    [[nodiscard]] bool isWaiting() const noexcept { return waiting_; }
    [[nodiscard]] QString text() const;
    [[nodiscard]] QString details() const { return details_; }

signals:
    void activated();
    void waitingChanged(bool waiting);

private:
    bool waiting_ = false;
    QString details_;
    TraceLine* line_;
    QAbstractButton* action_;
    Tooltip* tooltip_;
};

/// Sync snapshot. Counts drive progress; byte totals take precedence in the metric label.
class SyncProgressBar : public QWidget {
    Q_OBJECT
public:
    struct Snapshot {
        QString label;
        qint64 done = 0;
        qint64 total = 0;
        qint64 bytesDone = 0;
        qint64 bytesTotal = 0;
        qint64 alreadySynced = 0;
        bool metadata = false;
    };
    explicit SyncProgressBar(QWidget* parent = nullptr);
    void setProgress(Snapshot progress);
    [[nodiscard]] Snapshot progress() const { return progress_; }
    /// -1 while indeterminate; metadata without a total is the 95% checkpoint.
    [[nodiscard]] int percent() const;
    [[nodiscard]] QString metricText() const;
    void setCompact(bool compact);
    [[nodiscard]] bool isCompact() const noexcept { return compact_; }

signals:
    void percentChanged(int percent);

private:
    Snapshot progress_;
    bool compact_ = false;
    QLabel* label_;
    QLabel* metric_;
    Progress* bar_;
    QLabel* footnote_;
};

} // namespace shadcn
