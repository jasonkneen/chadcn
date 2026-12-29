// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/widgets.hpp>
#include <QList>
#include <optional>

class QButtonGroup;

namespace shadcn {

class Accordion;

/// Task times are milliseconds since epoch. Without an end, a block reaches now.
/// Snapshots use unique, non-empty IDs. Browsing includes tasks outside the window.
class AgentLanes : public Card {
    Q_OBJECT
public:
    enum class Status { Done, Running, Waiting, Failed };
    Q_ENUM(Status)
    struct Agent {
        QString id, name;
        QString model = {};
        bool operator==(const Agent&) const = default;
    };
    struct Task {
        QString id, agentId, title;
        Status status = Status::Running;
        qint64 startMs = 0;
        std::optional<qint64> endMs = {};
        QString detail = {};
        QString handoffTo = {};
        bool operator==(const Task&) const = default;
    };

    explicit AgentLanes(QWidget* parent = nullptr);
    bool setLanes(const QList<Agent>& agents, const QList<Task>& tasks);
    bool setTasks(const QList<Task>& tasks) { return setLanes(agents_, tasks); }
    [[nodiscard]] QList<Agent> agents() const { return agents_; }
    [[nodiscard]] QList<Task> tasks() const { return tasks_; }
    /// Pass std::nullopt to resume following the system clock.
    void setNow(std::optional<qint64> nowMs);
    void setSpan(qint64 milliseconds);
    [[nodiscard]] QString currentTaskId() const;
    bool selectTask(const QString& id);
    bool renameTask(const QString& id, const QString& title);
    /// Only waiting tasks can be decided. Approval resumes; rejection ends the task.
    bool decide(const QString& id, bool approve);
signals:
    void taskSelected(const QString& id);
    void taskRenamed(const QString& id, const QString& title);
    void taskApproved(const QString& id);
    void taskRejected(const QString& id);
protected:
    void keyPressEvent(QKeyEvent* event) override;
private:
    class Timeline;
    void browse(int delta);
    void refresh();
    void edit(bool enabled);
    QList<Agent> agents_;
    QList<Task> tasks_;
    int current_ = -1;
    Timeline* timeline_;
    QLabel* summary_;
    QWidget* inspector_;
    QLabel* context_;
    QLabel* name_;
    QLabel* detail_;
    Input* editor_;
    Button* edit_;
    Button* previous_;
    Button* next_;
    Button* approve_;
    Button* reject_;
};

/// A local policy preview. Pinned actions require review at every level.
class AutonomyDial : public Card {
    Q_OBJECT
public:
    enum class Level { AlwaysAsk, IfRisky, FullAuto };
    Q_ENUM(Level)
    enum class Risk { Safe, Risky, Destructive };
    Q_ENUM(Risk)
    struct Action {
        QString id, label;
        Risk risk = Risk::Safe;
        QString detail = {};
        QString icon = {}; // werkIcon name
        bool pinned = false;
        bool operator==(const Action&) const = default;
    };

    explicit AutonomyDial(QWidget* parent = nullptr);
    bool setActions(const QList<Action>& actions);
    [[nodiscard]] QList<Action> actions() const { return actions_; }
    [[nodiscard]] Level level() const { return level_; }
    void setLevel(Level level);
    bool setPinned(const QString& id, bool pinned);
    [[nodiscard]] bool asksFirst(const QString& id) const;
signals:
    void levelChanged(shadcn::AutonomyDial::Level level);
    void pinnedChanged(const QString& id, bool pinned);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
private:
    bool moveLevel(int key);
    void regroup();
    struct Group {
        QVBoxLayout* rows;
        Badge* count;
        QLabel* empty;
    };
    Level level_ = Level::IfRisky;
    QList<Action> actions_;
    QButtonGroup* levels_;
    QLabel* hint_;
    Group groups_[2];
    QList<Button*> pins_;
};

/// Pending decisions only. Preview never answers an item. An answer removes it
/// before notifying the host, which can safely install a replacement snapshot.
class DecisionInbox : public Card {
    Q_OBJECT
public:
    struct Decision {
        QString id, title;
        QString detail = {};
        QString primary = QStringLiteral("Approve");
        QString secondary = QStringLiteral("Reject");
        bool collapsed = false;
        bool operator==(const Decision&) const = default;
    };

    explicit DecisionInbox(QWidget* parent = nullptr);
    bool setDecisions(const QList<Decision>& decisions);
    [[nodiscard]] QList<Decision> decisions() const { return decisions_; }
    bool preview(const QString& id);
    bool approve(const QString& id);
    bool reject(const QString& id);
signals:
    void previewed(const QString& id);
    void approved(const QString& id);
    void rejected(const QString& id);
private:
    bool answer(QString id, bool approve);
    void refresh();
    QList<Decision> decisions_;
    Accordion* list_;
    QLabel* heading_;
    QLabel* receipt_;
};

} // namespace shadcn
