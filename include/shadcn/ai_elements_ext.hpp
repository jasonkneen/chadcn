// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui @ 7d685c2 (scroll-fade, typography) and
// vercel/ai-elements @ 3f8282d (remaining 24 element source files).
#pragma once

#include <shadcn/ai.hpp>
#include <shadcn/ai_core.hpp>
#include <shadcn/canvas.hpp>

#include <QAbstractScrollArea>
#include <QByteArray>
#include <QElapsedTimer>
#include <QFrame>
#include <QHash>
#include <QLabel>
#include <QList>
#include <QPainterPath>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QSizeF>
#include <QStringList>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QWidget>

#include <functional>

class QHBoxLayout;
class QVBoxLayout;

namespace shadcn {

// ============================================================================
// shadcn-ui/ui utilities & components: ScrollFade, Typography
// ============================================================================

/// Transparent overlay that fades edges of an attached scroll area when more content overflows.
class ScrollFade : public QWidget {
    Q_OBJECT
public:
    explicit ScrollFade(QWidget* parent = nullptr);

    void attach(QAbstractScrollArea& area, Qt::Orientations orientations = Qt::Vertical);
    void setFadeSize(int pixels);
    [[nodiscard]] int fadeSize() const noexcept { return fadeSize_; }
    [[nodiscard]] Qt::Orientations orientations() const noexcept { return orientations_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void syncGeometry();

    QPointer<QAbstractScrollArea> area_;
    Qt::Orientations orientations_ = Qt::Vertical;
    int fadeSize_ = 28;
};

/// Vertical typographic scale stack matching shadcn/ui Typography examples.
class Typography : public QFrame {
    Q_OBJECT
public:
    explicit Typography(QWidget* parent = nullptr);

    QLabel& addH1(const QString& text);
    QLabel& addH2(const QString& text);
    QLabel& addH3(const QString& text);
    QLabel& addH4(const QString& text);
    QLabel& addParagraph(const QString& text);
    QLabel& addLead(const QString& text);
    QLabel& addLarge(const QString& text);
    QLabel& addSmall(const QString& text);
    QLabel& addMuted(const QString& text);
    QLabel& addBlockquote(const QString& text);
    QLabel& addInlineCode(const QString& text);
    QWidget& addList(const QStringList& items);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refreshStyles();
    QLabel* makeLabel(const QString& text, int pixelSize, QFont::Weight weight, Role role,
                      bool wrap = true, int headingLevel = 0);

    struct Entry {
        QPointer<QLabel> label;
        Role role = Role::Foreground;
        bool blockquote = false;
        bool inlineCode = false;
    };

    QVBoxLayout* layout_;
    QList<Entry> entries_;
};

// ============================================================================
// Extended vercel/ai-elements widgets (all 24 remaining source files)
// ============================================================================

/// 1. Artifact — side-pane / embedded generated content card (artifact.tsx).
class Artifact : public QFrame {
    Q_OBJECT
public:
    explicit Artifact(QWidget* parent = nullptr);

    void setTitle(const QString& title);
    [[nodiscard]] QString title() const { return title_->text(); }
    void setDescription(const QString& description);
    [[nodiscard]] QString description() const { return description_->text(); }
    void setCloseVisible(bool visible);
    void addActionWidget(QWidget& widget);
    [[nodiscard]] QVBoxLayout& content() { return *content_; }

signals:
    void closed();

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QVBoxLayout* outer_;
    QLabel* title_;
    QLabel* description_;
    QHBoxLayout* actions_;
    Button* close_;
    QVBoxLayout* content_;
};

/// 2. AudioPlayer: one joined row of play, seek, time and volume controls (audio-player.tsx).
///
/// It plays nothing itself. Connect the signals to a player such as QMediaPlayer, and report that
/// player's position and length back with the setters.
class AudioPlayer : public ButtonGroup {
    Q_OBJECT
public:
    explicit AudioPlayer(QWidget* parent = nullptr);

    void setDurationSeconds(double seconds);
    [[nodiscard]] double durationSeconds() const noexcept { return duration_; }
    void setCurrentTimeSeconds(double seconds);
    [[nodiscard]] double currentTimeSeconds() const noexcept { return currentTime_; }
    void setPlaying(bool playing);
    [[nodiscard]] bool isPlaying() const noexcept { return playing_; }
    void setMuted(bool muted);
    [[nodiscard]] bool isMuted() const noexcept { return muted_; }
    /// From 0 to 1. Muting keeps it, so that the sound comes back as loud as before.
    void setVolume(double volume);
    [[nodiscard]] double volume() const noexcept { return volume_; }

signals:
    void playToggled(bool playing);
    void seekRequested(double seconds);
    /// The volume to play at, which is 0 while muted.
    void volumeChanged(double volume);

private:
    [[nodiscard]] double heardVolume() const noexcept { return muted_ ? 0.0 : volume_; }
    void refresh();
    static QString formatTime(double seconds);

    double duration_ = 0.0;
    double currentTime_ = 0.0;
    bool playing_ = false;
    bool muted_ = false;
    double volume_ = 1.0;
    Button* playButton_;
    QLabel* timeLabel_;
    Slider* timeRange_;
    QLabel* durationLabel_;
    Button* muteButton_;
    Slider* volumeRange_;
};

// 3. Canvas, graph, ports and connections: <shadcn/canvas.hpp>.

/// 4. Commit — collapsible git commit summary with hash copy and changed files (commit.tsx).
class Commit : public TraceCollapsible {
    Q_OBJECT
public:
    explicit Commit(QWidget* parent = nullptr);

    void setHash(const QString& hash);
    [[nodiscard]] QString hash() const { return hash_; }
    void setMessage(const QString& message);
    void setAuthor(const QString& author);
    void setTimestamp(const QString& timestamp);
    void addFile(const QString& path, FileChangeStatus status, int additions, int deletions);
    [[nodiscard]] int fileCount() const noexcept { return fileCount_; }

protected:
    void changeEvent(QEvent* event) override;

private:
    void updateHeader();

    QString hash_;
    QString message_;
    QString author_;
    QString timestamp_;
    int fileCount_ = 0;
    int totalAdditions_ = 0;
    int totalDeletions_ = 0;
    QLabel* metaLabel_;
    CodeBlockCopyButton* copyHash_;
    Trace* filesTrace_;
};

/// 5. EnvironmentVariables — secret-masked env var list with copy/.env export
/// (environment-variables.tsx).
class EnvironmentVariables : public QFrame {
    Q_OBJECT
public:
    explicit EnvironmentVariables(QWidget* parent = nullptr);

    void addVariable(const QString& key, const QString& value, bool secret = true,
                     bool required = false);
    [[nodiscard]] int variableCount() const noexcept { return static_cast<int>(vars_.size()); }
    void setRevealAll(bool reveal);
    [[nodiscard]] bool revealAll() const noexcept { return revealAll_; }
    [[nodiscard]] QString exportDotEnv() const;

signals:
    void copied(const QString& text);

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    struct Var {
        QString key;
        QString value;
        bool secret = true;
        bool required = false;
        bool revealed = false;
        QPointer<QLabel> valueLabel;
        QPointer<Button> toggleBtn;
    };

    void updateRow(Var& v);

    bool revealAll_ = false;
    QList<Var> vars_;
    QVBoxLayout* rowsLayout_;
    Button* revealAllBtn_;
    CodeBlockCopyButton* copyAllBtn_;
};

/// 6. GeneratedImage — image preview card with loading skeleton and actions (image.tsx).
class GeneratedImage : public QFrame {
    Q_OBJECT
public:
    explicit GeneratedImage(QWidget* parent = nullptr);

    void setPixmap(const QPixmap& pixmap);
    void setBase64(const QByteArray& base64);
    void setLoading(bool loading);
    [[nodiscard]] bool isLoading() const noexcept { return loading_; }
    void setPrompt(const QString& prompt);
    [[nodiscard]] QString prompt() const { return promptLabel_->text(); }

signals:
    void copyRequested();
    void saveRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    bool loading_ = false;
    QLabel* imageLabel_;
    Skeleton* skeleton_;
    QLabel* promptLabel_;
    Button* copyBtn_;
    Button* saveBtn_;
};

/// 7. JsxPreview: shows JSX text as working controls while it arrives (jsx-preview.tsx).
///
/// The text is read, never run: braces may hold values, conditions, array callbacks and the
/// bindings, event handlers are dropped, and nothing is fetched. Tags are HTML elements, our own
/// controls under their shadcn names and setComponent(). Classes cover the common Tailwind ones.
class JsxPreview : public QWidget {
    Q_OBJECT
public:
    /// Makes the widget for one element. `text` is all the text inside it.
    using Component = std::function<QWidget*(const QVariantMap& props, const QString& text)>;

    explicit JsxPreview(QWidget* parent = nullptr);

    void setJsx(const QString& jsx);
    [[nodiscard]] QString jsx() const { return jsx_; }
    /// While streaming, open tags are closed, and text that cannot be read yet leaves the last
    /// good result in place instead of showing an error.
    void setStreaming(bool streaming);
    [[nodiscard]] bool isStreaming() const noexcept { return streaming_; }
    void setBindings(const QVariantMap& bindings);
    void setComponent(const QString& name, Component component);
    [[nodiscard]] QString error() const { return error_; }

signals:
    void errorOccurred(const QString& error);
    void linkActivated(const QUrl& url);

private:
    void refresh();

    QString jsx_;
    QString shown_;
    QString error_;
    bool streaming_ = false;
    QVariantMap bindings_;
    QHash<QString, Component> components_;
    QPointer<QWidget> content_;
    QWidget* errorBox_;
    QLabel* errorLabel_;
};

struct Microphone {
    QString id;
    QString label;
};

/// 8. MicSelector: a button that opens a searchable list of microphones (mic-selector.tsx).
///
/// On macOS the list is the computer's own and follows devices being plugged in and out.
/// Elsewhere it is empty until setDevices().
class MicSelector : public Button {
    Q_OBJECT
public:
    explicit MicSelector(QWidget* parent = nullptr);

    /// Replaces the computer's own list.
    void setDevices(const QList<Microphone>& devices);
    [[nodiscard]] QList<Microphone> devices() const { return devices_; }
    /// An unknown id shows as nothing chosen.
    void setCurrentDevice(const QString& id);
    [[nodiscard]] QString currentDevice() const { return current_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void deviceChanged(const QString& id);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void applyDevices(const QList<Microphone>& devices);
    void open();
    void updateLabel();

    QList<Microphone> devices_;
    QString current_;
    bool ownList_ = true;
    Popover* popup_;
    Command* command_;
};

/// 9. VoiceSelector — searchable voice picker with badges and preview button (voice-selector.tsx).
struct VoiceOption {
    QString id;
    QString name;
    QString gender;
    QString accent;
    QString description;
};

class VoiceSelector : public QFrame {
    Q_OBJECT
public:
    explicit VoiceSelector(QWidget* parent = nullptr);

    void setVoices(const QList<VoiceOption>& voices);
    void setCurrentVoice(const QString& id);
    [[nodiscard]] QString currentVoice() const { return currentId_; }
    [[nodiscard]] int voiceCount() const noexcept { return static_cast<int>(voices_.size()); }
    void setFilterText(const QString& filter);

signals:
    void voiceChanged(const QString& id);
    void previewRequested(const QString& id);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void rebuild();

    QList<VoiceOption> voices_;
    QString currentId_;
    QString filter_;
    Input* search_;
    QVBoxLayout* listLayout_;
};

/// 10. OpenInChat — dropdown launching the current prompt in external AI tools (open-in-chat.tsx).
class OpenInChat : public QWidget {
    Q_OBJECT
public:
    explicit OpenInChat(QWidget* parent = nullptr);

    void setPrompt(const QString& prompt);
    [[nodiscard]] QString prompt() const { return prompt_; }
    void addProvider(const QString& id, const QString& label, const QString& urlTemplate);
    [[nodiscard]] int providerCount() const noexcept { return static_cast<int>(providers_.size()); }

signals:
    void providerSelected(const QString& id, const QUrl& url);

private:
    struct Provider {
        QString id;
        QString label;
        QString urlTemplate;
    };
    void rebuildMenu();

    QString prompt_;
    QList<Provider> providers_;
    Button* trigger_;
    DropdownMenu* menu_;
};

/// 11. PackageInfo — dependency update card with change badge and deps (package-info.tsx).
enum class PackageChangeType { Major, Minor, Patch, Added, Removed };

class PackageInfo : public QFrame {
    Q_OBJECT
public:
    explicit PackageInfo(QWidget* parent = nullptr);

    void setPackage(const QString& name, const QString& currentVersion, const QString& newVersion,
                    PackageChangeType changeType);
    void setDescription(const QString& description);
    void addDependency(const QString& name, const QString& version);
    [[nodiscard]] int dependencyCount() const noexcept { return depCount_; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QLabel* nameLabel_;
    QLabel* versionLabel_;
    Badge* badge_;
    QLabel* descLabel_;
    TraceCollapsible* deps_;
    int depCount_ = 0;
};

/// 12. Persona — animated state-reactive AI voice orb (persona.tsx).
///
/// Upstream plays Rive files. This paints its default "obsidian" look natively: a dark glass
/// sphere that breathes when idle, ripples when listening, sweeps when thinking, glows when
/// speaking and goes dim and still when asleep. State changes cross-fade.
enum class PersonaState { Idle, Listening, Thinking, Speaking, Asleep };

class Persona : public QWidget {
    Q_OBJECT
public:
    explicit Persona(QWidget* parent = nullptr);

    void setState(PersonaState state);
    [[nodiscard]] PersonaState state() const noexcept { return state_; }
    QSize sizeHint() const override { return {96, 96}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    struct Look {
        double breathe = 0.0;     ///< Size change per breath, as a share of the radius.
        double breathRate = 0.0;  ///< Breaths per second.
        double glow = 0.0;
        double glowRadius = 0.0;
        double ripple = 0.0;
        double sweep = 0.0;
        double voice = 0.0;
        double light = 0.0;
    };

    static Look lookFor(PersonaState state) noexcept;
    void updateTimer();
    void advance();

    PersonaState state_ = PersonaState::Idle;
    Look look_ = lookFor(PersonaState::Idle);
    double time_ = 0.0;
    double breath_ = 0.0;
    QTimer timer_;
    QElapsedTimer clock_;
};

/// 13. Sandbox: a bordered box with the code a tool ran and what it printed (sandbox.tsx).
class Sandbox : public Collapsible {
    Q_OBJECT
public:
    explicit Sandbox(const QString& title = QStringLiteral("Sandbox"), QWidget* parent = nullptr);

    void setTitle(const QString& title);
    [[nodiscard]] QString title() const { return title_->text(); }
    void setToolState(ai::ToolUIPartState state);
    [[nodiscard]] ai::ToolUIPartState toolState() const noexcept { return state_; }
    void setCode(const QString& code, const QString& language = QStringLiteral("python"));
    void setOutput(const QString& output, bool isError = false);
    [[nodiscard]] Tabs& tabs() { return *tabs_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    class StatusBadge;
    void nameTrigger();

    ai::ToolUIPartState state_ = ai::ToolUIPartState::InputStreaming;
    QLabel* title_;
    StatusBadge* status_;
    Tabs* tabs_;
    CodeBlock* codeBlock_;
    CodeBlock* outputBlock_;
};

/// 14. SchemaDisplay — API endpoint/schema viewer (schema-display.tsx).
struct SchemaProperty {
    QString name;
    QString type;
    bool required = false;
    QString description;
};

class SchemaDisplay : public QFrame {
    Q_OBJECT
public:
    explicit SchemaDisplay(QWidget* parent = nullptr);

    void setEndpoint(const QString& method, const QString& path,
                     const QString& description = {});
    void addParameter(const SchemaProperty& param);
    void addProperty(const SchemaProperty& prop);
    void setExampleJson(const QString& json);

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void addRow(TraceCollapsible& section, const SchemaProperty& item);

    Badge* methodBadge_;
    QLabel* pathLabel_;
    QLabel* descLabel_;
    TraceCollapsible* paramsSection_;
    TraceCollapsible* propsSection_;
    CodeBlock* exampleBlock_;
};

/// 15. Snippet — compact single-line copyable command bar (snippet.tsx).
class Snippet : public QFrame {
    Q_OBJECT
public:
    explicit Snippet(const QString& code = {}, QWidget* parent = nullptr);

    void setPrefix(const QString& prefix);
    void setCode(const QString& code);
    [[nodiscard]] QString code() const { return code_->text(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QLabel* prefix_;
    QLabel* code_;
    CodeBlockCopyButton* copy_;
};

/// 16. SpeechInput — dictation toggle button with pulsing status and timer (speech-input.tsx).
class SpeechInput : public QWidget {
    Q_OBJECT
public:
    explicit SpeechInput(QWidget* parent = nullptr);

    void setListening(bool listening);
    [[nodiscard]] bool isListening() const noexcept { return listening_; }
    void emitTranscript(const QString& text);

signals:
    void listeningChanged(bool listening);
    void transcriptReady(const QString& text);

protected:
    void changeEvent(QEvent* event) override;

private:
    void updateLabel();

    bool listening_ = false;
    int elapsedSeconds_ = 0;
    Button* button_;
    QLabel* timerLabel_;
    QTimer timer_;
};

/// 17. Transcription — clickable timestamped transcript segments (transcription.tsx).
struct TranscriptSegment {
    QString text;
    double startSeconds = 0.0;
    double endSeconds = 0.0;
};

class Transcription : public QFrame {
    Q_OBJECT
public:
    explicit Transcription(QWidget* parent = nullptr);

    void setSegments(const QList<TranscriptSegment>& segments);
    [[nodiscard]] int segmentCount() const noexcept { return static_cast<int>(segments_.size()); }
    void setCurrentTime(double seconds);
    [[nodiscard]] int activeIndex() const noexcept { return activeIndex_; }

signals:
    void seekRequested(double seconds);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void updateHighlight();

    QList<TranscriptSegment> segments_;
    QList<QPointer<Button>> buttons_;
    int activeIndex_ = -1;
    QVBoxLayout* layout_;
};

/// 18. WebPreview — browser preview shell with URL bar, viewport switcher and console (web-preview.tsx).
class WebPreview : public QFrame {
    Q_OBJECT
public:
    explicit WebPreview(QWidget* parent = nullptr);

    void setUrl(const QUrl& url);
    [[nodiscard]] QUrl url() const { return currentUrl_; }
    void setHtml(const QString& html);
    void addConsoleLog(const QString& level, const QString& message);
    [[nodiscard]] int consoleLogCount() const noexcept { return logCount_; }
    void setViewportMode(const QString& mode);

signals:
    void urlSubmitted(const QUrl& url);
    void reloadRequested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QUrl currentUrl_;
    Input* urlInput_;
    QTextBrowser* browser_;
    TraceCollapsible* console_;
    int logCount_ = 0;
};

/// 19. Agent — static agent definition card: name + model badge, an
/// instructions panel, a Tools accordion of JSON schemas, and an output
/// schema (agent.tsx).
///
/// Distinct from Subagent (ai.hpp), which traces one delegated agent *run*
/// (live steps, status, result); Agent instead describes an agent's fixed
/// configuration and never changes state on its own.
class Agent : public QFrame {
    Q_OBJECT
public:
    explicit Agent(const QString& name = {}, QWidget* parent = nullptr);

    void setName(const QString& name);
    [[nodiscard]] QString name() const;
    /// Empty hides the model badge entirely, matching upstream's
    /// `model && <Badge>` conditional.
    void setModel(const QString& model);
    [[nodiscard]] QString model() const { return model_; }

    void setInstructions(const QString& instructions);
    [[nodiscard]] QString instructions() const;

    /// Adds one row to the Tools accordion. description becomes the trigger
    /// text ("No description" if empty, matching upstream's
    /// `tool.description ?? "No description"`); schemaJson is shown verbatim
    /// in a CodeBlock (upstream prefers `tool.jsonSchema`, falling back to
    /// `tool.inputSchema` -- callers pass whichever JSON they already have).
    /// Returns the new tool's index.
    int addTool(const QString& name, const QString& description, const QString& schemaJson);
    void clearTools();
    [[nodiscard]] int toolCount() const noexcept { return toolCount_; }

    /// TypeScript source shown in a CodeBlock, matching upstream's
    /// `<CodeBlock code={schema} language="typescript" />`.
    void setOutputSchema(const QString& typescriptSchema);
    [[nodiscard]] QString outputSchema() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    QString model_;
    TraceIcon* botIcon_;
    QLabel* nameLabel_;
    Badge* modelBadge_;
    QFrame* instructionsPanel_;
    QLabel* instructionsLabel_;
    QWidget* toolsSection_;
    QFrame* toolsPanel_;
    Accordion* toolsAccordion_;
    QWidget* outputSection_;
    QFrame* outputPanel_;
    CodeBlock* outputBlock_;
    int toolCount_ = 0;
};

} // namespace shadcn
