// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui @ 7d685c2 (commit 4233ed1: trace, code-block and AI elements).
#pragma once

#include <shadcn/ai_core.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/feedback.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/overlays.hpp>
#include <shadcn/rows.hpp>
#include <shadcn/widgets.hpp>

#include <QAbstractButton>
#include <QElapsedTimer>
#include <QFrame>
#include <QLabel>
#include <QList>
#include <QPlainTextEdit>
#include <QPointer>
#include <QStringList>
#include <QSyntaxHighlighter>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>
#include <QWidget>
#include <optional>

class QActionGroup;
class QHBoxLayout;
class QVBoxLayout;

namespace shadcn {

// ============================================================================
// Shimmer utility
// ============================================================================

/// Text element with a subtle theme-aware sweeping highlight.
/// Automatically disables animation when MotionPolicy::Reduced is active.
class ShimmerLabel : public QWidget {
    Q_OBJECT
public:
    explicit ShimmerLabel(const QString& text = {}, QWidget* parent = nullptr);

    void setText(const QString& text);
    [[nodiscard]] QString text() const { return text_; }

    void setShimmering(bool shimmering);
    [[nodiscard]] bool isShimmering() const noexcept { return shimmering_; }

    void setDuration(int milliseconds);
    [[nodiscard]] int duration() const noexcept { return duration_; }

    void setPlayOnce(bool once);
    [[nodiscard]] bool playOnce() const noexcept { return playOnce_; }

    void setReversed(bool reversed);
    [[nodiscard]] bool isReversed() const noexcept { return reversed_; }

    void setElideMode(Qt::TextElideMode mode);
    [[nodiscard]] Qt::TextElideMode elideMode() const noexcept { return elideMode_; }

    void setTextRole(Role role);
    [[nodiscard]] Role textRole() const noexcept { return textRole_; }

    void setCustomColor(const QColor& color);
    void clearCustomColor();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void updateAnimation();
    QColor baseColor() const;

    QString text_;
    bool shimmering_ = true;
    int duration_ = 2000;
    bool playOnce_ = false;
    bool reversed_ = false;
    Qt::TextElideMode elideMode_ = Qt::ElideRight;
    Role textRole_ = Role::MutedForeground;
    QColor customColor_;
    bool hasCustomColor_ = false;
    double phase_ = 0.0;
    QTimer timer_;
    QElapsedTimer clock_;
};

// ============================================================================
// Code Block primitives
// ============================================================================

enum class CodeBlockVariant { Default, Destructive };
enum class CodeBlockSize { Default, Sm };
enum class CodeBlockLineVariant { Default, Added, Removed, Highlighted };

struct CodeLine {
    QString text;
    CodeBlockLineVariant variant = CodeBlockLineVariant::Default;
};

/// Copy button that copies its value to the clipboard and briefly switches to a check icon.
class CodeBlockCopyButton : public Button {
    Q_OBJECT
public:
    explicit CodeBlockCopyButton(const QString& value = {}, QWidget* parent = nullptr);

    void setValue(const QString& value);
    [[nodiscard]] QString value() const { return value_; }
    [[nodiscard]] bool isCopied() const noexcept { return copied_; }

signals:
    void copiedChanged(bool copied);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void triggerCopy();
    void updateAccessible();

    QString value_;
    bool copied_ = false;
    QTimer resetTimer_;
};

/// Title slot inside a CodeBlockHeader.
class CodeBlockTitle : public QWidget {
    Q_OBJECT
public:
    explicit CodeBlockTitle(const QString& text = {}, QWidget* parent = nullptr);

    void setText(const QString& text);
    [[nodiscard]] QString text() const { return label_->text(); }

    void setIcon(const QPixmap& icon);
    void setBlockSize(CodeBlockSize size);
    void setDestructive(bool destructive);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshStyle();

    QLabel* icon_;
    QLabel* label_;
    CodeBlockSize size_ = CodeBlockSize::Default;
    bool destructive_ = false;
};

/// Action row inside a CodeBlockHeader or floating overlay.
class CodeBlockActions : public QWidget {
    Q_OBJECT
public:
    explicit CodeBlockActions(QWidget* parent = nullptr);
    void addWidget(QWidget& widget);
    [[nodiscard]] QHBoxLayout& layout() { return *layout_; }

private:
    QHBoxLayout* layout_;
};

/// Header bar for a CodeBlock.
class CodeBlockHeader : public QFrame {
    Q_OBJECT
public:
    explicit CodeBlockHeader(QWidget* parent = nullptr);

    [[nodiscard]] CodeBlockTitle& title() { return *title_; }
    [[nodiscard]] CodeBlockActions& actions() { return *actions_; }
    void setBlockSize(CodeBlockSize size);
    void setDestructive(bool destructive);

private:
    QHBoxLayout* layout_;
    CodeBlockTitle* title_;
    CodeBlockActions* actions_;
};

/// Footer bar for a CodeBlock.
class CodeBlockFooter : public QFrame {
    Q_OBJECT
public:
    explicit CodeBlockFooter(QWidget* parent = nullptr);

    void setText(const QString& text);
    [[nodiscard]] QString text() const { return label_->text(); }
    void addWidget(QWidget& widget);
    void setBlockSize(CodeBlockSize size);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshStyle();

    QHBoxLayout* layout_;
    QLabel* label_;
    CodeBlockSize size_ = CodeBlockSize::Default;
};

/// Read-only monospace code surface with optional line numbers, diff markers and highlighting.
class CodeBlockContent : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit CodeBlockContent(QWidget* parent = nullptr);

    void setCode(const QString& code, const QString& language = {});
    void setLines(const QList<CodeLine>& lines, const QString& language = {});
    void setLanguage(const QString& language);
    [[nodiscard]] QString language() const { return language_; }

    void setLineNumbersVisible(bool visible);
    [[nodiscard]] bool lineNumbersVisible() const noexcept { return lineNumbers_; }

    void setStartLine(int startLine);
    [[nodiscard]] int startLine() const noexcept { return startLine_; }

    void setWordWrap(bool wrap);
    [[nodiscard]] bool wordWrap() const noexcept { return wordWrap_; }

    void setBlockSize(CodeBlockSize size);
    [[nodiscard]] CodeBlockSize blockSize() const noexcept { return size_; }

    void setVariant(CodeBlockVariant variant);
    [[nodiscard]] CodeBlockVariant variant() const noexcept { return variant_; }

    void setMaxContentHeight(int maxHeight);
    [[nodiscard]] int maxContentHeight() const noexcept { return maxContentHeight_; }

    /// Extra right-edge viewport margin, so text doesn't run under a floating
    /// copy button raised above the content (used when there is no header).
    void setRightReservation(int px);

    [[nodiscard]] bool hasDiffMarkers() const;
    [[nodiscard]] int gutterWidth() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool event(QEvent* event) override;

private:
    void refreshTheme();
    void updateGutter();
    void updateLineSelections();
    void paintGutter(QPaintEvent* event);
    void updateGeometryMetrics();
    int verticalPadding() const;
    [[nodiscard]] qreal lineHeight() const;
    int horizontalScrollBarReservation() const;

    friend class CodeBlockGutter;

    QWidget* gutter_;
    QSyntaxHighlighter* highlighter_;
    QString language_;
    QList<CodeBlockLineVariant> lineVariants_;
    bool lineNumbers_ = false;
    int startLine_ = 1;
    bool wordWrap_ = false;
    CodeBlockSize size_ = CodeBlockSize::Default;
    CodeBlockVariant variant_ = CodeBlockVariant::Default;
    int maxContentHeight_ = 0;
    int rightReservation_ = 0;
};

/// Bordered code container matching shadcn/ui CodeBlock with optional header, footer and copy button.
class CodeBlock : public QFrame {
    Q_OBJECT
public:
    explicit CodeBlock(QWidget* parent = nullptr);

    void setCode(const QString& code, const QString& language = {});
    [[nodiscard]] QString code() const;

    void setLines(const QList<CodeLine>& lines, const QString& language = {});

    void setTitle(const QString& title);
    [[nodiscard]] QString title() const;

    void setLanguage(const QString& language);
    [[nodiscard]] QString language() const;

    void setVariant(CodeBlockVariant variant);
    [[nodiscard]] CodeBlockVariant variant() const noexcept { return variant_; }

    void setBlockSize(CodeBlockSize size);
    [[nodiscard]] CodeBlockSize blockSize() const noexcept { return size_; }

    void setLineNumbersVisible(bool visible);
    void setStartLine(int startLine);
    void setWordWrap(bool wrap);
    void setCopyButtonVisible(bool visible);
    /// Without a border and fill the code sits directly on the surface around it.
    void setBordered(bool bordered);
    void setMaxContentHeight(int maxHeight);

    [[nodiscard]] CodeBlockHeader& header();
    [[nodiscard]] CodeBlockFooter& footer();
    [[nodiscard]] CodeBlockActions& actions();
    [[nodiscard]] CodeBlockContent& content() { return *content_; }
    [[nodiscard]] CodeBlockCopyButton& copyButton() { return *copy_; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void syncFloatingCopyPosition();
    void updatePadding();

    QVBoxLayout* layout_;
    CodeBlockHeader* header_ = nullptr;
    CodeBlockContent* content_;
    CodeBlockFooter* footer_ = nullptr;
    CodeBlockCopyButton* copy_;
    CodeBlockVariant variant_ = CodeBlockVariant::Default;
    CodeBlockSize size_ = CodeBlockSize::Default;
    bool copyVisible_ = true;
    bool bordered_ = true;
};

// ============================================================================
// Trace primitives
// ============================================================================

enum class TraceStatus { Idle, Running, Error, Pending };

enum class TraceGlyph {
    None,
    Sparkle,
    Terminal,
    Search,
    Globe,
    Check,
    Circle,
    Alert,
    FileCode,
    Layers,
    GitCommit,
    ListChecks,
    Bot,
    ChevronRight,
    ArrowUpRight,
    Folder,
    File,
    Wrench,
    Play,
    Shield,
    CircleX,
    CircleCheck,
    CircleDot,
    CircleDashed,
    Cross,
    Flask,
    Route,
    ListTodo,
    Code,
    Clock,
    ChevronDown,
    ChevronsUpDown,
    Pause,
    SeekBackward,
    SeekForward,
    Volume,
    VolumeLow,
    VolumeOff,
    Pencil,
    Trash,
};

/// 16x16 monochrome vector icon for Trace rows, hidden from accessibility.
class TraceIcon : public QWidget {
    Q_OBJECT
public:
    explicit TraceIcon(TraceGlyph glyph = TraceGlyph::None, QWidget* parent = nullptr);

    void setGlyph(TraceGlyph glyph);
    [[nodiscard]] TraceGlyph glyph() const noexcept { return glyph_; }

    void setSpinning(bool spinning);
    [[nodiscard]] bool isSpinning() const noexcept { return spinning_; }

    void setRotationDegrees(double degrees);
    [[nodiscard]] double rotationDegrees() const noexcept { return rotation_; }

    void setColorRole(Role role);
    void setCustomColor(const QColor& color);
    void clearCustomColor();

    QSize sizeHint() const override { return {16, 16}; }
    QSize minimumSizeHint() const override { return {16, 16}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void updateTimer();

    TraceGlyph glyph_ = TraceGlyph::None;
    bool spinning_ = false;
    double rotation_ = 0.0;
    int angle_ = 0;
    Role role_ = Role::MutedForeground;
    QColor customColor_;
    bool hasCustomColor_ = false;
    QTimer timer_;
};

/// Single-line elided title inside a TraceLine. Shimmers when status is Running.
class TraceTitle : public ShimmerLabel {
    Q_OBJECT
public:
    explicit TraceTitle(const QString& text = {}, QWidget* parent = nullptr);
};

/// Secondary non-truncating tabular metadata in a TraceLine.
class TraceDescription : public QLabel {
    Q_OBJECT
public:
    explicit TraceDescription(const QString& text = {}, QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshStyle();
};

/// Single trace status row: icon, title, optional description, optional trailing icon.
class TraceLine : public QWidget {
    Q_OBJECT
public:
    explicit TraceLine(const QString& title = {}, QWidget* parent = nullptr);

    void setGlyph(TraceGlyph glyph);
    [[nodiscard]] TraceGlyph glyph() const { return icon_->glyph(); }

    void setTrailingGlyph(TraceGlyph glyph);

    /// Installs an optional widget (e.g. a status Badge) between the
    /// description and the trailing glyph. Replaces any previous one;
    /// pass nullptr to remove it. TraceLine takes ownership (reparents it).
    void setTrailingWidget(QWidget* widget);

    void setTitle(const QString& title);
    [[nodiscard]] QString title() const { return title_->text(); }

    void setDescription(const QString& description);
    [[nodiscard]] QString description() const { return description_->text(); }

    void setStatus(TraceStatus status);
    [[nodiscard]] TraceStatus status() const noexcept { return status_; }

    /// The description follows the title. Set this to put it at the far edge instead, as in
    /// a list of files with their sizes.
    void setSpread(bool spread);

    void setHovered(bool hovered);
    [[nodiscard]] bool isHovered() const noexcept { return hovered_; }

    [[nodiscard]] TraceIcon& icon() { return *icon_; }
    [[nodiscard]] TraceTitle& titleLabel() { return *title_; }
    [[nodiscard]] TraceDescription& descriptionLabel() { return *description_; }

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshAppearance();

    QHBoxLayout* layout_;
    TraceIcon* icon_;
    TraceTitle* title_;
    TraceDescription* description_;
    QPointer<QWidget> trailingWidget_;
    TraceIcon* trailingIcon_;
    TraceStatus status_ = TraceStatus::Idle;
    bool hovered_ = false;
};

/// Keyboard-accessible button wrapping a TraceLine with a rotating chevron indicator.
class TraceCollapsibleTrigger : public QAbstractButton {
    Q_OBJECT
public:
    explicit TraceCollapsibleTrigger(const QString& title = {}, QWidget* parent = nullptr);

    [[nodiscard]] TraceLine& line() { return *line_; }
    void setExpandable(bool expandable);
    void setExpanded(bool expanded);
    [[nodiscard]] bool isExpanded() const noexcept { return expanded_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QHBoxLayout* layout_;
    TraceLine* line_;
    TraceIcon* chevron_;
    bool expanded_ = false;
    QVariantAnimation* chevronAnim_;
};

/// Animated expandable detail area with a left hairline guide under a TraceCollapsible.
class TraceCollapsibleContent : public QWidget {
    Q_OBJECT
public:
    explicit TraceCollapsibleContent(QWidget* parent = nullptr);

    [[nodiscard]] QVBoxLayout& innerLayout() { return *innerLayout_; }
    void addWidget(QWidget& widget);
    void setOpen(bool open, bool animate = true);
    [[nodiscard]] bool isOpen() const noexcept { return open_; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void updateTargetHeight(bool animate);

    QVBoxLayout* outerLayout_;
    QWidget* innerHost_;
    QVBoxLayout* innerLayout_;
    QVariantAnimation* animation_;
    bool open_ = false;
};

/// Expandable row combining TraceCollapsibleTrigger and TraceCollapsibleContent.
class TraceCollapsible : public QWidget {
    Q_OBJECT
public:
    explicit TraceCollapsible(const QString& title = {}, QWidget* parent = nullptr);

    void setOpen(bool open);
    [[nodiscard]] bool isOpen() const noexcept { return open_; }
    void toggle();

    void setTitle(const QString& title);
    [[nodiscard]] QString title() const;

    void setDescription(const QString& description);
    [[nodiscard]] QString description() const;

    void setStatus(TraceStatus status);
    [[nodiscard]] TraceStatus status() const;

    void setGlyph(TraceGlyph glyph);
    [[nodiscard]] TraceGlyph glyph() const;

    /// Makes the row full width, with its description and arrow at the far edge.
    void setSpread(bool spread);

    void addContentWidget(QWidget& widget);
    [[nodiscard]] QVBoxLayout& content() { return content_->innerLayout(); }
    [[nodiscard]] TraceCollapsibleTrigger& trigger() { return *trigger_; }
    [[nodiscard]] TraceCollapsibleContent& collapsibleContent() { return *content_; }

signals:
    void openChanged(bool open);

protected:
    /// Opens or closes with the work it shows, until a click or setOpen() decides instead.
    void followOpen(bool open);
    /// Without an arrow the row is a plain line that does not open.
    void setExpandable(bool expandable);

private:
    void applyOpen(bool open);

    QVBoxLayout* layout_;
    TraceCollapsibleTrigger* trigger_;
    TraceCollapsibleContent* content_;
    bool open_ = false;
    bool openChosen_ = false;
};

/// Vertical list of Trace rows, collapsible rows and links.
class Trace : public QFrame {
    Q_OBJECT
public:
    explicit Trace(QWidget* parent = nullptr);

    TraceLine& addLine(const QString& title, TraceStatus status = TraceStatus::Idle,
                       TraceGlyph glyph = TraceGlyph::None, const QString& description = {});
    TraceCollapsible& addCollapsible(const QString& title,
                                     TraceStatus status = TraceStatus::Idle,
                                     TraceGlyph glyph = TraceGlyph::None,
                                     const QString& description = {});
    QAbstractButton& addLink(const QString& title, const QUrl& url,
                             TraceGlyph glyph = TraceGlyph::Globe);
    /// Adds a clickable row showing the line, which the row then owns.
    QAbstractButton& addButton(TraceLine& line);
    void addWidget(QWidget& widget);
    [[nodiscard]] QVBoxLayout& content() { return *layout_; }

signals:
    void linkActivated(const QUrl& url);

private:
    QVBoxLayout* layout_;
};

// ============================================================================
// AI Elements (all 21 official shadcn/ui patterns)
// ============================================================================

/// 1. Reasoning: thinking text under a line that is open while it streams and closes when it
/// stops, unless it was opened or closed by hand. Until there is text it is a plain line.
class Reasoning : public TraceCollapsible {
    Q_OBJECT
public:
    explicit Reasoning(QWidget* parent = nullptr);

    void setStreaming(bool streaming);
    [[nodiscard]] bool isStreaming() const noexcept { return streaming_; }

    void setDurationSeconds(int seconds);
    [[nodiscard]] int durationSeconds() const noexcept { return durationSeconds_; }

    /// Markdown.
    void setReasoningText(const QString& text);
    void appendReasoningText(const QString& chunk);
    [[nodiscard]] QString reasoningText() const { return text_; }
    /// Reformat inline code after an independent editor font change.
    void refreshTypography() { updateText(true); }

protected:
    void changeEvent(QEvent* event) override;

private:
    void updateHeader();
    void updateText(bool again = false);

    bool streaming_ = false;
    int durationSeconds_ = 0;
    QString text_;
    QVBoxLayout* paragraphs_;
    QStringList shown_;  // what each paragraph was made from
    QElapsedTimer streamClock_;
};

/// 2. ToolCall — single tool invocation with state, input and output code blocks.
enum class ToolCallState { Pending, Running, Completed, Error, ApprovalRequired };

class ToolCall : public TraceCollapsible {
    Q_OBJECT
public:
    explicit ToolCall(const QString& toolName = {}, QWidget* parent = nullptr);

    void setToolName(const QString& name);
    [[nodiscard]] QString toolName() const { return toolName_; }

    void setSummary(const QString& summary);
    void setState(ToolCallState state);
    void setPartState(ai::ToolUIPartState state);
    [[nodiscard]] ToolCallState state() const noexcept { return state_; }

    void setInput(const QString& input, const QString& language = QStringLiteral("json"));
    void setOutput(const QString& output, const QString& language = QStringLiteral("text"));
    void setErrorText(const QString& error);

protected:
    void changeEvent(QEvent* event) override;

private:
    void updateHeader();

    QString toolName_;
    QString summary_;
    ToolCallState state_ = ToolCallState::Pending;
    QLabel* inputLabel_;
    CodeBlock* inputBlock_;
    QLabel* outputLabel_;
    CodeBlock* outputBlock_;
};

/// 3. ChainOfThought — expandable summary of reasoning/action steps with optional badges.
class ChainOfThought : public TraceCollapsible {
    Q_OBJECT
public:
    explicit ChainOfThought(const QString& title = QStringLiteral("Chain of thought"),
                            QWidget* parent = nullptr);

    /// Without a glyph the icon follows the status: a spinner while it runs, then a check or an alert.
    int addStep(const QString& title, TraceStatus status = TraceStatus::Idle,
                const QString& description = {}, TraceGlyph glyph = TraceGlyph::None,
                const QString& badge = {});
    void setStepStatus(int index, TraceStatus status);
    [[nodiscard]] int stepCount() const noexcept { return static_cast<int>(steps_.size()); }

private:
    struct StepRow {
        QPointer<TraceLine> line;
        bool ownGlyph = false;
    };
    Trace* stepsTrace_;
    QList<StepRow> steps_;
};

/// 4. AgentPlan — agent plan steps with completion counter.
class AgentPlan : public TraceCollapsible {
    Q_OBJECT
public:
    explicit AgentPlan(const QString& title = QStringLiteral("Plan"), QWidget* parent = nullptr);

    void setPlanTitle(const QString& title);
    void setPlanDescription(const QString& description);
    int addStep(const QString& title, TraceStatus status = TraceStatus::Pending,
                const QString& description = {});
    void setStepStatus(int index, TraceStatus status);
    [[nodiscard]] int completedCount() const;
    [[nodiscard]] int stepCount() const noexcept { return static_cast<int>(steps_.size()); }

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshSummary();

    struct Step {
        QPointer<TraceLine> line;
        TraceStatus status = TraceStatus::Pending;
    };
    QString planTitle_;
    QLabel* descriptionLabel_;
    Trace* stepsTrace_;
    QList<Step> steps_;
};

/// 5. AgentQueue: todos in two groups, "to do" and "completed". A group with nothing in it is hidden.
class AgentQueue : public Trace {
    Q_OBJECT
public:
    explicit AgentQueue(QWidget* parent = nullptr);

    int addTodo(const QString& title, bool done = false, const QString& description = {});
    void setTodoDone(int index, bool done);
    /// Idle means completed. A running todo stays in the "to do" group.
    void setTodoStatus(int index, TraceStatus status);
    [[nodiscard]] int pendingCount() const;
    [[nodiscard]] int completedCount() const;

private:
    struct Group {
        TraceCollapsible* item;
        Trace* lines;
    };
    struct Todo {
        TraceLine* line;
        TraceStatus status;
    };
    Group& groupFor(TraceStatus status) { return status == TraceStatus::Idle ? completed_ : pending_; }
    void refreshGroups();

    Group pending_;
    Group completed_;
    QList<Todo> todos_;
};

/// A message waiting for the agent to be free.
struct QueuedMessage {
    QString text;
    QStringList attachments;
};

/// Messages waiting their turn, each with buttons to send it now, change it or drop it. Hidden while empty.
class MessageQueue : public QFrame {
    Q_OBJECT
public:
    explicit MessageQueue(QWidget* parent = nullptr);

    void append(const QueuedMessage& message);
    void prepend(const QueuedMessage& message);
    QueuedMessage take(int index = 0);
    [[nodiscard]] int count() const noexcept { return static_cast<int>(rows_.size()); }
    [[nodiscard]] QStringList texts() const;
    [[nodiscard]] QList<QueuedMessage> messages() const;

    /// A paused queue says so and offers to carry on.
    void setPaused(bool paused);
    [[nodiscard]] bool isPaused() const noexcept { return paused_; }
    /// The label and tooltip of the button that sends one message at once.
    void setSendAction(const QString& label, const QString& tip);
    /// Joined to the control below: square at the bottom, without a border there.
    void setAttached(bool attached);

signals:
    void sendRequested(int index);
    void editRequested(int index);
    void resumeRequested();
    /// The messages changed, including through a row's own remove button.
    void messagesChanged();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct Row {
        QueuedMessage message;
        QWidget* widget;
        Button* send;
        Button* edit;
        Button* remove;
    };
    void insert(int index, const QueuedMessage& message);
    [[nodiscard]] int indexOf(const QWidget* row) const;
    void refresh();

    QList<Row> rows_;
    QLabel* summary_;
    Button* resume_;
    ScrollArea* scroll_;
    QVBoxLayout* list_;
    QString sendLabel_ = QStringLiteral("Send now");
    QString sendTip_ = QStringLiteral("Send this message now");
    bool paused_ = false;
    bool attached_ = false;
};

/// 6. AgentTask — live task execution trace.
class AgentTask : public TraceCollapsible {
    Q_OBJECT
public:
    explicit AgentTask(const QString& title = QStringLiteral("Task"), QWidget* parent = nullptr);

    void setTaskTitle(const QString& title);
    int addStep(const QString& title, TraceStatus status = TraceStatus::Pending,
                const QString& detail = {});
    void setStepStatus(int index, TraceStatus status);
    [[nodiscard]] int stepCount() const noexcept { return static_cast<int>(steps_.size()); }

private:
    void refreshStatus();

    Trace* trace_;
    QList<QPointer<TraceLine>> steps_;
};

/// 7. Subagent — nested subagent run with role badge, steps and result summary.
class Subagent : public TraceCollapsible {
    Q_OBJECT
public:
    explicit Subagent(const QString& agentName = QStringLiteral("Subagent"),
                      QWidget* parent = nullptr);

    void setAgentName(const QString& name);
    void setRoleBadge(const QString& badge);
    void setState(TraceStatus status);
    int addStep(const QString& title, TraceStatus status = TraceStatus::Idle,
                const QString& detail = {});
    void setResult(const QString& result);

protected:
    void changeEvent(QEvent* event) override;

private:
    QString agentName_;
    QString roleBadge_;
    Trace* stepsTrace_;
    QLabel* resultLabel_;
};

/// 8. Sources — collapsible list of clickable reference URLs.
class Sources : public TraceCollapsible {
    Q_OBJECT
public:
    explicit Sources(QWidget* parent = nullptr);

    void addSource(const QString& title, const QUrl& url);
    [[nodiscard]] int sourceCount() const noexcept { return count_; }

signals:
    void sourceActivated(const QUrl& url);

private:
    void updateTitle();

    Trace* trace_;
    int count_ = 0;
};

/// 9. TerminalOutput — command execution row with streaming/destructive CodeBlock output.
class TerminalOutput : public TraceCollapsible {
    Q_OBJECT
public:
    explicit TerminalOutput(const QString& command = {}, QWidget* parent = nullptr);

    void setCommand(const QString& command);
    [[nodiscard]] QString command() const { return command_; }

    void setOutput(const QString& output);
    void appendOutput(const QString& chunk);
    [[nodiscard]] QString output() const { return block_->code(); }

    void setRunning(bool running);
    void setExitCode(int exitCode);
    [[nodiscard]] int exitCode() const noexcept { return exitCode_; }

private:
    void updateHeader();
    void updateOpen();

    QString command_;
    bool running_ = false;
    bool hasExitCode_ = false;
    int exitCode_ = 0;
    CodeBlock* block_;
};

/// 10. StackTrace — failed tool call and expandable stack frames.
struct StackFrame {
    QString function;
    QString file;
    int line = 0;
    int column = 0;
    bool internal = false;
};

class StackTrace : public TraceCollapsible {
    Q_OBJECT
public:
    explicit StackTrace(QWidget* parent = nullptr);

    void setError(const QString& type, const QString& message);
    void addFrame(const StackFrame& frame);
    /// Framework frames fold into a line of their own, below the frames you can fix.
    void setShowInternalFrames(bool show) { internal_->setOpen(show); }
    [[nodiscard]] bool showInternalFrames() const noexcept { return internal_->isOpen(); }
signals:
    void frameActivated(const shadcn::StackFrame& frame);

protected:
    void changeEvent(QEvent* event) override;

private:
    void rebuildFrames();
    void styleMessage();

    QList<StackFrame> frames_;
    QLabel* messageLabel_;
    Trace* framesTrace_;
    TraceCollapsible* internal_;
    QLabel* internalLines_;
};

/// 11. TestResults — grouped test run suites with pass/fail/skip counts and failure output.
enum class TestStatus { Passed, Failed, Skipped };

class TestResults : public TraceCollapsible {
    Q_OBJECT
public:
    explicit TestResults(QWidget* parent = nullptr);

    int addSuite(const QString& name);
    void addTest(int suiteIndex, const QString& name, TestStatus status,
                 const QString& duration = {}, const QString& failureOutput = {});

    [[nodiscard]] int passedCount() const noexcept { return passed_; }
    [[nodiscard]] int failedCount() const noexcept { return failed_; }
    [[nodiscard]] int skippedCount() const noexcept { return skipped_; }

private:
    struct Suite {
        QPointer<TraceCollapsible> item;
        QString name;
        int total = 0;
        int failed = 0;
        int skipped = 0;
    };

    QList<Suite> suites_;
    Trace* suitesTrace_;
    int passed_ = 0;
    int failed_ = 0;
    int skipped_ = 0;
};

/// 12. Confirmation — approval prompt to approve or deny a tool call before execution.
enum class ConfirmationState { Pending, Approved, Denied };

class Confirmation : public QFrame {
    Q_OBJECT
public:
    explicit Confirmation(QWidget* parent = nullptr);

    void setTitle(const QString& title);
    void setDescription(const QString& description);
    void setCommandPreview(const QString& command);
    void setState(ConfirmationState state);
    [[nodiscard]] ConfirmationState state() const noexcept { return state_; }

signals:
    void approved();
    void denied();

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void updateStateUi();

    ConfirmationState state_ = ConfirmationState::Pending;
    QVBoxLayout* layout_;
    QLabel* title_;
    QLabel* description_;
    CodeBlock* preview_;
    QWidget* actionsHost_;
    Button* denyButton_;
    Button* approveButton_;
    Badge* statusBadge_;
};

/// 13. ContextUsage — compact button opening a HoverCard with context window token breakdown.
class ContextUsage : public QWidget {
    Q_OBJECT
public:
    explicit ContextUsage(QWidget* parent = nullptr);

    void setUsage(int inputTokens, int outputTokens, int reasoningTokens, int limitTokens);
    [[nodiscard]] int usedTokens() const noexcept { return input_ + output_ + reasoning_; }
    [[nodiscard]] int percent() const noexcept;
    [[nodiscard]] static QString formatTokens(int value);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refresh();

    int input_ = 0;
    int output_ = 0;
    int reasoning_ = 0;
    int limit_ = 128000;
    Button* trigger_;
    HoverCard* card_;
    QLabel* totalLabel_;
    Progress* bar_;
    QLabel* inputValue_;
    QLabel* outputValue_;
    QLabel* reasoningValue_;
};

/// 14. Checkpoint — conversation restore marker with separator lines and Restore button.
class Checkpoint : public QFrame {
    Q_OBJECT
public:
    explicit Checkpoint(const QString& label = QStringLiteral("Checkpoint"),
                        QWidget* parent = nullptr);

    void setLabel(const QString& label);
    [[nodiscard]] QString label() const { return label_->text(); }
    [[nodiscard]] QLabel& captionLabel() const { return *label_; }

    void setRestoreEnabled(bool enabled);
    [[nodiscard]] bool restoreEnabled() const { return restore_->isEnabled(); }
    /// A non-interactive timeline boundary, with a centered, wrapping caption.
    void setStatusOnly(bool statusOnly);

signals:
    void restoreRequested();

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshStyle();

    QFrame* before_;
    QFrame* after_;
    QLabel* statusIcon_;
    QLabel* label_;
    Button* restore_;
};

/// 15. PromptInput — bordered composer with attachments, auto-growing textarea and send/stop button.
class PromptInput : public QFrame {
    Q_OBJECT
public:
    explicit PromptInput(QWidget* parent = nullptr);

    void setPlaceholder(const QString& text);
    [[nodiscard]] QString text() const;
    void setText(const QString& text);

    void setBusy(bool busy);
    [[nodiscard]] bool isBusy() const noexcept { return busy_; }

    /// Lets a message be written while busy: Return asks to queue it, and Ctrl+Return (Command on a Mac) to send it now.
    void setQueueing(bool queueing);
    [[nodiscard]] bool isQueueing() const noexcept { return queueing_; }

    void addAttachment(const QString& title, const QString& description = {});
    /// Use a custom chip (owned by the input) while retaining normal submission semantics.
    void addAttachmentWidget(const QString& title, QWidget& chip);
    void removeAttachment(const QString& title);
    [[nodiscard]] QStringList attachments() const { return attachments_; }
    void clearAttachments();

    void addToolbarWidget(QWidget& widget);
    [[nodiscard]] QHBoxLayout& toolbar() const { return *toolbar_; }
    [[nodiscard]] Button& attachButton() const { return *attachButton_; }
    [[nodiscard]] Button& sendButton() const { return *sendButton_; }
    /// Attach completion pickers to the actual editor without replacing its send/queue handling.
    [[nodiscard]] Textarea& editor() const { return *input_; }
    /// Optional per-composer history, oldest first. Up/Down at the ends recall and restore drafts.
    void setHistory(const QStringList& messages);
    [[nodiscard]] QStringList history() const { return history_; }
    void setHistoryLimit(int limit);

signals:
    void submitted(const QString& text, const QStringList& attachments);
    void queued(const QString& text, const QStringList& attachments);
    void sendNowRequested(const QString& text, const QStringList& attachments);
    void stopRequested();
    void attachRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void submitCurrent(bool now = false);
    bool recall(int direction);
    void updateSendButton();
    void updateInputHeight();
    void updateSurfaceMargins();

    bool busy_ = false;
    bool queueing_ = false;
    QString placeholder_ = QStringLiteral("Ask anything...");
    QStringList attachments_;
    QStringList history_;
    QString draft_;
    int historyLimit_ = 0;
    int historyIndex_ = -1;
    QVBoxLayout* layout_;
    QWidget* attachmentsHost_;
    QHBoxLayout* attachmentsLayout_;
    Textarea* input_;
    QHBoxLayout* toolbar_;
    Button* attachButton_;
    Button* queueButton_;
    Button* sendButton_;
};

/// 16. ModelSelector — paired model and reasoning-effort dropdown menus.
struct ModelCapabilities {
    std::optional<bool> tools = {}; // Unknown is distinct from explicitly unsupported.
    bool vision = false;
    bool reasoning = false;
    bool structuredOutput = false;
};

struct ModelOption {
    QString id;
    QString name;
    QString provider;
    /// Empty uses the selector's shared effort list.
    QStringList efforts = {};
    QString defaultEffort = {};
    QString authLabel = {}; // Display metadata only, never credential material.
    ModelCapabilities capabilities = {};
};

class ModelSelector : public QWidget {
    Q_OBJECT
public:
    explicit ModelSelector(QWidget* parent = nullptr);

    void setModels(const QList<ModelOption>& models);
    void setCurrentModel(const QString& id);
    [[nodiscard]] QString currentModel() const { return currentModel_; }
    [[nodiscard]] ModelOption currentOption() const;
    void setSearchEnabled(bool enabled);
    [[nodiscard]] bool searchEnabled() const { return searchEnabled_; }
    void setFavoriteModels(const QStringList& ids);
    [[nodiscard]] QStringList favoriteModels() const { return favorites_; }

    void setEfforts(const QStringList& efforts);
    void setCurrentEffort(const QString& effort);
    [[nodiscard]] QString currentEffort() const { return currentEffort_; }
    [[nodiscard]] Button& modelButton() const { return *modelButton_; }
    [[nodiscard]] Button& effortButton() const { return *effortButton_; }
    void setEffortLabelVisible(bool visible);

signals:
    void modelsChanged();
    void modelChanged(const QString& id);
    void favoriteModelsChanged(const QStringList& ids);
    void effortChanged(const QString& effort);

private:
    void rebuildModelMenu();
    void rebuildEffortMenu();
    void syncEffort(bool modelChanged);
    void updateLabels();

    QList<ModelOption> models_;
    QString currentModel_;
    QStringList efforts_;
    QString currentEffort_;
    Button* modelButton_;
    DropdownMenu* modelMenu_;
    Button* effortButton_;
    DropdownMenu* effortMenu_;
    QActionGroup* modelActions_;
    QActionGroup* effortActions_;
    bool effortLabelVisible_ = true;
    bool searchEnabled_ = false;
    QStringList favorites_;
    Popover* popup_ = nullptr;
    Command* commands_ = nullptr;
};

/// 17. SuggestionBar — row of quick-send prompt pills.
class SuggestionBar : public QFrame {
    Q_OBJECT
public:
    explicit SuggestionBar(QWidget* parent = nullptr);

    void addSuggestion(const QString& text);
    void setSuggestions(const QStringList& suggestions);
    [[nodiscard]] int count() const noexcept { return static_cast<int>(buttons_.size()); }

signals:
    void suggestionClicked(const QString& text);

private:
    QHBoxLayout* layout_;
    QList<QPointer<Button>> buttons_;
};

/// 18. InlineCitation — inline pill opening a HoverCard with navigable source snippets.
struct CitationSource {
    QString title;
    QUrl url;
    QString snippet;
};

class InlineCitation : public QWidget {
    Q_OBJECT
public:
    explicit InlineCitation(QWidget* parent = nullptr);

    void setSources(const QList<CitationSource>& sources);
    [[nodiscard]] int sourceCount() const noexcept { return static_cast<int>(sources_.size()); }
    [[nodiscard]] int currentIndex() const noexcept { return index_; }
    void setCurrentIndex(int index);

signals:
    void sourceActivated(const QUrl& url);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refresh();

    QList<CitationSource> sources_;
    int index_ = 0;
    Button* trigger_;
    HoverCard* card_;
    QLabel* counterLabel_;
    Button* prevButton_;
    Button* nextButton_;
    QLabel* titleLabel_;
    QLabel* snippetLabel_;
    Button* linkButton_;
};

/// 19. FileTree — collapsible file/folder change tree matching shadcn/ui File Tree pattern.
enum class FileChangeStatus { Unchanged, Added, Modified, Deleted };

class FileTree : public QFrame {
    Q_OBJECT
public:
    explicit FileTree(QWidget* parent = nullptr);
    ~FileTree() override;

    void addFolder(const QString& path, bool expanded = true);
    void addFile(const QString& path, FileChangeStatus status = FileChangeStatus::Unchanged);
    void setExpanded(const QString& folderPath, bool expanded);
    [[nodiscard]] int fileCount() const noexcept { return fileCount_; }

signals:
    void fileActivated(const QString& path);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct Node {
        QString path;
        QString name;
        bool isFolder = false;
        bool expanded = true;
        FileChangeStatus status = FileChangeStatus::Unchanged;
        QList<Node*> children;
    };

    Node* ensureFolder(const QString& folderPath, bool expanded);
    void clearNodes(Node* node);
    void rebuild();
    void renderNode(Node* node, int depth);

    Node root_;
    QVBoxLayout* layout_;
    int fileCount_ = 0;
};

/// 20. AssistantMessage — one agent reply turn with optional trace steps, prose body and actions.
class AssistantMessage : public QFrame {
    Q_OBJECT
public:
    explicit AssistantMessage(QWidget* parent = nullptr);

    void setAuthor(const QString& author);
    void setText(const QString& text);
    void setMarkdown(const QString& markdown);
    void appendText(const QString& chunk);
    [[nodiscard]] QString text() const { return rawText_; }

    void addTraceWidget(QWidget& widget);
    /// Reformat cached Markdown without rebuilding fenced code or actions.
    void refreshTypography();
    void setActionsVisible(bool visible);
    /// Like and dislike, for callers with somewhere to send them. Shown by default.
    void setFeedbackVisible(bool visible);

signals:
    void copyRequested(const QString& text);
    void regenerateRequested();
    void feedbackGiven(bool positive);
    /// Only ever emitted for an http(s) link; any other scheme, including a
    /// bare file path, is shown as plain label text and never becomes
    /// clickable in the first place.
    void linkActivated(const QUrl& url);

protected:
    void changeEvent(QEvent* event) override;

private:
    friend class Reasoning;  // splits its text the same way
    /// One fenced-code or prose run of the reply, in source order. Prose
    /// segments render through QTextDocument::setMarkdown (headings, lists,
    /// tables, quotes, rules, links); fenced segments get a real CodeBlock
    /// (language, highlighting, copy). Kept as a plain source/kind record
    /// (not a QWidget) so appendText() can compare the new parse against the
    /// last one and leave any segment whose text hasn't changed completely
    /// alone -- only the still-growing tail segment is ever re-rendered
    /// while streaming.
    struct Segment {
        enum class Kind { Prose, Code } kind = Kind::Prose;
        QString source;
        QString language;
        bool closed = true;
        [[nodiscard]] bool operator==(const Segment&) const = default;
    };
    [[nodiscard]] static QList<Segment> segmentMarkdown(const QString& input);
    void renderSegments();
    [[nodiscard]] QWidget* createSegmentWidget(const Segment& segment);
    void updateSegmentWidget(QWidget* widget, const Segment& segment);
    void handleLinkActivated(const QString& link);

    QString rawText_;
    bool markdownMode_ = false;
    Message* message_;
    QLabel* authorLabel_;
    bool author_ = false;
    QWidget* traceHost_;
    QVBoxLayout* traceLayout_;
    QWidget* bodyHost_;
    QVBoxLayout* bodyLayout_;
    QList<Segment> segments_;
    QList<QWidget*> segmentWidgets_;
    QWidget* actionsHost_;
    CodeBlockCopyButton* copy_;
    QWidget* like_ = nullptr;
    QWidget* dislike_ = nullptr;
};

/// 21. Chat — full conversational thread combining MessageScroller, SuggestionBar, PromptInput,
/// ModelSelector and ContextUsage.
class Chat : public QFrame {
    Q_OBJECT
public:
    explicit Chat(QWidget* parent = nullptr);

    void addUserMessage(const QString& text);
    AssistantMessage& addAssistantMessage(const QString& markdown = {});
    Checkpoint& addCheckpoint(const QString& label);
    void setStatus(ai::ChatStatus status);
    [[nodiscard]] ai::ChatStatus status() const noexcept { return status_; }
    void applyMessage(const ai::UIMessage& message);
    [[nodiscard]] int messageCount() const noexcept { return messageCount_; }

    [[nodiscard]] MessageScroller& scroller() { return *scroller_; }
    [[nodiscard]] PromptInput& promptInput() { return *prompt_; }
    [[nodiscard]] SuggestionBar& suggestions() { return *suggestions_; }
    [[nodiscard]] ModelSelector& modelSelector() { return *modelSelector_; }
    [[nodiscard]] ContextUsage& contextUsage() { return *contextUsage_; }
    [[nodiscard]] MessageQueue& queue() { return *queue_; }

    /// Lets messages be queued while the agent works. The next one is submitted when the status becomes
    /// Ready. After Stop or an error the queue waits for Resume or another message.
    void setQueueing(bool queueing);
    /// Submits a message ahead of the queue, as soon as the agent is free.
    void submitNext(const QueuedMessage& message);

signals:
    void messageSubmitted(const QString& text, const QStringList& attachments);
    /// A message for the turn that is running. The app steers with it, or hands it to submitNext().
    void steerRequested(const QString& text, const QStringList& attachments);

protected:
    bool focusNextPrevChild(bool next) override;

private:
    [[nodiscard]] bool isBusy() const noexcept { return prompt_->isBusy(); }
    void submit(const QueuedMessage& message);
    void sendNow(const QueuedMessage& message);
    void sendNextQueued();

    QVBoxLayout* layout_;
    MessageScroller* scroller_;
    SuggestionBar* suggestions_;
    MessageQueue* queue_;
    PromptInput* prompt_;
    ModelSelector* modelSelector_;
    ContextUsage* contextUsage_;
    ai::ChatStatus status_ = ai::ChatStatus::Ready;
    QPointer<AssistantMessage> reply_; ///< The one being written, read out when it is complete.
    int messageCount_ = 0;
};

} // namespace shadcn
