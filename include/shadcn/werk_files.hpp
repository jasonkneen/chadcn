// SPDX-License-Identifier: MIT
// Native document, pane and file controls inspired by Werk's desktop renderer.
#pragma once

#include <shadcn/controls.hpp>
#include <shadcn/navigation.hpp>

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QTabBar>
#include <QTreeView>

class QDrag;
class QGraphicsView;
class QMimeData;
class QStandardItemModel;
class QSyntaxHighlighter;

namespace shadcn {

/// Populate the + menu with the actions the host supports, including jumps to
/// other documents. Adjacent choices with the same section are grouped.
class NewTabMenu : public DropdownMenu {
    Q_OBJECT
public:
    struct Choice {
        QString id;
        QString label;
        QString section = {};
        QIcon icon = {};
        bool enabled = true;
    };
    explicit NewTabMenu(QWidget* parent = nullptr);
    void setChoices(const QList<Choice>& choices);
    [[nodiscard]] QList<Choice> choices() const { return choices_; }
    void setSplitEnabled(bool enabled);
    [[nodiscard]] bool splitEnabled() const { return split_; }
signals:
    void actionRequested(const QString& id);
    void splitRequested(Qt::Edge edge);
private:
    void rebuild();
    QList<Choice> choices_;
    bool split_ = false;
};

/// Identified by a stable, non-empty key, not by the (possibly repeated) title.
struct DocumentTab {
    QString id;
    QString title;
    QString hint = {};
    QIcon icon = {};
    bool dirty = false;
    bool closable = true;
    bool pinned = false;
};

/// A scrolling tab list. Close gestures request removal; the host can save or
/// cancel before calling removeTab (or PaneManager::closeTab for managed tabs).
class DocumentTabStrip : public QWidget {
    Q_OBJECT
public:
    explicit DocumentTabStrip(QWidget* parent = nullptr);
    [[nodiscard]] int count() const;
    [[nodiscard]] QStringList tabIds() const;
    [[nodiscard]] DocumentTab tab(const QString& id) const;
    [[nodiscard]] QString currentId() const;
    [[nodiscard]] const QTabBar& tabBar() const { return *bar_; }
    [[nodiscard]] NewTabMenu& newTabMenu() { return *menu_; }
    bool addTab(const DocumentTab& tab);
    bool removeTab(const QString& id);
    bool moveTab(const QString& id, int index);
    void setCurrentId(const QString& id);
    void setDirty(const QString& id, bool dirty);
    void setPinned(const QString& id, bool pinned);
    void setTabTitle(const QString& id, const QString& title);
    void requestClose(const QString& id);
    void setTransferVisible(bool visible);
signals:
    void transferRequested(const QString& id);
    void currentChanged(const QString& id);
    void tabCloseRequested(const QString& id);
    void tabMoved(const QString& id, int from, int to);
    void dirtyChanged(const QString& id, bool dirty);
    void pinnedChanged(const QString& id, bool pinned);
    /// Emitted synchronously just before showing the tab context menu.
    void populateTabMenu(const QString& id, QMenu* menu);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;
private:
    int indexOf(const QString& id) const;
    void refresh();
    void syncCurrent();
    bool canDropTab(const QDropEvent* event) const;
    void showMenu(int index, const QPoint& globalPos);
    QTabBar* bar_;
    NewTabMenu* menu_;
    Button* transfer_;
    QHash<QString, DocumentTab> tabs_;
    QString current_;
    QPoint pressPos_;
    QString pressedId_;
};

/// The thread step of the title-bar path, with inline rename and optional
/// archive and merge state. Ancestors are ordered from outermost to innermost.
class TabPath : public QWidget {
    Q_OBJECT
public:
    explicit TabPath(QWidget* parent = nullptr);
    void setAncestors(const QStringList& labels);
    void setThread(const QString& id, const QString& title, bool archived = false);
    void setConflictCount(int count); // Negative: none. Zero: finish merge.
    [[nodiscard]] QString threadId() const { return id_; }
    [[nodiscard]] QString title() const { return title_; }
    void beginRename();
signals:
    void ancestorActivated(int index);
    void conversationRequested(const QString& id);
    void renameRequested(const QString& id, const QString& title);
    void actionRequested(const QString& id, const QString& action);
    void resolveRequested(const QString& id);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    void finishRename(bool accept);
    QString id_;
    QString title_;
    QHBoxLayout* ancestors_;
    Button* step_;
    Input* rename_;
    Button* actions_;
    Button* archive_;
    DropdownMenu* threadMenu_;
    Badge* archived_;
    Button* conflicts_;
};

/// Nested splitter groups with one stack per pane. Tab ids are unique across
/// the manager. Moving a tab preserves the page (including focus/undo state).
class PaneManager : public QWidget {
    Q_OBJECT
public:
    explicit PaneManager(QWidget* parent = nullptr);
    ~PaneManager() override;
    [[nodiscard]] QStringList paneIds() const;
    [[nodiscard]] QString activePane() const { return active_; }
    [[nodiscard]] QString paneOf(const QString& tabId) const;
    [[nodiscard]] QString currentId() const;
    [[nodiscard]] QWidget* page(const QString& tabId) const;
    /// Use the strip for selection, titles, menu choices and markers. Add,
    /// remove and transfer pages through the manager, not through its strip.
    [[nodiscard]] DocumentTabStrip* strip(const QString& paneId) const;
    void setActivePane(const QString& paneId);
    void setCurrentId(const QString& tabId);
    /// Takes ownership on success. An omitted pane means the active pane.
    bool addTab(const DocumentTab& tab, QWidget* page, const QString& paneId = {});
    /// Detaches the page and transfers ownership to the caller.
    [[nodiscard]] QWidget* takeTab(const QString& tabId);
    bool closeTab(const QString& tabId);
    [[nodiscard]] QString splitPane(const QString& paneId, Qt::Edge edge);
    /// Merges the pane's tabs into a neighbour; never discards documents.
    bool closePane(const QString& paneId);
    bool moveTab(const QString& tabId, const QString& paneId, int index = -1);
    /// Dock in a new split. Cannot split the only tab away from its own pane.
    [[nodiscard]] QString splitTab(const QString& tabId, const QString& paneId, Qt::Edge edge);
    /// Stack horizontal splits below this width. Zero preserves explicit splits.
    /// The optional minimum protects each column while dragging the splitter.
    void setStackBelow(int width, int minimumColumnWidth = 120);
    /// Suppress the inner outline when a surrounding workspace already draws a frame.
    void setPaneFramesVisible(bool visible);
    // Use the same drop geometry for a docked tab or a host document from outside the strip.
    using DockHandler = std::function<void(const QString& pane, Qt::Edges edge)>;
    void execDockDrag(QDrag* drag, DockHandler open = {});
    /// Dock at a manager-local position using the same snap zones as drag and drop.
    bool dockTabAt(const QString& tabId, const QPoint& point);
signals:
    void activePaneChanged(const QString& paneId);
    void currentChanged(const QString& tabId);
    void tabCloseRequested(const QString& tabId);
    void tabMoved(const QString& tabId, const QString& fromPane, const QString& toPane);
    void paneAdded(const QString& paneId);
    void paneClosed(const QString& paneId);
    void newTabRequested(const QString& paneId, const QString& action);
protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
private:
    void updatePanes();
    int stackBelow_ = 0;
    int minimumColumnWidth_ = 120;
    bool paneFramesVisible_ = true;
    class Pane;
    Pane* findPane(const QString& id) const;
    Pane* createPane();
    void removePane(Pane* pane);
    void syncCurrent();
    void handleDrag(QDropEvent* event, bool drop);
    bool routeDock(const QString& tabId, const QPoint& point, bool drop, bool external);
    DockHandler openDragged_;
    QPointer<QObject> dragSource_;
    QList<Pane*> panes_;
    QVBoxLayout* layout_;
    QWidget* indicator_;
    QString active_;
    QString current_;
    int serial_ = 0;
    bool transferring_ = false;
};

/// Optional host-supplied icon pack. Lower-case keys: basename, then *.ext
/// (files only), then *. An unmatched item gets a theme-coloured line icon.
struct FileIconTheme {
    QHash<QString, QIcon> files;
    QHash<QString, QIcon> folders;
    QHash<QString, QIcon> expandedFolders;
};

class FileThemeIcon : public QWidget {
    Q_OBJECT
public:
    explicit FileThemeIcon(QWidget* parent = nullptr);
    void setFile(const QString& name, bool directory = false, bool expanded = false);
    void setExpanded(bool expanded);
    void setIconTheme(const FileIconTheme& theme);
    void setIconSize(int pixels);
    [[nodiscard]] QIcon icon() const;
    [[nodiscard]] static QIcon iconFor(const QWidget& widget, const FileIconTheme& theme,
                                      const QString& name, bool directory, bool expanded = false);
    [[nodiscard]] QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    FileIconTheme theme_;
    QString name_;
    bool directory_ = false;
    bool expanded_ = false;
    int pixels_ = 16;
};

/// A resolved project link. Click, right-click or use the keyboard for its
/// actions. Resolution and all host actions, even copy, are left to the caller.
class FileLink : public Button {
    Q_OBJECT
public:
    explicit FileLink(QWidget* parent = nullptr);
    void setPath(const QString& path, bool directory = false, const QString& label = {});
    [[nodiscard]] QString path() const { return path_; }
    [[nodiscard]] ContextMenu& fileMenu() { return *menu_; }
    [[nodiscard]] static QString stripLocation(const QString& path);
signals:
    void openRequested(const QString& path);
    void splitRequested(const QString& path, Qt::Edge edge);
    /// Actions: copy, reveal, browser, default.
    void actionRequested(const QString& action, const QString& path);
private:
    ContextMenu* menu_;
    QString path_;
};

/// Can be attached to any link widget. Non-web addresses are copy-only except
/// for werk://thread/... and loop://thread/... . Empty/anchor links are inert.
class LinkMenu : public ContextMenu {
    Q_OBJECT
public:
    explicit LinkMenu(QWidget* parent = nullptr);
    void setHref(const QString& href);
    [[nodiscard]] QString href() const { return href_; }
    [[nodiscard]] QString copyText() const { return copy_; }
signals:
    void openRequested(const QString& href);
    void splitRequested(const QString& href, Qt::Edge edge);
    void externalOpenRequested(const QString& href);
    void threadRequested(const QString& id);
    void copyRequested(const QString& text);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    QString href_;
    QString copy_;
};

/// Copy and Save As requests carry the actual in-memory image, not a URL.
class ImageMenu : public ContextMenu {
    Q_OBJECT
public:
    explicit ImageMenu(QWidget* parent = nullptr);
    void setImage(const QString& name, const QImage& image);
    [[nodiscard]] QImage image() const { return image_; }
    [[nodiscard]] QString name() const { return name_; }
    void requestCopy();
    void requestSave();
signals:
    void copyRequested(const QImage& image);
    void saveRequested(const QString& name, const QImage& image);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    QString name_;
    QImage image_;
};

/// Fit, zoom and pan a supplied image. A preview can be replaced by calling
/// setImage again with the full image when the host has it.
class ImageViewer : public QWidget {
    Q_OBJECT
public:
    explicit ImageViewer(QWidget* parent = nullptr);
    void setImage(const QString& name, const QImage& image);
    [[nodiscard]] QImage image() const { return menu_->image(); }
    [[nodiscard]] ImageMenu& imageMenu() { return *menu_; }
    [[nodiscard]] bool isFitting() const { return fitting_; }
    [[nodiscard]] double zoom() const { return zoom_; }
    void setZoom(double scale);
    void fitToView();
signals:
    void zoomChanged(double scale);
    void copyRequested(const QImage& image);
    void saveRequested(const QString& name, const QImage& image);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    void applyZoom(double scale);
    QGraphicsView* view_;
    ImageMenu* menu_;
    QLabel* caption_;
    Button* fit_;
    double zoom_ = 1.0;
    bool fitting_ = true;
};

/// Plain-text, undoable drafts. Loading resets the saved snapshot. A save
/// gesture alone never clears dirty state: acknowledge the saved text explicitly.
class FileEditor : public Textarea {
    Q_OBJECT
public:
    explicit FileEditor(QWidget* parent = nullptr);
    void setFile(const QString& path, const QString& text);
    [[nodiscard]] QString path() const { return path_; }
    [[nodiscard]] QString savedText() const { return saved_; }
    [[nodiscard]] bool isDirty() const { return dirty_; }
    void requestSave();
    void markSaved(const QString& savedText);
    void revert();
    bool goToLine(int line, int column = 1);
    void refreshCodeFont();
signals:
    void dirtyChanged(bool dirty);
    void saveRequested(const QString& path, const QString& text);
    /// A one-based line and its current draft text, not the saved snapshot.
    void lineCommentRequested(int line, const QString& excerpt);
protected:
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool event(QEvent* event) override;
private:
    class Gutter;
    class Minimap;
    void updateDirty();
    void updateGutter();
    Gutter* gutter_;
    Minimap* minimap_;
    QSyntaxHighlighter* highlighter_ = nullptr;
    QString path_;
    QString saved_;
    bool dirty_ = false;
};

/// File header and switchable content, all supplied by the host. For a rich
/// document, setText then supply a rendered preview; switching preserves edits.
class FileViewer : public QWidget {
    Q_OBJECT
public:
    explicit FileViewer(QWidget* parent = nullptr);
    /// Use the containing document strip as the title when embedded in a pane.
    void setHeaderVisible(bool visible);
    void setText(const QString& path, const QString& text, bool editable = false);
    void setImage(const QString& path, const QImage& image);
    void setNotice(const QString& path, const QString& message);
    /// Takes ownership. A new file or preview retires the previous preview.
    void setPreview(QWidget* preview);
    void setSourceVisible(bool visible);
    [[nodiscard]] QString path() const { return path_; }
    [[nodiscard]] FileEditor& editor() { return *editor_; }
    [[nodiscard]] ImageViewer& imageViewer() { return *image_; }
    [[nodiscard]] FileLink& fileLink() { return *link_; }
signals:
    void reloadRequested(const QString& path);
    void saveRequested(const QString& path, const QString& text);
    void dirtyChanged(bool dirty);
private:
    void reset(const QString& path);
    void updateActions();
    QString path_;
    FileLink* link_;
    QWidget* header_;
    QWidget* footer_;
    QLabel* info_;
    Button* toggle_;
    Button* save_;
    Button* revert_;
    QStackedWidget* stack_;
    FileEditor* editor_;
    ImageViewer* image_;
    QLabel* notice_;
    QPointer<QWidget> preview_;
};

/// A model-backed explorer of project-relative paths, not a filesystem model.
/// Moves are validated requests; the model changes only on a new snapshot.
class ProjectTree : public QTreeView {
    Q_OBJECT
public:
    enum class Status { Unchanged, Added, Modified, Deleted, Untracked, Ignored, Conflict };
    Q_ENUM(Status)
    enum DataRole { PathRole = Qt::UserRole + 1, DirectoryRole, StatusRole };
    struct Entry {
        QString path;
        bool directory = false;
        Status status = Status::Unchanged;
    };
    explicit ProjectTree(QWidget* parent = nullptr);
    void setEntries(const QList<Entry>& entries);
    void setIconTheme(const FileIconTheme& theme);
    [[nodiscard]] QModelIndex indexForPath(const QString& path) const;
    [[nodiscard]] QString selectedPath() const;
    bool reveal(const QString& path, bool expandFolder = false);
    [[nodiscard]] bool canMove(const QString& source, const QString& directory) const;
signals:
    void fileActivated(const QString& path, bool newTab);
    void splitRequested(const QString& path, Qt::Edge edge);
    /// Actions: new-file, new-folder, rename, delete, reveal, copy, refresh.
    void actionRequested(const QString& action, const QString& path);
    void moveRequested(const QString& source, const QString& directory);
    void filesDropped(const QStringList& localPaths, const QString& directory);
protected:
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void startDrag(Qt::DropActions supported) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;
private:
    void refreshIcons();
    void updateRow(const QModelIndex& index);
    void activate(const QModelIndex& index, bool newTab);
    void handleDrag(QDropEvent* event, bool drop);
    QStandardItemModel* entries_;
    QHash<QString, QPersistentModelIndex> byPath_;
    FileIconTheme theme_;
    QWidget* indicator_;
};

/// Keyboard-accessible drop target for local file URLs and project paths.
/// No path is stat'ed, opened, resolved against the working directory or read.
class FileDropZone : public QWidget {
    Q_OBJECT
public:
    explicit FileDropZone(QWidget* parent = nullptr);
    void setPrompt(const QString& text);
    void setAllowedSuffixes(const QStringList& suffixes);
    void setMultiple(bool multiple);
    [[nodiscard]] bool dragActive() const { return active_; }
    [[nodiscard]] QStringList acceptedPaths(const QMimeData& mime) const;
    [[nodiscard]] QSize sizeHint() const override;
signals:
    void filesDropped(const QStringList& localPaths);
    void projectFileDropped(const QString& projectPath);
    void browseRequested();
    void dragActiveChanged(bool active);
protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
private:
    void setActive(bool active);
    void handleDrag(QDropEvent* event, bool drop);
    QString prompt_;
    QStringList suffixes_;
    bool active_ = false;
    bool pressed_ = false;
    bool multiple_ = true;
};

} // namespace shadcn
