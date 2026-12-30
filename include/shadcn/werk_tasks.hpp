// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/overlays.hpp>

#include <QDateTime>
#include <QSet>
#include <QTimeEdit>
#include <functional>

class QMimeData;

namespace shadcn {

/// Stable, non-empty ids are shared across the board, editor and link picker.
/// Source is a display name; the host supplies the tasks from enabled sources.
struct WerkTask {
    enum class Status { InStage, Working, Waiting, SentBack, Done };
    struct Step {
        QString id;
        QString text;
        bool done = false;
        bool operator==(const Step&) const = default;
    };
    QString id;
    QString title;
    QString stageId = {};
    Status status = Status::InStage;
    QString notes = {};
    QString source = QStringLiteral("Local");
    QString key = {};
    QString workspace = {};
    QString assignee = {};
    QDate plannedFor = {};
    QList<Step> checklist = {};
    QString threadId = {};
    bool dismissed = false;
    bool operator==(const WerkTask&) const = default;
};

struct WerkStage {
    QString id;
    QString name;
    bool gate = false; // A forward move here waits for approval.
    bool completes = false; // For a Done column rather than another work stage.
    bool operator==(const WerkStage&) const = default;
};

class KanbanBoard;

/// Enter or click opens a task. Ctrl+arrows request a move; arrows without
/// Ctrl browse the board. A stand-alone card emits the same action signals.
class TaskCard : public Card {
    Q_OBJECT
  public:
    explicit TaskCard(QWidget* parent = nullptr);
    explicit TaskCard(const WerkTask& task, QWidget* parent = nullptr);
    [[nodiscard]] WerkTask task() const { return task_; }
    void setTask(const WerkTask& task);
    /// A custom drag handle can pass this to QDrag::setMimeData (takes ownership).
    [[nodiscard]] QMimeData* createDragData() const;
  signals:
    void activated(const QString& id);
    void moveRequested(const QString& id, int stageDelta, int rowDelta);
    void completionRequested(const QString& id, bool completed);
    void removeRequested(const QString& id);
  protected:
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
  private:
    friend class KanbanBoard;
    void present(const WerkTask& task, bool previous, bool next);
    KanbanBoard* board_ = nullptr;
    WerkTask task_;
    QLabel* title_;
    QLabel* key_;
    QLabel* status_;
    QLabel* details_;
    QLabel* checks_;
    QWidget* checklist_;
    Button* remove_;
    Button* back_;
    Button* next_;
    bool hasNext_ = false;
    bool pressed_ = false;
    QPoint pressPosition_;
};

/// Ordered stages with stable card widgets during moves. Snapshot setters
/// reject duplicate/empty ids and blank titles atomically. Retired stage ids
/// fall back to the first stage, as in Werk. Listen to tasksChanged to persist.
class KanbanBoard : public QWidget {
    Q_OBJECT
  public:
    explicit KanbanBoard(QWidget* parent = nullptr);
    /// Visibility affects presentation only. Existing cards retain focus and task data.
    struct CardFields {
        bool key = true, status = true, assignee = true, date = true, checklist = true, source = true;
        int titleSize = 13, cardGap = 7;
        bool operator==(const CardFields&) const = default;
    };
    [[nodiscard]] CardFields cardFields() const { return fields_; }
    void setCardFields(CardFields fields);
    [[nodiscard]] QList<WerkStage> stages() const;
    [[nodiscard]] QList<WerkTask> tasks() const;
    bool setStages(const QList<WerkStage>& stages);
    bool setTasks(const QList<WerkTask>& tasks);
    bool addTask(const WerkTask& task);
    bool updateTask(const WerkTask& task);
    bool removeTask(const QString& id);
    /// Final zero-based row in the destination after removing the card; -1 appends.
    bool moveTask(const QString& id, const QString& stageId, int row = -1);
    /// Borrowed until removal or a snapshot replacement. Use updateTask for edits.
    [[nodiscard]] TaskCard* card(const QString& id) const;
    [[nodiscard]] Input& newTaskInput() { return *newTask_; }
  signals:
    void taskActivated(const QString& id);
    void taskAdded(const shadcn::WerkTask& task);
    void taskRemoved(const QString& id);
    void taskMoved(const QString& id, const QString& fromStageId, const QString& toStageId, int row);
    void tasksChanged();
    void stagesChanged();
  protected:
    void resizeEvent(QResizeEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
  private:
    friend class TaskCard;
    struct Column {
        WerkStage stage;
        QWidget* panel;
        QLabel* count;
        QLabel* empty;
        QVBoxLayout* stack;
        QList<TaskCard*> cards;
    };
    int stageIndex(const QString& id) const;
    void load(const QList<WerkTask>& tasks);
    void insert(const WerkTask& task, int column);
    bool replace(TaskCard* card, WerkTask task, int column, int row);
    void refresh();
    void navigate(TaskCard* card, int stageDelta, int rowDelta, bool move);
    TaskCard* dragSource(const QDropEvent* event) const;
    bool dropPosition(const QDropEvent* event, int& column, int& row);
    void arrangeColumns();
    CardFields fields_;
    QList<Column> columns_;
    ScrollArea* scroll_;
    QWidget* entry_;
    int entryColumn_ = 0;
    Input* newTask_;
    QWidget* marker_;
};

/// Save is asynchronous. Resolve each saveRequested with finishSave; an error
/// keeps the dialog open. Escape, outside click and Cancel all mean keep editing.
class UnsavedChangesDialog : public Dialog {
    Q_OBJECT
  public:
    explicit UnsavedChangesDialog(QWidget* parent = nullptr);
    enum { Discarded = 2 }; // Accepted = saved, Rejected = cancelled
    [[nodiscard]] bool isPending() const noexcept { return pending_; }
    [[nodiscard]] QString saveError() const { return error_->text(); }
    [[nodiscard]] Button& saveButton() { return *save_; }
    [[nodiscard]] Button& discardButton() { return *discard_; }
    [[nodiscard]] Button& cancelButton() { return *cancel_; }
  public slots:
    void open() override;
    void save();
    void finishSave(const QString& error = {});
    void discard();
    void done(int result) override;
  signals:
    void saveRequested();
    void saved();
    void discarded();
    void cancelled();
  protected:
    void showEvent(QShowEvent* event) override;
  private:
    void setPending(bool pending, const QString& error = {});
    QLabel* error_;
    Button* cancel_;
    Button* discard_;
    Button* save_;
    bool pending_ = false;
    bool closing_ = false;
};

/// A draft editor. setTask loads a snapshot, saveRequested gives the host a
/// validated copy and finishSave commits it or keeps the draft for retry.
class TaskDetailPanel : public QWidget {
    Q_OBJECT
  public:
    explicit TaskDetailPanel(QWidget* parent = nullptr);
    void setTask(const WerkTask& task);
    void setWorkspaces(const QStringList& names);
    [[nodiscard]] WerkTask task() const { return task_; }
    [[nodiscard]] WerkTask draft() const;
    [[nodiscard]] bool isDirty() const noexcept { return dirty_; }
    [[nodiscard]] bool isPending() const noexcept { return pending_; }
    [[nodiscard]] QString saveError() const { return error_->text(); }
    [[nodiscard]] Input& titleInput() { return *title_; }
    [[nodiscard]] Textarea& notesInput() { return *notes_; }
    [[nodiscard]] Select& statusSelect() { return *status_; }
    [[nodiscard]] DatePicker& plannedDate() { return *planned_; }
    [[nodiscard]] QListWidget& checklist() { return *steps_; }
    bool addStep(const QString& text);
    bool removeStep(const QString& stepId);
  public slots:
    void save();
    void finishSave(const QString& error = {});
    void discard();
    /// Prompts before leaving a dirty task. Listen for closeRequested to hide.
    void requestClose();
  signals:
    void dirtyChanged(bool dirty);
    void saveRequested(const shadcn::WerkTask& task);
    void saved(const shadcn::WerkTask& task);
    void discarded();
    void closeRequested();
    void deleteRequested(const QString& id);
    void openThreadRequested(const QString& threadId);
    void startThreadRequested(const QString& id);
  private:
    void edited();
    void refresh(const QString& error = {});
    void selectWorkspace(const QString& workspace);
    WerkTask task_;
    WerkTask submitted_;
    bool loading_ = false;
    bool dirty_ = false;
    bool dismissed_ = false;
    bool pending_ = false;
    QLabel* source_;
    ScrollArea* body_;
    Input* title_;
    Textarea* notes_;
    Select* status_;
    Input* assignee_;
    Select* workspace_;
    DatePicker* planned_;
    QListWidget* steps_;
    Input* newStep_;
    Button* thread_;
    Button* remove_;
    Button* discard_;
    Button* save_;
    QLabel* error_;
    UnsavedChangesDialog* confirm_;
};

/// A right sheet for linking existing, non-dismissed tasks. Selection survives
/// filtering. Linked rows are checked but never submitted again.
class TaskDrawer : public Sheet {
    Q_OBJECT
  public:
    explicit TaskDrawer(QWidget* parent = nullptr);
    void setWorkspaceName(const QString& name);
    void setTasks(const QList<WerkTask>& tasks);
    void setLinkedTaskIds(const QSet<QString>& ids);
    [[nodiscard]] QStringList selectedTaskIds() const;
    [[nodiscard]] bool isPending() const noexcept { return pending_; }
    [[nodiscard]] QString linkError() const { return error_->text(); }
    [[nodiscard]] Input& searchInput() { return *search_; }
    [[nodiscard]] Select& sourceSelect() { return *source_; }
    [[nodiscard]] QListWidget& list() { return *list_; }
    [[nodiscard]] Button& linkButton() { return *link_; }
  public slots:
    void link();
    void finishLink(const QString& error = {});
    void done(int result) override;
  signals:
    void selectionChanged(const QStringList& ids);
    void linkRequested(const QStringList& ids);
  protected:
    void showEvent(QShowEvent* event) override;
  private:
    void rebuild();
    void filter();
    void refresh(const QString& error = {});
    QList<WerkTask> tasks_;
    QSet<QString> linked_;
    QSet<QString> picked_;
    bool pending_ = false;
    Input* search_;
    Select* source_;
    QListWidget* list_;
    QLabel* empty_;
    QLabel* count_;
    QLabel* error_;
    Button* cancel_;
    Button* link_;
};

/// Local wall-clock draft. Only Once uses date, Hourly uses minute instead
/// of time, and Weekly uses day (Qt's Monday=1 ... Sunday=7).
struct WerkSchedule {
    enum class Kind { Once, Hourly, Daily, Weekdays, Weekly };
    QString message;
    Kind kind = Kind::Once;
    QDate date = {};
    QTime time = QTime(9, 0);
    int minute = 0;
    Qt::DayOfWeek day = Qt::Monday;
    bool operator==(const WerkSchedule&) const = default;
    /// Strictly after the given instant; invalid for a past or nonexistent one-off.
    [[nodiscard]] QDateTime nextRun(QDateTime after = QDateTime::currentDateTime()) const;
};

/// Inline workspace forms omit the standalone welcome page and auxiliary controls.
enum class WerkTaskLayout { Standalone, Inline };

/// Editors and a local next-run preview, not a timer or a scheduler service.
class SchedulePicker : public QWidget {
    Q_OBJECT
  public:
    enum class Preset { In30Minutes, In1Hour, In3Hours, TomorrowNine, NextMondayNine };
    Q_ENUM(Preset)
    explicit SchedulePicker(QWidget* parent = nullptr);
    explicit SchedulePicker(WerkTaskLayout layout, QWidget* parent = nullptr);
    [[nodiscard]] WerkSchedule schedule() const;
    bool setSchedule(const WerkSchedule& schedule);
    void pick(Preset preset, QDateTime now = QDateTime::currentDateTime());
    [[nodiscard]] Textarea& messageInput() { return *message_; }
    [[nodiscard]] Select& repeatSelect() { return *repeat_; }
    [[nodiscard]] DatePicker& datePicker() { return *date_; }
    [[nodiscard]] QTimeEdit& timeEdit() { return *time_; }
    [[nodiscard]] Select& daySelect() { return *day_; }
    [[nodiscard]] Select& minuteSelect() { return *minute_; }
    [[nodiscard]] bool isPending() const noexcept { return pending_; }
    [[nodiscard]] QString error() const { return error_->text(); }
  public slots:
    void submit();
    void finishSave(const QString& error = {});
    void cancel();
  signals:
    void scheduleChanged(const shadcn::WerkSchedule& schedule);
    void scheduleRequested(const shadcn::WerkSchedule& schedule);
    void cancelled();
  private:
    void edited();
    void refresh(const QString& error = {});
    bool loading_ = false;
    bool pending_ = false;
    bool inline_;
    QWidget* frequency_;
    Textarea* message_;
    Select* repeat_;
    Select* preset_;
    DatePicker* date_;
    QTimeEdit* time_;
    Select* day_;
    Select* minute_;
    QLabel* preview_;
    QLabel* error_;
    Button* cancel_;
    Button* submit_;
};

/// Werk's setup flow. Supply provider/model, app and import catalogs; empty
/// catalogs omit optional pages. The host handles sign-in and persistence.
class OnboardingStepper : public QWidget {
    Q_OBJECT
  public:
    enum class Step { Welcome, Appearance, Provider, Model, Apps, Import };
    Q_ENUM(Step)
    struct Provider {
        QString name;
        QStringList models = {}; // empty means automatic model choice
    };
    explicit OnboardingStepper(QWidget* parent = nullptr);
    explicit OnboardingStepper(WerkTaskLayout layout, QWidget* parent = nullptr);
    void setProviders(const QList<Provider>& providers);
    void setApps(const QStringList& apps);
    void setImportSources(const QStringList& sources);
    /// Called after built-in validation. Return an empty string to advance.
    void setValidator(std::function<QString(Step)> validator);
    [[nodiscard]] QList<Step> steps() const;
    [[nodiscard]] Step currentStep() const noexcept { return current_; }
    [[nodiscard]] bool isComplete() const noexcept { return complete_; }
    [[nodiscard]] bool isBusy() const noexcept { return busy_; }
    [[nodiscard]] QString error() const { return error_->text(); }
    [[nodiscard]] QString appearance() const;
    [[nodiscard]] QString provider() const;
    [[nodiscard]] QString model() const;
    [[nodiscard]] QStringList selectedApps() const;
    [[nodiscard]] QStringList selectedImports() const;
    [[nodiscard]] Select& appearanceSelect() { return *appearance_; }
    [[nodiscard]] Select& providerSelect() { return *provider_; }
    [[nodiscard]] Select& modelSelect() { return *model_; }
    [[nodiscard]] QListWidget& appList() { return *apps_; }
    [[nodiscard]] QListWidget& importList() { return *imports_; }
  public slots:
    void setBusy(bool busy);
    bool next();
    bool skip();
    bool back();
    /// Only steps before the current one are reachable without validation.
    bool goBackTo(shadcn::OnboardingStepper::Step step);
    void restart();
  signals:
    void currentStepChanged(shadcn::OnboardingStepper::Step step);
    void stepCompleted(shadcn::OnboardingStepper::Step step, bool skipped);
    void completed();
  protected:
    void keyPressEvent(QKeyEvent* event) override;
  private:
    bool advance(bool skip);
    void showStep(Step step);
    void refresh(const QString& error = {});
    bool inline_;
    Step current_ = Step::Welcome;
    bool busy_ = false;
    bool complete_ = false;
    std::function<QString(Step)> validator_;
    QLabel* heading_;
    QLabel* description_;
    QLabel* error_;
    QStackedWidget* pages_;
    Select* appearance_;
    QWidget* appearanceTabs_;
    Select* provider_;
    Select* model_;
    QListWidget* apps_;
    QListWidget* imports_;
    QList<Button*> stops_;
    Button* back_;
    Button* skip_;
    Button* next_;
};

} // namespace shadcn

Q_DECLARE_METATYPE(shadcn::WerkTask)
Q_DECLARE_METATYPE(shadcn::WerkSchedule)
