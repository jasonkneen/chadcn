// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/widgets.hpp>
#include <QMap>
#include <QStringList>

namespace shadcn {
class Command;
class CopyButton;
class ListView;
class Select;
class Textarea;

/// A {name} may occur more than once. Values are literal, not nested templates.
struct PromptTemplate {
    QString id, title, body;
    QString category = {};
    QMap<QString, QString> values = {};
};

class PromptLibrary : public Card {
    Q_OBJECT
public:
    explicit PromptLibrary(QWidget* parent = nullptr);
    void setTemplates(const QList<PromptTemplate>& templates);
    [[nodiscard]] Input& search() const;
    [[nodiscard]] QString currentId() const;
    void setCurrentId(const QString& id);
    [[nodiscard]] Input* variableInput(const QString& name) const { return inputs_.value(name); }
    [[nodiscard]] QString prompt() const;
    [[nodiscard]] bool isReady() const { return ready_; }
signals:
    void currentChanged(const QString& id);
    void promptChanged(const QString& text);
    void used(const QString& id, const QString& text);
private:
    void select(int row);
    void render();
    QList<PromptTemplate> templates_;
    int row_ = -1;
    bool ready_ = false;
    Command* picker_;
    QVBoxLayout* fields_;
    QMap<QString, Input*> inputs_;
    Textarea* preview_;
    QLabel* status_;
    CopyButton* copy_;
    Button* use_;
};

struct MemoryEntry {
    QString id, text, scope;
    bool pinned = false;
    QString source = {};
};

class MemoryPanel : public Card {
    Q_OBJECT
public:
    explicit MemoryPanel(QWidget* parent = nullptr);
    void setMemories(const QList<MemoryEntry>& memories);
    [[nodiscard]] QList<MemoryEntry> memories() const { return entries_; }
    [[nodiscard]] Input& search() const { return *search_; }
    [[nodiscard]] QString scope() const;
    void setScope(const QString& scope);
    [[nodiscard]] QStringList visibleIds() const;
    void setPinned(const QString& id, bool pinned);
    void editMemory(const QString& id, const QString& text);
    void removeMemory(const QString& id);
signals:
    void scopeChanged(const QString& scope);
    void pinnedChanged(const QString& id, bool pinned);
    void memoryEdited(const QString& id, const QString& text);
    void memoryRemoved(const QString& id);
private:
    void rebuild(const QString& editing = {});
    void filter();
    QList<MemoryEntry> entries_;
    Input* search_;
    Select* scope_;
    QVBoxLayout* rows_;
    QLabel* status_;
};

/// Recorded results only. Scores are out of five; 3 earns half credit, 4+ passes.
struct EvaluationCase {
    QString input;
    int score = 0;
    int latencyMs = 0;
    QString expected = {}, output = {};
};

struct EvaluationRun {
    QString id, name;
    QList<EvaluationCase> cases;
    [[nodiscard]] double averageScore() const;
    [[nodiscard]] double passPercent() const;
    [[nodiscard]] double medianLatencyMs() const;
};

/// Compare runs against the first (baseline) and inspect the selected run's cases.
class ExperimentCard : public Card {
    Q_OBJECT
public:
    enum class Metric { Score, PassRate, Latency };
    Q_ENUM(Metric)
    explicit ExperimentCard(QWidget* parent = nullptr);
    void setRuns(const QList<EvaluationRun>& runs);
    [[nodiscard]] Metric currentMetric() const;
    void setMetric(Metric metric);
    [[nodiscard]] QString currentRunId() const;
    void setCurrentRunId(const QString& id);
    [[nodiscard]] QString leaderId() const;
signals:
    void metricChanged(shadcn::ExperimentCard::Metric metric);
    void runChanged(const QString& id);
    void winnerChosen(const QString& id);
private:
    void compare();
    void inspect();
    QList<EvaluationRun> runs_;
    Select* metric_;
    ListView* comparison_;
    ListView* cases_;
    QLabel* detail_;
    Button* choose_;
};
} // namespace shadcn
