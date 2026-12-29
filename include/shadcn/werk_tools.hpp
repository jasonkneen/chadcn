// SPDX-License-Identifier: MIT
// Native controls adapted from Werk's terminal, settings, vim, ports and mcp views.
#pragma once

#include <shadcn/controls.hpp>
#include <shadcn/rows.hpp>
#include <shadcn/widgets.hpp>

#include <QHBoxLayout>
#include <QKeySequence>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QTextCursor>
#include <memory>

namespace shadcn {

class Select;
namespace detail {
class DeveloperList;

// A Werk toolbar wraps at the preferred widths of its controls. A stretched
// item fills its line, with the same 132px starting width as a web search box.
class ToolRow final : public QHBoxLayout {
public:
    explicit ToolRow(QWidget* parent = nullptr);
    [[nodiscard]] QSize minimumSize() const override;
    [[nodiscard]] QSize maximumSize() const override { return {QWIDGETSIZE_MAX, QWIDGETSIZE_MAX}; }
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] int heightForWidth(int width) const override;
    void setGeometry(const QRect& rect) override;
private:
    int arrange(const QRect& rect, bool place) const;
};
}

/// Incremental find in a borrowed plain-text view. Match indexes are zero-based, or -1.
class TerminalSearch : public QWidget {
    Q_OBJECT
public:
    explicit TerminalSearch(QWidget* parent = nullptr);
    ~TerminalSearch() override;
    void setTarget(QPlainTextEdit* view);
    [[nodiscard]] QPlainTextEdit* target() const { return target_; }
    [[nodiscard]] Input& input() const { return *input_; }
    [[nodiscard]] QString query() const;
    void setQuery(const QString& query);
    [[nodiscard]] bool caseSensitive() const;
    void setCaseSensitive(bool enabled);
    [[nodiscard]] bool regularExpression() const;
    void setRegularExpression(bool enabled);
    [[nodiscard]] int matchCount() const;
    [[nodiscard]] int currentMatch() const { return current_; }
    void open();
    void dismiss();
    void findNext();
    void findPrevious();
signals:
    void resultsChanged(int index, int count);
    void dismissed();
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
private:
    void refresh(bool preserveMatch = false);
    void showMatch(int index, bool reveal);
    void decorate();
    QPointer<QPlainTextEdit> target_;
    QMetaObject::Connection textConnection_;
    QMetaObject::Connection destroyConnection_;
    Input* input_;
    Toggle* matchCase_;
    Toggle* regex_;
    QLabel* count_;
    Button* previous_;
    Button* next_;
    QList<QTextCursor> matches_;
    int current_ = -1;
    bool dismissed_ = false;
};

/// Read-only, host-fed scrollback and a separate line editor. No process, echo or I/O.
/// appendOutput accepts chunked ANSI SGR, CR/LF and line erasure, not a full VT screen.
class InteractiveTerminal : public QWidget {
    Q_OBJECT
public:
    explicit InteractiveTerminal(QWidget* parent = nullptr);
    ~InteractiveTerminal() override;
    [[nodiscard]] QPlainTextEdit& view() const { return *view_; }
    [[nodiscard]] Input& input() const { return *input_; }
    [[nodiscard]] TerminalSearch& search() const { return *search_; }
    [[nodiscard]] QString output() const;
    void setOutput(const QString& text);
    void appendOutput(const QString& chunk);
    void clearOutput();
    void setPrompt(const QString& text);
    [[nodiscard]] QStringList history() const { return history_; }
    void setHistory(const QStringList& lines);
    [[nodiscard]] QString themeName() const { return themeName_; }
    void setThemeName(const QString& name);
    void submit();
signals:
    void lineSubmitted(const QString& line);
    void interruptRequested();
    void outputCleared();
    void themeChanged(const QString& name);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
private:
    struct Renderer;
    void applyTheme();
    void stepHistory(int delta);
    TerminalSearch* search_;
    QPlainTextEdit* view_;
    QLabel* prompt_;
    Input* input_;
    std::unique_ptr<Renderer> renderer_;
    QString themeName_ = QStringLiteral("auto");
    QStringList history_;
    qsizetype historyIndex_ = 0;
    QString draft_;
};

/// Palette swatches and an optional light-mode override. Connect themeChanged to
/// InteractiveTerminal::setThemeName. "auto" follows the widget's shadcn theme.
class TerminalThemePicker : public QWidget {
    Q_OBJECT
public:
    explicit TerminalThemePicker(QWidget* parent = nullptr);
    [[nodiscard]] static QStringList themeNames();
    [[nodiscard]] QString themeName() const;
    void setThemeName(const QString& name);
    [[nodiscard]] QString lightThemeName() const;
    void setLightThemeName(const QString& name);
    void setLightOverrideVisible(bool visible);
    [[nodiscard]] QString effectiveThemeName() const;
signals:
    void themeChanged(const QString& effectiveName);
    void preferencesChanged(const QString& name, const QString& lightName);
protected:
    void changeEvent(QEvent* event) override;
private:
    void updateTheme();
    Select* primary_;
    Select* light_;
    Switch* separate_;
    QLabel* overrideLabel_;
    QLabel* swatch_;
    QString effective_;
};

struct ShortcutEntry {
    QString id;
    QString label;
    QKeySequence sequence;
    QString category = {};
    QString description = {};
    QList<QKeySequence> alternatives = {};
};

/// A focus-scoped keyboard inspector, not a system-wide shortcut listener.
class KeyboardMap : public QWidget {
    Q_OBJECT
public:
    enum class Layout { Full, Compact };
    explicit KeyboardMap(QWidget* parent = nullptr);
    explicit KeyboardMap(Layout layout, QWidget* parent = nullptr);
    void setShortcuts(const QList<ShortcutEntry>& shortcuts);
    [[nodiscard]] Qt::Key selectedKey() const { return selected_; }
    void setSelectedKey(Qt::Key key);
    void clearSelection();
    void setPreview(const QKeySequence& sequence);
    [[nodiscard]] Button* keyButton(Qt::Key key) const;
signals:
    void selectedKeyChanged(Qt::Key key);
    void shortcutPressed(const QKeySequence& sequence);
    void clearRequested();
protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
private:
    void refresh();
    QList<ShortcutEntry> shortcuts_;
    QList<QList<Button*>> rows_;
    Layout layoutMode_;
    QHash<Qt::Key, Button*> keys_;
    Qt::Key selected_ = Qt::Key_unknown;
    Qt::Key hovered_ = Qt::Key_unknown;
    QKeySequence preview_;
    QLabel* status_;
    Button* clear_;
};

/// Click or activate the button to capture one chord. Escape/focus loss cancels.
class ShortcutRecorder : public Button {
    Q_OBJECT
    Q_PROPERTY(QKeySequence sequence READ sequence WRITE setSequence NOTIFY sequenceChanged)
public:
    explicit ShortcutRecorder(QWidget* parent = nullptr);
    [[nodiscard]] QKeySequence sequence() const { return sequence_; }
    void setSequence(const QKeySequence& sequence);
    [[nodiscard]] bool isRecording() const { return recording_; }
    void startRecording();
    void cancelRecording();
    void clear();
signals:
    void sequenceChanged(const QKeySequence& sequence);
    void recordingChanged(bool recording);
protected:
    bool event(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
private:
    void refresh();
    QKeySequence sequence_;
    bool recording_ = false;
};

/// Grouped shortcut catalog. An empty category and Qt::Key_unknown remove filters.
class ShortcutList : public QWidget {
    Q_OBJECT
public:
    explicit ShortcutList(QWidget* parent = nullptr);
    void setShortcuts(const QList<ShortcutEntry>& shortcuts);
    [[nodiscard]] const QList<ShortcutEntry>& shortcuts() const { return shortcuts_; }
    [[nodiscard]] ListView& view() const;
    [[nodiscard]] Input& filterInput() const;
    [[nodiscard]] QString filter() const;
    void setFilter(const QString& text);
    [[nodiscard]] QString category() const;
    void setCategory(const QString& category);
    [[nodiscard]] Qt::Key keyFilter() const { return key_; }
    void setKeyFilter(Qt::Key key);
    void setClearButtonVisible(bool visible);
    void clearFilters();
    [[nodiscard]] QStringList visibleIds() const;
    [[nodiscard]] QString selectedId() const { return selected_; }
    void setSelectedId(const QString& id);
signals:
    void selectedIdChanged(const QString& id);
    void previewChanged(const QKeySequence& sequence);
    void filtersCleared();
private:
    void refresh();
    void preview(int index);
    detail::DeveloperList* list_;
    QList<ShortcutEntry> shortcuts_;
    Button* clear_;
    Qt::Key key_ = Qt::Key_unknown;
    QString selected_;
};

/// A keycap that takes no space when Vim navigation is off or the command is unbound.
class VimKeyHint : public Kbd {
    Q_OBJECT
public:
    explicit VimKeyHint(const QString& keys = {}, QWidget* parent = nullptr);
    [[nodiscard]] QString keys() const { return text(); }
    void setKeys(const QString& keys);
    [[nodiscard]] bool vimEnabled() const { return enabled_; }
    void setVimEnabled(bool enabled);
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    bool enabled_ = true;
};

struct VimHint {
    QString keys;
    QString label;
};

/// Local mode display with optional pending prefix, continuations and keymap diagnostic.
class VimIndicator : public QWidget {
    Q_OBJECT
public:
    enum class Mode { Normal, Insert, Visual, Command };
    Q_ENUM(Mode)
    explicit VimIndicator(QWidget* parent = nullptr);
    [[nodiscard]] Mode mode() const { return mode_; }
    void setMode(Mode mode);
    [[nodiscard]] QString pending() const;
    void setPending(const QString& prefix, const QList<VimHint>& hints = {});
    void setProblem(const QString& message);
    [[nodiscard]] QString problem() const;
signals:
    void modeChanged(shadcn::VimIndicator::Mode mode);
    void hintActivated(const QString& keys);
protected:
    void keyPressEvent(QKeyEvent* event) override;
private:
    void refresh();
    Mode mode_ = Mode::Normal;
    Badge* modeLabel_;
    VimKeyHint* prefix_;
    Badge* problem_;
    QWidget* choices_;
    QList<VimHint> hints_;
};

struct PortEntry {
    quint16 port = 0;
    QString processName = {};
    QString bindAddress = {};
    QString protocol = QStringLiteral("TCP");
    qint64 pid = -1;
    QString command = {};
    bool ownedByPlace = false;
};

/// Inspects a supplied snapshot only. Indexes refer to ports(), not the filtered view.
class PortList : public QWidget {
    Q_OBJECT
public:
    enum class Scope { All, Checkout, Other };
    Q_ENUM(Scope)
    explicit PortList(QWidget* parent = nullptr);
    void setPorts(const QList<PortEntry>& ports);
    void setSnapshotLabel(const QString& label);
    [[nodiscard]] const QList<PortEntry>& ports() const { return ports_; }
    [[nodiscard]] ListView& view() const;
    [[nodiscard]] Input& filterInput() const;
    [[nodiscard]] QString filter() const;
    void setFilter(const QString& text);
    [[nodiscard]] Scope scope() const;
    void setScope(Scope scope);
    [[nodiscard]] bool grouped() const;
    void setGrouped(bool grouped);
    [[nodiscard]] QList<int> visibleIndexes() const;
    [[nodiscard]] int selectedIndex() const { return selected_; }
    void setSelectedIndex(int index);
signals:
    void selectedIndexChanged(int index);
private:
    void refresh();
    detail::DeveloperList* list_;
    Toggle* group_;
    QList<PortEntry> ports_;
    int selected_ = -1;
};

struct ToolEntry {
    QString name;
    QString description = {};
    QString group = {}; // If omitted, infer a subject from names such as list_issues and get_issue.
};

/// Searchable tool directory. Names identify tools; selection discloses plain text only.
class ToolList : public QWidget {
    Q_OBJECT
public:
    explicit ToolList(QWidget* parent = nullptr);
    void setTools(const QList<ToolEntry>& tools);
    [[nodiscard]] const QList<ToolEntry>& tools() const { return tools_; }
    [[nodiscard]] ListView& view() const;
    [[nodiscard]] Input& filterInput() const;
    [[nodiscard]] QString filter() const;
    void setFilter(const QString& text);
    [[nodiscard]] QStringList groups() const { return groups_; }
    [[nodiscard]] QString group() const;
    void setGroup(const QString& group);
    [[nodiscard]] QStringList visibleNames() const;
    [[nodiscard]] QString selectedName() const { return selected_; }
    void setSelectedName(const QString& name);
signals:
    void groupChanged(const QString& group);
    void selectedNameChanged(const QString& name);
private:
    void refresh();
    detail::DeveloperList* list_;
    QList<ToolEntry> tools_;
    QStringList subjects_;
    QStringList groups_;
    QString selected_;
};

} // namespace shadcn
