// SPDX-License-Identifier: MIT
// Design source: Werk desktop's document editor, comments, checks and review notes.
#pragma once

#include <shadcn/controls.hpp>
#include <shadcn/rows.hpp>

#include <QImage>
#include <QTabBar>
#include <QTextCursor>
#include <optional>

class QMenu;
class QScrollArea;
class QStandardItemModel;

namespace shadcn {

/// The gutter and slash menu use the same command ids (h1, bullet, quote, …).
class BlockGutter : public QWidget {
    Q_OBJECT
public:
    explicit BlockGutter(QWidget* parent = nullptr);
    void setBlock(int number, int count);
    [[nodiscard]] int blockNumber() const { return number_; }
    [[nodiscard]] bool menuOpen() const;
    void openMenu();

signals:
    void commandRequested(int blockNumber, const QString& command);

private:
    int number_ = -1;
    Button* options_;
    QMenu* menu_;
    QAction* up_;
    QAction* down_;
};

class FloatingFormattingToolbar : public QFrame {
    Q_OBJECT
public:
    enum class Mark { Bold, Italic, Code, Strike };
    Q_ENUM(Mark)
    explicit FloatingFormattingToolbar(QWidget* parent = nullptr);
    void setFormat(const QTextCharFormat& format);
    void setBlockTools(bool enabled);
    void editLink();
    void closeLinkEditor();
    [[nodiscard]] Input* linkInput() const { return url_; }

signals:
    void markRequested(shadcn::FloatingFormattingToolbar::Mark mark);
    void linkRequested(const QString& href);
    void commentRequested();
    void blocksRequested();
    void dismissed();

protected:
    bool eventFilter(QObject* object, QEvent* event) override;
    void paintEvent(QPaintEvent*) override;

private:
    QWidget* actions_;
    QWidget* linkEditor_;
    Input* url_;
    Toggle* link_;
    Button* comment_;
    Button* blocks_;
    QList<Toggle*> marks_;
    QString href_;
};

/// Keeps keyboard focus in the document. The editor forwards navigation keys only.
class SlashMenu : public ListView {
    Q_OBJECT
public:
    explicit SlashMenu(QWidget* parent = nullptr);
    void setQuery(const QString& query);
    [[nodiscard]] QString query() const { return query_; }
    [[nodiscard]] QString currentCommand() const;
    [[nodiscard]] int matchCount() const;
    bool handleKey(int key);

signals:
    void commandChosen(const QString& id);
    void dismissed();

private:
    QStandardItemModel* commands_;
    QString query_;
};

/// Compact level ticks with a keyboard-accessible menu of the full heading titles.
class OutlineMinimap : public Button {
    Q_OBJECT
public:
    struct Heading {
        int blockNumber;
        int level;
        QString title;
        bool operator==(const Heading&) const = default;
    };
    explicit OutlineMinimap(QWidget* parent = nullptr);
    void setHeadings(const QList<Heading>& headings);
    void setCurrentBlock(int number);
    [[nodiscard]] const QList<Heading>& headings() const { return headings_; }
    [[nodiscard]] int activeIndex() const { return active_; }
    void jumpTo(int index);
    QSize sizeHint() const override;

signals:
    void blockRequested(int blockNumber);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QMenu* menu_;
    QList<Heading> headings_;
    int active_ = -1;
};

class MentionChip : public Button {
    Q_OBJECT
public:
    enum class Kind { File, Folder, Thread, App, Project, Bot };
    Q_ENUM(Kind)
    explicit MentionChip(QWidget* parent = nullptr);
    void setMention(Kind kind, const QString& target, const QString& label, const QIcon& icon = {});
    [[nodiscard]] Kind kind() const { return kind_; }
    [[nodiscard]] QString target() const { return target_; }
    [[nodiscard]] QString mentionText() const;
    void copy();

signals:
    void copied(const QString& text);

private:
    Kind kind_ = Kind::File;
    QString target_;
    QString label_;
};

/// No file or URL is opened by this widget. A host supplies pixels for the requested source.
class MarkdownImage : public Button {
    Q_OBJECT
public:
    enum class State { Pending, Ready, Error };
    Q_ENUM(State)
    explicit MarkdownImage(QWidget* parent = nullptr);
    void setSource(const QString& source, const QString& alt = {});
    void setImage(const QImage& image);
    void setError(const QString& reason);
    [[nodiscard]] QString source() const { return source_; }
    [[nodiscard]] State state() const { return state_; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int heightForWidth(int width) const override;

signals:
    void imageRequested(const QString& source);
    void openRequested(const QString& source);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void refresh();
    QString source_, alt_, error_;
    QImage image_;
    State state_ = State::Pending;
};

/// A point is relative to the layer (0..1). A non-negative start instead anchors a
/// range of rendered text, in QTextCursor positions, not Markdown byte offsets.
struct CommentAnchor {
    QPointF point;
    int start = -1;
    int length = 0;
    QString quote;
    QString source;
    bool code = false;
};

struct CommentMessage {
    QString id;
    QString text;
    QString author;  ///< Empty for the local author.
    bool sent = false;
};

struct CommentData {
    enum class Progress { Idle, Waiting, Working };
    QString id;
    int number = 0;
    CommentAnchor anchor;
    QList<CommentMessage> messages;
    bool resolved = false;
    Progress progress = Progress::Idle;
    [[nodiscard]] bool hasDrafts() const;
    [[nodiscard]] bool canDelete() const;
};

class CommentPin : public Button {
    Q_OBJECT
public:
    explicit CommentPin(QWidget* parent = nullptr);
    void setComment(const CommentData& comment, bool active = false);
    [[nodiscard]] QString commentId() const { return id_; }
    [[nodiscard]] int number() const { return number_; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString id_;
    int number_ = 0;
    bool active_ = false;
    bool resolved_ = false;
};

class QuoteExcerpt : public QFrame {
    Q_OBJECT
public:
    explicit QuoteExcerpt(QWidget* parent = nullptr);
    void setQuote(const QString& quote, bool code = false, const QString& source = {});
    [[nodiscard]] QString quote() const { return quote_; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString quote_;
    QLabel* label_;
};

/// Enter submits a trimmed draft, Shift+Enter inserts a line, Escape cancels.
class CommentEditor : public QFrame {
    Q_OBJECT
public:
    explicit CommentEditor(QWidget* parent = nullptr);
    void setQuote(const CommentAnchor& anchor);
    void setText(const QString& text);
    [[nodiscard]] QString text() const;
    [[nodiscard]] Textarea* input() const { return input_; }
    void setSubmitLabel(const QString& label);
    void setSendEnabled(bool enabled);
    bool submit(bool sendNow = false);
    void cancel();

signals:
    void submitted(const QString& text, bool sendNow);
    void cancelled();

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    QuoteExcerpt* quote_;
    Textarea* input_;
    Button* submit_;
    Button* send_;
};

/// A thread view emits requests. CommentLayer owns the state when it hosts the view.
class CommentThread : public QFrame {
    Q_OBJECT
public:
    explicit CommentThread(QWidget* parent = nullptr);
    void setThread(const CommentData& thread);
    [[nodiscard]] const CommentData& thread() const { return thread_; }
    [[nodiscard]] CommentEditor* editor() const { return editor_; }
    bool editMessage(const QString& messageId);

signals:
    void replyRequested(const QString& text, bool sendNow);
    void editRequested(const QString& messageId, const QString& text);
    void resolveRequested(bool resolved);
    void deleteRequested();
    void closeRequested();

private:
    friend class CommentLayer;
    void resetEditor();
    bool inline_ = false;
    CommentData thread_;
    QString editing_;
    CommentPin* pin_;
    Badge* state_;
    Button* resolve_;
    Button* remove_;
    QuoteExcerpt* quote_;
    QScrollArea* history_;
    CommentEditor* editor_;
};

/// Standalone annotation surface, or an overlay on a Prose viewport. Outside
/// comment mode only pins and the open panel participate in hit testing.
class CommentLayer : public QWidget {
    Q_OBJECT
public:
    explicit CommentLayer(QWidget* parent = nullptr);
    explicit CommentLayer(Prose& prose);
    void setThreads(const QList<CommentData>& threads);
    [[nodiscard]] const QList<CommentData>& threads() const { return threads_; }
    [[nodiscard]] CommentPin* pin(const QString& id) const;
    [[nodiscard]] CommentThread* threadView() const { return thread_; }
    [[nodiscard]] CommentEditor* composer() const { return composer_; }
    /// Show the existing composer/thread inline instead of covering the page.
    void dockPanel(QVBoxLayout& layout);
    void setCommenting(bool enabled);
    [[nodiscard]] bool commenting() const { return commenting_; }
    void setShowResolved(bool show);
    [[nodiscard]] bool showResolved() const { return showResolved_; }
    [[nodiscard]] QString activeId() const { return active_; }
    [[nodiscard]] bool drafting() const { return draft_.has_value(); }
    void beginDraft(const CommentAnchor& anchor);
    bool quoteSelection();
    bool reveal(const QString& id);
    void closePanel();
    bool setResolved(const QString& id, bool resolved);
    bool editMessage(const QString& id, const QString& messageId, const QString& text);
    bool removeMessage(const QString& id, const QString& messageId);
    bool removeThread(const QString& id);
    void sendDrafts();

signals:
    void threadsChanged();
    void activeChanged(const QString& id);
    void commentAdded(const QString& id, const QString& text, bool sendNow);
    void replyAdded(const QString& id, const QString& text, bool sendNow);
    void messageEdited(const QString& id, const QString& messageId, const QString& text);
    void messageRemoved(const QString& id, const QString& messageId);
    void resolvedChanged(const QString& id, bool resolved);
    void threadRemoved(const QString& id);
    void sendRequested(const QStringList& threadIds);

protected:
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    CommentData* find(const QString& id);
    void post(const QString& text, bool sendNow);
    void syncPins();
    void refresh();
    void updateHighlights();
    void trackEdits();
    void trackAnchor(const QString& id, CommentAnchor& anchor);
    [[nodiscard]] QPoint location(const QString& id, const CommentAnchor& anchor) const;
    QPointer<Prose> prose_;
    QList<CommentData> threads_;
    QHash<QString, CommentPin*> pins_;
    QHash<QString, QTextCursor> ranges_;
    std::optional<CommentAnchor> draft_;
    QString active_;
    CommentPin* draftPin_;
    QScrollArea* panel_;
    QPointer<QWidget> inlinePanel_;
    CommentThread* thread_;
    CommentEditor* composer_;
    bool commenting_ = false;
    bool showResolved_ = false;
    int nextNumber_ = 1;
};

/// Staged local messages. Edits, removal, reveal and batch send use the same
/// CommentLayer as the document's pins; the tray has no second copy of the data.
class CommentTray : public QFrame {
    Q_OBJECT
public:
    explicit CommentTray(CommentLayer& layer, QWidget* parent = nullptr);
    [[nodiscard]] int count() const { return count_; }
    void setExpanded(bool expanded);
    [[nodiscard]] bool isExpanded() const;

private:
    void refresh();
    QPointer<CommentLayer> layer_;
    Button* expand_;
    Button* next_;
    Button* send_;
    QScrollArea* list_;
    int count_ = 0;
};

/// Rich Markdown editing on Prose. Loading an external value never echoes a
/// change back. Edited content uses Qt's GitHub Markdown dialect without HTML.
class DocumentEditor : public QWidget {
    Q_OBJECT
public:
    explicit DocumentEditor(QWidget* parent = nullptr);
    [[nodiscard]] Prose* prose() const { return prose_; }
    [[nodiscard]] BlockGutter* gutter() const { return gutter_; }
    [[nodiscard]] FloatingFormattingToolbar* toolbar() const { return toolbar_; }
    [[nodiscard]] SlashMenu* slashMenu() const { return slash_; }
    [[nodiscard]] OutlineMinimap* outline() const { return outline_; }
    [[nodiscard]] CommentLayer* comments() const { return comments_; }
    [[nodiscard]] QString markdown() const { return markdown_; }
    void setMarkdown(const QString& markdown);
    void setOutlineVisible(bool visible);
    /// Use page typography, persistent line controls and a content-based height.
    void setPageMode(bool enabled);
    [[nodiscard]] bool pageMode() const { return pageMode_; }
    void showBlockMenu();
    void setReadOnly(bool readOnly);
    [[nodiscard]] bool isReadOnly() const;
    void toggleMark(FloatingFormattingToolbar::Mark mark);
    void setLink(const QString& href);
    void setHeadingLevel(int level);
    bool goToBlock(int number);
    bool runCommand(const QString& id);
    void insertImage(const QString& source, const QString& alt = {}, const QImage& image = {});
    void setImageResource(const QString& source, const QImage& image);
    void insertMention(const MentionChip& chip);
    QSize sizeHint() const override;

signals:
    void markdownChanged(const QString& markdown);
    void saveRequested(const QString& markdown);
    void imageRequested();
    void imagePasted(const QImage& image);
    void commandExecuted(const QString& id);

protected:
    bool eventFilter(QObject* object, QEvent* event) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void updateMarkdown();
    void updateOutline();
    void updateSelection();
    void updateInsets();
    void positionControls();
    void detectSlash();
    void dismissSlash();
    bool handleKey(QKeyEvent* event);
    bool changeBlock(const QString& id, QTextCursor& cursor);
    Prose* prose_;
    BlockGutter* gutter_;
    FloatingFormattingToolbar* toolbar_;
    SlashMenu* slash_;
    OutlineMinimap* outline_;
    CommentLayer* comments_;
    QList<Button*> addButtons_;
    QString markdown_, canonical_;
    int slashStart_ = -1;
    bool slashFromGutter_ = false;
    bool insertBelow_ = false;
    bool pageMode_ = false;
    bool loading_ = false;
    bool executing_ = false;
    bool showOutline_ = true;
};

/// Compact segmented tabs shared by the document view and review filters.
class EditorTabs : public QTabBar {
public:
    explicit EditorTabs(QWidget* parent = nullptr);
protected:
    QSize tabSizeHint(int index) const override;
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
};

class ReviewThread : public QFrame {
    Q_OBJECT
public:
    enum class Filter { Open, Resolved, All };
    Q_ENUM(Filter)
    struct Comment {
        QString author, text, time;
        QPixmap avatar;
    };
    struct Thread {
        QString id, path;
        int line = 0;
        QList<Comment> comments;
        bool resolved = false;
        QString url;
    };
    explicit ReviewThread(QWidget* parent = nullptr);
    void setThreads(const QList<Thread>& threads);
    [[nodiscard]] const QList<Thread>& threads() const { return threads_; }
    void setFilter(Filter filter);
    [[nodiscard]] Filter filter() const { return filter_; }
    [[nodiscard]] int count(Filter filter) const;
    void setExpanded(bool expanded);
    bool setResolved(const QString& id, bool resolved);

signals:
    void fileRequested(const QString& path, int line);
    void linkRequested(const QString& url);
    void replyAdded(const QString& id, const QString& text);
    void resolvedChanged(const QString& id, bool resolved);
    void filterChanged(shadcn::ReviewThread::Filter filter);

private:
    void refresh();
    QList<Thread> threads_;
    Filter filter_ = Filter::Open;
    bool expanded_ = true;
    EditorTabs* filters_;
    QVBoxLayout* cards_;
};

class FindingNotes : public QFrame {
    Q_OBJECT
public:
    enum class Decision { Pending, Added, Dismissed };
    Q_ENUM(Decision)
    struct Finding {
        QString id, path;
        int startLine = 0, endLine = 0;
        QString title, detail, severity;
        Decision decision = Decision::Pending;
        QString suggestion;
    };
    explicit FindingNotes(QWidget* parent = nullptr);
    void setFindings(const QList<Finding>& findings);
    void setPath(const QString& path);
    [[nodiscard]] QString path() const { return path_; }
    [[nodiscard]] QList<Finding> notes() const;
    bool decide(const QString& id, Decision decision);

signals:
    void lineRequested(const QString& path, int line);
    void decisionChanged(const QString& id, shadcn::FindingNotes::Decision decision);

private:
    void refresh();
    QString path_;
    QList<Finding> findings_;
    QVBoxLayout* notes_;
};

} // namespace shadcn
