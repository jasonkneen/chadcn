// SPDX-License-Identifier: MIT
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QWidget>
#include <memory>

namespace shadcn {

/// A visual agent workspace. The application owns the transport and decides
/// when to perform an operation; replaying a layout never repeats a request.
class AgentComposer final : public QWidget {
    Q_OBJECT
public:
    enum class Panel { Activity, Changes, Files, History };
    Q_ENUM(Panel)
    enum class Status { Waiting, Active, Done, Failed };
    Q_ENUM(Status)
    explicit AgentComposer(QWidget* parent = nullptr);
    ~AgentComposer() override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    QPlainTextEdit& editor() const;
    /// Opt in to a per-workspace QSettings group. Empty disables persistence.
    void setLayoutSettingsKey(const QString& key);
    void setWorkspace(const QString& name, const QStringList& paths = {});
    void setModels(const QStringList& names, const QString& selected = {});
    QString model() const;
    QString mode() const;
    /// Current per-run folder focus, skill IDs, capabilities flag and effort level.
    [[nodiscard]] QJsonObject runOptions() const;
    [[nodiscard]] QString activePicker() const;
    [[nodiscard]] bool cardVisible(const QString& id) const;
    QStringList roles() const;
    void setRoles(const QStringList& roles);
    /// Replaces the sample thumbnails. Up to six are shown; select up to four.
    void setReferences(const QList<QImage>& images);
    bool addReference(const QImage& image);
    QList<QImage> selectedReferences() const;
    bool running() const;
    double zoom() const;
    QPointF cardPosition(const QString& id) const;
    /// A click on an agent toggles just that agent's detail, not the whole workspace.
    [[nodiscard]] bool isAgentExpanded(int index) const;
    /// Apply a typed event from the host, for example agent_start, delta,
    /// agent_done, changes, approval, complete or error. No commands run here.
    void acceptEvent(const QJsonObject& event);
    void setAgentStatus(int index, Status status, const QString& detail = {});
    void notify(const QString& text);
    bool inspectorVisible() const;
    Panel panel() const;

public slots:
    void submit();
    void stop();
    /// Kept for source compatibility. The real workspace's circular arrow recenters.
    void replay();
    void fitView();
    void setZoom(double factor);
    void showInspector(shadcn::AgentComposer::Panel panel = Panel::Activity);
    void closeInspector();

signals:
    void submitted(const QString& prompt, const QString& model, const QString& mode, const QStringList& roles);
    void stopRequested();
    void settingsRequested();
    void pickerRequested(const QString& kind);
    void choiceRequested(const QString& kind, const QString& value);
    void fileRequested(const QString& path);
    void referencesChanged();
    void imageRequested();
    void voiceRequested();
    void approvalRequested(const QString& id, bool approved);
    void changesRequested(bool apply);
    void changePreviewRequested(const QString& path);
    void changeDecisionRequested(const QString& path, bool apply);
    void cardMoved(const QString& id, const QPointF& position);
    void zoomChanged(double factor);
    void replayFinished();
    void runningChanged(bool running);

protected:
    bool event(QEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void changeEvent(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
private:
    void paintContent(QPainter& painter, bool gpu);
    struct State;
    std::unique_ptr<State> d;
};

} // namespace shadcn
