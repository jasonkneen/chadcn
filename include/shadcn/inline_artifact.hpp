// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/ai_elements_ext.hpp>
#include <shadcn/werk_changes.hpp>

namespace shadcn {

/// An editable, inline C++ artifact. The widget never executes source itself.
/// Connect runRequested to a runner and return its ticket to setProgress and
/// finish. Editing invalidates the ticket; late output cannot replace new code.
class InlineArtifact final : public Artifact {
    Q_OBJECT
public:
    struct Result {
        QString output;
        QString diagnostics{};
        QString error{};
        int exitCode = 0; // -1 if compilation failed before the program ran
        double compileMs = -1;
        double runMs = -1;
    };

    explicit InlineArtifact(QWidget* parent = nullptr);
    void setSource(const QString& source, const QString& fileName = QStringLiteral("main.cpp"));
    [[nodiscard]] QString source() const;
    [[nodiscard]] CodeEditor& editor() const { return *editor_; }
    [[nodiscard]] Button& runButton() const { return *run_; }
    [[nodiscard]] bool isRunning() const { return running_; }
    [[nodiscard]] const Result& result() const { return result_; }
    void setSourceVisible(bool visible);
    /// Install a trusted renderer before setting a result. No module paths are
    /// interpreted from generated source or from the result.
    void setComponent(const QString& tag, JsxPreview::Component component);
    QJsonObject controlState() const;
    void restoreControlState(const QJsonObject& state);
    void setProgress(quint64 ticket, const QString& status);
    /// Returns false for an old ticket. Must be called on the widget's thread.
    bool finish(quint64 ticket, const Result& result);
    /// Restore previously computed output without sending a run request.
    void setResult(const Result& result);
public slots:
    void run();
signals:
    void runRequested(quint64 ticket, const QString& source);
    void sourceChanged(const QString& source);
    void controlStateChanged();
    /// Emitted only on explicit user action. The host decides where to attach it.
    void captureRequested(const QString& kind, const QJsonObject& data);
private:
    void invalidate();
    void refreshEditor();
    CodeEditor* editor_;
    Button *run_, *toggle_, *copy_;
    QLabel* status_;
    QPlainTextEdit* output_;
    JsxPreview* preview_ = nullptr;
    QHash<QString,JsxPreview::Component> components_;
    QString lastSource_;
    Result result_;
    quint64 ticket_ = 0;
    bool running_ = false;
};

} // namespace shadcn
