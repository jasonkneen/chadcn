// SPDX-License-Identifier: MIT
#pragma once

#include "ui.hpp"
#include "appearance.hpp"
#include "user_themes.hpp"
#include "acp.hpp"
#include <QDateTime>
#include <QMap>
#include <QTimer>
#include <QStackedWidget>
#include <QSplitter>

namespace werkapp {

struct Turn {
    QString prompt, reply, error, modelId;
    QDateTime created;
    qint64 inputTokens = 0, outputTokens = 0;
    double cost = 0;
    bool hasCost = false;
    QJsonObject artifacts; // Per-fence edits and completed results, keyed by ordinal.
    QVariantList fileComments; // Only excerpts explicitly attached by the user.
};
struct Thread {
    QString id, title, workspace, branch, age;
    bool unread = false;
    bool archived = false;
    QString prompt; // An unsent draft, never dispatched on restore.
    QList<Turn> turns;
    QDateTime updated;
    QString modelId, effort;
    int contextLimit = 0;
};
struct Workspace {
    QString id, name, folder;
};
enum class Area { Thread, Tab, Workspace, Tasks, Bots, Memory, Scratchpad, Settings, Start, Panel, Mobile, Other };
struct Destination {
    QString id, title, glyph;
    Area area;
};
const QList<Destination>& destinations();

// One navigation owner for both the desktop frame and phone layout. Pages are
// mounted lazily and retained across visits; there are no gallery dependencies.
class Shell final : public QWidget {
    Q_OBJECT
public:
    explicit Shell(const QString& initial = {}, Appearance appearance = {}, bool reduced = false);
    ~Shell() override;
    bool onboardingComplete() const { return onboarded_; }
    void finishOnboarding();
    QString home() const;
    QString workspaceFolder() const;
    QString workspaceBranch() const;
    bool workspaceReady() const;
    bool flagEnabled(const QString& id) const;
    void setFlag(const QString& id, bool enabled);
    void addFileComment(const QString& path, int line, const QString& excerpt, const QString& comment);
    void setTypography(const QString& ui, int pixels, const QString& mono, int codePixels);
    bool destinationEnabled(const Destination& d) const;
    // Domain pages store only JSON-compatible values. Changes are flushed on
    // navigation, on exit and after edits; model/profile stores stay separate.
    void saveState();
    void scheduleSave();
    void setTurns(const QString& id, const QList<Turn>& turns);
    void setDraft(const QString& id, const QString& text);
    QByteArray exportThread(const QString& id) const;
    QString importThread(const QString& text);
    void refreshFiles();
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
    void openChange(const QString& path, const QString& source, const QByteArray& status);
#endif
    QString readDocument(const QString& path, QString* error = nullptr);
    QString saveDocument(const QString& path, const QString& text, const QString& expected);
    bool hasWorkspace() const { return !workspaceId_.isEmpty(); }
    void go(const QString& id);
    void back();
    void showPanel(const QString& id);
    void showCommands();
    void quickOpen();
    void notify(const QString& message, const QString& detail = {});
    const Appearance& appearance() const { return appearance_; }
    UserThemes userThemes;
    void setTheme(const QString& id);
    void setMode(const QString& mode);
    void syncSystemMode();
    void setReducedMotion(bool enabled);
    void setRailNames(bool enabled);
    bool dark() const;
    bool reducedMotion() const;
    bool railNames() const;
    bool mobile() const { return phone_; }
    QString current() const { return location_; }
    QString workspaceId() const { return workspaceId_; }
    QString workspaceName() const;
    const QList<Workspace>& workspaces() const { return workspaces_; }
    const QList<Thread>& threads() const { return threads_; }
    Thread thread(const QString& id) const;
    QString activeThread() const { return threadId_; }
    void startThread(const QString& prompt, const QString& modelId = {});
    void sendNewThread(const QString& prompt, const Model& model);
    void setArchived(const QString& id, bool archived);
    void selectWorkspace(const QString& id);
    bool saveWorkspace(const QString& name, const QString& folder, bool create, bool initialize = false);
    // documents is an index. Native content is loaded on demand, never copied
    // wholesale into preferences. Browser documents live in the local store.
    ModelStore models{this};
    Agents agents{models,this};
    QMap<QString, QString> documents;
    QVariantMap preferences;

signals:
    void appearanceChanged();
    void filesChanged();
    void diffRequested(const QString& path);
    void threadsChanged();
    void workspaceChanged();
    void preferencesChanged();
    void mcpChanged();
    void flagsChanged();
    void fileCommentsChanged();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    Appearance appearance_;
    void loadState();
    void ensureDefaultWorkspace();
    void activateWorkspace(const QString& id);
    void resetWorkspaceViews();
    QString startupPage(const QString& initial) const;
    bool onboarded_ = false, stateReady_ = false, saving_ = false;
    QString stateError_;
    QTimer saveTimer_;
    QMap<QString, QMap<QString,QString>> localDocuments_;
    QString lastThread_, revision_;
    void forgetPage(const QString& key);
    void newThread(const QString& prompt, const Model& model, bool send);
    void applyAppearance(bool reduced);
    void route(const QString& id, bool record);
    void layoutFrame(bool animate = false);
    void setPaneExtent(QSplitter* split, QWidget* pane, int target, bool animate);
    void updateNavigation();
    void buildRail();
    void rebuildSidebar();
    void selectSidebarRow();
    void resetOverview();
    void buildPanel();
    void buildShortcuts();
    void sheet();
    void showMobileMenu();
    void setDockBottom(bool bottom);
    void showDialog(const QString& id);
    void openTab(const Destination& dest);
    struct ChangeTarget { QString source; QByteArray status; };
    QMap<QString, ChangeTarget> changeTargets_;
    QWidget* diffPage(const QString& path);
    QString readChange(const QString& path, QString& before, QString& after);
    void closeTab(const QString& id);
    void configurePane(const QString& pane);
    void updateStrips();
    void updatePath();
    void openBrowserMenu();
    void loadPanel(const QString& id);
    void handleThreadAction(const QString& id, const QString& action);
    void switchPanelTools();
    QString groupName(Area area) const;
    Destination lookup(const QString& id) const;
    QWidget* createPage(const Destination& dest);
    QWidget* mobilePage(const QString& id);
    QList<Thread> threads_;
    QList<Workspace> workspaces_;
    QString location_, threadId_, workspaceId_, panelId_ = "files";
    QString underlying_ = "new-thread", conversationId_ = "new-thread";
    QString sidebarSection_;
    ScrollArea* sidebarScroll_ = nullptr;
    int sidebarWidth_ = 250, panelWidth_ = 310, panelHeight_ = 280;
    bool toolsOnSide_ = false;
    bool panelAvailable() const;
    QHash<QString, QAbstractButton*> toolButtons_;
    bool phone_ = false, sideOpen_ = true, panelOpen_ = false, dockBottom_ = false;
    bool navigating_ = false;
    WindowBar* bar_;
    QWidget *pathGap_, *phoneBar_, *frame_, *sidebar_, *panel_, *panelTools_, *desktop_;
    PanelAction *phoneBack_, *phoneMenu_, *phonePanel_, *addTab_, *paletteButton_;
    QBoxLayout *panelBox_, *toolsBox_;
    TabPath* path_;
    QLabel *title_, *phoneTitle_;
    AppRail* rail_;
    MobileNavigation* mobileNav_;
    QSplitter *split_, *inner_;
    QStackedWidget *root_, *pages_, *panels_, *conversations_;
    PaneManager* panes_;
    QHash<QString, QWidget*> cache_, panelPages_;
    Sonner* toasts_;
};

// Factories return an unmounted widget. The shell owns it once mounted.
QWidget* conversationPage(Shell& app, const QString& id);
QWidget* usagePage(Shell& app);
#ifdef Q_OS_MACOS
QWidget* terminalPage(Shell& app);
#endif
QWidget* startPage(Shell& app, const QString& id);
QWidget* settingsPage(Shell& app, const QString& id);
QWidget* modelsPage(Shell& app);
void mcpSettings(Shell& app, Page p);
QList<SettingsSelect::Option> permissionModes(const AgentProfile& profile = {});
QString permissionLabel(const AgentProfile& profile, const QString& mode = {});
void addProvider(Shell& app, std::function<void(QString)> added);
void editCustomModel(Shell& app, const QString& profile, const Model& existing = {});
void submitFirst(QWidget* conversation, const QString& prompt);
QWidget* productivityPage(Shell& app, const QString& id);
QWidget* projectsPage(Shell& app, const QString& id);
QWidget* studioPage(Shell& app, const QString& id);
QWidget* studioPanel(Shell& app, const QString& id);
void connectProvider(Shell& app, QWidget* owner, const QString& profile, std::function<void(QString)> connected);
QWidget* browserPage(Shell& app);
} // namespace werkapp
