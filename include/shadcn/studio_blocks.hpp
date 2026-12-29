// SPDX-License-Identifier: MIT
// Adapted from chadcn/packages/ui/src, Copyright (c) 2026 Jason Kneen.
#pragma once

#include <QJsonObject>
#include <QTimer>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QVBoxLayout;

namespace shadcn {
class Button;
class ChipSelect;
class Popover;
class Textarea;
namespace detail { class SchemaFields; }

/// Visual and JSON editors share the last valid object schema. Invalid drafts
/// remain editable but never replace schema() or emit schemaChanged.
class SchemaBuilder : public QWidget {
    Q_OBJECT
public:
    explicit SchemaBuilder(QWidget* parent = nullptr);
    [[nodiscard]] QJsonObject schema() const { return schema_; }
    [[nodiscard]] QString json() const;
    [[nodiscard]] QString validationError() const { return error_; }
    [[nodiscard]] bool isValid() const { return error_.isEmpty(); }
    [[nodiscard]] QPlainTextEdit& codeEditor() const { return *code_; }
    bool setJson(const QString& json);
    bool setSchema(const QJsonObject& schema);
signals:
    void schemaChanged(const QJsonObject& schema);
    void validationChanged(const QString& error);
private:
    void readCode();
    void readFields();
    void commit(const QJsonObject& schema, const QString& error);
    detail::SchemaFields* fields_;
    QPlainTextEdit* code_;
    Button* format_;
    QLabel* warning_;
    QJsonObject schema_;
    QString error_;
};

/// Local composer. Model IDs and app actions are showcase data, not services.
class AIChatBar : public QWidget {
    Q_OBJECT
public:
    struct Model { QString id, name, effort; QStringList efforts; };
    struct Context { QString kind, label; };
    struct Message {
        QString text, mode, model, effort;
        bool automatic = false;
        QList<Context> context;
        QStringList files;
    };
    explicit AIChatBar(QWidget* parent = nullptr);
    [[nodiscard]] Textarea& editor() const { return *editor_; }
    [[nodiscard]] Message draft() const;
    [[nodiscard]] bool isBusy() const { return busy_; }
    [[nodiscard]] qsizetype queuedCount() const { return queue_.size(); }
    void setModels(const QList<Model>& models);
    bool selectModel(const QString& id, const QString& effort = {});
    void addContext(const Context& item);
    void addFiles(const QStringList& paths);
    void setUpgradeVisible(bool visible);
public slots:
    void submit();
    /// Set true on submission to queue follow-ups, false to deliver the next one.
    void setBusy(bool busy);
signals:
    void submitted(const shadcn::AIChatBar::Message& message);
    void stopRequested();
    void upgradeRequested();
protected:
    bool eventFilter(QObject*, QEvent*) override;
private:
    void showModels();
    void showContext(const QString& category = {});
    void refresh();
    void refreshQueue();
    void refreshChips();
    Textarea* editor_;
    ChipSelect* mode_;
    Button *model_, *context_, *send_, *fold_;
    QWidget *banner_, *chips_, *queued_;
    QVBoxLayout* queueRows_;
    Popover* picker_;
    QList<Model> models_;
    Message selection_;
    QList<Message> queue_;
    QStringList installed_{"Anthropic", "Spacelift", "GitHub"};
    bool busy_ = false;
};

/// A host-driven progress list, or a timed local preview when autoPlay is on.
class AITodoList : public QWidget {
    Q_OBJECT
public:
    struct Part { QString value; bool chip = false; };
    struct Task { QString id; QList<Part> parts; };
    explicit AITodoList(QWidget* parent = nullptr);
    void setTasks(const QList<Task>& tasks);
    [[nodiscard]] QList<Task> tasks() const { return tasks_; }
    void setAutoPlay(bool enabled);
    [[nodiscard]] bool autoPlay() const { return autoPlay_; }
    [[nodiscard]] bool isFolded() const { return folded_; }
    [[nodiscard]] int completedCount() const { return done_; }
    void setUsage(int seconds, int tokens, int percent = 73);
public slots:
    void restart();
    void setCompletedCount(int count);
    void setFolded(bool folded);
signals:
    void completed();
    void foldedChanged(bool folded);
protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent*) override;
private:
    void play();
    void render();
    QList<Task> tasks_;
    QTimer clock_;
    Button *toggle_, *usage_;
    QLabel* count_;
    QWidget* rows_;
    int visible_ = 0, done_ = 0, elapsed_ = 0, percent_ = 73;
    bool autoPlay_ = true, folded_ = false, finished_ = false;
};
} // namespace shadcn

Q_DECLARE_METATYPE(shadcn::AIChatBar::Message)
