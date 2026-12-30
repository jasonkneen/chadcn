// SPDX-License-Identifier: MIT
#include "../src/jsx.hpp"
#include <future>
#include <QApplication>
#include <QClipboard>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QTest>
#include <QWheelEvent>
#include <shadcn/ai_elements_ext.hpp>

using namespace shadcn;

namespace {

// Share of pixels that differ between two grabs taken `ms` apart.
double motionOver(QWidget& widget, int ms) {
    const auto before = widget.grab().toImage();
    QTest::qWait(ms);
    const auto after = widget.grab().toImage();
    qsizetype changed = 0;
    for (int y = 0; y < before.height(); ++y)
        for (int x = 0; x < before.width(); ++x) changed += before.pixel(x, y) != after.pixel(x, y);
    return static_cast<double>(changed) / static_cast<double>(before.width() * before.height());
}

// Two unconnected nodes at zoom 1 with the default 24px pan.
void addPair(Canvas& canvas) {
    canvas.resize(640, 360);
    canvas.addNode({QStringLiteral("a"), QStringLiteral("A"), {}, {}, {}, {20, 60}, {150, 96}, false, true});
    canvas.addNode({QStringLiteral("b"), QStringLiteral("B"), {}, {}, {}, {300, 60}, {150, 96}, true, false});
    canvas.show();
    QVERIFY(QTest::qWaitForWindowExposed(&canvas));
}
constexpr QPoint outputOfA{194, 132};
constexpr QPoint inputOfB{324, 132};

} // namespace

class AiElementsExtTest final : public QObject {
    Q_OBJECT
private slots:
    void independentEvaluationBudgets() {
        auto heavy = std::async(std::launch::async, [] {
            const QVariantMap bindings{{"items", QVariantList(21000, 1)}};
            return jsx::parse("<div>{items.map(x => x)}</div>", bindings).error;
        });
        for (int i = 0; i < 100; ++i)
            QVERIFY(jsx::parse("<div>ok</div>", {}).error.isEmpty());
        QVERIFY(!heavy.get().isEmpty());
        QVERIFY(jsx::parse("<div>ok</div>", {}).error.isEmpty());
    }
    void initTestCase() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
    }

    void scrollFadeAndTypography() {
        ScrollArea area;
        area.resize(200, 100);
        ScrollFade fade;
        fade.attach(area, Qt::Vertical);
        fade.setFadeSize(24);
        QCOMPARE(fade.fadeSize(), 24);

        Typography typo;
        (void)typo.addH1(QStringLiteral("Title"));
        (void)typo.addH2(QStringLiteral("Section"));
        (void)typo.addH3(QStringLiteral("Sub"));
        (void)typo.addH4(QStringLiteral("Small Heading"));
        (void)typo.addParagraph(QStringLiteral("Body"));
        (void)typo.addLead(QStringLiteral("Lead"));
        (void)typo.addLarge(QStringLiteral("Large"));
        (void)typo.addSmall(QStringLiteral("Small"));
        (void)typo.addMuted(QStringLiteral("Muted"));
        (void)typo.addBlockquote(QStringLiteral("Quote"));
        (void)typo.addInlineCode(QStringLiteral("code()"));
        (void)typo.addList({QStringLiteral("One"), QStringLiteral("Two")});
        typo.show();
        QVERIFY(!typo.grab().isNull());
    }

    void voiceSelectorAndTranscriptionHideStaleRows() {
        // Same defensive hardening as FileTree/StackTrace: rebuild()/setSegments()
        // take rows out of their layout and deleteLater() them, so they must be
        // hidden immediately or two back-to-back calls (no event loop in between)
        // leave stale rows visible at their old position.
        VoiceSelector voices;
        voices.setVoices({
            {QStringLiteral("alloy"), QStringLiteral("Alloy"), QStringLiteral("Neutral"),
             QStringLiteral("US"), QStringLiteral("Balanced")},
        });
        // The button lives inside a row QWidget that rebuild() hides directly;
        // a child button's own isHidden() flag does not reflect a hidden ancestor.
        auto* firstVoiceButton = voices.findChild<QPushButton*>();
        QVERIFY(firstVoiceButton != nullptr);
        auto* firstVoiceRow = firstVoiceButton->parentWidget();
        QVERIFY(firstVoiceRow != nullptr);
        QVERIFY(!firstVoiceRow->isHidden());
        voices.setVoices({
            {QStringLiteral("sage"), QStringLiteral("Sage"), QStringLiteral("Warm"),
             QStringLiteral("UK"), QStringLiteral("Calm")},
        });
        QVERIFY(firstVoiceRow->isHidden());

        Transcription transcript;
        transcript.setSegments({
            {QStringLiteral("Welcome."), 0.0, 2.0},
        });
        auto* firstSegmentRow = transcript.findChild<QPushButton*>();
        QVERIFY(firstSegmentRow != nullptr);
        QVERIFY(!firstSegmentRow->isHidden());
        transcript.setSegments({
            {QStringLiteral("Hello again."), 0.0, 2.0},
        });
        QVERIFY(firstSegmentRow->isHidden());
    }

    void extendedElementsAndSdkWiring() {
        Artifact art;
        art.setTitle(QStringLiteral("Plan.md"));
        art.setDescription(QStringLiteral("Draft"));
        QCOMPARE(art.title(), QStringLiteral("Plan.md"));

        AudioPlayer audio;
        audio.setDurationSeconds(120.0);
        audio.setCurrentTimeSeconds(30.0);
        audio.setPlaying(true);
        QCOMPARE(audio.currentTimeSeconds(), 30.0);
        QVERIFY(audio.isPlaying());

        Canvas canvas;
        canvas.addNode({QStringLiteral("a"), QStringLiteral("A"), {}, {}, {}, {10, 10}});
        canvas.addNode({QStringLiteral("b"), QStringLiteral("B"), {}, {}, {}, {240, 10}});
        canvas.addEdge({QStringLiteral("e"), QStringLiteral("a"), QStringLiteral("b"), {}, CanvasEdgeStyle::Animated});
        canvas.setSelectedNode(QStringLiteral("a"));
        canvas.setZoom(1.2);
        QCOMPARE(canvas.nodeCount(), 2);
        QCOMPARE(canvas.edgeCount(), 1);
        QCOMPARE(canvas.selectedNode(), QStringLiteral("a"));

        Commit commit;
        commit.setHash(QStringLiteral("abcdef123456"));
        commit.setMessage(QStringLiteral("Initial"));
        commit.addFile(QStringLiteral("a.cpp"), FileChangeStatus::Added, 10, 0);
        QCOMPARE(commit.fileCount(), 1);

        EnvironmentVariables env;
        env.addVariable(QStringLiteral("KEY"), QStringLiteral("VAL"), true, true);
        QCOMPARE(env.variableCount(), 1);
        QCOMPARE(env.exportDotEnv(), QStringLiteral("KEY=VAL"));
        env.setRevealAll(true);
        QVERIFY(env.revealAll());

        // Real-input: the per-row Reveal/Hide toggle must actually show the secret
        // value, and the header copy button must put the .env export on the clipboard.
        EnvironmentVariables envInteractive;
        envInteractive.addVariable(QStringLiteral("API_KEY"), QStringLiteral("sk-secret"), true, false);
        QLabel* valueLabel = nullptr;
        for (auto* lbl : envInteractive.findChildren<QLabel*>()) {
            if (lbl->text() == QStringLiteral("••••••••")) valueLabel = lbl;
        }
        QVERIFY(valueLabel != nullptr);
        QPushButton* revealBtn = nullptr;
        for (auto* btn : envInteractive.findChildren<QPushButton*>()) {
            if (btn->text() == QStringLiteral("Reveal")) revealBtn = btn;
        }
        QVERIFY(revealBtn != nullptr);
        QTest::mouseClick(revealBtn, Qt::LeftButton);
        QCOMPARE(valueLabel->text(), QStringLiteral("sk-secret"));
        QCOMPARE(revealBtn->text(), QStringLiteral("Hide"));
        QTest::mouseClick(revealBtn, Qt::LeftButton);
        QCOMPARE(valueLabel->text(), QStringLiteral("••••••••"));

        auto* envCopyBtn = envInteractive.findChild<CodeBlockCopyButton*>();
        QVERIFY(envCopyBtn != nullptr);
        QSignalSpy envCopiedSpy(&envInteractive, &EnvironmentVariables::copied);
        QTest::mouseClick(envCopyBtn, Qt::LeftButton);
        QCOMPARE(envCopiedSpy.count(), 1);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("API_KEY=sk-secret"));

        GeneratedImage img;
        img.setLoading(true);
        QVERIFY(img.isLoading());
        img.setPrompt(QStringLiteral("Sky"));
        QCOMPARE(img.prompt(), QStringLiteral("Sky"));

        JsxPreview jsx;
        jsx.setJsx(QStringLiteral("<div>Hi</div>"));
        jsx.setStreaming(true);
        QVERIFY(jsx.isStreaming());
        jsx.setStreaming(false);
        jsx.setJsx(QStringLiteral("<div>Hi"));
        QVERIFY(!jsx.error().isEmpty());

        MicSelector mic;
        mic.setDevices({{QStringLiteral("usb"), QStringLiteral("Studio USB Mic")}});
        mic.setCurrentDevice(QStringLiteral("usb"));
        QCOMPARE(mic.currentDevice(), QStringLiteral("usb"));

        VoiceSelector voices;
        voices.setVoices({{QStringLiteral("v1"), QStringLiteral("Nova"), {}, QStringLiteral("US"), {}}});
        voices.setCurrentVoice(QStringLiteral("v1"));
        QCOMPARE(voices.voiceCount(), 1);
        QCOMPARE(voices.currentVoice(), QStringLiteral("v1"));

        OpenInChat open;
        open.setPrompt(QStringLiteral("Hello"));
        open.addProvider(QStringLiteral("custom"), QStringLiteral("Custom"), QStringLiteral("https://example.com/?q=%1"));
        QVERIFY(open.providerCount() >= 6);

        PackageInfo pkg;
        pkg.setPackage(QStringLiteral("shadcn-cpp"), QStringLiteral("0.1.0"), QStringLiteral("0.2.0"), PackageChangeType::Minor);
        pkg.addDependency(QStringLiteral("Qt6"), QStringLiteral("6.8+"));
        QCOMPARE(pkg.dependencyCount(), 1);

        Persona persona;
        persona.setState(PersonaState::Thinking);
        QCOMPARE(persona.state(), PersonaState::Thinking);

        Sandbox sandbox;
        sandbox.setToolState(ai::ToolUIPartState::OutputAvailable);
        sandbox.setCode(QStringLiteral("print(1)"));
        sandbox.setOutput(QStringLiteral("1"));
        QCOMPARE(sandbox.toolState(), ai::ToolUIPartState::OutputAvailable);
        // Regression: the header used to show the raw enum identifier
        // ("output-available") instead of a human-readable label like upstream's
        // tool.tsx statusLabels ("Completed"). Upstream shows this label as a
        // Badge in the trigger row, not as plain description text (see the
        // dedicated sandboxShowsStatusAsBadge() test for the full Badge check).
        auto* sandboxBadge = sandbox.findChild<Badge*>();
        QVERIFY(sandboxBadge != nullptr);
        QCOMPARE(sandboxBadge->text(), QStringLiteral("Completed"));
        sandbox.setToolState(ai::ToolUIPartState::ApprovalRequested);
        QCOMPARE(sandboxBadge->text(), QStringLiteral("Awaiting Approval"));
        sandbox.setToolState(ai::ToolUIPartState::OutputError);
        QCOMPARE(sandboxBadge->text(), QStringLiteral("Error"));

        SchemaDisplay schema;
        schema.setEndpoint(QStringLiteral("POST"), QStringLiteral("/api/chat"));
        schema.addParameter({QStringLiteral("id"), QStringLiteral("string"), true, {}});
        schema.addProperty({QStringLiteral("ok"), QStringLiteral("boolean"), true, {}});
        schema.setExampleJson(QStringLiteral("{\"ok\":true}"));

        Snippet snippet(QStringLiteral("cmake --build build"));
        QCOMPARE(snippet.code(), QStringLiteral("cmake --build build"));
        auto* snippetCopyBtn = snippet.findChild<QPushButton*>();
        QVERIFY(snippetCopyBtn != nullptr);
        QTest::mouseClick(snippetCopyBtn, Qt::LeftButton);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("cmake --build build"));

        SpeechInput speech;
        QSignalSpy transcriptSpy(&speech, &SpeechInput::transcriptReady);
        speech.setListening(true);
        QVERIFY(speech.isListening());
        speech.emitTranscript(QStringLiteral("test"));
        QVERIFY(!speech.isListening());
        QCOMPARE(transcriptSpy.count(), 1);

        Transcription transcript;
        transcript.setSegments({
            {QStringLiteral("One"), 0.0, 2.0},
            {QStringLiteral("Two"), 2.0, 5.0},
        });
        transcript.setCurrentTime(3.0);
        QCOMPARE(transcript.activeIndex(), 1);

        WebPreview web;
        web.setUrl(QUrl(QStringLiteral("https://ui.shadcn.com")));
        web.setHtml(QStringLiteral("<p>Hello</p>"));
        web.addConsoleLog(QStringLiteral("error"), QStringLiteral("Oops"));
        QCOMPARE(web.consoleLogCount(), 1);

        // Vercel AI SDK UI wiring into Chat & ToolCall
        ToolCall tool(QStringLiteral("deploy"));
        tool.setPartState(ai::ToolUIPartState::ApprovalRequested);
        QCOMPARE(tool.state(), ToolCallState::ApprovalRequired);
        tool.setPartState(ai::ToolUIPartState::OutputAvailable);
        QCOMPARE(tool.state(), ToolCallState::Completed);
        // Regression: input-streaming/input-available were swapped relative to
        // upstream's statusLabels ("input-streaming" = Pending, "input-available"
        // = Running, not the reverse).
        tool.setPartState(ai::ToolUIPartState::InputStreaming);
        QCOMPARE(tool.state(), ToolCallState::Pending);
        tool.setPartState(ai::ToolUIPartState::InputAvailable);
        QCOMPARE(tool.state(), ToolCallState::Running);

        // Regression: ToolCall's description text must match upstream tool.tsx's
        // statusLabels exactly ("Done"/"Approval required"/"Approved" were wrong).
        ToolCall labelTool(QStringLiteral("deploy"));
        struct { ai::ToolUIPartState state; QString label; } expected[] = {
            {ai::ToolUIPartState::ApprovalRequested, QStringLiteral("Awaiting Approval")},
            {ai::ToolUIPartState::ApprovalResponded, QStringLiteral("Responded")},
            {ai::ToolUIPartState::InputAvailable, QStringLiteral("Running")},
            {ai::ToolUIPartState::InputStreaming, QStringLiteral("Pending")},
            {ai::ToolUIPartState::OutputAvailable, QStringLiteral("Completed")},
            {ai::ToolUIPartState::OutputDenied, QStringLiteral("Denied")},
            {ai::ToolUIPartState::OutputError, QStringLiteral("Error")},
        };
        for (const auto& e : expected) {
            labelTool.setPartState(e.state);
            QCOMPARE(labelTool.description(), e.label);
        }

        Chat chat;
        chat.setStatus(ai::ChatStatus::Streaming);
        QCOMPARE(chat.status(), ai::ChatStatus::Streaming);
        ai::UIMessage msg;
        msg.id = "m1";
        msg.role = ai::MessageRole::Assistant;
        ai::UIMessagePart r;
        r.kind = ai::UIMessagePartKind::Reasoning;
        r.text = "Thinking...";
        msg.parts.push_back(r);
        ai::UIMessagePart t;
        t.kind = ai::UIMessagePartKind::Text;
        t.text = "Hello from AI SDK UI!";
        msg.parts.push_back(t);
        chat.applyMessage(msg);
        QCOMPARE(chat.messageCount(), 1);

        // Dark mode smoke render
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        canvas.resize(400, 240);
        canvas.show();
        QTest::qWait(10);
        QVERIFY(!canvas.grab().isNull());
    }

    void personaAnimatesInEveryAwakeState() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Full);
        QList<QImage> looks;
        for (auto state : {PersonaState::Idle, PersonaState::Listening, PersonaState::Thinking,
                           PersonaState::Speaking, PersonaState::Asleep}) {
            Persona persona;
            persona.resize(128, 128);
            persona.setState(state);
            persona.show();
            QTest::qWait(60);
            looks.append(persona.grab().toImage());
            const double moved = motionOver(persona, 250);
            if (state == PersonaState::Asleep)
                QCOMPARE(moved, 0.0);
            else
                QVERIFY2(moved > 0.05, qPrintable(QString::number(moved)));
        }
        for (qsizetype i = 0; i < looks.size(); ++i)
            for (qsizetype j = i + 1; j < looks.size(); ++j) QVERIFY(looks[i] != looks[j]);
    }

    void personaFadesToSleepThenStops() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Full);
        Persona persona;
        persona.resize(128, 128);
        persona.show();
        QTest::qWait(60);
        persona.setState(PersonaState::Asleep);
        QVERIFY(motionOver(persona, 100) > 0.05);
        QTRY_COMPARE_WITH_TIMEOUT(motionOver(persona, 100), 0.0, 5000);
        persona.setState(PersonaState::Speaking);
        QVERIFY(motionOver(persona, 200) > 0.05);
    }

    void personaHoldsStillWithReducedMotion() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        Persona persona;
        persona.resize(128, 128);
        persona.show();
        const auto idle = persona.grab().toImage();
        persona.setState(PersonaState::Speaking);
        QVERIFY(persona.grab().toImage() != idle);
        QCOMPARE(motionOver(persona, 100), 0.0);
    }

    void canvasAnimatesEdges() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Full);
        Canvas canvas;
        addPair(canvas);
        QCOMPARE(motionOver(canvas, 120), 0.0);
        canvas.addEdge({QStringLiteral("e"), QStringLiteral("a"), QStringLiteral("b"), {}, CanvasEdgeStyle::Animated});
        QVERIFY(motionOver(canvas, 120) > 0.0);
    }

    void canvasConnectsNodesByDraggingHandles() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        Canvas canvas;
        addPair(canvas);
        QSignalSpy moved(&canvas, &Canvas::nodeMoved);
        QSignalSpy connected(&canvas, &Canvas::nodesConnected);
        const auto drag = [&canvas](QPoint from, QPoint to) {
            QTest::mousePress(&canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(&canvas, (from + to) / 2);
            QTest::mouseMove(&canvas, to);
            QTest::mouseRelease(&canvas, Qt::LeftButton, {}, to);
        };
        drag(outputOfA, {500, 320}); // dropped on empty space
        QCOMPARE(canvas.edgeCount(), 0);
        drag(outputOfA, inputOfB);
        QCOMPARE(canvas.edgeCount(), 1);
        QCOMPARE(connected.count(), 1);
        QCOMPARE(connected.first().at(0).toString(), QStringLiteral("a"));
        QCOMPARE(connected.first().at(1).toString(), QStringLiteral("b"));
        drag(inputOfB, outputOfA); // the same link, drawn backwards
        QCOMPARE(canvas.edgeCount(), 1);
        QCOMPARE(moved.count(), 0);
        drag({100, 110}, {140, 150});
        QVERIFY(moved.count() > 0);
        QCOMPARE(moved.last().at(1).toPointF(), QPointF(60, 100));
    }

    void canvasDeletesSelection() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        Canvas canvas;
        addPair(canvas);
        canvas.addEdge({QStringLiteral("e"), QStringLiteral("a"), QStringLiteral("b"), {}, CanvasEdgeStyle::Solid});
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, (outputOfA + inputOfB) / 2);
        QTest::keyClick(&canvas, Qt::Key_Backspace);
        QCOMPARE(canvas.edgeCount(), 0);
        QCOMPARE(canvas.nodeCount(), 2);
        canvas.addEdge({QStringLiteral("e"), QStringLiteral("a"), QStringLiteral("b"), {}, CanvasEdgeStyle::Solid});
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, {100, 110});
        QTest::keyClick(&canvas, Qt::Key_Delete);
        QCOMPARE(canvas.nodeCount(), 1);
        QCOMPARE(canvas.edgeCount(), 0);
    }

    void canvasWheelPansAndModifierWheelZoomsAtCursor() {
        install(*qApp, Theme::neutral(ColorMode::Dark), MotionPolicy::Reduced);
        Canvas canvas;
        addPair(canvas);
        const auto wheel = [&canvas](QPointF at, int dy, Qt::KeyboardModifiers modifiers) {
            QWheelEvent event(at, canvas.mapToGlobal(at), {}, {0, dy}, Qt::NoButton, modifiers,
                              Qt::NoScrollPhase, false);
            QApplication::sendEvent(&canvas, &event);
        };
        wheel(outputOfA, 120, Qt::ControlModifier);
        QVERIFY(canvas.zoom() > 1.0);
        // The point under the cursor stays put, so its handle still starts a connection.
        QTest::mousePress(&canvas, Qt::LeftButton, {}, outputOfA);
        QTest::mouseMove(&canvas, {400, 132});
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, {400, 132});
        QCOMPARE(canvas.edgeCount(), 1);
        const double zoom = canvas.zoom();
        const auto before = canvas.grab().toImage();
        wheel(outputOfA, 120, Qt::NoModifier);
        QCOMPARE(canvas.zoom(), zoom);
        QVERIFY(canvas.grab().toImage() != before);
    }

    /// The state is a word on a neutral badge, whatever it is. Only its icon has a colour.
    void sandboxShowsStatusAsBadge() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Sandbox sandbox(QStringLiteral("primes.py"));
        sandbox.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sandbox));
        auto* badge = sandbox.findChild<Badge*>();
        QVERIFY(badge != nullptr);
        using enum ai::ToolUIPartState;
        const std::pair<ai::ToolUIPartState, const char*> states[] = {
            {ApprovalRequested, "Awaiting Approval"}, {ApprovalResponded, "Responded"}, {InputAvailable, "Running"},
            {InputStreaming, "Pending"}, {OutputAvailable, "Completed"}, {OutputDenied, "Denied"}, {OutputError, "Error"}};
        for (const auto& [state, label] : states) {
            sandbox.setToolState(state);
            QCOMPARE(badge->text(), QString::fromLatin1(label));
            QCOMPARE(badge->variant(), Variant::Secondary);
            QCOMPARE(sandbox.trigger().accessibleName(), QStringLiteral("primes.py, %1").arg(QString::fromLatin1(label)));
        }
    }

    /// The box starts open on the code. Clicks on the tabs switch pages and the header closes it.
    void realClickDrivesSandbox() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Sandbox sandbox;
        sandbox.setCode(QStringLiteral("print(1)"), QStringLiteral("python"));
        sandbox.setOutput(QStringLiteral("1"));
        sandbox.resize(360, 240);
        sandbox.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sandbox));
        QVERIFY(sandbox.isOpen());
        QCOMPARE(sandbox.tabs().currentValue(), QStringLiteral("code"));

        CodeBlock *code = nullptr, *output = nullptr;
        for (auto* block : sandbox.findChildren<CodeBlock*>()) (block->code() == QStringLiteral("print(1)") ? code : output) = block;
        QVERIFY(code != nullptr && output != nullptr);
        QVERIFY(code->isVisible() && !output->isVisible());
        QCOMPARE(code->width(), sandbox.width() - 2); // edge to edge inside the border

        const auto tab = [&](const QString& label) -> QPushButton* {
            for (auto* button : sandbox.tabs().findChildren<QPushButton*>())
                if (button->text() == label) return button;
            return nullptr;
        };
        QTest::mouseClick(tab(QStringLiteral("Output")), Qt::LeftButton);
        QVERIFY(output->isVisible() && !code->isVisible());
        QTest::mouseClick(tab(QStringLiteral("Code")), Qt::LeftButton);
        QVERIFY(code->isVisible() && !output->isVisible());

        // The words and icons on the header do not swallow the click.
        auto* badge = sandbox.findChild<Badge*>();
        QTest::mouseClick(sandbox.windowHandle(), Qt::LeftButton, {}, badge->mapTo(&sandbox, badge->rect().center()));
        QVERIFY(!sandbox.isOpen());
        QVERIFY(!code->isVisible());
        QTest::mouseClick(&sandbox.trigger(), Qt::LeftButton);
        QVERIFY(sandbox.isOpen() && code->isVisible());
    }

    /// Opens the list, searches it and picks from it, with input sent through the windows.
    void realInputDrivesMicSelector() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        QWidget host;
        host.setGeometry(200, 200, 340, 80);
        MicSelector mic(&host);
        mic.setGeometry(20, 20, 300, mic.sizeHint().height());
        mic.setDevices({{QStringLiteral("built-in"), QStringLiteral("MacBook Pro Microphone")},
                        {QStringLiteral("usb"), QStringLiteral("Studio USB & Line")}});
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        QCOMPARE(mic.text(), QStringLiteral("Select microphone..."));
        QCOMPARE(mic.currentDevice(), QString());
        auto* popup = mic.findChild<Popover*>();
        auto* command = mic.findChild<Command*>();
        QVERIFY(popup != nullptr && command != nullptr);
        const auto press = [&] { QTest::mouseClick(host.windowHandle(), Qt::LeftButton, {}, mic.geometry().center()); };

        press();
        QTRY_VERIFY(popup->isVisible());
        QVERIFY(popup->isWindow());
        QCOMPARE(popup->width(), mic.width());
        QCOMPARE(command->list().count(), 2);
        // The same button closes it.
        QTest::mouseClick(popup->windowHandle(), Qt::LeftButton, {}, popup->mapFromGlobal(mic.mapToGlobal(mic.rect().center())));
        QTest::qWait(50);
        QVERIFY(!popup->isVisible());

        QSignalSpy chosen(&mic, &MicSelector::deviceChanged);
        press();
        QTRY_VERIFY(popup->isVisible());
        QTRY_VERIFY(command->search().hasFocus());
        for (const char key : QByteArray("nothing")) QTest::keyClick(popup->windowHandle(), key);
        bool saysSo = false;
        for (auto* label : command->findChildren<QLabel*>())
            saysSo |= label->isVisible() && label->text() == QStringLiteral("No microphone found.");
        QVERIFY(saysSo);
        command->search().clear();
        for (const char key : QByteArray("usb")) QTest::keyClick(popup->windowHandle(), key);
        QTest::keyClick(popup->windowHandle(), Qt::Key_Return);
        QTRY_VERIFY(!popup->isVisible());
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.first().first().toString(), QStringLiteral("usb"));
        QCOMPARE(mic.currentDevice(), QStringLiteral("usb"));
        QCOMPARE(mic.accessibleName(), QStringLiteral("Studio USB & Line"));
        QCOMPARE(mic.text(), QStringLiteral("Studio USB && Line")); // drawn as one ampersand

        // It opens again with an empty search and the current microphone marked, and Escape closes it.
        press();
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(command->search().text(), QString());
        QCOMPARE(command->list().currentRow(), 1);
        auto& list = command->list();
        const auto first = list.visualItemRect(list.item(0)).center();
        QTest::mouseClick(popup->windowHandle(), Qt::LeftButton, {}, list.viewport()->mapTo(popup, first));
        QTRY_VERIFY(!popup->isVisible());
        QCOMPARE(mic.currentDevice(), QStringLiteral("built-in"));
        press();
        QTRY_VERIFY(popup->isVisible());
        QTest::keyClick(popup->windowHandle(), Qt::Key_Escape);
        QTRY_VERIFY(!popup->isVisible());

        // An unplugged microphone is no longer shown as chosen.
        mic.setDevices({});
        QCOMPARE(mic.text(), QStringLiteral("Select microphone..."));
    }

    void realInputDrivesAudioPlayer() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        AudioPlayer player;
        player.setDurationSeconds(145.0);
        player.setCurrentTimeSeconds(30.0);
        player.show();
        QVERIFY(QTest::qWaitForWindowExposed(&player));
        const auto button = [&](const char* name) -> Button* {
            for (auto* candidate : player.findChildren<Button*>())
                if (candidate->accessibleName() == QString::fromLatin1(name)) return candidate;
            return nullptr;
        };
        const auto texts = [&] {
            QStringList shown;
            for (auto* label : player.findChildren<QLabel*>()) shown.append(label->text());
            return shown;
        };
        QCOMPARE(texts(), (QStringList{QStringLiteral("0:30"), QStringLiteral("2:25")}));

        QSignalSpy played(&player, &AudioPlayer::playToggled);
        QTest::mouseClick(button("Play"), Qt::LeftButton);
        QVERIFY(player.isPlaying());
        QTest::mouseClick(button("Pause"), Qt::LeftButton);
        QVERIFY(!player.isPlaying());
        QCOMPARE(played.count(), 2);

        QSignalSpy sought(&player, &AudioPlayer::seekRequested);
        QTest::mouseClick(button("Forward 10 seconds"), Qt::LeftButton);
        QCOMPARE(player.currentTimeSeconds(), 40.0);
        for (int i = 0; i < 5; ++i) QTest::mouseClick(button("Back 10 seconds"), Qt::LeftButton);
        QCOMPARE(player.currentTimeSeconds(), 0.0);
        QCOMPARE(sought.count(), 6);

        Slider *time = nullptr, *volume = nullptr;
        for (auto* slider : player.findChildren<Slider*>())
            (slider->accessibleName() == QStringLiteral("Seek") ? time : volume) = slider;
        QTest::mouseClick(time, Qt::LeftButton, {}, time->rect().center());
        QVERIFY(std::abs(player.currentTimeSeconds() - 72.5) < 2.0);
        QCOMPARE(sought.last().first().toDouble(), player.currentTimeSeconds());

        // Drag the volume down to a quarter, mute, and get the same quarter back.
        QSignalSpy heard(&player, &AudioPlayer::volumeChanged);
        const auto at = [&](double part) { return QPoint(8 + static_cast<int>(part * (volume->width() - 16)), volume->height() / 2); };
        QTest::mousePress(volume, Qt::LeftButton, {}, at(1.0));
        QTest::mouseMove(volume, at(0.6));
        QTest::mouseMove(volume, at(0.25));
        QTest::mouseRelease(volume, Qt::LeftButton, {}, at(0.25));
        QVERIFY(std::abs(player.volume() - 0.25) < 0.03);
        const auto quarter = player.volume();
        QCOMPARE(heard.last().first().toDouble(), quarter);
        QTest::mouseClick(button("Mute"), Qt::LeftButton);
        QVERIFY(player.isMuted());
        QCOMPARE(heard.last().first().toDouble(), 0.0);
        QCOMPARE(volume->values().first(), 0.0);
        QTest::mouseClick(button("Unmute"), Qt::LeftButton);
        QCOMPARE(heard.last().first().toDouble(), quarter);
        // Moving the volume turns the sound back on, and moving it to nothing turns it off.
        QTest::mouseClick(button("Mute"), Qt::LeftButton);
        QTest::mouseClick(volume, Qt::LeftButton, {}, at(0.8));
        QVERIFY(!player.isMuted());
        QTest::mouseClick(volume, Qt::LeftButton, {}, at(0.0));
        QVERIFY(player.isMuted());
        QTest::mouseClick(button("Unmute"), Qt::LeftButton);
        QCOMPARE(player.volume(), 0.25);
    }

    /// Neighbours in a group share one border, and only the ends of the row are round.
    void buttonGroupJoinsItsChildren() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        ButtonGroup group;
        QList<Button*> buttons;
        for (const char* text : {"One", "Two", "Three"}) {
            buttons.append(new Button(QString::fromLatin1(text), &group));
            buttons.last()->setVariant(Variant::Outline);
            group.addButton(*buttons.last());
        }
        group.show();
        QVERIFY(QTest::qWaitForWindowExposed(&group));
        const auto corner = [&](Button* button, bool right, bool bottom) {
            const auto image = button->grab().toImage();
            const auto pixel = image.pixelColor(right ? image.width() - 1 : 0, bottom ? image.height() - 1 : 0);
            const auto background = button->palette().color(QPalette::Window);
            return pixel != background;
        };
        const auto shape = [&] {
            QString out;
            for (auto* button : buttons) {
                if (button->isHidden()) continue;
                // The right side carries the shared border, so its corner is drawn when it is joined.
                out += corner(button, true, true) ? QLatin1Char('|') : QLatin1Char(')');
            }
            return out;
        };
        QTRY_COMPARE(shape(), QStringLiteral("||)"));
        buttons.last()->hide();
        QTRY_COMPARE(shape(), QStringLiteral("|)"));
        buttons.last()->show();
        QTRY_COMPARE(shape(), QStringLiteral("||)"));
    }

    void sandboxFitsThePageThatShows() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* sandbox = new Sandbox;
        layout->addWidget(sandbox);
        layout->addStretch(1);
        sandbox->setCode(QStringLiteral("a\n").repeated(20), QStringLiteral("python"));
        sandbox->setOutput(QStringLiteral("1"));
        window.resize(400, 600);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_VERIFY(sandbox->height() > 350);
        const auto tall = sandbox->height();
        sandbox->tabs().setCurrentValue(QStringLiteral("output"));
        QTRY_VERIFY(sandbox->height() < 150);
        sandbox->tabs().setCurrentValue(QStringLiteral("code"));
        QTRY_COMPARE(sandbox->height(), tall);
    }

    /// Words in the preview, one entry per paragraph or control.
    static QStringList wordsIn(const JsxPreview& jsx) {
        QStringList out;
        for (const auto* label : jsx.findChildren<QLabel*>())
            if (label->isVisibleTo(&jsx) && !label->text().isEmpty()) out << label->text();
        return out;
    }

    /// The text becomes working controls that react to real input.
    void canvasStyleNamesPreserveExistingArtifacts() {
        const struct { const char* current; const char* legacy; CanvasPreset preset; } styles[] = {
            {"Essential", "shadcn", CanvasPreset::Essential},
            {"Iris", "langflow", CanvasPreset::Iris},
            {"Blueprint", "flowise", CanvasPreset::Blueprint},
            {"Studio", "krea", CanvasPreset::Studio},
            {"Circuit", "comfyui", CanvasPreset::Circuit},
        };
        for (const auto& style : styles) {
            for (const auto* name : {style.current, style.legacy}) {
                JsxPreview preview;
                preview.setJsx(QStringLiteral("<Canvas preset='%1' />").arg(QString::fromLatin1(name)));
                QVERIFY2(preview.error().isEmpty(), qPrintable(preview.error()));
                const auto* canvas = preview.findChild<Canvas*>();
                QVERIFY(canvas);
                QCOMPARE(canvas->preset(), style.preset);
            }
        }
    }

    void jsxPreviewShowsWorkingControls() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        JsxPreview jsx;
        jsx.resize(420, 420);
        jsx.setJsx(QStringLiteral(R"(<Card className="w-full">
  <CardHeader><CardTitle>Sign in</CardTitle></CardHeader>
  <CardContent className="space-y-4">
    <Input id="mail" placeholder="you@example.com" />
    <div className="flex items-center gap-2"><Checkbox id="keep" /><Label htmlFor="keep">Keep me signed in</Label></div>
    <Tabs defaultValue="b"><TabsList><TabsTrigger value="a">One</TabsTrigger><TabsTrigger value="b">Two</TabsTrigger></TabsList>
      <TabsContent value="a">First page</TabsContent><TabsContent value="b">Second page</TabsContent></Tabs>
  </CardContent>
  <CardFooter className="justify-between"><Button variant="outline" onClick={() => { const text = '}'; alert(text); }}>Cancel</Button><Button>Go</Button></CardFooter>
</Card>)"));
        QCOMPARE(jsx.error(), QString());
        jsx.show();
        QVERIFY(QTest::qWaitForWindowExposed(&jsx));

        auto* input = jsx.findChild<Input*>();
        QVERIFY(input != nullptr);
        QTest::mouseClick(input, Qt::LeftButton);
        QTest::keyClicks(input, QStringLiteral("a@b.c"));
        QCOMPARE(input->text(), QStringLiteral("a@b.c"));

        auto* box = jsx.findChild<Checkbox*>();
        Label* label = nullptr;
        for (auto* each : jsx.findChildren<Label*>()) if (each->text() == QStringLiteral("Keep me signed in")) label = each;
        QVERIFY(box != nullptr && label != nullptr);
        QTest::mouseClick(label, Qt::LeftButton);
        QVERIFY(box->isChecked());

        QVERIFY(wordsIn(jsx).contains(QStringLiteral("Second page")));
        for (auto* tab : jsx.findChild<Tabs*>()->findChildren<QPushButton*>())
            if (tab->text() == QStringLiteral("One")) QTest::mouseClick(tab, Qt::LeftButton);
        QTRY_VERIFY(wordsIn(jsx).contains(QStringLiteral("First page")));
        QVERIFY(!wordsIn(jsx).contains(QStringLiteral("Second page")));

        // justify-between puts the buttons at the two edges of the card's padding.
        Button *cancel = nullptr, *go = nullptr;
        for (auto* each : jsx.findChildren<Button*>()) (each->text() == QStringLiteral("Go") ? go : cancel) = each;
        QVERIFY(cancel != nullptr && go != nullptr);
        QCOMPARE(cancel->mapTo(&jsx, QPoint()).x(), 17);
        QCOMPARE(go->mapTo(&jsx, QPoint(go->width(), 0)).x(), 420 - 17);
        QCOMPARE(cancel->variant(), Variant::Outline);

        // The same text again keeps what was typed.
        jsx.setStreaming(true);
        jsx.setStreaming(false);
        QCOMPARE(jsx.findChild<Input*>(), input);
    }

    void jsxPreviewReadsExpressions() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        JsxPreview jsx;
        jsx.setBindings({{QStringLiteral("user"), QVariantMap{{QStringLiteral("name"), QStringLiteral("Ada")}, {QStringLiteral("age"), 36}}},
                         {QStringLiteral("items"), QVariantList{QStringLiteral("x"), QStringLiteral("y")}}});
        const auto shows = [&](const char* source, const QStringList& expected) {
            jsx.setJsx(QString::fromUtf8(source));
            if (!jsx.error().isEmpty()) qWarning() << source << jsx.error();
            const auto found = wordsIn(jsx);
            if (found != expected) qWarning() << source << found << expected;
            return jsx.error().isEmpty() && found == expected;
        };
        QVERIFY(shows("<p>Hello {user.name}, {user.age + 1}!</p>", {QStringLiteral("Hello Ada, 37!")}));
        QVERIFY(shows("<p>{user.age > 30 && user.name === 'Ada' ? `is ${user.name.toUpperCase()}` : 'no'}</p>", {QStringLiteral("is ADA")}));
        QVERIFY(shows("<ul>{items.map((item, i) => <li key={i}>{i + 1}. {item}</li>)}</ul>", {QStringLiteral("1. x"), QStringLiteral("2. y")}));
        QVERIFY(shows("<ul>{[{n: 'a', on: true}, {n: 'b'}].filter(({on}) => on).map(({n: label}) => { return <li>{label}</li>; })}</ul>", {QStringLiteral("a")}));
        QVERIFY(shows("<>{/* note */}<p>{user.missing?.deep ?? 'none'}</p>{false}{null}{0}</>", {QStringLiteral("none"), QStringLiteral("0")}));
        QVERIFY(shows("<p>a  <b>bold</b>\n   word &amp; &copy; &#65;{' '}\u00e9</p>", {QStringLiteral("a bold word & \u00a9 A \u00e9")}));
        QVERIFY(shows("<p>{2 ** 3 ** 2 / 2 - -1 * (4 % 3)}{'7' * 2 === 14 && ' ok'}</p>", {QStringLiteral("257 ok")}));
        QVERIFY(shows("<div onclick='x' {...{onClick: 1}}>kept</div>", {QStringLiteral("kept")}));
        QVERIFY(shows("<p {...{hidden: true}}>gone</p>", {}));
        QVERIFY(shows("<div><script>alert(1)</script><Unknown>kept</Unknown></div>", {QStringLiteral("kept")}));

        jsx.setComponent(QStringLiteral("Price"), [](const QVariantMap& props, const QString& text) {
            return new Badge(props.value(QStringLiteral("currency")).toString() + text);
        });
        QVERIFY(shows("<div><Price currency=\"$\">{4 * 5}</Price></div>", {QStringLiteral("$20")}));

        // What cannot be read is an error, and what asks for too much ends.
        for (const char* source : {"<div>", "<div></p>", "</div>", "<div a=></div>", "<p>{</p>", "<p>{a b}</p>", "<p>}</p>", "<p>{'x}</p>", "<p>{fetch('x')}</p>",
                                   "<p>{new Date()}</p>", "<p>{(() => 1)()}</p>", "<", "<a", "{", "{`", "{[", "{{", "{(", "{x.", "{x ?", "<a b='", "<a {", "<a {...", "{/*", "&#;<"}) {
            QSignalSpy errors(&jsx, &JsxPreview::errorOccurred);
            jsx.setJsx(QString::fromUtf8(source));
            if (jsx.error().isEmpty()) qWarning() << source;
            QVERIFY(!jsx.error().isEmpty());
            QCOMPARE(errors.count(), 1);
            QVERIFY(wordsIn(jsx) == QStringList{jsx.error()});
        }
        const auto many = QStringLiteral("[1,2,3,4,5,6,7,8,9,10].map(a => ");
        jsx.setJsx(QStringLiteral("<p>{") + many.repeated(12) + QStringLiteral("a") + QStringLiteral(")").repeated(12) + QStringLiteral("}</p>"));
        QVERIFY(!jsx.error().isEmpty());
        jsx.setJsx(QStringLiteral("<div>").repeated(100000));
        QVERIFY(!jsx.error().isEmpty());
        for (const char* part : {"!", "1+", "1**", "x.x.", "[", "(", "{a:", "x?1:", "a=>", "`${", "<a b={"}) {
            jsx.setJsx(QStringLiteral("<p>{") + QString::fromLatin1(part).repeated(50000) + QStringLiteral("1}</p>"));
            QVERIFY2(!jsx.error().isEmpty(), part);
        }
        const auto twice = QStringLiteral("[a+a].map(a => ");
        jsx.setJsx(QStringLiteral("<p>{['xxxxxxxxxx'].map(a => ") + twice.repeated(20) + QStringLiteral("[a,a,a,a,a,a,a,a].map(b => [a,a,a,a,a,a,a,a])") + QStringLiteral(")").repeated(21) + QStringLiteral("}</p>"));
        QVERIFY(!jsx.error().isEmpty());
    }

    /// Every length of Vercel's sample shows something sensible and never an error.
    void jsxPreviewStreams() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        const auto sample = QStringLiteral(R"jsx(<div className="rounded-lg border bg-card p-6 shadow-sm">
  <div className="flex items-center gap-4 mb-4">
    <div className="h-12 w-12 rounded-full bg-primary/10 flex items-center justify-center">
      <span className="text-primary text-xl font-bold">AI</span>
    </div>
    <div>
      <h2 className="text-lg font-semibold">AI-Generated Component</h2>
      <p className="text-sm text-muted-foreground">Rendered from JSX string</p>
    </div>
  </div>
  <div className="space-y-3">
    <p className="text-sm">This component was dynamically rendered from a JSX string. The JSXPreview component supports streaming mode, automatically closing unclosed tags as content arrives.</p>
    <div className="flex gap-2">
      <span className="inline-flex items-center rounded-full bg-blue-100 px-2.5 py-0.5 text-xs font-medium text-blue-800">React</span>
      <span className="inline-flex items-center rounded-full bg-green-100 px-2.5 py-0.5 text-xs font-medium text-green-800">Streaming</span>
      <span className="inline-flex items-center rounded-full bg-purple-100 px-2.5 py-0.5 text-xs font-medium text-purple-800">Dynamic</span>
    </div>
  </div>
  <div className="mt-4 pt-4 border-t">
    <div className="flex justify-between items-center">
      <span className="text-xs text-muted-foreground">Generated just now</span>
      <button className="px-3 py-1.5 text-sm bg-primary text-primary-foreground rounded-md hover:bg-primary/90 transition-colors">
        Learn more
      </button>
    </div>
  </div>
</div>)jsx");
        JsxPreview jsx;
        jsx.resize(600, 400);
        jsx.show();
        QVERIFY(QTest::qWaitForWindowExposed(&jsx));
        QSignalSpy errors(&jsx, &JsxPreview::errorOccurred);
        jsx.setStreaming(true);
        qsizetype most = 0;
        for (qsizetype size = 1; size <= sample.size(); ++size) {
            jsx.setJsx(sample.left(size));
            QCOMPARE(jsx.error(), QString());
            const auto length = wordsIn(jsx).join(QString()).size();
            QVERIFY2(length >= most, qPrintable(sample.left(size).right(60)));
            most = length;
        }
        jsx.setStreaming(false);
        QCOMPARE(errors.count(), 0);
        const auto words = wordsIn(jsx);
        for (const auto* each : {"AI", "AI-Generated Component", "Rendered from JSX string", "React", "Streaming", "Dynamic", "Generated just now", "Learn more"})
            QVERIFY2(words.contains(QString::fromLatin1(each)), each);

        // Text that cannot be read yet leaves the last good result, and is an error once complete.
        jsx.setJsx(QStringLiteral("<p>Good</p>"));
        jsx.setStreaming(true);
        jsx.setJsx(QStringLiteral("<p>Good</p>{items.map(x"));
        QCOMPARE(wordsIn(jsx), QStringList{QStringLiteral("Good")});
        QCOMPARE(errors.count(), 0);
        jsx.setStreaming(false);
        QCOMPARE(errors.count(), 1);
        QCOMPARE(wordsIn(jsx), QStringList{jsx.error()});
        // An old error does not stay beside new text that is still arriving.
        jsx.setStreaming(true);
        jsx.setJsx(QStringLiteral("<p>{items.map(x"));
        QCOMPARE(jsx.error(), QString());
        QCOMPARE(wordsIn(jsx), QStringList());
        jsx.setStreaming(false);
        QVERIFY(!jsx.error().isEmpty());
        jsx.setJsx(QStringLiteral("<p>Better</p>"));
        QCOMPARE(wordsIn(jsx), QStringList{QStringLiteral("Better")});
    }

    void agentShowsHeaderInstructionsToolsAndOutput() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Agent agent(QStringLiteral("Research Agent"));
        agent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&agent));
        QCOMPARE(agent.name(), QStringLiteral("Research Agent"));
        QVERIFY(agent.model().isEmpty());
        QCOMPARE(agent.toolCount(), 0);

        agent.setModel(QStringLiteral("gpt-5"));
        QCOMPARE(agent.model(), QStringLiteral("gpt-5"));
        auto* modelBadge = agent.findChild<Badge*>();
        QVERIFY(modelBadge != nullptr);
        QVERIFY(modelBadge->isVisible());
        QCOMPARE(modelBadge->text(), QStringLiteral("gpt-5"));

        agent.setInstructions(QStringLiteral("Search the web and summarize findings."));
        QCOMPARE(agent.instructions(), QStringLiteral("Search the web and summarize findings."));

        const int firstIndex = agent.addTool(QStringLiteral("web_search"), QStringLiteral("Search the web"),
                                              QStringLiteral("{\"query\":\"string\"}"));
        QCOMPARE(firstIndex, 0);
        const int secondIndex = agent.addTool(QStringLiteral("fetch_url"), QString{},
                                               QStringLiteral("{\"url\":\"string\"}"));
        QCOMPARE(secondIndex, 1);
        QCOMPARE(agent.toolCount(), 2);

        auto* accordion = agent.findChild<Accordion*>();
        QVERIFY(accordion != nullptr);
        const auto items = accordion->items();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items.at(0)->title(), QStringLiteral("Search the web"));
        // Upstream falls back to "No description" when a tool has none.
        QCOMPARE(items.at(1)->title(), QStringLiteral("No description"));

        const auto codeBlocks = agent.findChildren<CodeBlock*>();
        QVERIFY(codeBlocks.size() >= 2);
        bool foundToolSchema = false;
        for (auto* block : codeBlocks) {
            if (block->code() == QStringLiteral("{\"url\":\"string\"}")) foundToolSchema = true;
        }
        QVERIFY(foundToolSchema);

        agent.setOutputSchema(QStringLiteral("type Output = { ok: boolean };"));
        QCOMPARE(agent.outputSchema(), QStringLiteral("type Output = { ok: boolean };"));

        agent.clearTools();
        QCOMPARE(agent.toolCount(), 0);
        QCOMPARE(accordion->items().size(), 0);

        QVERIFY(!agent.grab().isNull());
    }

    /// Regression: a shown Agent used to settle permanently short of its own
    /// sizeHint() by exactly the wrapped instructions label's missing
    /// height, squeezing whatever laid out after it -- the output schema
    /// CodeBlock ended up rendered below its own minimum height, clipping
    /// its last line. Matches the real gallery demo's call order: fix the
    /// width, populate every section, then show() -- with no explicit
    /// resize-to-fit afterwards, since nothing in a plain show() path does
    /// that for a host that sizes to minimumSizeHint().
    void agentNeverSqueezesBelowItsOwnSizeHint() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Agent agent(QStringLiteral("Research Agent"));
        agent.setFixedWidth(480);
        agent.setModel(QStringLiteral("gpt-5"));
        agent.setInstructions(
            QStringLiteral("Search the web for sources, then summarize findings with citations."));
        agent.addTool(QStringLiteral("web_search"), QStringLiteral("Search the web for a query"),
                      QStringLiteral("{\n  \"query\": \"string\"\n}"));
        agent.addTool(QStringLiteral("fetch_url"), QString{}, QStringLiteral("{\n  \"url\": \"string\"\n}"));
        agent.setOutputSchema(
            QStringLiteral("type Output = {\n  summary: string;\n  sources: string[];\n};"));
        agent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&agent));
        QTest::qWait(50);

        QCOMPARE(agent.height(), agent.sizeHint().height());

        const auto codeBlocks = agent.findChildren<CodeBlock*>();
        CodeBlock* outputBlock = nullptr;
        for (auto* block : codeBlocks)
            if (block->code().startsWith(QStringLiteral("type Output"))) outputBlock = block;
        QVERIFY(outputBlock != nullptr);
        QVERIFY(outputBlock->height() >= outputBlock->sizeHint().height());
        auto* edit = outputBlock->findChild<QPlainTextEdit*>();
        QVERIFY(edit != nullptr);
        QCOMPARE(edit->verticalScrollBar()->maximum(), 0); // nothing clipped, no internal scroll needed
    }

    /// The instructions box follows its text both ways, and Tab goes through the tools before
    /// the output schema below them.
    void agentInstructionsShrinkAgainAndTabFollowsTheScreen() {
        QWidget host;
        auto* layout = new QVBoxLayout(&host);
        auto* agent = new Agent(QStringLiteral("Research Agent"));
        layout->addWidget(agent);
        layout->addStretch();
        const auto text = QStringLiteral("Search the web for sources, then summarize findings with citations. "
                                         "Prefer primary sources, and say when two of them disagree.");
        agent->setInstructions(text);
        agent->setOutputSchema(QStringLiteral("type Output = {};"));
        agent->addTool(QStringLiteral("one"), QStringLiteral("First tool"), QStringLiteral("{}"));
        agent->addTool(QStringLiteral("two"), QStringLiteral("Second tool"), QStringLiteral("{}"));
        host.resize(300, 900);
        host.show();
        QVERIFY(QTest::qWaitForWindowActive(&host));
        QLabel* label = nullptr;
        for (auto* candidate : agent->findChildren<QLabel*>())
            if (candidate->text() == text) label = candidate;
        QVERIFY(label);
        const auto needed = [&] {
            QLabel fresh(label->text());
            fresh.setFont(label->font());
            fresh.setWordWrap(true);
            return fresh.heightForWidth(label->width());
        };
        for (const int width : {300, 800, 260, 500}) {
            host.resize(width, 900);
            QTRY_COMPARE(label->height(), needed());
        }
        agent->setInstructions(QStringLiteral("Short."));
        QTRY_COMPARE(label->height(), needed());

        host.setFocusPolicy(Qt::ClickFocus);
        host.setFocus();
        QStringList visited;
        for (int i = 0; i < 4; ++i) {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
            auto* now = QApplication::focusWidget();
            auto* button = qobject_cast<QPushButton*>(now);
            visited << (button && !button->text().isEmpty() ? button->text() : QStringLiteral("code"));
        }
        QCOMPARE(visited.mid(0, 3), QStringList({QStringLiteral("First tool"), QStringLiteral("Second tool"), QStringLiteral("code")}));
    }

    /// A real click on a tool's AccordionTrigger must expand it and reveal
    /// its schema CodeBlock, not just toggle AccordionItem::isExpanded()
    /// through the API.
    void realClickExpandsAgentTool() {
        install(*qApp, Theme::neutral(ColorMode::Light), MotionPolicy::Reduced);
        Agent agent(QStringLiteral("Research Agent"));
        agent.resize(480, 400);
        agent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&agent));

        agent.addTool(QStringLiteral("web_search"), QStringLiteral("Search the web for a query"),
                      QStringLiteral("{\"query\":\"string\"}"));

        auto* accordion = agent.findChild<Accordion*>();
        QVERIFY(accordion != nullptr);
        const auto items = accordion->items();
        QCOMPARE(items.size(), 1);
        auto* item = items.first();
        QVERIFY(!item->isExpanded());

        auto* schemaBlock = item->findChild<CodeBlock*>();
        QVERIFY(schemaBlock != nullptr);
        QVERIFY(!schemaBlock->isVisible());

        QTest::mouseClick(&item->trigger(), Qt::LeftButton);
        QTRY_VERIFY(item->isExpanded());
        QTRY_VERIFY(schemaBlock->isVisible());

        QTest::mouseClick(&item->trigger(), Qt::LeftButton);
        QTRY_VERIFY(!item->isExpanded());
        QTRY_VERIFY(!schemaBlock->isVisible());
    }
};

QTEST_MAIN(AiElementsExtTest)
#include "ai_elements_ext_test.moc"
