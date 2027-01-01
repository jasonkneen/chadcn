// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui @ 7d685c2 (commit 4233ed1: ai-elements patterns).
#include <shadcn/ai.hpp>
#include <shadcn/werk_icons.hpp>

#include "accessibility.hpp"
#include "code_font.hpp"
#include "focus_ring.hpp"
#include "surface_paint.hpp"
#include "glyphs.hpp"
#include "kept_colour.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextDocument>
#include <QTextTable>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace shadcn {

namespace {

const Style* installedStyle(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style;
    if (qApp) return qobject_cast<const Style*>(qApp->style());
    return nullptr;
}

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = installedStyle(widget)) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

QColor colour(const QWidget& widget, Role role) {
    const auto c = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

QColor withAlpha(QColor c, double factor) {
    c.setAlphaF(static_cast<float>(std::clamp(static_cast<double>(c.alphaF()) * factor, 0.0, 1.0)));
    return c;
}

double radius(const QWidget& widget) {
    return std::max(0.0, themeFor(widget).radius() - 2.0);
}

void rounded(QPainter& painter, const QRectF& rect, double cornerRadius,
             const QColor& fill, const QColor& border = QColor(Qt::transparent),
             double width = 1.0) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(border.alpha() == 0 ? Qt::NoPen : QPen(border, width));
    const auto clamped = std::min(cornerRadius, std::min(rect.width(), rect.height()) / 2.0);
    painter.drawRoundedRect(rect, clamped, clamped);
}

bool isThemeChange(QEvent* event) {
    return event && (event->type() == QEvent::StyleChange ||
                     event->type() == QEvent::PaletteChange ||
                     event->type() == QEvent::ApplicationPaletteChange);
}

void setMutedLabel(QLabel& label, const QWidget& themeOwner) {
    detail::keepColour(label, themeOwner, QPalette::WindowText,
                       [](const QWidget& w) { return colour(w, Role::MutedForeground); });
}

// Icons for a list of things to do, where the current one is marked with a dot.
TraceGlyph todoGlyph(TraceStatus status) {
    switch (status) {
    case TraceStatus::Idle: return TraceGlyph::CircleCheck;
    case TraceStatus::Running: return TraceGlyph::CircleDot;
    case TraceStatus::Error: return TraceGlyph::Alert;
    case TraceStatus::Pending: break;
    }
    return TraceGlyph::Circle;
}

// Icons for work in progress, where a running circle is drawn as a spinner.
TraceGlyph workGlyph(TraceStatus status) {
    return status == TraceStatus::Running ? TraceGlyph::Circle : todoGlyph(status);
}

QString hostnameOf(const QUrl& url) {
    auto host = url.host();
    if (host.startsWith(QStringLiteral("www."))) host = host.mid(4);
    return host.isEmpty() ? url.toString() : host;
}

QString statusLabel(TraceStatus status) {
    switch (status) {
    case TraceStatus::Running: return QStringLiteral("running");
    case TraceStatus::Error: return QStringLiteral("error");
    case TraceStatus::Pending: return QStringLiteral("pending");
    case TraceStatus::Idle: return QString{};
    }
    return QString{};
}

// Renders one prose segment through Qt's own GitHub-flavoured markdown
// importer rather than a hand-rolled parser, so nested lists, task lists,
// quotes, rules and tables all work rather than only the handful of patterns
// a regex pass happens to cover. MarkdownNoHTML makes any raw HTML in the
// source (a stray "<script>", a pasted tag) show as literal escaped text
// instead of being interpreted. Images are stripped before parsing, never
// becoming an <img> (no network/resource load at all); headings are resized
// down from the browser-style defaults Qt's importer applies, paragraph/list
// spacing is loosened slightly, and any link whose target isn't http/https
// (e.g. a local file path) has its href removed -- it stays as plain text
// rather than silently becoming non-clickable-but-still-styled-as-a-link.
QString renderProseMarkdown(const QString& source, const QWidget& owner) {
    QString working = source;
    working.replace(QRegularExpression(QStringLiteral("!\\[([^\\]]*)\\]\\(([^\\s\\)]*)\\)")),
                     QStringLiteral("[image: \\1]"));

    QTextDocument doc;
    // toHtml() bakes the document font into the body. Start with the actual
    // message font, not a default captured by the Markdown importer.
    doc.setDefaultFont(owner.font());
    doc.setMarkdown(working, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub |
                                                              QTextDocument::MarkdownNoHTML));

    // Upstream renders replies with Streamdown: text-3xl, 2xl, xl, lg, base and sm.
    static constexpr std::array<int, 6> headingPixels{30, 24, 20, 18, 16, 14};
    const int bodyPixels = owner.font().pixelSize();
    const auto scale = bodyPixels > 0 ? bodyPixels / 14.0 : 1.0;
    // Opt in per message. Transcript headings fit a dense reading column
    // while standalone messages keep the upstream document typography.
    const bool transcript = owner.property("shadcnTranscriptTypography").toBool();
    static constexpr std::array<int, 6> transcriptHeadings{18, 16, 15, 14, 14, 14};
    const auto& headings = transcript ? transcriptHeadings : headingPixels;
    const int monoPixels = owner.property("shadcnInlineCodePixels").toInt();
    const int leading = owner.property("shadcnLineHeightPercent").toInt();
    const bool compactLists = transcript || owner.property("shadcnCompactLists").toBool();

    enum class FragmentFix { StripLink, ColorLink, FixMonoFont };
    struct Fixup {
        int start;
        int length;
        FragmentFix kind;
    };
    QList<Fixup> fixups;

    for (auto block = doc.begin(); block.isValid(); block = block.next()) {
        QTextCursor sel(block);
        sel.movePosition(QTextCursor::StartOfBlock);
        sel.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        const auto bf = block.blockFormat();
        if (const int level = bf.headingLevel(); level > 0) {
            // Qt scales a heading again by its level, so this carries the size alone.
            QList<std::tuple<int, int, QTextCharFormat>> runs;
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto run = it.fragment();
                auto format = run.charFormat();
                format.clearProperty(QTextFormat::FontSizeAdjustment);
                format.setProperty(QTextFormat::FontPixelSize,
                                   qRound(scale * headings[static_cast<std::size_t>(std::min(level, 6) - 1)]));
                format.setFontWeight(QFont::DemiBold);
                runs.append({run.position(), run.length(), format});
            }
            for (const auto& [start, length, format] : runs) {
                QTextCursor run(&doc);
                run.setPosition(start);
                run.setPosition(start + length, QTextCursor::KeepAnchor);
                run.setCharFormat(format);
            }
            QTextBlockFormat nbf;
            nbf.setTopMargin(level <= 2 ? 10 : 8);
            nbf.setBottomMargin(6);
            nbf.setHeadingLevel(0);
            sel.mergeBlockFormat(nbf);
        } else {
            QTextBlockFormat nbf;
            if (compactLists && block.textList()) {
                // Qt takes the bullet from the block font and the text from
                // individual runs. Scale both without losing bold or links.
                QTextCharFormat listFont;
                listFont.setProperty(QTextFormat::FontPixelSize, qRound((transcript ? 14 : 13) * scale));
                sel.mergeBlockCharFormat(listFont);
                sel.mergeCharFormat(listFont);
                nbf.setTopMargin(4 * scale);
                nbf.setBottomMargin(4 * scale);
                nbf.setLineHeight(115, QTextBlockFormat::ProportionalHeight);
            } else {
                nbf.setTopMargin(std::max<qreal>(bf.topMargin(), 8));
                nbf.setBottomMargin(std::max<qreal>(bf.bottomMargin(), 8));
            }
            sel.mergeBlockFormat(nbf);
            if (bf.leftMargin() > 0 && bf.indent() == 0) {
                // Blockquote (Qt's importer only distinguishes it by an
                // applied left margin, no class/tag of its own).
                QTextCharFormat quoteCf;
                quoteCf.setFontItalic(true);
                sel.mergeCharFormat(quoteCf);
            }
        }

        // Use proportional leading so mixed fonts and wrapped table cells
        // retain their natural ascent and descent, even with larger code.
        if (leading > 0) {
            QTextBlockFormat spacing;
            spacing.setLineHeight(std::clamp(leading, 100, 180), QTextBlockFormat::ProportionalHeight);
            sel.mergeBlockFormat(spacing);
        }

        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto frag = it.fragment();
            if (!frag.isValid()) continue;
            const auto cf = frag.charFormat();
            if (cf.isAnchor()) {
                const QUrl url(cf.anchorHref());
                const auto scheme = url.scheme().toLower();
                // Only http/https may stay a real, clickable link; a local
                // file path (or any other scheme) keeps just its label text.
                if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
                    fixups.append({frag.position(), frag.length(), FragmentFix::StripLink});
                else
                    // Qt's importer hard-codes the browser default link blue,
                    // which doesn't adapt to the theme (barely readable in
                    // dark mode); use the theme's own accent colour instead.
                    fixups.append({frag.position(), frag.length(), FragmentFix::ColorLink});
            }
            // QTextCharFormat::fontFamily() crashes when no family override is
            // set on a fragment (asserts on an empty internal list), so query
            // the raw property instead; inline code is the one place Qt's own
            // markdown importer sets the generic, often-unresolvable
            // "monospace" CSS family, so swap in a family actually installed.
            const QStringList families = cf.fontFamilies().toStringList();
            if (!families.isEmpty() && families.first().compare(QStringLiteral("monospace"), Qt::CaseInsensitive) == 0)
                fixups.append({frag.position(), frag.length(), FragmentFix::FixMonoFont});
        }
    }

    for (const auto& fix : fixups) {
        QTextCursor cursor(&doc);
        cursor.setPosition(fix.start);
        cursor.setPosition(fix.start + fix.length, QTextCursor::KeepAnchor);
        QTextCharFormat format = cursor.charFormat();
        if (fix.kind == FragmentFix::StripLink) {
            format.setAnchor(false);
            format.clearProperty(QTextFormat::AnchorHref);
            format.setForeground(QBrush(colour(owner, Role::Foreground)));
            // setAnchor(false) alone leaves the underline Qt's importer
            // applies to every link; without clearing it too, a stripped
            // file-path link still looks like a (non-functional) hyperlink.
            format.setFontUnderline(false);
            format.clearProperty(QTextFormat::TextUnderlineStyle);
        } else if (fix.kind == FragmentFix::ColorLink) {
            format.setForeground(QBrush(colour(owner, Role::Primary)));
        } else {
            format.setFontFamilies({detail::inlineCodeFontFamily()});
            if (const int pixels = monoPixels > 0 ? monoPixels : transcript ? qRound(14 * scale) : detail::inlineCodeFontPixels(0); pixels > 0) {
                format.clearProperty(QTextFormat::FontPointSize);
                // A large editor font must not inflate a row of inline paths.
                const bool inList = monoPixels <= 0 && !transcript && compactLists && cursor.block().textList();
                format.setProperty(QTextFormat::FontPixelSize, inList ? std::min(pixels, qRound(12 * scale)) : pixels);
            }
            format.setBackground(QBrush(colour(owner, Role::Muted)));
        }
        cursor.setCharFormat(format);
    }

    // Each segment's QLabel sits in bodyLayout_, which already supplies the
    // gap between segments; without zeroing a segment's own first-top and
    // last-bottom margins, that gap stacks on top of the block margins set
    // above, visibly doubling the space right where two segments meet (a
    // table hugging the code block above it, etc).
    if (QTextCursor first(doc.begin()); first.blockFormat().topMargin() != 0) {
        QTextBlockFormat nbf;
        nbf.setTopMargin(0);
        first.mergeBlockFormat(nbf);
    }
    if (QTextCursor last(doc.lastBlock()); last.blockFormat().bottomMargin() != 0) {
        QTextBlockFormat nbf;
        nbf.setBottomMargin(0);
        last.mergeBlockFormat(nbf);
    }

    // Qt's markdown importer gives every table cell its own border as well as
    // the table a border, which doubles up into a visibly thick/uneven edge;
    // a single thin border with no inter-cell spacing reads as one hairline
    // grid, matching upstream's table styling.
    for (auto* frame : doc.rootFrame()->childFrames()) {
        if (auto* table = qobject_cast<QTextTable*>(frame)) {
            auto tf = table->format();
            tf.setBorder(1);
            tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            tf.setBorderBrush(QBrush(colour(owner, Role::Border)));
            tf.setCellSpacing(0);
            tf.setCellPadding(4);
            table->setFormat(tf);
        }
    }

    return doc.toHtml();
}

} // namespace

// ============================================================================
// 1. Reasoning
// ============================================================================

namespace {
// Qt normally posts a separate LayoutRequest at each level of a growing
// message. In between, an old height can clip a list and squeeze earlier
// paragraphs. Recalculate the changed branch before the next paint.
void reflowTranscript(QWidget* body) {
    if (!body->isVisible() || body->width() <= 0) return;
    auto* content = body->layout();
    if (content->hasHeightForWidth() && content->totalHeightForWidth(body->width()) == body->height()) return;
    for (auto* node = body; node; node = node->parentWidget()) {
        if (auto* area = qobject_cast<QScrollArea*>(node)) {
            QEvent request(QEvent::LayoutRequest);
            QCoreApplication::sendEvent(area, &request);
            if (auto* page = area->widget(); page && page->layout()) page->layout()->activate();
            return;
        }
        if (node->isWindow()) return;
        // updateGeometry invalidates the widget item in its parent. The
        // widget's own nested layouts also cache minimumHeightForWidth.
        if (auto* layout = node->layout()) layout->invalidate();
        node->updateGeometry();
    }
}

/// Tab goes straight to the first link. QLabel takes one press to focus and marks nothing yet.
class ProseLabel final : public QLabel {
public:
    using QLabel::QLabel;

    int heightForWidth(int width) const override {
        // The scroll area tries several widths for every insertion. Reuse
        // the measurements of finished paragraphs until their inputs change.
        const auto html = text();
        if (lastText_ != html) {
            lastText_ = html;
            heights_.clear();
        }
        for (const auto& size : heights_) if (size.width() == width) return size.height();
        const int height = QLabel::heightForWidth(width);
        if (heights_.size() >= 8) heights_.clear();
        heights_.append(QSize(width, height));
        return height;
    }

protected:
    void changeEvent(QEvent* event) override {
        heights_.clear();
        QLabel::changeEvent(event);
    }

    void focusInEvent(QFocusEvent* event) override {
        QLabel::focusInEvent(event);
        const auto reason = event->reason();
        if ((reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason) && focusPolicy() & Qt::TabFocus)
            focusNextPrevChild(reason == Qt::TabFocusReason);
    }

private:
    mutable QString lastText_;
    mutable QList<QSize> heights_;
};
}  // namespace

Reasoning::Reasoning(QWidget* parent) : TraceCollapsible(QStringLiteral("Thought"), parent) {
    auto* text = new QWidget(this);
    paragraphs_ = new QVBoxLayout(text);
    paragraphs_->setContentsMargins(0, 0, 0, 0);
    paragraphs_->setSpacing(8);
    addContentWidget(*text);
    setExpandable(false);
    updateHeader();
}

void Reasoning::setStreaming(bool streaming) {
    if (streaming_ == streaming) return;
    streaming_ = streaming;
    if (streaming) streamClock_.start();
    else setDurationSeconds(static_cast<int>(std::ceil(static_cast<double>(streamClock_.elapsed()) / 1000.0)));
    followOpen(streaming && !reasoningText().isEmpty());
    updateHeader();
}

void Reasoning::setDurationSeconds(int seconds) {
    durationSeconds_ = std::max(0, seconds);
    updateHeader();
}

void Reasoning::setReasoningText(const QString& text) {
    text_ = text;
    updateText();
    setExpandable(!text.isEmpty());
    followOpen(streaming_ && !text.isEmpty());
}

void Reasoning::appendReasoningText(const QString& chunk) { setReasoningText(reasoningText() + chunk); }

void Reasoning::changeEvent(QEvent* event) {
    TraceCollapsible::changeEvent(event);
    if (isThemeChange(event) || event->type() == QEvent::FontChange) refreshTypography();
}

void Reasoning::updateText(bool again) {
    // Only the paragraph that is still growing is drawn again, as in a reply.
    const auto segments = AssistantMessage::segmentMarkdown(text_);
    for (qsizetype i = 0; i < std::max(segments.size(), shown_.size()); ++i) {
        if (i >= segments.size()) {
            delete paragraphs_->itemAt(static_cast<int>(segments.size()))->widget();
            continue;
        }
        const auto index = static_cast<int>(i);
        auto* old = i < shown_.size() ? paragraphs_->itemAt(index)->widget() : nullptr;
        const auto& segment = segments[i];
        const bool code = segment.kind == AssistantMessage::Segment::Kind::Code;
        const auto source = (code ? QStringLiteral("```") + segment.language + QLatin1Char('\n') : QString()) + segment.source;
        if (old && !again && shown_[i] == source) continue;
        if (code) {
            auto* block = qobject_cast<CodeBlock*>(old);
            if (!block) {
                delete old;
                block = new CodeBlock(paragraphs_->parentWidget());
                block->setBlockSize(CodeBlockSize::Sm);
                paragraphs_->insertWidget(index, block);
            }
            block->setCode(segment.source, segment.language);
        } else {
            auto* label = dynamic_cast<ProseLabel*>(old);
            if (!label) {
                delete old;
                label = new ProseLabel(paragraphs_->parentWidget());
                label->setTextFormat(Qt::RichText);
                label->setOpenExternalLinks(true);  // renderProseMarkdown() leaves only web links
                label->setWordWrap(true);
                paragraphs_->insertWidget(index, label);
            }
            setMutedLabel(*label, *this);
            const auto html = renderProseMarkdown(segment.source, *this);
            label->setTextInteractionFlags(html.contains(QLatin1String("<a ")) ? Qt::TextInteractionFlags(Qt::TextBrowserInteraction)
                                                                               : Qt::TextSelectableByMouse);
            label->setText(html);
        }
        if (i < shown_.size()) shown_[i] = source;
        else shown_.append(source);
    }
    shown_.resize(segments.size());
}

void Reasoning::updateHeader() {
    setStatus(streaming_ ? TraceStatus::Running : TraceStatus::Idle);
    if (streaming_) setTitle(QStringLiteral("Thinking"));
    else if (durationSeconds_ >= 60)
        setTitle(QStringLiteral("Thought for %1m %2s").arg(durationSeconds_ / 60).arg(durationSeconds_ % 60));
    else if (durationSeconds_ > 0) setTitle(QStringLiteral("Thought for %1s").arg(durationSeconds_));
    else setTitle(QStringLiteral("Thought"));
}

// ============================================================================
// 2. ToolCall
// ============================================================================

ToolCall::ToolCall(const QString& toolName, QWidget* parent)
    : TraceCollapsible(toolName, parent),
      toolName_(toolName),
      inputLabel_(new QLabel(QStringLiteral("Input"), this)),
      inputBlock_(new CodeBlock(this)),
      outputLabel_(new QLabel(QStringLiteral("Output"), this)),
      outputBlock_(new CodeBlock(this)) {
    setGlyph(TraceGlyph::Wrench);
    inputBlock_->setBlockSize(CodeBlockSize::Sm);
    inputBlock_->setMaxContentHeight(160);
    outputBlock_->setBlockSize(CodeBlockSize::Sm);
    outputBlock_->setMaxContentHeight(200);
    setMutedLabel(*inputLabel_, *this);
    setMutedLabel(*outputLabel_, *this);
    inputLabel_->setVisible(false);
    inputBlock_->setVisible(false);
    outputLabel_->setVisible(false);
    outputBlock_->setVisible(false);
    addContentWidget(*inputLabel_);
    addContentWidget(*inputBlock_);
    addContentWidget(*outputLabel_);
    addContentWidget(*outputBlock_);
    updateHeader();
}

void ToolCall::setToolName(const QString& name) {
    toolName_ = name;
    updateHeader();
}

void ToolCall::setSummary(const QString& summary) {
    summary_ = summary;
    updateHeader();
}

void ToolCall::setState(ToolCallState state) {
    state_ = state;
    updateHeader();
}

void ToolCall::setPartState(ai::ToolUIPartState state) {
    // Matches upstream tool.tsx's statusLabels/statusIcons: "input-streaming" is
    // the pending state (a static dot, no spinner yet) and "input-available" is
    // the one actually running (a pulsing clock) -- the reverse of what the
    // state names alone suggest.
    switch (state) {
    case ai::ToolUIPartState::InputStreaming:
        setSummary(QStringLiteral("Pending"));
        setState(ToolCallState::Pending);
        break;
    case ai::ToolUIPartState::InputAvailable:
        setSummary(QStringLiteral("Running"));
        setState(ToolCallState::Running);
        break;
    case ai::ToolUIPartState::ApprovalRequested:
        setSummary(QStringLiteral("Awaiting Approval"));
        setState(ToolCallState::ApprovalRequired);
        break;
    case ai::ToolUIPartState::ApprovalResponded:
        setSummary(QStringLiteral("Responded"));
        setState(ToolCallState::Running);
        break;
    case ai::ToolUIPartState::OutputAvailable:
        setSummary(QStringLiteral("Completed"));
        setState(ToolCallState::Completed);
        break;
    case ai::ToolUIPartState::OutputError:
        setSummary(QStringLiteral("Error"));
        setState(ToolCallState::Error);
        break;
    case ai::ToolUIPartState::OutputDenied:
        setSummary(QStringLiteral("Denied"));
        setState(ToolCallState::Error);
        break;
    }
}

void ToolCall::setInput(const QString& input, const QString& language) {
    inputBlock_->setCode(input, language);
    const bool show = !input.isEmpty();
    inputLabel_->setVisible(show);
    inputBlock_->setVisible(show);
}

void ToolCall::setOutput(const QString& output, const QString& language) {
    outputLabel_->setText(QStringLiteral("Output"));
    outputBlock_->setVariant(CodeBlockVariant::Default);
    outputBlock_->setCode(output, language);
    const bool show = !output.isEmpty();
    outputLabel_->setVisible(show);
    outputBlock_->setVisible(show);
}

void ToolCall::setErrorText(const QString& error) {
    outputLabel_->setText(QStringLiteral("Error"));
    outputBlock_->setVariant(CodeBlockVariant::Destructive);
    outputBlock_->setCode(error, QStringLiteral("text"));
    const bool show = !error.isEmpty();
    outputLabel_->setVisible(show);
    outputBlock_->setVisible(show);
    if (show) setState(ToolCallState::Error);
}

void ToolCall::changeEvent(QEvent* event) {
    TraceCollapsible::changeEvent(event);
    if (isThemeChange(event)) {
        setMutedLabel(*inputLabel_, *this);
        setMutedLabel(*outputLabel_, *this);
    }
}

void ToolCall::updateHeader() {
    const auto base = toolName_.isEmpty() ? QStringLiteral("Tool call") : toolName_;
    switch (state_) {
    case ToolCallState::Pending:
        setTitle(base);
        setDescription(summary_.isEmpty() ? QStringLiteral("Pending") : summary_);
        setStatus(TraceStatus::Pending);
        setGlyph(TraceGlyph::Wrench);
        break;
    case ToolCallState::Running:
        setTitle(QStringLiteral("Running %1").arg(base));
        setDescription(summary_);
        setStatus(TraceStatus::Running);
        setGlyph(TraceGlyph::Circle);  // drawn as a spinner
        break;
    case ToolCallState::Completed:
        setTitle(base);
        setDescription(summary_.isEmpty() ? QStringLiteral("Completed") : summary_);
        setStatus(TraceStatus::Idle);
        setGlyph(TraceGlyph::CircleCheck);
        break;
    case ToolCallState::Error:
        setTitle(QStringLiteral("Failed %1").arg(base));
        setDescription(summary_.isEmpty() ? QStringLiteral("Error") : summary_);
        setStatus(TraceStatus::Error);
        setGlyph(TraceGlyph::Alert);
        break;
    case ToolCallState::ApprovalRequired:
        setTitle(QStringLiteral("Approval needed for %1").arg(base));
        setDescription(summary_.isEmpty() ? QStringLiteral("Awaiting Approval") : summary_);
        setStatus(TraceStatus::Pending);
        setGlyph(TraceGlyph::Shield);
        break;
    }
}

// ============================================================================
// 3. ChainOfThought
// ============================================================================

ChainOfThought::ChainOfThought(const QString& title, QWidget* parent)
    : TraceCollapsible(title, parent), stepsTrace_(new Trace(this)) {
    setGlyph(TraceGlyph::Layers);
    addContentWidget(*stepsTrace_);
}

int ChainOfThought::addStep(const QString& title, TraceStatus status,
                            const QString& description, TraceGlyph glyph,
                            const QString& badge) {
    auto* row = new QWidget(stepsTrace_);
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(6);
    auto* line = new TraceLine(title, row);
    const bool ownGlyph = glyph != TraceGlyph::None;
    line->setGlyph(ownGlyph ? glyph : workGlyph(status));
    line->setDescription(description);
    line->setStatus(status);
    rowLayout->addWidget(line, 0);
    if (!badge.isEmpty()) {
        auto* tag = new Badge(badge, row);
        tag->setVariant(Variant::Secondary);
        rowLayout->addWidget(tag, 0);
    }
    rowLayout->addStretch(1);
    stepsTrace_->addWidget(*row);
    steps_.append({line, ownGlyph});
    setDescription(QStringLiteral("%1 steps").arg(steps_.size()));
    return static_cast<int>(steps_.size()) - 1;
}

void ChainOfThought::setStepStatus(int index, TraceStatus status) {
    if (index < 0 || index >= steps_.size() || !steps_[index].line) return;
    if (!steps_[index].ownGlyph) steps_[index].line->setGlyph(workGlyph(status));
    steps_[index].line->setStatus(status);
}

// ============================================================================
// 4. AgentPlan
// ============================================================================

AgentPlan::AgentPlan(const QString& title, QWidget* parent)
    : TraceCollapsible(title, parent),
      planTitle_(title),
      descriptionLabel_(new QLabel(this)),
      stepsTrace_(new Trace(this)) {
    setGlyph(TraceGlyph::Route);
    descriptionLabel_->setTextFormat(Qt::PlainText);
    descriptionLabel_->setWordWrap(true);
    descriptionLabel_->setVisible(false);
    setMutedLabel(*descriptionLabel_, *this);
    addContentWidget(*descriptionLabel_);
    addContentWidget(*stepsTrace_);
}

void AgentPlan::setPlanTitle(const QString& title) {
    planTitle_ = title;
    refreshSummary();
}

void AgentPlan::setPlanDescription(const QString& description) {
    descriptionLabel_->setText(description);
    descriptionLabel_->setVisible(!description.isEmpty());
}

void AgentPlan::changeEvent(QEvent* event) {
    TraceCollapsible::changeEvent(event);
    if (isThemeChange(event)) setMutedLabel(*descriptionLabel_, *this);
}

int AgentPlan::addStep(const QString& title, TraceStatus status, const QString& description) {
    auto& line = stepsTrace_->addLine(title, status, todoGlyph(status), description);
    steps_.append({&line, status});
    refreshSummary();
    return static_cast<int>(steps_.size()) - 1;
}

void AgentPlan::setStepStatus(int index, TraceStatus status) {
    if (index < 0 || index >= steps_.size()) return;
    steps_[index].status = status;
    if (steps_[index].line) {
        steps_[index].line->setStatus(status);
        steps_[index].line->setGlyph(todoGlyph(status));
    }
    refreshSummary();
}

int AgentPlan::completedCount() const {
    return static_cast<int>(std::count_if(steps_.cbegin(), steps_.cend(), [](const Step& s) {
        return s.status == TraceStatus::Idle;
    }));
}

void AgentPlan::refreshSummary() {
    setTitle(planTitle_);
    if (!steps_.isEmpty())
        setDescription(QStringLiteral("%1 of %2 done").arg(completedCount()).arg(steps_.size()));
    const bool running = std::any_of(steps_.cbegin(), steps_.cend(), [](const Step& s) {
        return s.status == TraceStatus::Running;
    });
    const bool errored = std::any_of(steps_.cbegin(), steps_.cend(), [](const Step& s) {
        return s.status == TraceStatus::Error;
    });
    setStatus(errored ? TraceStatus::Error : (running ? TraceStatus::Running : TraceStatus::Idle));
}

// ============================================================================
// 5. AgentQueue
// ============================================================================

AgentQueue::AgentQueue(QWidget* parent) : Trace(parent) {
    const auto group = [this](TraceGlyph glyph) {
        auto& item = addCollapsible({}, TraceStatus::Idle, glyph);
        auto* lines = new Trace(&item);
        item.addContentWidget(*lines);
        item.setOpen(true);
        item.hide();
        return Group{&item, lines};
    };
    pending_ = group(TraceGlyph::ListTodo);
    completed_ = group(TraceGlyph::ListChecks);
}

int AgentQueue::addTodo(const QString& title, bool done, const QString& description) {
    const auto status = done ? TraceStatus::Idle : TraceStatus::Pending;
    // Waiting todos are drawn like finished ones, so only the icon tells them apart.
    todos_.append({&groupFor(status).lines->addLine(title, TraceStatus::Idle, todoGlyph(status), description), status});
    refreshGroups();
    return static_cast<int>(todos_.size()) - 1;
}

void AgentQueue::setTodoDone(int index, bool done) {
    setTodoStatus(index, done ? TraceStatus::Idle : TraceStatus::Pending);
}

void AgentQueue::setTodoStatus(int index, TraceStatus status) {
    if (index < 0 || index >= todos_.size()) return;
    auto& todo = todos_[index];
    auto& from = groupFor(todo.status);
    auto& to = groupFor(status);
    todo.status = status;
    todo.line->setStatus(status == TraceStatus::Pending ? TraceStatus::Idle : status);
    todo.line->setGlyph(todoGlyph(status));
    if (from.lines != to.lines) {
        // Each group keeps the order the todos were added in.
        const auto place = std::count_if(todos_.cbegin(), todos_.cbegin() + index, [&](const Todo& earlier) {
            return groupFor(earlier.status).lines == to.lines;
        });
        from.lines->content().removeWidget(todo.line);
        to.lines->content().insertWidget(static_cast<int>(place), todo.line);
        todo.line->show();
    }
    refreshGroups();
}

int AgentQueue::pendingCount() const { return static_cast<int>(todos_.size()) - completedCount(); }

int AgentQueue::completedCount() const {
    return static_cast<int>(std::count_if(todos_.cbegin(), todos_.cend(), [](const Todo& todo) {
        return todo.status == TraceStatus::Idle;
    }));
}

void AgentQueue::refreshGroups() {
    pending_.item->setTitle(QStringLiteral("%1 to do").arg(pendingCount()));
    pending_.item->setVisible(pendingCount() > 0);
    completed_.item->setTitle(QStringLiteral("%1 completed").arg(completedCount()));
    completed_.item->setVisible(completedCount() > 0);
}

// ============================================================================
// MessageQueue
// ============================================================================

namespace {
constexpr int rowHeight = 28;
}

MessageQueue::MessageQueue(QWidget* parent)
    : QFrame(parent),
      summary_(new QLabel(this)),
      resume_(new Button(QStringLiteral("Resume"), this)),
      scroll_(new ScrollArea(this)),
      list_(nullptr) {
    setFrameStyle(QFrame::NoFrame);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(QStringLiteral("Queued messages"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 6, 6, 6);
    layout->setSpacing(2);
    auto* head = new QHBoxLayout;
    setMutedLabel(*summary_, *this);
    summary_->setMinimumHeight(24);
    resume_->setVariant(Variant::Outline);
    resume_->setButtonSize(ButtonSize::Xs);
    resume_->setToolTip(QStringLiteral("Send the queued messages"));
    resume_->setFocusPolicy(Qt::TabFocus);
    connect(resume_, &QPushButton::clicked, this, &MessageQueue::resumeRequested);
    head->addWidget(summary_);
    head->addStretch(1);
    head->addWidget(resume_);
    layout->addLayout(head);

    auto* body = new QWidget;
    list_ = new QVBoxLayout(body);
    list_->setContentsMargins(0, 0, 0, 0);
    list_->setSpacing(0);
    scroll_->setWidget(body);
    scroll_->setWidgetResizable(true);
    scroll_->setFrameStyle(QFrame::NoFrame);
    scroll_->setFocusPolicy(Qt::NoFocus);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(scroll_);
    refresh();
}

void MessageQueue::append(const QueuedMessage& message) { insert(count(), message); }
void MessageQueue::prepend(const QueuedMessage& message) { insert(0, message); }

void MessageQueue::insert(int index, const QueuedMessage& message) {
    const auto line = message.text.isEmpty() ? message.attachments.join(QStringLiteral(", ")) : message.text.simplified();
    auto* row = new QWidget(list_->parentWidget());
    row->setFixedHeight(rowHeight);
    row->setToolTip(message.text);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    auto* text = new TraceTitle(line, row);
    text->setTextRole(Role::MutedForeground);
    layout->addWidget(text, 1);
    if (!message.attachments.isEmpty() && !message.text.isEmpty()) {
        const auto files = message.attachments.size();
        auto* badge = new Badge(files == 1 ? QStringLiteral("1 file") : QStringLiteral("%1 files").arg(files), row);
        badge->setVariant(Variant::Secondary);
        layout->addWidget(badge);
    }
    auto* send = new Button(sendLabel_, row);
    send->setVariant(Variant::Ghost);
    send->setButtonSize(ButtonSize::Xs);
    auto* edit = new Button({}, row);
    edit->setIcon(detail::traceGlyph(TraceGlyph::Pencil));
    edit->setToolTip(QStringLiteral("Edit"));
    edit->setAccessibleName(QStringLiteral("Edit: %1").arg(line));
    auto* remove = new Button({}, row);
    remove->setIcon(detail::traceGlyph(TraceGlyph::Trash));
    remove->setToolTip(QStringLiteral("Remove from queue"));
    remove->setAccessibleName(QStringLiteral("Remove from queue: %1").arg(line));
    for (auto* button : {edit, remove}) {
        button->setVariant(Variant::Ghost);
        button->setButtonSize(ButtonSize::IconXs);
    }
    layout->addWidget(send);
    layout->addWidget(edit);
    layout->addWidget(remove);
    // A click leaves the keyboard where it was, not on the next message's button.
    for (auto* button : {send, edit, remove}) button->setFocusPolicy(Qt::TabFocus);
    connect(send, &QPushButton::clicked, this, [this, row] { emit sendRequested(indexOf(row)); });
    connect(edit, &QPushButton::clicked, this, [this, row] { emit editRequested(indexOf(row)); });
    connect(remove, &QPushButton::clicked, this, [this, row, line] {
        take(indexOf(row));
        // The queue itself hides with its last message.
        detail::announce(*window(), QStringLiteral("Removed from queue: %1").arg(line));
    });
    list_->insertWidget(index, row);
    row->show();
    rows_.insert(index, {message, row, send, edit, remove});
    detail::tabInLayoutOrder(*this);
    refresh();
    emit messagesChanged();
}

QueuedMessage MessageQueue::take(int index) {
    const auto row = rows_.takeAt(index);
    // One of the row's own buttons may be asking. Hiding it would leave the keyboard on
    // whatever comes next, which is the button that sends the following message.
    if (const auto* held = window()->focusWidget(); held && row.widget->isAncestorOf(held) && !rows_.isEmpty()) {
        const auto& next = rows_.at(std::min(index, count() - 1));
        (held == row.send ? next.send : held == row.edit ? next.edit : next.remove)->setFocus();
    }
    row.widget->hide();
    list_->removeWidget(row.widget);
    row.widget->deleteLater();
    refresh();
    emit messagesChanged();
    return row.message;
}

QList<QueuedMessage> MessageQueue::messages() const {
    QList<QueuedMessage> out;
    for (const auto& row : rows_) out.append(row.message);
    return out;
}

int MessageQueue::indexOf(const QWidget* row) const {
    return static_cast<int>(std::ranges::find(rows_, row, &Row::widget) - rows_.begin());
}

QStringList MessageQueue::texts() const {
    QStringList out;
    for (const auto& row : rows_) out.append(row.message.text);
    return out;
}

void MessageQueue::setPaused(bool paused) {
    paused_ = paused;
    refresh();
}

void MessageQueue::setSendAction(const QString& label, const QString& tip) {
    sendLabel_ = label;
    sendTip_ = tip;
    refresh();
}

void MessageQueue::setAttached(bool attached) {
    attached_ = attached;
    update();
}

void MessageQueue::refresh() {
    summary_->setText(paused_ ? QStringLiteral("%1 queued, paused").arg(count()) : QStringLiteral("%1 queued").arg(count()));
    resume_->setVisible(paused_);
    for (const auto& row : rows_) {
        row.send->setText(sendLabel_);
        row.send->setToolTip(sendTip_);
        row.send->setAccessibleName(QStringLiteral("%1: %2").arg(sendLabel_, row.message.text.simplified()));
    }
    scroll_->setFixedHeight(std::min(count(), 4) * rowHeight);
    setVisible(!rows_.isEmpty());
}

void MessageQueue::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    // The bottom corners and border fall outside the widget when it is joined to the one below.
    const auto corner = radius(*this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, attached_ ? corner + 2 : -0.5), corner,
            colour(*this, Role::Background), colour(*this, attached_ ? Role::Input : Role::Border));
}

// ============================================================================
// 6. AgentTask
// ============================================================================

AgentTask::AgentTask(const QString& title, QWidget* parent)
    : TraceCollapsible(title, parent), trace_(new Trace(this)) {
    setGlyph(TraceGlyph::Circle);
    addContentWidget(*trace_);
}

void AgentTask::setTaskTitle(const QString& title) { setTitle(title); }

int AgentTask::addStep(const QString& title, TraceStatus status, const QString& detail) {
    auto& line = trace_->addLine(title, status, workGlyph(status), detail);
    steps_.append(&line);
    refreshStatus();
    return static_cast<int>(steps_.size()) - 1;
}

void AgentTask::setStepStatus(int index, TraceStatus status) {
    if (index < 0 || index >= steps_.size() || !steps_[index]) return;
    steps_[index]->setStatus(status);
    steps_[index]->setGlyph(workGlyph(status));
    refreshStatus();
}

void AgentTask::refreshStatus() {
    const auto any = [this](TraceStatus status) {
        return std::any_of(steps_.cbegin(), steps_.cend(), [status](const auto& step) {
            return step && step->status() == status;
        });
    };
    const auto status = any(TraceStatus::Error)     ? TraceStatus::Error
                        : any(TraceStatus::Running) ? TraceStatus::Running
                        : any(TraceStatus::Pending) ? TraceStatus::Pending
                                                    : TraceStatus::Idle;
    // The task itself is never faded: only a step can still be waiting.
    setStatus(status == TraceStatus::Pending ? TraceStatus::Idle : status);
    setGlyph(workGlyph(status));
}

// ============================================================================
// 7. Subagent
// ============================================================================

Subagent::Subagent(const QString& agentName, QWidget* parent)
    : TraceCollapsible(agentName, parent),
      agentName_(agentName),
      stepsTrace_(new Trace(this)),
      resultLabel_(new QLabel(this)) {
    setGlyph(TraceGlyph::Bot);
    resultLabel_->setTextFormat(Qt::PlainText);
    resultLabel_->setWordWrap(true);
    resultLabel_->setVisible(false);
    setMutedLabel(*resultLabel_, *this);
    addContentWidget(*stepsTrace_);
    addContentWidget(*resultLabel_);
}

void Subagent::setAgentName(const QString& name) {
    agentName_ = name;
    setTitle(roleBadge_.isEmpty() ? agentName_ : QStringLiteral("%1 · %2").arg(agentName_, roleBadge_));
}

void Subagent::setRoleBadge(const QString& badge) {
    roleBadge_ = badge;
    setTitle(roleBadge_.isEmpty() ? agentName_ : QStringLiteral("%1 · %2").arg(agentName_, roleBadge_));
}

void Subagent::setState(TraceStatus status) {
    setStatus(status);
    setDescription(statusLabel(status));
}

int Subagent::addStep(const QString& title, TraceStatus status, const QString& detail) {
    auto& line = stepsTrace_->addLine(title, status,
                                      workGlyph(status), detail);
    Q_UNUSED(line);
    return stepsTrace_->content().count() - 1;
}

void Subagent::setResult(const QString& result) {
    resultLabel_->setText(result);
    resultLabel_->setVisible(!result.isEmpty());
}

void Subagent::changeEvent(QEvent* event) {
    TraceCollapsible::changeEvent(event);
    if (isThemeChange(event)) setMutedLabel(*resultLabel_, *this);
}

// ============================================================================
// 8. Sources
// ============================================================================

Sources::Sources(QWidget* parent)
    : TraceCollapsible(QStringLiteral("Sources"), parent), trace_(new Trace(this)) {
    setGlyph(TraceGlyph::Globe);
    addContentWidget(*trace_);
    connect(trace_, &Trace::linkActivated, this, &Sources::sourceActivated);
    updateTitle();
}

void Sources::addSource(const QString& title, const QUrl& url) {
    (void)trace_->addLink(title.isEmpty() ? hostnameOf(url) : title, url, TraceGlyph::None);
    ++count_;
    updateTitle();
}

void Sources::updateTitle() {
    setTitle(count_ == 1 ? QStringLiteral("Used 1 source")
                         : QStringLiteral("Used %1 sources").arg(count_));
}

// ============================================================================
// 9. TerminalOutput
// ============================================================================

TerminalOutput::TerminalOutput(const QString& command, QWidget* parent)
    : TraceCollapsible(command.isEmpty() ? QStringLiteral("Terminal") : command, parent),
      command_(command),
      block_(new CodeBlock(this)) {
    setGlyph(TraceGlyph::Terminal);
    block_->setBlockSize(CodeBlockSize::Sm);
    // terminal.tsx renders output through Ansi with no syntax highlighting
    // at all (colour comes only from literal ANSI escapes in the data, if
    // any); "bash" here was wrong -- it was highlighting a program's literal
    // stdout/stderr as if it were shell *source*, so plain output like a
    // test runner's "Test #1: foo ... Passed" came out with keyword
    // colouring on "Test" and the "..." run treated as a comment.
    block_->setLanguage(QStringLiteral("text"));
    block_->setMaxContentHeight(256);
    addContentWidget(*block_);
    updateHeader();
}

void TerminalOutput::setCommand(const QString& command) {
    command_ = command;
    updateHeader();
}

void TerminalOutput::setOutput(const QString& output) {
    block_->setCode(output, QStringLiteral("text"));
    updateOpen();
}

void TerminalOutput::appendOutput(const QString& chunk) { setOutput(output() + chunk); }

void TerminalOutput::setRunning(bool running) {
    running_ = running;
    if (running) hasExitCode_ = false;
    updateHeader();
    updateOpen();
}

/// Open while the command runs and has printed something.
void TerminalOutput::updateOpen() { followOpen(running_ && !output().isEmpty()); }

void TerminalOutput::setExitCode(int exitCode) {
    running_ = false;
    hasExitCode_ = true;
    exitCode_ = exitCode;
    block_->setVariant(exitCode == 0 ? CodeBlockVariant::Default : CodeBlockVariant::Destructive);
    updateHeader();
    updateOpen();
}

void TerminalOutput::updateHeader() {
    const auto cmd = command_.isEmpty() ? QStringLiteral("command") : command_;
    if (running_) {
        setTitle(QStringLiteral("Running %1").arg(cmd));
        setDescription({});
        setStatus(TraceStatus::Running);
    } else if (hasExitCode_ && exitCode_ != 0) {
        setTitle(QStringLiteral("%1 exited with code %2").arg(cmd).arg(exitCode_));
        setStatus(TraceStatus::Error);
    } else if (hasExitCode_) {
        setTitle(QStringLiteral("Ran %1").arg(cmd));
        setStatus(TraceStatus::Idle);
    } else {
        setTitle(cmd);
        setDescription({});
        setStatus(TraceStatus::Idle);
    }
}

// ============================================================================
// 10. StackTrace
// ============================================================================

namespace {
/// Lines of code on the muted fill, on one line each. Long ones scroll sideways.
class MutedLines final : public QScrollArea {
public:
    explicit MutedLines(QWidget* parent) : QScrollArea(parent), lines_(new QLabel) {
        setFrameShape(QFrame::NoFrame);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        lines_->setTextFormat(Qt::PlainText);
        lines_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lines_->setContentsMargins(12, 12, 12, 12);
        QFont mono(detail::inlineCodeFontFamily());
        mono.setPixelSize(detail::inlineCodeFontPixels(12));
        lines_->setProperty("werkCodeFont", true);
        lines_->setFont(mono);
        setMutedLabel(*lines_, *this);
        setWidget(lines_);
        setWidgetResizable(true);
        viewport()->setAutoFillBackground(false);
        lines_->setAutoFillBackground(false);
    }
    [[nodiscard]] QLabel& lines() { return *lines_; }
    QSize sizeHint() const override {
        const auto text = lines_->sizeHint();
        const bool scrolls = text.width() > width();
        return {text.width(), text.height() + (scrolls ? horizontalScrollBar()->sizeHint().height() : 0)};
    }
    QSize minimumSizeHint() const override { return {60, sizeHint().height()}; }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        updateGeometry(); // the scroll bar comes and goes with the width
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(viewport());
        rounded(painter, QRectF(viewport()->rect()), radius(*this), colour(*this, Role::Muted));
    }

private:
    QLabel* lines_;
};

QString frameLocation(const StackFrame& frame) {
    return frame.line > 0 ? QStringLiteral("%1:%2").arg(frame.file).arg(frame.line) : frame.file;
}
} // namespace

StackTrace::StackTrace(QWidget* parent)
    : TraceCollapsible(QStringLiteral("Failed"), parent),
      messageLabel_(new QLabel(this)),
      framesTrace_(new Trace(this)),
      internal_(new TraceCollapsible({}, this)) {
    setGlyph(TraceGlyph::Terminal);
    setStatus(TraceStatus::Error);
    styleMessage();
    messageLabel_->setTextFormat(Qt::PlainText);
    messageLabel_->setWordWrap(true);
    messageLabel_->setVisible(false);
    auto* internalBox = new MutedLines(internal_);
    internalLines_ = &internalBox->lines();
    internal_->setGlyph(TraceGlyph::Layers);
    internal_->addContentWidget(*internalBox);
    internal_->setVisible(false);
    addContentWidget(*messageLabel_);
    addContentWidget(*framesTrace_);
    addContentWidget(*internal_);
    setOpen(true);
}

void StackTrace::setError(const QString& type, const QString& message) {
    const auto error = type.isEmpty() ? message
                       : message.isEmpty() ? type
                                           : QStringLiteral("%1: %2").arg(type, message);
    setTitle(QStringLiteral("Failed: %1").arg(error));
    messageLabel_->setText(error);
    messageLabel_->setVisible(!error.isEmpty());
}

void StackTrace::styleMessage() {
    QFont mono(detail::inlineCodeFontFamily());
    mono.setPixelSize(12);
    messageLabel_->setFont(mono);
    detail::keepColour(*messageLabel_, *this, QPalette::WindowText,
                       [](const QWidget& w) { return colour(w, Role::Destructive); });
}

void StackTrace::changeEvent(QEvent* event) {
    TraceCollapsible::changeEvent(event);
    if (isThemeChange(event)) styleMessage();
}

void StackTrace::addFrame(const StackFrame& frame) {
    frames_.append(frame);
    rebuildFrames();
}

void StackTrace::rebuildFrames() {
    while (auto* item = framesTrace_->content().takeAt(0)) {
        if (auto* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    QStringList internalLines;
    for (const auto& frame : frames_) {
        const auto name = frame.function.isEmpty() ? QStringLiteral("<anonymous>") : frame.function;
        const auto location = frameLocation(frame);
        if (frame.internal) {
            const auto column = frame.column > 0 ? QStringLiteral(":%1").arg(frame.column) : QString();
            internalLines.append(QStringLiteral("at %1 (%2%3)").arg(name, location, column));
            continue;
        }
        auto* line = new TraceLine(QStringLiteral("%1 in %2").arg(name, location));
        line->setGlyph(TraceGlyph::FileCode);
        connect(&framesTrace_->addButton(*line), &QAbstractButton::clicked, this,
                [this, frame] { emit frameActivated(frame); });
    }
    framesTrace_->setVisible(internalLines.size() < frames_.size());
    internalLines_->setText(internalLines.join(QLatin1Char('\n')));
    internal_->setTitle(internalLines.size() == 1 ? QStringLiteral("1 framework frame")
                                                  : QStringLiteral("%1 framework frames").arg(internalLines.size()));
    internal_->setVisible(!internalLines.isEmpty());
}

// ============================================================================
// 11. TestResults
// ============================================================================

namespace {
QString testCounts(int total, int failed, int skipped) {
    auto text = total == 1 ? QStringLiteral("1 test") : QStringLiteral("%1 tests").arg(total);
    if (failed > 0) text += QStringLiteral(", %1 failed").arg(failed);
    if (skipped > 0) text += QStringLiteral(", %1 skipped").arg(skipped);
    return text;
}
} // namespace

TestResults::TestResults(QWidget* parent)
    : TraceCollapsible(QStringLiteral("Test results"), parent),
      suitesTrace_(new Trace(this)) {
    setGlyph(TraceGlyph::Flask);
    addContentWidget(*suitesTrace_);
}

int TestResults::addSuite(const QString& name) {
    suites_.append({&suitesTrace_->addCollapsible(name, TraceStatus::Idle, TraceGlyph::FileCode), name});
    return static_cast<int>(suites_.size()) - 1;
}

void TestResults::addTest(int suiteIndex, const QString& name, TestStatus status,
                          const QString& duration, const QString& failureOutput) {
    if (suiteIndex < 0 || suiteIndex >= suites_.size() || !suites_[suiteIndex].item) return;
    auto& suite = suites_[suiteIndex];
    const auto failed = status == TestStatus::Failed;
    const auto skipped = status == TestStatus::Skipped;
    ++suite.total;
    if (failed) { ++failed_; ++suite.failed; }
    else if (skipped) { ++skipped_; ++suite.skipped; }
    else ++passed_;

    if (failed && !failureOutput.isEmpty()) {
        auto* row = new TraceCollapsible(name, suite.item);
        row->setGlyph(TraceGlyph::Cross);
        row->setStatus(TraceStatus::Error);
        row->setDescription(duration);
        auto* block = new CodeBlock(row);
        block->setBlockSize(CodeBlockSize::Sm);
        block->setWordWrap(true);
        block->setMaxContentHeight(256);
        block->setCode(failureOutput, QStringLiteral("text"));
        row->addContentWidget(*block);
        row->setOpen(true);
        suite.item->addContentWidget(*row);
    } else {
        auto* line = new TraceLine(skipped ? QStringLiteral("Skipped %1").arg(name) : name, suite.item);
        line->setGlyph(failed ? TraceGlyph::Cross : skipped ? TraceGlyph::CircleDashed : TraceGlyph::Check);
        line->setStatus(failed ? TraceStatus::Error : TraceStatus::Idle);
        line->setDescription(duration);
        suite.item->addContentWidget(*line);
    }

    suite.item->setTitle(suite.name + QStringLiteral(", ")
                         + testCounts(suite.total, suite.failed, suite.skipped));
    setTitle(QStringLiteral("Ran ") + testCounts(passed_ + failed_ + skipped_, failed_, skipped_));
    // The first failure opens the way to itself. After that it stays as the person leaves it.
    if (failed && suite.failed == 1) {
        suite.item->setStatus(TraceStatus::Error);
        suite.item->setOpen(true);
    }
    if (failed && failed_ == 1) {
        setStatus(TraceStatus::Error);
        setOpen(true);
    }
}

// ============================================================================
// 12. Confirmation
// ============================================================================

Confirmation::Confirmation(QWidget* parent)
    : QFrame(parent),
      layout_(new QVBoxLayout(this)),
      title_(new QLabel(QStringLiteral("Approve tool call?"), this)),
      description_(new QLabel(this)),
      preview_(new CodeBlock(this)),
      actionsHost_(new QWidget(this)),
      denyButton_(new Button(QStringLiteral("Deny"), actionsHost_)),
      approveButton_(new Button(QStringLiteral("Approve"), actionsHost_)),
      statusBadge_(new Badge(QString{}, this)) {
    setFrameStyle(QFrame::NoFrame);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(title_->text());
    layout_->setContentsMargins(16, 14, 16, 14);
    layout_->setSpacing(10);

    auto* head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    auto tf = title_->font();
    tf.setWeight(QFont::Medium);
    title_->setFont(tf);
    title_->setTextFormat(Qt::PlainText);
    head->addWidget(title_, 1);
    head->addWidget(statusBadge_, 0);
    layout_->addLayout(head);

    description_->setTextFormat(Qt::PlainText);
    description_->setWordWrap(true);
    description_->setVisible(false);
    setMutedLabel(*description_, *this);
    layout_->addWidget(description_);

    preview_->setBlockSize(CodeBlockSize::Sm);
    preview_->setLanguage(QStringLiteral("bash"));
    preview_->setVisible(false);
    layout_->addWidget(preview_);

    auto* actions = new QHBoxLayout(actionsHost_);
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    actions->addStretch();
    denyButton_->setVariant(Variant::Outline);
    denyButton_->setButtonSize(ButtonSize::Sm);
    approveButton_->setVariant(Variant::Default);
    approveButton_->setButtonSize(ButtonSize::Sm);
    actions->addWidget(denyButton_);
    actions->addWidget(approveButton_);
    layout_->addWidget(actionsHost_);

    connect(denyButton_, &QPushButton::clicked, this, [this] {
        setState(ConfirmationState::Denied);
        emit denied();
    });
    connect(approveButton_, &QPushButton::clicked, this, [this] {
        setState(ConfirmationState::Approved);
        emit approved();
    });
    updateStateUi();
}

void Confirmation::setTitle(const QString& title) {
    title_->setText(title);
    setAccessibleName(title);
}

void Confirmation::setDescription(const QString& description) {
    description_->setText(description);
    description_->setVisible(!description.isEmpty());
}

void Confirmation::setCommandPreview(const QString& command) {
    preview_->setCode(command, QStringLiteral("bash"));
    preview_->setVisible(!command.isEmpty());
}

void Confirmation::setState(ConfirmationState state) {
    if (state_ == state) return;
    state_ = state;
    updateStateUi();
    detail::announce(*this, statusBadge_->text());
}

void Confirmation::showEvent(QShowEvent* event) {
    QFrame::showEvent(event);
    if (event->spontaneous() || state_ != ConfirmationState::Pending || !detail::appearsLate(*this)) return;
    QStringList parts{title_->text(), description_->text()};
    parts.removeAll(QString());
    detail::announce(*this, parts.join(u' '), true);
}

void Confirmation::updateStateUi() {
    switch (state_) {
    case ConfirmationState::Pending:
        statusBadge_->setText(QStringLiteral("Approval required"));
        statusBadge_->setVariant(Variant::Secondary);
        actionsHost_->setVisible(true);
        break;
    case ConfirmationState::Approved:
        statusBadge_->setText(QStringLiteral("Approved"));
        statusBadge_->setVariant(Variant::Default);
        actionsHost_->setVisible(false);
        break;
    case ConfirmationState::Denied:
        statusBadge_->setText(QStringLiteral("Denied"));
        statusBadge_->setVariant(Variant::Destructive);
        actionsHost_->setVisible(false);
        break;
    }
    update();
}

void Confirmation::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        setMutedLabel(*description_, *this);
        update();
    }
}

void Confirmation::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

// ============================================================================
// 13. ContextUsage
// ============================================================================

ContextUsage::ContextUsage(QWidget* parent)
    : QWidget(parent),
      trigger_(new Button(QStringLiteral("0% context"), this)),
      card_(new HoverCard(this)),
      totalLabel_(new QLabel(card_)),
      bar_(new Progress(card_)),
      inputValue_(new QLabel(card_)),
      outputValue_(new QLabel(card_)),
      reasoningValue_(new QLabel(card_)) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    trigger_->setVariant(Variant::Outline);
    trigger_->setButtonSize(ButtonSize::Sm);
    lay->addWidget(trigger_);

    card_->setContentWidth(240);
    card_->setOpenDelay(10);
    card_->setCloseDelay(100);
    auto* head = new QHBoxLayout;
    auto* label = new QLabel(QStringLiteral("Context"), card_);
    auto lf = label->font();
    lf.setWeight(QFont::Medium);
    label->setFont(lf);
    head->addWidget(label);
    head->addStretch();
    setMutedLabel(*totalLabel_, *this);
    head->addWidget(totalLabel_);
    card_->content().addLayout(head);

    bar_->setRange(0, 100);
    bar_->setAccessibleName(QStringLiteral("Context used"));
    card_->content().addWidget(bar_);

    const auto addRow = [this](const QString& name, QLabel* val) {
        auto* row = new QHBoxLayout;
        auto* key = new QLabel(name, card_);
        setMutedLabel(*key, *this);
        row->addWidget(key);
        row->addStretch();
        row->addWidget(val);
        card_->content().addLayout(row);
    };
    addRow(QStringLiteral("Input"), inputValue_);
    addRow(QStringLiteral("Output"), outputValue_);
    addRow(QStringLiteral("Reasoning"), reasoningValue_);

    card_->attach(*trigger_);
    refresh();
}

void ContextUsage::setUsage(int inputTokens, int outputTokens, int reasoningTokens, int limitTokens) {
    input_ = std::max(0, inputTokens);
    output_ = std::max(0, outputTokens);
    reasoning_ = std::max(0, reasoningTokens);
    limit_ = std::max(1, limitTokens);
    refresh();
}

int ContextUsage::percent() const noexcept {
    if (limit_ <= 0) return 0;
    const double ratio = static_cast<double>(usedTokens()) / static_cast<double>(limit_);
    return std::clamp(static_cast<int>(std::lround(ratio * 100.0)), 0, 100);
}

QString ContextUsage::formatTokens(int value) {
    if (value < 1000) return QString::number(value);
    auto formatted = QString::number(static_cast<double>(value) / 1000.0, 'f', 1);
    if (formatted.endsWith(QStringLiteral(".0"))) formatted.chop(2);
    return formatted + QLatin1Char('k');
}

void ContextUsage::refresh() {
    const int pct = percent();
    trigger_->setText(QStringLiteral("%1% context").arg(pct));
    totalLabel_->setText(QStringLiteral("%1 / %2").arg(formatTokens(usedTokens()), formatTokens(limit_)));
    bar_->setValue(pct);
    inputValue_->setText(formatTokens(input_));
    outputValue_->setText(formatTokens(output_));
    reasoningValue_->setText(formatTokens(reasoning_));
}

void ContextUsage::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (isThemeChange(event)) setMutedLabel(*totalLabel_, *this);
}

// ============================================================================
// 14. Checkpoint
// ============================================================================

Checkpoint::Checkpoint(const QString& label, QWidget* parent)
    : QFrame(parent),
      before_(new QFrame(this)),
      after_(new QFrame(this)),
      statusIcon_(new QLabel(this)),
      label_(new QLabel(label, this)),
      restore_(new Button(QStringLiteral("Restore"), this)) {
    setFrameStyle(QFrame::NoFrame);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 4, 0, 4);
    row->setSpacing(8);
    before_->setFrameShape(QFrame::HLine);
    after_->setFrameShape(QFrame::HLine);
    before_->setFixedHeight(1);
    after_->setFixedHeight(1);
    label_->setTextFormat(Qt::PlainText);
    restore_->setVariant(Variant::Ghost);
    restore_->setButtonSize(ButtonSize::Xs);
    statusIcon_->setFixedSize(14, 14);
    statusIcon_->hide();
    row->addWidget(before_, 1);
    row->addWidget(statusIcon_, 0, Qt::AlignVCenter);
    row->addWidget(label_, 0);
    row->addWidget(restore_, 0);
    row->addWidget(after_, 1);
    connect(restore_, &QPushButton::clicked, this, &Checkpoint::restoreRequested);
    refreshStyle();
}

void Checkpoint::setLabel(const QString& label) { label_->setText(label); }
void Checkpoint::setRestoreEnabled(bool enabled) { restore_->setEnabled(enabled); }

void Checkpoint::setStatusOnly(bool statusOnly) {
    restore_->setVisible(!statusOnly);
    label_->setAlignment(statusOnly ? Qt::AlignCenter : Qt::AlignLeft | Qt::AlignVCenter);
    label_->setWordWrap(statusOnly);
    before_->setMinimumWidth(statusOnly ? 16 : 0);
    after_->setMinimumWidth(statusOnly ? 16 : 0);
    statusIcon_->setVisible(statusOnly);
    refreshStyle();
}

void Checkpoint::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshStyle();
}

void Checkpoint::refreshStyle() {
    const bool status = !statusIcon_->isHidden();
    if (status) {
        detail::keepColour(*label_, *this, QPalette::WindowText, [](const QWidget& w) {
            return withAlpha(colour(w, Role::MutedForeground), .76);
        });
        const auto icon = werkIcon("retry", withAlpha(colour(*this, Role::MutedForeground), .76));
        statusIcon_->setPixmap(icon.pixmap(statusIcon_->size(), devicePixelRatioF()));
    } else setMutedLabel(*label_, *this);
    const auto rule = status ? withAlpha(colour(*this, Role::MutedForeground), .24) : colour(*this, Role::Border);
    const auto sheet = QStringLiteral("background:%1; border:0;").arg(rule.name(QColor::HexArgb));
    before_->setStyleSheet(sheet);
    after_->setStyleSheet(sheet);
}

// ============================================================================
// 15. PromptInput
// ============================================================================

PromptInput::PromptInput(QWidget* parent)
    : QFrame(parent),
      layout_(new QVBoxLayout(this)),
      attachmentsHost_(new QWidget(this)),
      attachmentsLayout_(new QHBoxLayout(attachmentsHost_)),
      input_(new Textarea(this)),
      toolbar_(new QHBoxLayout),
      attachButton_(new Button(QStringLiteral("+"), this)),
      queueButton_(new Button(QStringLiteral("Queue"), this)),
      sendButton_(new Button(QStringLiteral("Send"), this)) {
    setFrameStyle(QFrame::NoFrame);
    updateSurfaceMargins();
    layout_->setSpacing(6);

    attachmentsLayout_->setContentsMargins(0, 0, 0, 0);
    attachmentsLayout_->setSpacing(6);
    attachmentsLayout_->addStretch();
    attachmentsHost_->setVisible(false);
    layout_->addWidget(attachmentsHost_);

    input_->setProperty("shadcnEmbedded", true);
    input_->setAccessibleName(tr("Message"));
    input_->viewport()->setAutoFillBackground(false);
    // Starts at one line and grows with its content, up to a cap -- matching
    // upstream's auto-sizing textarea instead of always reserving ~6 lines.
    // Upstream (prompt-input.tsx): "max-h-48 min-h-16" -> 192px / 64px at a
    // 16px root font.
    input_->setMinimumHeight(64);
    input_->setMaximumHeight(192);
    input_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    input_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    input_->setFrameStyle(QFrame::NoFrame);
    input_->installEventFilter(this);
    layout_->addWidget(input_);
    connect(input_->document(), &QTextDocument::contentsChanged, this, &PromptInput::updateInputHeight);

    toolbar_->setContentsMargins(0, 0, 0, 0);
    toolbar_->setSpacing(6);
    attachButton_->setVariant(Variant::Outline);
    attachButton_->setButtonSize(ButtonSize::IconSm);
    attachButton_->setAccessibleName(QStringLiteral("Attach file"));
    sendButton_->setVariant(Variant::Default);
    sendButton_->setButtonSize(ButtonSize::Sm);
    sendButton_->setAccessibleName(QStringLiteral("Send message"));
    toolbar_->addWidget(attachButton_);
    toolbar_->addStretch();
    toolbar_->addWidget(queueButton_);
    toolbar_->addWidget(sendButton_);
    layout_->addLayout(toolbar_);
    queueButton_->setVariant(Variant::Outline);
    queueButton_->setButtonSize(ButtonSize::Sm);
    queueButton_->setAccessibleName(QStringLiteral("Queue message"));
    queueButton_->setToolTip(QStringLiteral("Send this when the agent has finished"));
    connect(queueButton_, &QPushButton::clicked, this, [this] {
        submitCurrent();
        input_->setFocus();  // the button hides, and Stop is next to it
    });

    connect(input_, &QPlainTextEdit::textChanged, this, [this] {
        // Typing into a recalled message makes it the new draft, not an edit of history.
        historyIndex_ = -1;
        draft_.clear();
        updateSendButton();
    });
    connect(attachButton_, &QPushButton::clicked, this, &PromptInput::attachRequested);
    connect(sendButton_, &QPushButton::clicked, this, [this] {
        if (busy_) emit stopRequested();
        else submitCurrent();
    });
    updateSendButton();
    updateInputHeight();
}

void PromptInput::updateInputHeight() {
    // QPlainTextEdit's document layout is lazy about laying out blocks outside
    // the viewport, so document()->size() does not reliably report wrapped
    // content height here. Estimate visual line count directly instead.
    const auto fm = input_->fontMetrics();
    const int viewportWidth = std::max(1, input_->viewport()->width());
    int visualLines = 0;
    for (auto block = input_->document()->begin(); block.isValid(); block = block.next()) {
        // Shift+Enter inserts a soft line break (U+2028) within the same
        // block rather than starting a new one, so split on it too.
        const QStringList subLines = block.text().split(QChar(0x2028));
        for (const auto& sub : subLines) {
            if (sub.isEmpty()) {
                visualLines += 1;
                continue;
            }
            const int textWidth = fm.horizontalAdvance(sub);
            visualLines += std::max(1, (textWidth + viewportWidth - 1) / viewportWidth);
        }
    }
    visualLines = std::max(1, visualLines);
    const int frame = 2 * input_->frameWidth();
    const auto margins = input_->contentsMargins();
    const int target = visualLines * fm.lineSpacing() + frame + margins.top() + margins.bottom() + 12;
    input_->setFixedHeight(std::clamp(target, 64, 192));
}

void PromptInput::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    updateInputHeight();
}

void PromptInput::setPlaceholder(const QString& text) {
    placeholder_ = text;
    updateSendButton();
}
QString PromptInput::text() const { return input_->toPlainText(); }
void PromptInput::setText(const QString& text) { input_->setPlainText(text); }

void PromptInput::setHistoryLimit(int limit) {
    historyLimit_ = std::max(0, limit);
    if (history_.size() > historyLimit_) history_ = history_.last(historyLimit_);
    historyIndex_ = -1;
    draft_.clear();
}

void PromptInput::setHistory(const QStringList& messages) {
    if (!historyLimit_ && !messages.isEmpty()) historyLimit_ = 100;
    history_ = messages.size() > historyLimit_ ? messages.last(historyLimit_) : messages;
    historyIndex_ = -1;
    draft_.clear();
}

bool PromptInput::recall(int direction) {
    if (history_.isEmpty() || input_->isReadOnly()) return false;
    auto cursor = input_->textCursor();
    // Let the editor handle selection and movement within multi-line messages.
    if (cursor.hasSelection() || cursor.movePosition(direction < 0 ? QTextCursor::Up : QTextCursor::Down))
        return false;
    const int count = static_cast<int>(history_.size());
    const int next = (historyIndex_ < 0 ? count : historyIndex_) + direction;
    if (next < 0 || next > count) return false;
    const auto draft = historyIndex_ < 0 ? text() : draft_;
    setText(next == count ? draft : history_.at(next));
    input_->moveCursor(QTextCursor::End);
    if (next != count) {
        draft_ = draft;
        historyIndex_ = next;
    }
    return true;
}

void PromptInput::setBusy(bool busy) {
    if (busy_ == busy) return;
    busy_ = busy;
    updateSendButton();
}

void PromptInput::setQueueing(bool queueing) {
    queueing_ = queueing;
    updateSendButton();
}

void PromptInput::addAttachment(const QString& title, const QString& description) {
    auto* chip = new Badge(description.isEmpty() ? title : QStringLiteral("%1 (%2)").arg(title, description),
                           attachmentsHost_);
    chip->setVariant(Variant::Secondary);
    addAttachmentWidget(title, *chip);
}

void PromptInput::addAttachmentWidget(const QString& title, QWidget& chip) {
    attachments_.append(title);
    attachmentsLayout_->insertWidget(attachmentsLayout_->count() - 1, &chip);
    attachmentsHost_->setVisible(true);
    updateSendButton();
}

void PromptInput::removeAttachment(const QString& title) {
    const auto index = attachments_.indexOf(title);
    if (index < 0) return;
    attachments_.removeAt(index);
    auto* item = attachmentsLayout_->takeAt(static_cast<int>(index));
    item->widget()->hide();
    item->widget()->deleteLater();
    delete item;
    attachmentsHost_->setVisible(!attachments_.isEmpty());
    updateSendButton();
}

void PromptInput::clearAttachments() {
    attachments_.clear();
    while (attachmentsLayout_->count() > 1) {
        if (auto* item = attachmentsLayout_->takeAt(0)) {
            if (auto* w = item->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete item;
        }
    }
    attachmentsHost_->setVisible(false);
    updateSendButton();
}

void PromptInput::addToolbarWidget(QWidget& widget) {
    const int insertAt = std::max(1, toolbar_->count() - 2);
    toolbar_->insertWidget(insertAt, &widget);
}

void PromptInput::submitCurrent(bool now) {
    const auto msg = input_->toPlainText().trimmed();
    if (msg.isEmpty() && attachments_.isEmpty()) return;
    const auto files = attachments_;
    if (historyLimit_ && !msg.isEmpty() && (history_.isEmpty() || history_.last() != msg)) {
        if (history_.size() == historyLimit_) history_.removeFirst();
        history_.append(msg);
    }
    input_->clear();
    clearAttachments();
    if (!busy_) emit submitted(msg, files);
    else if (now) emit sendNowRequested(msg, files);
    else emit queued(msg, files);
}

void PromptInput::updateSendButton() {
    const bool empty = input_->toPlainText().trimmed().isEmpty() && attachments_.isEmpty();
    queueButton_->setVisible(busy_ && queueing_ && !empty);
    input_->setPlaceholderText(busy_ && queueing_ ? QStringLiteral("Queue a message, or press %1 to send it now")
                                                        .arg(QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText))
                                                  : placeholder_);
    if (busy_) {
        sendButton_->setText(QStringLiteral("Stop"));
        sendButton_->setEnabled(true);
        sendButton_->setAccessibleName(QStringLiteral("Stop response"));
    } else {
        sendButton_->setText(QStringLiteral("Send"));
        sendButton_->setEnabled(!empty);
        sendButton_->setAccessibleName(QStringLiteral("Send message"));
    }
}

bool PromptInput::eventFilter(QObject* watched, QEvent* event) {
    if (watched == input_ && event->type() == QEvent::FontChange) updateInputHeight();
    if (watched == input_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->modifiers() == Qt::NoModifier &&
            (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down) &&
            recall(key->key() == Qt::Key_Up ? -1 : 1))
            return true;
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
            !(key->modifiers() & Qt::ShiftModifier)) {
            // Deliberate divergence from prompt-input.tsx: upstream's own
            // handleKeyDown always calls form.requestSubmit() -> onSubmit()
            // on Enter regardless of status, leaving it entirely to the
            // app wiring onSubmit to ignore a submit while busy. This port
            // enforces that once, here, so Enter can never fire a second
            // submission while a response is still streaming. With setQueueing()
            // it queues the message instead.
            if (!busy_ || queueing_) submitCurrent(key->modifiers().testFlag(Qt::ControlModifier));
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void PromptInput::updateSurfaceMargins() {
    // The composer is a raised panel. Its editor and toolbar must stay inside
    // the face, including when a live theme change adds or removes the shadow.
    const auto space = detail::shadowSpace(themeFor(*this).surfaces().normal);
    layout_->setContentsMargins(10, 8, 10 + space.width(), 8 + space.height());
}

void PromptInput::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        updateSurfaceMargins();
        update();
    }
}

void PromptInput::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto& theme = themeFor(*this);
    const auto& style = theme.surfaces();
    const auto face = detail::surfaceFace(rect(), style.normal);
    const auto corners = style.largeRadius >= 0 ? theme.largeRadius() : theme.radius();
    const auto fill = theme.mode() == ColorMode::Dark && !style.outlined && !style.normal.specified
        ? withAlpha(colour(*this, Role::Input), 0.3) : colour(*this, Role::Background);
    detail::paintSurface(painter, face, corners, fill, colour(*this, Role::Input),
                         style.borderWidth, style.normal);
}

// ============================================================================
// 16. ModelSelector
// ============================================================================

ModelSelector::ModelSelector(QWidget* parent)
    : QWidget(parent),
      modelButton_(new Button(QStringLiteral("Model"), this)),
      modelMenu_(new DropdownMenu(modelButton_)),
      effortButton_(new Button(QStringLiteral("Effort"), this)),
      effortMenu_(new DropdownMenu(effortButton_)),
      modelActions_(new QActionGroup(modelMenu_)),
      effortActions_(new QActionGroup(effortMenu_)) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);
    modelButton_->setVariant(Variant::Outline);
    modelButton_->setButtonSize(ButtonSize::Sm);
    modelButton_->setMenu(modelMenu_);
    effortButton_->setVariant(Variant::Outline);
    effortButton_->setButtonSize(ButtonSize::Sm);
    effortButton_->setMenu(effortMenu_);
    lay->addWidget(modelButton_);
    lay->addWidget(effortButton_);
    connect(modelButton_, &Button::clicked, this, [this] {
        if (!searchEnabled_) return;
        commands_->search().clear();
        popup_->showFor(*modelButton_, Side::Top);
        commands_->search().setFocus();
    });

    setModels({
        {QStringLiteral("gpt-5"), QStringLiteral("GPT-5"), QStringLiteral("OpenAI")},
        {QStringLiteral("gpt-5-mini"), QStringLiteral("GPT-5 mini"), QStringLiteral("OpenAI")},
        {QStringLiteral("claude-sonnet-4-5"), QStringLiteral("Claude Sonnet 4.5"), QStringLiteral("Anthropic")},
        {QStringLiteral("claude-haiku-4-5"), QStringLiteral("Claude Haiku 4.5"), QStringLiteral("Anthropic")},
    });
    setEfforts({QStringLiteral("Low"), QStringLiteral("Medium"), QStringLiteral("High")});
    setCurrentEffort(QStringLiteral("Medium"));
}

void ModelSelector::setModels(const QList<ModelOption>& models) {
    const auto oldId = currentModel_;
    models_ = models;
    if (models_.isEmpty()) currentModel_.clear();
    else if (currentOption().id.isEmpty()) currentModel_ = models_.first().id;
    rebuildModelMenu();
    syncEffort(currentModel_ != oldId);
    emit modelsChanged();
    if (currentModel_ != oldId) emit modelChanged(currentModel_);
}

ModelOption ModelSelector::currentOption() const {
    for (const auto& option : models_)
        if (option.id == currentModel_) return option;
    return {};
}

void ModelSelector::setFavoriteModels(const QStringList& ids) {
    auto unique = ids;
    unique.removeDuplicates();
    if (favorites_ == unique) return;
    favorites_ = unique;
    rebuildModelMenu();
    emit favoriteModelsChanged(favorites_);
}

void ModelSelector::setSearchEnabled(bool enabled) {
    if (enabled == searchEnabled_) return;
    searchEnabled_ = enabled;
    if (enabled && !popup_) {
        popup_ = new Popover(this);
        popup_->setContentWidth(360);
        popup_->content().setContentsMargins(0, 0, 0, 0);
        commands_ = new Command(popup_);
        commands_->layout()->setContentsMargins(8, 8, 8, 8);
        commands_->layout()->setSpacing(6);
        commands_->list().setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
        commands_->search().setAccessibleName(tr("Search models"));
        commands_->search().setPlaceholderText(tr("Search models…"));
        commands_->list().setAccessibleName(tr("Models"));
        commands_->setEmptyText(tr("No matching models"));
        popup_->content().addWidget(commands_);
        connect(commands_, &Command::triggered, this, [this](const QVariant& value) {
            const auto id = value.toString();
            popup_->hide();
            setCurrentModel(id);
        });
    }
    if (!enabled) popup_->hide();
    modelButton_->setMenu(enabled ? nullptr : modelMenu_);
    rebuildModelMenu();
}

void ModelSelector::setCurrentModel(const QString& id) {
    if (currentModel_ == id) return;
    currentModel_ = id;
    rebuildModelMenu();
    syncEffort(true);
    emit modelChanged(id);
}

void ModelSelector::setEfforts(const QStringList& efforts) {
    efforts_ = efforts;
    syncEffort(false);
}

void ModelSelector::setCurrentEffort(const QString& effort) {
    if (currentEffort_ == effort) return;
    currentEffort_ = effort;
    rebuildEffortMenu();
    updateLabels();
    emit effortChanged(effort);
}

void ModelSelector::rebuildModelMenu() {
    modelMenu_->clear();
    QList<CommandEntry> entries;
    QString lastProvider;
    auto ordered = models_;
    if (!favorites_.isEmpty()) {
        std::stable_partition(ordered.begin(), ordered.end(), [this](const auto& opt) {
            return favorites_.contains(opt.id);
        });
    }
    for (const auto& opt : std::as_const(ordered)) {
        const auto heading = favorites_.contains(opt.id) ? tr("Favorites") : opt.provider;
        if (commands_) entries.append({opt.name, opt.id, heading, {opt.provider, opt.id}, opt.authLabel});
        if (heading != lastProvider) {
            if (!lastProvider.isEmpty()) modelMenu_->addSeparatorLine();
            if (!heading.isEmpty()) modelMenu_->addLabel(heading);
            lastProvider = heading;
        }
        auto* act = modelMenu_->addAction(opt.name);
        act->setCheckable(true);
        act->setChecked(opt.id == currentModel_);
        modelActions_->addAction(act);
        const auto id = opt.id;
        connect(act, &QAction::triggered, this, [this, id] { setCurrentModel(id); });
    }
    if (commands_) commands_->setItems(entries);
}

void ModelSelector::syncEffort(bool switched) {
    const auto opt = currentOption();
    const auto& choices = opt.efforts.isEmpty() ? efforts_ : opt.efforts;
    const auto previous = currentEffort_;
    if ((switched && !opt.defaultEffort.isEmpty()) || !choices.contains(currentEffort_))
        currentEffort_ = choices.contains(opt.defaultEffort) ? opt.defaultEffort : choices.value(0);
    rebuildEffortMenu();
    updateLabels();
    if (currentEffort_ != previous) emit effortChanged(currentEffort_);
}

void ModelSelector::rebuildEffortMenu() {
    effortMenu_->clear();
    effortMenu_->addLabel(QStringLiteral("Effort"));
    const auto opt = currentOption();
    const auto& choices = opt.efforts.isEmpty() ? efforts_ : opt.efforts;
    effortButton_->setEnabled(!choices.isEmpty());
    for (const auto& eff : choices) {
        auto* act = effortMenu_->addAction(eff);
        act->setCheckable(true);
        act->setChecked(eff == currentEffort_);
        effortActions_->addAction(act);
        connect(act, &QAction::triggered, this, [this, eff] { setCurrentEffort(eff); });
    }
}

void ModelSelector::setEffortLabelVisible(bool visible) {
    effortLabelVisible_ = visible;
    updateLabels();
}

void ModelSelector::updateLabels() {
    QString modelName = currentModel_;
    for (const auto& opt : models_) {
        if (opt.id == currentModel_) {
            modelName = opt.name;
            break;
        }
    }
    modelButton_->setText(modelName.isEmpty() ? QStringLiteral("Model") : modelName);
    modelButton_->setAccessibleName(QStringLiteral("Model: %1").arg(modelButton_->text()));
    const auto label = currentEffort_.isEmpty() ? QStringLiteral("Effort") : QStringLiteral("Effort: %1").arg(currentEffort_);
    effortButton_->setText(effortLabelVisible_ || currentEffort_.isEmpty() ? label : currentEffort_);
    effortButton_->setAccessibleName(label);
}

// ============================================================================
// 17. SuggestionBar
// ============================================================================

SuggestionBar::SuggestionBar(QWidget* parent)
    : QFrame(parent), layout_(new QHBoxLayout(this)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(8);
    layout_->addStretch();
}

void SuggestionBar::addSuggestion(const QString& text) {
    auto* btn = new Button(text, this);
    btn->setVariant(Variant::Outline);
    btn->setButtonSize(ButtonSize::Sm);
    connect(btn, &QPushButton::clicked, this, [this, text] { emit suggestionClicked(text); });
    layout_->insertWidget(layout_->count() - 1, btn);
    buttons_.append(btn);
}

void SuggestionBar::setSuggestions(const QStringList& suggestions) {
    for (auto& b : buttons_) {
        if (b) {
            b->hide();
            b->deleteLater();
        }
    }
    buttons_.clear();
    for (const auto& s : suggestions) addSuggestion(s);
}

// ============================================================================
// 18. InlineCitation
// ============================================================================

namespace {
/// The source's address in small muted text, underlined under the pointer.
class SourceLink final : public Button {
public:
    explicit SourceLink(QWidget* parent) : Button({}, parent) {
        setVariant(Variant::Link);
        setButtonSize(ButtonSize::Xs);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override {
        auto f = font();
        f.setPixelSize(12);
        f.setWeight(QFont::Medium);
        const QFontMetrics metrics(f);
        return {metrics.horizontalAdvance(text()) + 4, metrics.height() + 4};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    QColor labelColour(const QColor&) const override { return colour(*this, Role::MutedForeground); }
};
} // namespace

InlineCitation::InlineCitation(QWidget* parent)
    : QWidget(parent),
      trigger_(new Button({}, this)),
      card_(new HoverCard(this)),
      counterLabel_(new QLabel(card_)),
      prevButton_(new Button(QStringLiteral("←"), card_)),
      nextButton_(new Button(QStringLiteral("→"), card_)),
      titleLabel_(new QLabel(card_)),
      snippetLabel_(new QLabel(card_)),
      linkButton_(new SourceLink(card_)) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    trigger_->setVariant(Variant::Secondary);
    trigger_->setButtonSize(ButtonSize::Xs);
    lay->addWidget(trigger_);

    card_->setContentWidth(256);
    card_->setOpenDelay(10);
    card_->setCloseDelay(100);
    card_->content().setSpacing(4);

    auto* nav = new QHBoxLayout;
    nav->setSpacing(4);
    prevButton_->setVariant(Variant::Ghost);
    prevButton_->setButtonSize(ButtonSize::IconXs);
    prevButton_->setAccessibleName(QStringLiteral("Previous source"));
    nextButton_->setVariant(Variant::Ghost);
    nextButton_->setButtonSize(ButtonSize::IconXs);
    nextButton_->setAccessibleName(QStringLiteral("Next source"));
    setMutedLabel(*counterLabel_, *this);
    nav->addWidget(prevButton_);
    nav->addWidget(nextButton_);
    nav->addStretch();
    nav->addWidget(counterLabel_);
    card_->content().addLayout(nav);

    auto tf = titleLabel_->font();
    tf.setWeight(QFont::Medium);
    titleLabel_->setFont(tf);
    titleLabel_->setWordWrap(true);
    titleLabel_->setTextFormat(Qt::PlainText);
    snippetLabel_->setWordWrap(true);
    snippetLabel_->setTextFormat(Qt::PlainText);
    setMutedLabel(*snippetLabel_, *this);
    card_->content().addWidget(titleLabel_);
    card_->content().addWidget(snippetLabel_);
    card_->content().addWidget(linkButton_, 0, Qt::AlignLeft);

    connect(prevButton_, &QPushButton::clicked, this, [this] {
        if (sources_.isEmpty()) return;
        setCurrentIndex((index_ - 1 + static_cast<int>(sources_.size())) %
                        static_cast<int>(sources_.size()));
    });
    connect(nextButton_, &QPushButton::clicked, this, [this] {
        if (sources_.isEmpty()) return;
        setCurrentIndex((index_ + 1) % static_cast<int>(sources_.size()));
    });
    connect(linkButton_, &QPushButton::clicked, this, [this] {
        if (index_ < 0 || index_ >= sources_.size()) return;
        emit sourceActivated(sources_[index_].url);
    });
    card_->attach(*trigger_);
    refresh();
}

void InlineCitation::setSources(const QList<CitationSource>& sources) {
    sources_ = sources;
    index_ = 0;
    refresh();
}

void InlineCitation::setCurrentIndex(int index) {
    if (sources_.isEmpty()) return;
    index_ = std::clamp(index, 0, static_cast<int>(sources_.size()) - 1);
    refresh();
}

void InlineCitation::refresh() {
    if (sources_.isEmpty()) {
        trigger_->setText(QStringLiteral("No sources"));
        trigger_->setEnabled(false);
        return;
    }
    trigger_->setEnabled(true);
    const auto& src = sources_[index_];
    const auto host = hostnameOf(src.url);
    trigger_->setText(sources_.size() > 1
                          ? QStringLiteral("%1 +%2").arg(host).arg(sources_.size() - 1)
                          : host);
    linkButton_->setText(host);
    linkButton_->setAccessibleName(QStringLiteral("%1 (opens in your browser)").arg(host));
    counterLabel_->setText(QStringLiteral("%1/%2").arg(index_ + 1).arg(sources_.size()));
    counterLabel_->setVisible(sources_.size() > 1);
    prevButton_->setVisible(sources_.size() > 1);
    nextButton_->setVisible(sources_.size() > 1);
    titleLabel_->setText(src.title.isEmpty() ? host : src.title);
    snippetLabel_->setText(src.snippet);
    snippetLabel_->setVisible(!src.snippet.isEmpty());
}

void InlineCitation::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (isThemeChange(event)) {
        setMutedLabel(*counterLabel_, *this);
        setMutedLabel(*snippetLabel_, *this);
    }
}

// ============================================================================
// 19. FileTree
// ============================================================================

FileTree::FileTree(QWidget* parent)
    : QFrame(parent), layout_(new QVBoxLayout(this)) {
    setFrameStyle(QFrame::NoFrame);
    detail::setAccess(*this, detail::Access::Group);
    setAccessibleName(tr("Files"));
    root_.isFolder = true;
    root_.expanded = true;
    layout_->setContentsMargins(8, 8, 8, 8);
    layout_->setSpacing(2);
}

FileTree::~FileTree() {
    clearNodes(&root_);
}

FileTree::Node* FileTree::ensureFolder(const QString& folderPath, bool expanded) {
    const auto parts = folderPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    Node* cur = &root_;
    QString accum;
    for (const auto& part : parts) {
        accum = accum.isEmpty() ? part : accum + QLatin1Char('/') + part;
        Node* found = nullptr;
        for (auto* child : cur->children) {
            if (child->isFolder && child->name == part) {
                found = child;
                break;
            }
        }
        if (!found) {
            found = new Node;
            found->path = accum;
            found->name = part;
            found->isFolder = true;
            found->expanded = expanded;
            cur->children.append(found);
        }
        cur = found;
    }
    return cur;
}

void FileTree::clearNodes(Node* node) {
    for (auto* child : node->children) {
        clearNodes(child);
        delete child;
    }
    node->children.clear();
}

void FileTree::addFolder(const QString& path, bool expanded) {
    auto* node = ensureFolder(path, expanded);
    node->expanded = expanded;
    rebuild();
}

void FileTree::addFile(const QString& path, FileChangeStatus status) {
    const auto parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return;
    const auto fileName = parts.last();
    QString parentPath;
    if (parts.size() > 1) parentPath = parts.mid(0, parts.size() - 1).join(QLatin1Char('/'));
    Node* folder = parentPath.isEmpty() ? &root_ : ensureFolder(parentPath, true);
    auto* file = new Node;
    file->path = path;
    file->name = fileName;
    file->isFolder = false;
    file->status = status;
    folder->children.append(file);
    ++fileCount_;
    rebuild();
}

void FileTree::setExpanded(const QString& folderPath, bool expanded) {
    const auto parts = folderPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    Node* cur = &root_;
    for (const auto& part : parts) {
        Node* next = nullptr;
        for (auto* child : cur->children) {
            if (child->isFolder && child->name == part) {
                next = child;
                break;
            }
        }
        if (!next) return;
        cur = next;
    }
    cur->expanded = expanded;
    rebuild();
}

void FileTree::rebuild() {
    // The row in use may be one of these, so they stay until there is another to take over.
    QWidgetList replaced;
    while (auto* item = layout_->takeAt(0)) {
        if (auto* w = item->widget()) replaced << w;
        delete item;
    }
    for (auto* child : root_.children) renderNode(child, 0);
    if (const auto* held = window()->focusWidget(); replaced.contains(held)) {
        for (int i = 0; i < layout_->count(); ++i) {
            auto* row = layout_->itemAt(i)->widget();
            if (row->objectName() != held->objectName()) continue;
            row->show();
            row->setFocus();
            break;
        }
    }
    for (auto* row : std::as_const(replaced)) {
        row->hide();
        row->deleteLater();
    }
    detail::tabInLayoutOrder(*this);
}

namespace {
/// A row draws nothing itself: its icon and labels are widgets of their own.
class FileRow final : public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize sizeHint() const override { return layout()->sizeHint(); }
protected:
    void paintEvent(QPaintEvent*) override {}
};
} // namespace

void FileTree::renderNode(Node* node, int depth) {
    auto* btn = new FileRow(this);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFocusPolicy(Qt::StrongFocus);
    btn->setProperty("shadcnRadius", 6.0);
    btn->setMinimumHeight(26);
    btn->setObjectName(node->path);
    if (node->isFolder) {
        detail::setAccess(*btn, detail::Access::Disclosure);
        btn->setCheckable(true);
        btn->setChecked(node->expanded);
    }
    btn->setAccessibleName(node->name);
    const auto status = node->status == FileChangeStatus::Added      ? tr("Added")
                        : node->status == FileChangeStatus::Modified ? tr("Modified")
                        : node->status == FileChangeStatus::Deleted  ? tr("Deleted")
                                                                     : QString();
    const auto level = tr("Level %1").arg(depth + 1);
    btn->setAccessibleDescription(status.isEmpty() ? level : tr("%1, %2").arg(level, status));
    auto* row = new QHBoxLayout(btn);
    row->setContentsMargins(depth * 14 + 4, 2, 6, 2);
    row->setSpacing(6);

    if (node->isFolder) {
        auto* chev = new TraceIcon(TraceGlyph::ChevronRight, btn);
        chev->setRotationDegrees(node->expanded ? 90.0 : 0.0);
        row->addWidget(chev);
        row->addWidget(new TraceIcon(TraceGlyph::Folder, btn));
        auto* name = new QLabel(node->name, btn);
        name->setTextFormat(Qt::PlainText);
        row->addWidget(name, 1);
        const auto p = node->path;
        const bool nextExpanded = !node->expanded;
        connect(btn, &QPushButton::clicked, this, [this, p, nextExpanded] {
            setExpanded(p, nextExpanded);
        });
    } else {
        auto* spacer = new QWidget(btn);
        spacer->setFixedWidth(16);
        row->addWidget(spacer);
        row->addWidget(new TraceIcon(TraceGlyph::File, btn));
        auto* name = new QLabel(node->name, btn);
        name->setTextFormat(Qt::PlainText);
        row->addWidget(name, 1);
        if (node->status != FileChangeStatus::Unchanged) {
            const auto tagText = node->status == FileChangeStatus::Added     ? QStringLiteral("A")
                                 : node->status == FileChangeStatus::Modified ? QStringLiteral("M")
                                                                              : QStringLiteral("D");
            auto* tag = new Badge(tagText, btn);
            detail::setAccess(*tag, detail::Access::Hidden); // the row says it in full
            tag->setVariant(node->status == FileChangeStatus::Deleted ? Variant::Destructive
                                                                      : Variant::Secondary);
            row->addWidget(tag, 0);
        }
        const auto p = node->path;
        connect(btn, &QPushButton::clicked, this, [this, p] { emit fileActivated(p); });
    }

    new detail::FocusRing(*btn);
    layout_->addWidget(btn);
    if (node->isFolder && node->expanded) {
        for (auto* child : node->children) renderNode(child, depth + 1);
    }
}

void FileTree::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this),
            colour(*this, Role::Card), colour(*this, Role::Border));
}

// ============================================================================
// 20. AssistantMessage
// ============================================================================

namespace {
/// The small icon buttons under a reply, drawn from the Lucide shapes upstream uses.
class MessageActionButton final : public Button {
public:
    enum Kind { Retry, Like, Dislike };
    MessageActionButton(Kind kind, QWidget* parent) : Button(QString{}, parent), kind_(kind) {
        setVariant(Variant::Ghost);
        setButtonSize(ButtonSize::IconSm);
        setAccessibleName(kind == Retry ? QStringLiteral("Retry")
                          : kind == Like ? QStringLiteral("Like") : QStringLiteral("Dislike"));
        setToolTip(kind == Retry ? QStringLiteral("Regenerate response")
                   : kind == Like ? QStringLiteral("Like this response")
                                  : QStringLiteral("Dislike this response"));
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        Button::paintEvent(event);
        QPainterPath path;
        if (kind_ == Retry) {
            const QRectF circle(3, 3, 18, 18);
            path.arcMoveTo(circle, 0);
            path.arcTo(circle, 0, 137);
            path.lineTo(3, 8);
            path.moveTo(3, 3);
            path.lineTo(3, 8);
            path.lineTo(8, 8);
            path.arcMoveTo(circle, 180);
            path.arcTo(circle, 180, 137);
            path.lineTo(21, 16);
            path.moveTo(16, 16);
            path.lineTo(21, 16);
            path.lineTo(21, 21);
        } else {
            path.moveTo(15, 5.88);
            path.lineTo(14, 10);
            path.lineTo(19.83, 10);
            path.quadTo(22.4, 10.2, 21.75, 12.56);
            path.lineTo(19.42, 20.56);
            path.quadTo(18.95, 22, 17.5, 22);
            path.lineTo(4, 22);
            path.quadTo(2, 22, 2, 20);
            path.lineTo(2, 12);
            path.quadTo(2, 10, 4, 10);
            path.lineTo(6.76, 10);
            path.quadTo(8, 10, 8.55, 8.89);
            path.lineTo(12, 2);
            path.quadTo(15.6, 2.4, 15, 5.88);
            path.moveTo(7, 10);
            path.lineTo(7, 22);
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2.0, height() / 2.0);
        painter.scale(14.0 / 24.0, 14.0 / 24.0);
        if (kind_ == Dislike) painter.rotate(180);
        painter.translate(-12, -12);
        const auto ink = colour(*this, isChecked() ? Role::Foreground : Role::MutedForeground);
        painter.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(path);
    }

private:
    Kind kind_;
};
} // namespace

AssistantMessage::AssistantMessage(QWidget* parent)
    : QFrame(parent),
      message_(new Message(this)),
      authorLabel_(new QLabel(QStringLiteral("Assistant"), this)),
      traceHost_(new QWidget(this)),
      traceLayout_(new QVBoxLayout(traceHost_)),
      bodyHost_(new QWidget(this)),
      bodyLayout_(new QVBoxLayout(bodyHost_)),
      actionsHost_(new QWidget(this)),
      copy_(new CodeBlockCopyButton({}, actionsHost_)) {
    setFrameStyle(QFrame::NoFrame);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    // Rich text's preferred size is measured at a tentative, often very narrow
    // width. Let the transcript use heightForWidth at the actual column width
    // instead of making that tentative height a hard scroll-area minimum.
    message_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    lay->addWidget(message_);

    auto af = authorLabel_->font();
    af.setWeight(QFont::Medium);
    authorLabel_->setFont(af);
    authorLabel_->setTextFormat(Qt::PlainText);
    authorLabel_->hide();

    traceLayout_->setContentsMargins(0, 0, 0, 4);
    traceLayout_->setSpacing(6);
    traceHost_->setVisible(false);
    message_->addContent(*traceHost_);

    bodyLayout_->setContentsMargins(0, 0, 0, 0);
    // renderProseMarkdown() zeroes each segment's own first-top/last-bottom
    // block margins, so this is the only source of the gap between segments
    // (prose-to-prose, prose-to-code, code-to-prose).
    bodyLayout_->setSpacing(12);
    bodyHost_->hide();
    message_->addContent(*bodyHost_);

    auto* acts = new QHBoxLayout(actionsHost_);
    acts->setContentsMargins(0, 4, 0, 0);
    acts->setSpacing(4);
    auto* retry = new MessageActionButton(MessageActionButton::Retry, actionsHost_);
    auto* like = new MessageActionButton(MessageActionButton::Like, actionsHost_);
    auto* dislike = new MessageActionButton(MessageActionButton::Dislike, actionsHost_);
    like_ = like;
    dislike_ = dislike;
    copy_->setButtonSize(ButtonSize::IconSm);
    copy_->setToolTip(QStringLiteral("Copy to clipboard"));
    copy_->hide();
    for (QWidget* action : std::initializer_list<QWidget*>{retry, like, dislike, copy_})
        acts->addWidget(action);
    acts->addStretch();
    message_->addFooter(*actionsHost_);

    connect(copy_, &CodeBlockCopyButton::clicked, this, [this] { emit copyRequested(rawText_); });
    connect(retry, &QPushButton::clicked, this, &AssistantMessage::regenerateRequested);
    connect(like, &QPushButton::clicked, this, [this] { emit feedbackGiven(true); });
    connect(dislike, &QPushButton::clicked, this, [this] { emit feedbackGiven(false); });
}

void AssistantMessage::setAuthor(const QString& author) {
    // As upstream, a reply carries no name or avatar unless the caller asks for one.
    if (!author_) {
        author_ = true;
        message_->setAvatar(*new Avatar(QStringLiteral("AI"), message_));
        message_->addHeader(*authorLabel_);
        authorLabel_->show();
    }
    authorLabel_->setText(author);
}

void AssistantMessage::setText(const QString& text) {
    rawText_ = text;
    markdownMode_ = false;
    // Plain mode never segments: one label, no markdown parsing at all.
    // Deleted immediately (not deleteLater()): this is a direct, external
    // call into AssistantMessage, not something running from inside one of
    // these widgets' own event handlers, so it's safe -- and it matters,
    // because deleteLater() only actually removes the widget once the event
    // loop next runs. A caller that issues several setText()/setMarkdown()/
    // appendText() calls back-to-back without yielding to the event loop
    // (bursty streaming, or a tight test loop) would otherwise still find
    // the "replaced" widget via findChildren() until then.
    while (segmentWidgets_.size() > 1) {
        QWidget* w = segmentWidgets_.takeLast();
        bodyLayout_->removeWidget(w);
        delete w;
    }
    segments_.clear();
    QLabel* label = segmentWidgets_.isEmpty() ? nullptr : qobject_cast<QLabel*>(segmentWidgets_.first());
    if (!label || label->textFormat() != Qt::PlainText) {
        for (QWidget* w : std::as_const(segmentWidgets_)) {
            bodyLayout_->removeWidget(w);
            delete w;
        }
        segmentWidgets_.clear();
        label = new QLabel(bodyHost_);
        label->setWordWrap(true);
        label->setTextFormat(Qt::PlainText);
        bodyLayout_->addWidget(label);
        segmentWidgets_.append(label);
    }
    label->setText(text);
    bodyHost_->setVisible(!rawText_.isEmpty());
    copy_->setValue(rawText_);
    copy_->setVisible(!rawText_.isEmpty());
}

void AssistantMessage::setMarkdown(const QString& markdown) {
    rawText_ = markdown;
    markdownMode_ = true;
    renderSegments();
    copy_->setValue(rawText_);
    copy_->setVisible(!rawText_.isEmpty());
}

void AssistantMessage::appendText(const QString& chunk) {
    if (chunk.isEmpty()) return;
    // Once a prose line contains a letter its prefix can no longer turn
    // into a fence, blank separator, or list marker. Extend only the active
    // segment. Structural boundaries still use the regular Markdown parser.
    if (markdownMode_ && !segments_.isEmpty() && segments_.constLast().kind == Segment::Kind::Prose &&
        !chunk.contains(QLatin1Char('\n')) && !chunk.contains(QLatin1Char('\r'))) {
        auto& tail = segments_.last();
        const auto line = QStringView(tail.source).sliced(tail.source.lastIndexOf(QLatin1Char('\n')) + 1);
        if (std::any_of(line.crbegin(), line.crend(), [](QChar c) { return c.isLetter(); }) &&
            rawText_.endsWith(tail.source)) {
            rawText_ += chunk;
            tail.source += chunk;
            updateSegmentWidget(segmentWidgets_.last(), tail);
            if (property("shadcnTranscriptTypography").toBool()) reflowTranscript(bodyHost_);
            copy_->setValue(rawText_);
            return;
        }
    }
    setMarkdown(rawText_ + chunk);
}

void AssistantMessage::addTraceWidget(QWidget& widget) {
    traceLayout_->addWidget(&widget);
    detail::tabInLayoutOrder(*this);
    traceHost_->setVisible(true);
}

void AssistantMessage::setActionsVisible(bool visible) { message_->setFooterVisible(visible); }
void AssistantMessage::setFeedbackVisible(bool visible) {
    like_->setVisible(visible);
    dislike_->setVisible(visible);
}

void AssistantMessage::handleLinkActivated(const QString& link) {
    const QUrl url(link);
    const auto scheme = url.scheme().toLower();
    // renderProseMarkdown() already strips the href from any non-http(s) link
    // (a local file path shows only its label), so nothing else can reach
    // here, but keep the check as defence in depth.
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")) return;
    emit linkActivated(url);
    QDesktopServices::openUrl(url);
}

// Splits raw markdown into fenced-code and prose runs, in source order, and
// further splits each prose run at blank lines into its own paragraph-sized
// segments -- so a plain prose reply (no fences at all, the common case)
// still only re-renders its still-growing last paragraph on each streamed
// chunk, rather than the whole reply. A blank line is NOT treated as a split
// point when the next non-blank line is indented (a list continuation/nested
// block) or when it sits between two list-item lines (so one list stays one
// segment, however it's spaced in the source) -- splitting there would break
// a single <ul>/<ol> into several, each starting its own list.
//
// An unterminated trailing fence (still streaming) becomes an open code
// segment rather than being swallowed into prose. The opening fence line only
// needs to start with "```" -- info-string text after the language (e.g. a
// title attribute) is tolerated -- and a closing fence is any bare run of at
// least as many backticks, matching CommonMark/Qt's own tolerance; without
// this, a line like "```c#" or "```ts title=\"x\"" wouldn't match a stricter
// pattern and would be left as prose, so the *next* bare "```" would wrongly
// be read as a new opener and invert code/prose for the rest of the reply.
QList<AssistantMessage::Segment> AssistantMessage::segmentMarkdown(const QString& input) {
    static const QRegularExpression listItemRe(QStringLiteral("^\\s*(?:[-*+]|\\d+[.)])\\s+"));

    auto splitProseIntoParagraphs = [](const QStringList& block, QList<Segment>& out) {
        QStringList buf;
        auto flush = [&] {
            const QString joined = buf.join(QLatin1Char('\n'));
            if (!joined.trimmed().isEmpty()) out.append(Segment{Segment::Kind::Prose, joined, {}, true});
            buf.clear();
        };
        for (qsizetype i = 0; i < block.size(); ++i) {
            const QString& line = block[i];
            if (!line.trimmed().isEmpty()) {
                buf << line;
                continue;
            }
            qsizetype j = i + 1;
            while (j < block.size() && block[j].trimmed().isEmpty()) ++j;
            if (j >= block.size()) {
                buf << line; // trailing blank line(s): keep, trimmed away on flush
                continue;
            }
            const QString& next = block[j];
            const bool nextIndented =
                !next.isEmpty() && (next.at(0) == QLatin1Char(' ') || next.at(0) == QLatin1Char('\t'));
            QString lastNonBlank;
            for (auto it = buf.crbegin(); it != buf.crend(); ++it) {
                if (!it->trimmed().isEmpty()) {
                    lastNonBlank = *it;
                    break;
                }
            }
            const bool continuesList =
                listItemRe.match(lastNonBlank).hasMatch() && listItemRe.match(next).hasMatch();
            if (!buf.isEmpty() && !nextIndented && !continuesList) {
                flush();
                continue; // the blank line itself is just a separator, drop it
            }
            buf << line;
        }
        flush();
    };

    const QStringList lines = input.split(QLatin1Char('\n'));
    QList<Segment> segments;
    QStringList proseBlock;
    auto flushProse = [&] {
        if (!proseBlock.isEmpty()) splitProseIntoParagraphs(proseBlock, segments);
        proseBlock.clear();
    };

    for (qsizetype i = 0; i < lines.size();) {
        const QString trimmedLine = lines[i].trimmed();
        if (trimmedLine.startsWith(QStringLiteral("```"))) {
            flushProse();
            qsizetype fenceLen = 0;
            while (fenceLen < trimmedLine.size() && trimmedLine.at(fenceLen) == QLatin1Char('`')) ++fenceLen;
            const QString info = trimmedLine.mid(fenceLen).trimmed();
            const QString language = info.split(QLatin1Char(' '), Qt::SkipEmptyParts).value(0);
            QStringList code;
            ++i;
            bool closed = false;
            for (; i < lines.size(); ++i) {
                const QString candidate = lines[i].trimmed();
                qsizetype candidateLen = 0;
                while (candidateLen < candidate.size() && candidate.at(candidateLen) == QLatin1Char('`'))
                    ++candidateLen;
                if (candidateLen > 0 && candidateLen == candidate.size() && candidateLen >= fenceLen) {
                    closed = true;
                    ++i;
                    break;
                }
                code << lines[i];
            }
            segments.append(Segment{Segment::Kind::Code, code.join(QLatin1Char('\n')), language, closed});
            continue;
        }
        proseBlock << lines[i];
        ++i;
    }
    flushProse();
    return segments;
}

QWidget* AssistantMessage::createSegmentWidget(const Segment& segment) {
    if (segment.kind == Segment::Kind::Code) {
        auto* block = new CodeBlock(bodyHost_);
        block->setBlockSize(CodeBlockSize::Sm);
        updateSegmentWidget(block, segment);
        return block;
    }
    auto* label = new ProseLabel(bodyHost_);
    if (property("shadcnTranscriptTypography").toBool()) label->setProperty("shadcnRetainedProse",true);
    label->setWordWrap(true);
    label->setTextFormat(Qt::RichText);
    label->setOpenExternalLinks(false);
    connect(label, &QLabel::linkActivated, this, &AssistantMessage::handleLinkActivated);
    updateSegmentWidget(label, segment);
    return label;
}

void AssistantMessage::updateSegmentWidget(QWidget* widget, const Segment& segment) {
    if (segment.kind == Segment::Kind::Code) {
        if (auto* block = qobject_cast<CodeBlock*>(widget)) block->setCode(segment.source, segment.language);
    } else {
        if (auto* label = qobject_cast<QLabel*>(widget)) {
            const auto html = renderProseMarkdown(segment.source, *this);
            // Tab stops at text only when there is a link in it to follow.
            label->setTextInteractionFlags(html.contains(QLatin1String("<a ")) ? Qt::TextInteractionFlags(Qt::TextBrowserInteraction)
                                                                               : Qt::TextSelectableByMouse);
            label->setText(html);
        }
    }
}

void AssistantMessage::renderSegments() {
    const auto newSegments = segmentMarkdown(rawText_);

    // If plain-text mode left a single stray label behind, drop it first.
    // (Immediate delete, not deleteLater() -- see setText()'s comment: a
    // widget "replaced" with deleteLater() is still found by findChildren()
    // until the event loop next runs, which a bursty/tight-loop caller may
    // not yield to between consecutive setMarkdown()/appendText() calls.)
    if (!segmentWidgets_.isEmpty() && segments_.isEmpty() &&
        qobject_cast<QLabel*>(segmentWidgets_.first()) &&
        qobject_cast<QLabel*>(segmentWidgets_.first())->textFormat() == Qt::PlainText) {
        for (QWidget* w : std::as_const(segmentWidgets_)) {
            bodyLayout_->removeWidget(w);
            delete w;
        }
        segmentWidgets_.clear();
    }

    while (segmentWidgets_.size() > newSegments.size()) {
        QWidget* w = segmentWidgets_.takeLast();
        bodyLayout_->removeWidget(w);
        delete w;
    }

    bool added = false;
    for (qsizetype i = 0; i < newSegments.size(); ++i) {
        const auto& seg = newSegments[i];
        if (i < segments_.size() && segments_[i] == seg) continue; // unchanged: leave it alone
        if (i < segmentWidgets_.size()) {
            const bool sameKind = i < segments_.size() && segments_[i].kind == seg.kind;
            if (sameKind) {
                updateSegmentWidget(segmentWidgets_[i], seg);
            } else {
                QWidget* old = segmentWidgets_[i];
                bodyLayout_->removeWidget(old);
                delete old;
                QWidget* fresh = createSegmentWidget(seg);
                bodyLayout_->insertWidget(static_cast<int>(i), fresh);
                segmentWidgets_[i] = fresh;
                added = true;
            }
        } else {
            QWidget* fresh = createSegmentWidget(seg);
            bodyLayout_->addWidget(fresh);
            segmentWidgets_.append(fresh);
            added = true;
        }
    }
    if (added) detail::tabInLayoutOrder(*this);

    segments_ = newSegments;
    bodyHost_->setVisible(!rawText_.isEmpty());
    if (property("shadcnTranscriptTypography").toBool() && bodyHost_->isVisible()) {
        if (added) {
            for (auto* widget : std::as_const(segmentWidgets_))
                if (!widget->isVisible()) widget->show();
        }
        reflowTranscript(bodyHost_);
    }
}

void AssistantMessage::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (isThemeChange(event) || event->type() == QEvent::FontChange) refreshTypography();
}

void AssistantMessage::refreshTypography() {
    if (!markdownMode_ || rawText_.isEmpty()) return;
    for (qsizetype i = 0; i < segments_.size(); ++i) {
        if (segments_[i].kind == Segment::Kind::Prose) updateSegmentWidget(segmentWidgets_[i], segments_[i]);
    }
}

// ============================================================================
// 21. Chat
// ============================================================================

Chat::Chat(QWidget* parent)
    : QFrame(parent),
      layout_(new QVBoxLayout(this)),
      scroller_(new MessageScroller(this)),
      suggestions_(new SuggestionBar(this)),
      queue_(new MessageQueue(this)),
      prompt_(new PromptInput(this)),
      modelSelector_(new ModelSelector(prompt_)),
      contextUsage_(new ContextUsage(prompt_)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(10);

    scroller_->setStartButtonShown(false);
    scroller_->content().setContentsMargins(0, 4, 14, 12); // clear of the scroll bar
    prompt_->addToolbarWidget(*modelSelector_);
    prompt_->addToolbarWidget(*contextUsage_);

    layout_->addWidget(scroller_, 1);
    layout_->addWidget(suggestions_, 0);
    auto* composer = new QVBoxLayout;
    composer->setSpacing(0);
    auto* waiting = new QHBoxLayout;
    waiting->setContentsMargins(16, 0, 16, 0);
    waiting->addWidget(queue_);
    queue_->setAttached(true);
    composer->addLayout(waiting);
    composer->addWidget(prompt_);
    layout_->addLayout(composer);

    connect(suggestions_, &SuggestionBar::suggestionClicked, this, [this](const QString& text) {
        if (isBusy() && prompt_->isQueueing()) queue_->append({text, {}});
        else submit({text, {}});
    });
    connect(prompt_, &PromptInput::submitted, this, [this](const QString& text, const QStringList& files) { submit({text, files}); });
    connect(prompt_, &PromptInput::queued, this, [this](const QString& text, const QStringList& files) { queue_->append({text, files}); });
    connect(prompt_, &PromptInput::sendNowRequested, this, [this](const QString& text, const QStringList& files) { sendNow({text, files}); });
    connect(prompt_, &PromptInput::stopRequested, this, [this] { queue_->setPaused(true); });
    connect(queue_, &MessageQueue::sendRequested, this, [this](int index) { sendNow(queue_->take(index)); });
    connect(queue_, &MessageQueue::editRequested, this, [this](int index) {
        const auto message = queue_->take(index);
        const auto draft = prompt_->text();
        prompt_->setText(draft.trimmed().isEmpty() ? message.text : message.text + QStringLiteral("\n\n") + draft);
        for (const auto& file : message.attachments) prompt_->addAttachment(file);
        prompt_->setFocus();
    });
    connect(queue_, &MessageQueue::resumeRequested, this, [this] {
        queue_->setPaused(false);
        if (!isBusy()) sendNextQueued();
    });
}

void Chat::setQueueing(bool queueing) { prompt_->setQueueing(queueing); }

void Chat::submit(const QueuedMessage& message) {
    queue_->setPaused(false);
    addUserMessage(message.text);
    emit messageSubmitted(message.text, message.attachments);
}

void Chat::submitNext(const QueuedMessage& message) {
    if (isBusy()) queue_->prepend(message);
    else submit(message);
}

void Chat::sendNow(const QueuedMessage& message) {
    // Until the agent has started there is no turn to steer.
    if (status_ == ai::ChatStatus::Streaming) emit steerRequested(message.text, message.attachments);
    else submitNext(message);
}

void Chat::sendNextQueued() {
    if (queue_->count() > 0 && !queue_->isPaused()) submit(queue_->take());
}

void Chat::addUserMessage(const QString& text) {
    auto* msg = new Message(scroller_);
    msg->setAlign(MessageAlign::End);
    auto* bubble = new Bubble(text, msg);
    bubble->setVariant(BubbleVariant::Muted);
    bubble->setAlign(BubbleAlign::End);
    msg->addContent(*bubble);
    scroller_->addWidget(*msg);
    detail::tabInLayoutOrder(*this);
    ++messageCount_;
}

AssistantMessage& Chat::addAssistantMessage(const QString& markdown) {
    auto* msg = new AssistantMessage(scroller_);
    if (!markdown.isEmpty()) msg->setMarkdown(markdown);
    scroller_->addWidget(*msg);
    detail::tabInLayoutOrder(*this);
    ++messageCount_;
    reply_ = msg;
    return *msg;
}

Checkpoint& Chat::addCheckpoint(const QString& label) {
    auto* cp = new Checkpoint(label, scroller_);
    scroller_->addWidget(*cp);
    return *cp;
}

bool Chat::focusNextPrevChild(bool next) {
    // Tool cards add their output to themselves later on.
    detail::tabInLayoutOrder(*this);
    return QFrame::focusNextPrevChild(next);
}

void Chat::setStatus(ai::ChatStatus status) {
    // A reply is read out once, when it is complete, and not a few words at a time as it grows.
    if (isBusy() && status == ai::ChatStatus::Error) {
        detail::announce(*this, tr("The response failed"), true);
    } else if (isBusy() && status == ai::ChatStatus::Ready && reply_) {
        QTextDocument text;
        text.setMarkdown(reply_->text());
        detail::announce(*this, text.toPlainText().trimmed());
        reply_ = nullptr;
    }
    status_ = status;
    prompt_->setBusy(status == ai::ChatStatus::Submitted || status == ai::ChatStatus::Streaming);
    if (status == ai::ChatStatus::Error) queue_->setPaused(true);
    if (status == ai::ChatStatus::Ready) sendNextQueued();
}

void Chat::applyMessage(const ai::UIMessage& message) {
    if (message.role == ai::MessageRole::User) {
        addUserMessage(QString::fromStdString(message.plainText()));
        return;
    }
    auto& reply = addAssistantMessage();
    Sources* sources = nullptr;
    QString textAccum;
    for (const auto& part : message.parts) {
        switch (part.kind) {
        case ai::UIMessagePartKind::Text:
            textAccum += QString::fromStdString(part.text);
            break;
        case ai::UIMessagePartKind::Reasoning: {
            auto* r = new Reasoning(&reply);
            r->setStreaming(part.streamState == ai::PartStreamState::Streaming);
            r->setReasoningText(QString::fromStdString(part.text));
            reply.addTraceWidget(*r);
            break;
        }
        case ai::UIMessagePartKind::Tool:
        case ai::UIMessagePartKind::DynamicTool: {
            auto* tool = new ToolCall(QString::fromStdString(part.toolName), &reply);
            tool->setPartState(part.toolState);
            if (!part.inputJson.empty())
                tool->setInput(QString::fromStdString(part.inputJson), QStringLiteral("json"));
            if (!part.outputJson.empty())
                tool->setOutput(QString::fromStdString(part.outputJson), QStringLiteral("json"));
            if (!part.errorText.empty())
                tool->setErrorText(QString::fromStdString(part.errorText));
            reply.addTraceWidget(*tool);
            break;
        }
        case ai::UIMessagePartKind::SourceUrl: {
            if (!sources) {
                sources = new Sources(&reply);
                reply.addTraceWidget(*sources);
            }
            sources->addSource(QString::fromStdString(part.title),
                               QUrl(QString::fromStdString(part.url)));
            break;
        }
        case ai::UIMessagePartKind::File:
        case ai::UIMessagePartKind::ReasoningFile: {
            auto* att = new Attachment(&reply);
            att->setTitle(QString::fromStdString(part.filename.empty() ? part.mediaType : part.filename));
            att->setDescription(QString::fromStdString(part.mediaType));
            reply.addTraceWidget(*att);
            break;
        }
        default:
            break;
        }
    }
    if (!textAccum.isEmpty()) reply.setMarkdown(textAccum);
}

} // namespace shadcn
