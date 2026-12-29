// SPDX-License-Identifier: MIT
#include <shadcn/inline_artifact.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/sketch_canvas.hpp>

#include <QApplication>
#include <QClipboard>
#include <QFontMetrics>
#include <QMetaMethod>
#include <QJsonArray>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

namespace shadcn {
namespace {
// Render a bounded, declarative view using our native controls. Never navigate
// to a document or feed stdout to a script engine, even on the web build.
QString viewSource(const QString& output) {
    if (output.size() > 64 * 1024) return {};
    auto source = output.trimmed();
    static const QRegularExpression body(QStringLiteral(R"(<body\b[^>]*>([\s\S]*?)</body\s*>)"),
                                         QRegularExpression::CaseInsensitiveOption);
    if (source.startsWith("<!doctype", Qt::CaseInsensitive) || source.startsWith("<html", Qt::CaseInsensitive))
        source = body.match(source).captured(1).trimmed();
    static const QRegularExpression root(QStringLiteral(R"(^<(?:[A-Z][A-Za-z0-9]*|div|section|article|main|p|span|h[1-6]|ul|ol|table|button|form|pre|strong)(?:\s|/?>))"));
    return root.match(source).hasMatch() && source.endsWith('>') ? source : QString{};
}
}

InlineArtifact::InlineArtifact(QWidget* parent)
    : Artifact(parent), editor_(new CodeEditor(this)), run_(new Button(tr("Run"),this)),
      toggle_(new Button({},this)), copy_(new Button({},this)), status_(new QLabel(this)),
      output_(new QPlainTextEdit(this)) {
    setCloseVisible(false);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    for (auto* action : {toggle_,copy_}) {
        action->setButtonSize(ButtonSize::IconXs);
        action->setVariant(Variant::Ghost);
        addActionWidget(*action);
    }
    toggle_->setIcon(werkIcon("code"));
    copy_->setIcon(werkIcon("copy"));
    copy_->setAccessibleName(tr("Copy source"));
    copy_->setToolTip(copy_->accessibleName());
    run_->setButtonSize(ButtonSize::Xs);
    run_->setAccessibleName(tr("Compile and run C++"));
    run_->setToolTip(tr("Compile and run C++ (%1)").arg(QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText)));
    addActionWidget(*run_);
    content().setContentsMargins(10,8,10,10);
    content().setSpacing(6);
    editor_->setLanguage(CodeEditor::Language::Cpp);
    editor_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    editor_->setPlaceholderText(tr("Write C++ here…"));
    content().addWidget(editor_);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    status_->setMinimumWidth(1);
    status_->setForegroundRole(QPalette::PlaceholderText);
    auto font = status_->font();
    font.setPixelSize(12);
    status_->setFont(font);
    content().addWidget(status_);
    output_->setAccessibleName(tr("Program output and diagnostics"));
    output_->setReadOnly(true);
    output_->setFont(editor_->font());
    output_->setFrameShape(QFrame::NoFrame);
    output_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);
    output_->viewport()->setAutoFillBackground(false);
    content().addWidget(output_);
    connect(toggle_,&Button::clicked,this,[this] { setSourceVisible(editor_->isHidden()); });
    connect(copy_,&Button::clicked,this,[this] { QApplication::clipboard()->setText(source()); });
    connect(run_,&Button::clicked,this,&InlineArtifact::run);
    auto* shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return),editor_);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut,&QShortcut::activated,this,&InlineArtifact::run);
    connect(editor_,&CodeEditor::textChanged,this,[this] {
        // QSyntaxHighlighter may signal a formatting change when a restored
        // card is parented or rethemed. Only a source edit invalidates a run.
        const auto code = source();
        if (code == lastSource_) return;
        lastSource_ = code;
        invalidate();
        refreshEditor();
        emit sourceChanged(code);
    });
    setSource({});
}

void InlineArtifact::setSource(const QString& text, const QString& fileName) {
    const QSignalBlocker guard(editor_);
    editor_->setFilePath(fileName);
    editor_->setPlainText(text);
    lastSource_ = source();
    editor_->setAccessibleName(tr("C++ source: %1").arg(fileName));
    setTitle(fontMetrics().elidedText(fileName,Qt::ElideMiddle,110));
    setAccessibleName(tr("C++ artifact: %1").arg(fileName));
    setSourceVisible(true);
    invalidate();
    refreshEditor();
}

QString InlineArtifact::source() const { return editor_->toPlainText(); }

void InlineArtifact::setSourceVisible(bool visible) {
    editor_->setVisible(visible);
    toggle_->setAccessibleName(visible ? tr("Hide source") : tr("Show source"));
    toggle_->setToolTip(toggle_->accessibleName());
    updateGeometry();
}

void InlineArtifact::refreshEditor() {
    editor_->setFixedHeight(std::clamp(editor_->blockCount(),3,16) * 20 + 26);
    run_->setEnabled(!source().trimmed().isEmpty());
    copy_->setEnabled(!editor_->document()->isEmpty());
    updateGeometry();
}

void InlineArtifact::invalidate() {
    ++ticket_;
    running_ = false;
    result_ = {};
    output_->hide();
    output_->clear();
    if (preview_) {
        preview_->hide();
        preview_->deleteLater();
        preview_ = nullptr;
    }
    status_->setText(tr("C++23 · Ready to run"));
    run_->setEnabled(!editor_->document()->isEmpty());
}

void InlineArtifact::run() {
    if (running_ || !run_->isEnabled()) return;
    const auto code = source();
    if (code.trimmed().isEmpty()) return;
    invalidate();
    if (!isSignalConnected(QMetaMethod::fromSignal(&InlineArtifact::runRequested))) {
        status_->setText(tr("No compiler connected"));
        return;
    }
    running_ = true;
    run_->setEnabled(false);
    status_->setText(tr("Compiling C++23…"));
    emit runRequested(ticket_,code);
}

void InlineArtifact::setProgress(quint64 ticket, const QString& status) {
    if (running_ && ticket == ticket_) status_->setText(status);
}

bool InlineArtifact::finish(quint64 ticket, const Result& result) {
    if (!running_ || ticket != ticket_) return false;
    setResult(result);
    return true;
}

void InlineArtifact::setResult(const Result& result) {
    const auto snapshot = result;
    invalidate();
    result_ = snapshot;
    const auto& r = result_;
    const bool success = r.error.isEmpty() && r.exitCode == 0;
    QStringList status;
    if (!r.error.isEmpty()) status << tr("Run failed");
    else if (r.exitCode < 0) status << tr("Compilation failed");
    else if (r.exitCode != 0) status << tr("Exited with code %1").arg(r.exitCode);
    else status << (r.output.isEmpty() ? tr("Finished · No output") : tr("Output"));
    if (r.compileMs >= 0) status << tr("Compiled in %1 ms").arg(qRound(r.compileMs));
    if (r.runMs >= 0) status << tr("Ran in %1 ms").arg(qRound(r.runMs));
    QStringList lines;
    const auto jsx = success ? viewSource(r.output) : QString{};
    if (!jsx.isEmpty()) {
        auto* view = new JsxPreview(this);
        for (auto it=components_.cbegin();it!=components_.cend();++it) view->setComponent(it.key(),it.value());
        view->setJsx(jsx);
        if (view->error().isEmpty()) {
            preview_ = view;
            for (auto* graph : view->findChildren<Canvas*>()) {
                connect(graph,&Canvas::graphChanged,this,&InlineArtifact::controlStateChanged);
                auto* capture=new Button(tr("Add graph to chat"),graph);
                capture->setObjectName("captureGraph");
                capture->setVariant(Variant::Outline);
                capture->setButtonSize(ButtonSize::Xs);
                graph->setPanelWidget(*capture);
                connect(capture,&Button::clicked,this,[this,graph] {
                    emit captureRequested(QStringLiteral("Graph"),graph->graph().toJson());
                });
            }
            for (auto* pad : view->findChildren<SketchCanvas*>()) {
                connect(pad,&SketchCanvas::drawingChanged,this,&InlineArtifact::controlStateChanged);
                connect(pad,&SketchCanvas::captureRequested,this,[this,pad] {
                    if (!pad->isEmpty()) emit captureRequested(QStringLiteral("Sketch"),pad->toJson());
                });
            }
            content().addWidget(view);
            status[0] = tr("Preview");
        } else delete view;
    }
    if (!preview_ && !r.output.isEmpty()) lines << r.output;
    if (!r.diagnostics.isEmpty()) lines << r.diagnostics;
    if (!r.error.isEmpty()) lines << r.error;
    status_->setText(status.join(QStringLiteral(" · ")));
    output_->setPlainText(lines.join('\n'));
    const int height = output_->fontMetrics().lineSpacing() * std::min(output_->blockCount(),12) + 24;
    output_->setFixedHeight(height);
    output_->setVisible(!lines.isEmpty());
    refreshEditor();
}

void InlineArtifact::setComponent(const QString& tag,JsxPreview::Component component) {
    if (component) components_.insert(tag,std::move(component));
    else components_.remove(tag);
}

QJsonObject InlineArtifact::controlState() const {
    QJsonObject result;
    if (!preview_) return result;
    int index=0;
    for (auto* graph : preview_->findChildren<Canvas*>())
        result.insert(QStringLiteral("graph%1").arg(index++),graph->graph().toJson());
    index=0;
    for (auto* pad : preview_->findChildren<SketchCanvas*>())
        result.insert(QStringLiteral("sketch%1").arg(index++),pad->toJson());
    return result;
}
void InlineArtifact::restoreControlState(const QJsonObject& state) {
    if (!preview_) return;
    const QSignalBlocker guard(this);
    int index=0;
    for (auto* graph : preview_->findChildren<Canvas*>()) {
        const auto record=state.value(QStringLiteral("graph%1").arg(index++)).toObject();
        if (record.isEmpty() || record["nodes"].toArray().size()>128 || record["edges"].toArray().size()>256) continue;
        if (const auto data=CanvasGraph::fromJson(record); data && graph->setGraph(*data)) {
            graph->clearHistory(); graph->fitView();
        }
    }
    index=0;
    for (auto* pad : preview_->findChildren<SketchCanvas*>())
        pad->setDrawing(state.value(QStringLiteral("sketch%1").arg(index++)).toObject());
}
} // namespace shadcn
