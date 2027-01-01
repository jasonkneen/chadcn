// SPDX-License-Identifier: MIT
#include <shadcn/werk_editor.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/navigation.hpp>

#include <QFontDatabase>
#include <QFormLayout>
#include <QPainter>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTextBlock>

namespace gallery {
using namespace shadcn;
namespace {

void fontSize(QWidget* widget, int px, QFont::Weight weight = QFont::Normal) {
    auto font = widget->font();
    font.setPixelSize(px);
    font.setWeight(weight);
    widget->setFont(font);
}

QLabel* muted(QWidget* parent, const QString& text) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(text);
    label->setForegroundRole(QPalette::PlaceholderText);
    label->setMinimumHeight(17);
    fontSize(label, 12);
    return label;
}

QLabel* statusLabel(QWidget* parent, const QString& text) {
    auto* status = muted(parent, text);
    status->setAccessibleName("Activity");
    return status;
}

// The outer gallery supplies the available width. Keep all three previews on
// the same 14px inset plus border, with no second header or footer padding.
Card* previewCard(QWidget* parent, const QString& title, const QString& description) {
    auto* card = new Card(parent);
    card->setAccessibleName(title);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    fontSize(card, 13);
    card->layout()->setContentsMargins(15, 15, 15, 15);
    card->content().setContentsMargins(0, 0, 0, 0);
    card->content().setSpacing(12);
    auto* heading = new QVBoxLayout;
    heading->setSpacing(0);
    auto* label = new QLabel(title, card);
    label->setTextFormat(Qt::PlainText);
    label->setMinimumHeight(20);
    fontSize(label, 14, QFont::DemiBold);
    heading->addWidget(label);
    heading->addWidget(muted(card, description));
    card->content().addLayout(heading);
    return card;
}

void addRow(Card* card, QHBoxLayout* leading, QHBoxLayout* trailing) {
    auto* layout = new QFormLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->setLayout(0, QFormLayout::LabelRole, leading);
    layout->setLayout(0, QFormLayout::FieldRole, trailing);
    card->content().addLayout(layout);
}

Button* small(QWidget* parent, const QString& text) {
    auto* button = new Button(text, parent);
    button->setButtonSize(ButtonSize::Xs);
    button->setVariant(Variant::Outline);
    return button;
}

class OutlineLink final : public Button {
public:
    OutlineLink(const QString& title, int level, bool compact, QWidget* parent)
        : Button(title, parent), level_(level), compact_(compact) {
        setAccessibleName(title);
        setToolTip(title.toHtmlEscaped());
        setVariant(Variant::Ghost);
        fontSize(this, 11, QFont::Medium);
        setSizePolicy(compact ? QSizePolicy::Fixed : QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    void setCurrent(bool current) {
        if (current_ == current) return;
        current_ = current;
        setAccessibleDescription(current ? tr("Current section") : QString());
        update();
    }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text()) + 18, 24}; }
    QSize minimumSizeHint() const override { return {0, 24}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool hot = current_ || underMouse() || hasFocus();
        if (hot) {
            p.setPen(Qt::NoPen);
            p.setBrush(palette().alternateBase());
            p.drawRoundedRect(rect(), 5, 5);
        }
        p.setPen(palette().color(hot ? QPalette::Text : QPalette::PlaceholderText));
        if (!compact_) {
            const int bar = level_ == 1 ? 14 : 8;
            p.fillRect(isRightToLeft() ? width() - 23 : 23 - bar, 11, bar, 2, p.pen().color());
        }
        const int start = compact_ ? 9 : 29;
        const auto box = rect().adjusted(isRightToLeft() ? 9 : start, 0, isRightToLeft() ? -start : -9, 0);
        p.drawText(box, Qt::AlignLeading | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, box.width()));
    }
private:
    bool current_ = false;
    int level_;
    bool compact_;
};

// Keep the native rich editor and source editor in one page slot. The outline
// is a separate scroll region and moves underneath the page on narrow cards.
class Paper final : public QFrame {
public:
    Paper(QWidget* parent, bool brief) : QFrame(parent), editor(new DocumentEditor(this)),
                                         box_(new QHBoxLayout(this)) {
        box_->setContentsMargins(1, 1, 1, 1);
        box_->setSpacing(0);
        editor->setReadOnly(brief);
        editor->setOutlineVisible(false);
        editor->setPageMode(true);
        box_->addWidget(editor, 74);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (brief) return;
        source = new Textarea(this);
        source->setProperty("shadcnEmbedded", true);
        source->setAccessibleName("Markdown source");
        auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        mono.setPixelSize(12);
        source->setFont(mono);
        source->setFixedHeight(284);
        source->hide();
        box_->addWidget(source, 74);
        divider_ = new Separator(Qt::Vertical, this);
        box_->addWidget(divider_);
        outline_ = new ScrollArea(this);
        outline_->setAccessibleName("Document outline");
        outline_->setFrameShape(QFrame::NoFrame);
        outline_->setWidgetResizable(true);
        outline_->viewport()->setAutoFillBackground(false);
        outline_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        box_->addWidget(outline_, 26);
        connect(editor->prose(), &Prose::cursorPositionChanged, this, &Paper::highlight);
        connect(source, &Textarea::cursorPositionChanged, this, &Paper::highlight);
    }

    void refreshOutline() {
        const auto headings = editor->outline()->headings();
        if (previous_ == headings && outline_->widget()) return highlight();
        previous_ = headings;
        links_.clear();
        auto* nav = new QWidget;
        auto* items = new QBoxLayout(compact_ ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, nav);
        items->setContentsMargins(compact_ ? QMargins(6, 6, 6, 6) : QMargins(8, 10, 8, 10));
        items->setSpacing(3);
        auto* caption = muted(nav, "Outline");
        caption->setWordWrap(false);
        caption->setContentsMargins(6, 4, 6, 4);
        items->addWidget(caption);
        if (headings.isEmpty()) items->addWidget(muted(nav, "No headings"));
        for (int i = 0; i < headings.size(); ++i) {
            const auto& heading = headings[i];
            auto* link = new OutlineLink(heading.title, heading.level, compact_, nav);
            if (compact_) link->setMaximumWidth(width() * 55 / 100);
            items->addWidget(link);
            links_.append(link);
            connect(link, &Button::clicked, this, [this, i] {
                if (source->isHidden()) editor->outline()->jumpTo(i);
                else {
                    source->setTextCursor(QTextCursor(source->document()->findBlockByNumber(sourceHeading(i))));
                    source->centerCursor();
                    source->setFocus();
                }
                highlight();
            });
        }
        items->addStretch();
        if (auto* old = outline_->takeWidget()) old->deleteLater();
        outline_->setWidget(nav);
        nav->setAutoFillBackground(false);
        highlight();
    }

    void switchView(int index) {
        const bool markdown = index == 1;
        const auto text = markdown ? editor->prose()->textCursor().block().text() : source->textCursor().block().text();
        editor->setVisible(!markdown);
        source->setVisible(markdown);
        if (markdown) {
            auto cursor = source->document()->find(text);
            if (cursor.isNull()) cursor = QTextCursor(source->document());
            cursor.movePosition(QTextCursor::EndOfBlock);
            source->setTextCursor(cursor);
            source->setFocus();
        } else {
            auto cursor = editor->prose()->document()->find(text);
            if (!cursor.isNull()) {
                cursor.clearSelection();
                editor->prose()->setTextCursor(cursor);
            }
            editor->prose()->setFocus();
        }
        highlight();
    }

    DocumentEditor* editor;
    Textarea* source = nullptr;
protected:
    void resizeEvent(QResizeEvent* event) override {
        QFrame::resizeEvent(event);
        if (!outline_ || compact_ == (width() <= 460)) return;
        compact_ = !compact_;
        box_->setDirection(compact_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        divider_->setOrientation(compact_ ? Qt::Horizontal : Qt::Vertical);
        outline_->setMinimumHeight(compact_ ? 40 : 0);
        outline_->setMaximumHeight(compact_ ? 40 : QWIDGETSIZE_MAX);
        outline_->setHorizontalScrollBarPolicy(compact_ ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        outline_->setVerticalScrollBarPolicy(compact_ ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
        previous_.clear();
        refreshOutline();
        updateGeometry();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto* s = qobject_cast<const Style*>(style());
        static const auto fallback = Theme::neutral();
        const auto& theme = s ? s->theme() : fallback;
        const auto border = theme.color(Role::Border);
        p.setPen(QColor::fromRgbF(static_cast<float>(border.r), static_cast<float>(border.g),
                                  static_cast<float>(border.b), static_cast<float>(border.a)));
        p.setBrush(palette().base());
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), theme.radius(), theme.radius());
    }
private:
    int sourceHeading(int index) const {
        static const QRegularExpression heading("^#{1,6}\\s+");
        for (auto b = source->document()->begin(); b.isValid(); b = b.next())
            if (b.text().contains(heading) && index-- == 0) return b.blockNumber();
        return 0;
    }
    void highlight() {
        int active = editor->outline()->activeIndex();
        if (!source->isHidden()) {
            active = -1;
            for (int i = 0; i < links_.size(); ++i)
                if (sourceHeading(i) <= source->textCursor().blockNumber()) active = i;
        }
        for (int i = 0; i < links_.size(); ++i) links_[i]->setCurrent(i == active);
    }
    QBoxLayout* box_;
    Separator* divider_ = nullptr;
    ScrollArea* outline_ = nullptr;
    bool compact_ = false;
    QList<OutlineMinimap::Heading> previous_;
    QList<OutlineLink*> links_;
};

// [demo:werk-editor] Document editor
QWidget* documentDemo(QWidget* parent) {
    auto* card = previewCard(parent, "Release notes",
                             "Click a block to edit. Select text to format, type / or use the gutter to insert a block.");
    auto* paper = new Paper(card, false);
    auto* editor = paper->editor;
    auto* source = paper->source;
    editor->setMarkdown("# A faster workspace\n\nThe new **outline** follows you as you write.\n\n"
                        "## What's new\n\n- Press / to insert a block\n- Jump between sections on the right\n\n"
                        "## Next steps\n\nSend the draft to the design team.\n");
    source->setPlainText(editor->markdown());
    editor->prose()->moveCursor(QTextCursor::End);
    paper->refreshOutline();
    card->setProperty("savedMarkdown", editor->markdown());
    auto* tools = new FloatingFormattingToolbar(card);
    tools->setBlockTools(true);
    auto* dock = new QHBoxLayout;
    dock->addWidget(tools);
    auto* view = new EditorTabs(card);
    view->setAccessibleName("Document view");
    view->addTab("Blocks");
    view->addTab("Markdown");
    auto* modes = new QHBoxLayout;
    modes->addStretch();
    modes->addWidget(view);
    addRow(card, dock, modes);
    card->content().addWidget(paper);
    QObject::connect(view, &QTabBar::currentChanged, paper, &Paper::switchView);
    QObject::connect(editor->prose(), &Prose::currentCharFormatChanged, tools, &FloatingFormattingToolbar::setFormat);
    using Mark = FloatingFormattingToolbar::Mark;
    QObject::connect(tools, &FloatingFormattingToolbar::markRequested, editor, [=](Mark mark) {
        if (source->isHidden()) return editor->toggleMark(mark);
        auto cursor = source->textCursor();
        const auto token = mark == Mark::Bold ? QStringLiteral("**") : mark == Mark::Italic ? QStringLiteral("_") : QStringLiteral("`");
        const auto selection = cursor.hasSelection() ? cursor.selectedText() : QStringLiteral("text");
        const int start = cursor.selectionStart();
        cursor.insertText(token + selection + token);
        cursor.setPosition(start + static_cast<int>(token.size()));
        cursor.setPosition(cursor.position() + static_cast<int>(selection.size()), QTextCursor::KeepAnchor);
        source->setTextCursor(cursor);
        source->setFocus();
    });
    QObject::connect(tools, &FloatingFormattingToolbar::blocksRequested, paper, [=] {
        if (source->isHidden()) return editor->showBlockMenu();
        auto* menu = new DropdownMenu(source);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto add = [=](const QString& label, const QString& content) {
            auto& entry = menu->addItem(label, [=] {
                auto cursor = source->textCursor();
                cursor.movePosition(QTextCursor::EndOfBlock);
                cursor.insertText("\n" + content);
                source->setTextCursor(cursor);
                source->setFocus();
            });
            entry.setIcon(werkIcon("plus"));
        };
        add("Paragraph", "Text");
        add("Heading 1", "# Heading");
        add("Heading 2", "## Heading");
        add("Bullet list", "- Item");
        add("Quote", "> Quote");
        add("Image", "![Weekly growth](assets/growth.png)");
        menu->popup(source->viewport()->mapToGlobal(source->cursorRect().bottomLeft()));
    });
    auto* mention = new MentionChip(card);
    mention->setMention(MentionChip::Kind::Project, "werk://project/design", "Design");
    auto* add = small(card, "Insert mention");
    add->setVariant(Variant::Ghost);
    auto* image = small(card, "Image");
    image->setAccessibleName("Insert image");
    auto* inserts = new QHBoxLayout;
    inserts->setSpacing(0);
    inserts->addWidget(mention);
    inserts->addWidget(add);
    inserts->addSpacing(8);
    inserts->addWidget(image);
    auto* status = statusLabel(card, "Draft");
    auto* restore = small(card, "Restore");
    restore->setVariant(Variant::Ghost);
    restore->setToolTip("Restore saved draft");
    restore->hide();
    auto* save = small(card, "Save");
    save->setVariant(Variant::Default);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch();
    actions->addWidget(status);
    actions->addWidget(restore);
    actions->addWidget(save);
    addRow(card, inserts, actions);
    const auto changed = [=] {
        const bool dirty = card->property("savedMarkdown").toString() != editor->markdown();
        restore->setVisible(dirty);
        status->setText(dirty ? "Edited" : "Saved here");
        paper->refreshOutline();
    };
    QObject::connect(editor, &DocumentEditor::markdownChanged, source, [=](const QString& value) {
        const QSignalBlocker blocker(source);
        if (source->toPlainText() != value) source->setPlainText(value);
        changed();
    });
    QObject::connect(source, &Textarea::textChanged, editor, [=] {
        editor->setMarkdown(source->toPlainText());
        changed();
    });
    QObject::connect(add, &Button::clicked, editor, [=] {
        if (!source->isHidden()) {
            source->insertPlainText(" @Design ");
            source->setFocus();
            return;
        }
        auto* prose = editor->prose();
        const auto cursor = prose->textCursor();
        if (!cursor.hasSelection() && !cursor.atBlockStart() && !cursor.document()->characterAt(cursor.position() - 1).isSpace())
            prose->insertPlainText(" ");
        editor->insertMention(*mention);
        prose->insertPlainText(" ");
    });
    QObject::connect(mention, &MentionChip::copied, status, [=] { status->setText("Copied"); });
    QObject::connect(image, &Button::clicked, editor, [=] {
        if (source->isHidden()) editor->runCommand("image");
        else {
            source->moveCursor(QTextCursor::EndOfBlock);
            source->insertPlainText("\n![Weekly growth](assets/growth.png)\n");
            source->setFocus();
        }
    });
    QObject::connect(editor, &DocumentEditor::imageRequested, editor, [=] {
        QImage chart(86, 42, QImage::Format_ARGB32_Premultiplied);
        chart.fill(Qt::transparent);
        QPainter p(&chart);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(editor->palette().highlight());
        for (int i = 0; i < 8; ++i) {
            const int h = 34 * (24 + i * 10) / 100;
            p.drawRoundedRect(4 + 10 * i, 38 - h, 7, h, 2, 2);
        }
        p.end();
        auto cursor = editor->prose()->textCursor();
        if (!cursor.block().text().isEmpty()) {
            cursor.movePosition(QTextCursor::EndOfBlock);
            cursor.insertBlock({}, {});
            editor->prose()->setTextCursor(cursor);
        }
        editor->insertImage("assets/growth.png", "Weekly growth", chart);
    });
    QObject::connect(editor, &DocumentEditor::imagePasted, editor, [=](const QImage& image) {
        editor->insertImage("assets/pasted.png", "Clipboard image", image);
    });
    const auto saveDraft = [=] {
        card->setProperty("savedMarkdown", editor->markdown());
        changed();
    };
    QObject::connect(restore, &Button::clicked, card, [=] {
        source->setPlainText(card->property("savedMarkdown").toString());
        if (source->isHidden()) editor->goToBlock(0);
        else source->setFocus();
    });
    auto* saveSource = new QShortcut(QKeySequence::Save, source);
    saveSource->setContext(Qt::WidgetShortcut);
    QObject::connect(saveSource, &QShortcut::activated, card, saveDraft);
    QObject::connect(save, &Button::clicked, card, saveDraft);
    QObject::connect(editor, &DocumentEditor::saveRequested, card, saveDraft);
    return card;
}
// [/demo:werk-editor]

// [demo:werk-comments] Comments and quotes
QWidget* commentsDemo(QWidget* parent) {
    auto* card = previewCard(parent, "Launch brief",
                             "Select a phrase and choose Quote, or turn on Place pin and click a line.");
    auto* controls = new QHBoxLayout;
    controls->setSpacing(8);
    auto* quote = small(card, "Quote");
    quote->setFocusPolicy(Qt::TabFocus);
    auto* place = small(card, "Place pin");
    place->setCheckable(true);
    auto* resolved = new Checkbox("Show resolved", card);
    controls->addWidget(quote);
    controls->addWidget(place);
    fontSize(resolved, 12);
    auto* options = new QHBoxLayout;
    options->addStretch();
    options->addWidget(resolved);
    addRow(card, controls, options);
    auto* paper = new Paper(card, true);
    auto* editor = paper->editor;
    editor->setMarkdown("# Campaign\n\nWe are launching on Thursday.\n\n"
                        "## Audience\n\nInvite the early access group first.\n\n"
                        "## Metrics\n\nTrack adoption by workspace.\n");
    card->content().addWidget(paper);
    auto* layer = editor->comments();
    CommentData timing;
    timing.id = "timing";
    timing.number = 1;
    const auto date = editor->prose()->document()->find("Thursday");
    timing.anchor.start = date.selectionStart();
    timing.anchor.length = date.selectionEnd() - date.selectionStart();
    timing.messages = {{"m1", "Can we include the time zone?", {}, false}};
    CommentData audience;
    audience.id = "audience";
    audience.number = 2;
    const auto group = editor->prose()->document()->find("early access");
    audience.anchor.start = group.selectionStart();
    audience.anchor.length = group.selectionEnd() - group.selectionStart();
    audience.messages = {{"m2", "How many people?", {}, true}, {"m3", "There are 40 invitations.", "Morgan", true}};
    layer->setThreads({timing, audience});
    auto* tray = new CommentTray(*layer, card);
    tray->setExpanded(false);
    card->content().addWidget(tray);
    layer->dockPanel(card->content());
    auto* status = statusLabel(card, "Open a numbered pin to reply, edit or resolve.");
    card->content().addWidget(status);
    QObject::connect(quote, &Button::clicked, layer, [=] {
        const auto cursor = editor->prose()->textCursor();
        if (cursor.selectedText().contains(QChar::ParagraphSeparator) || !layer->quoteSelection())
            status->setText("Select a phrase in one line first.");
        else status->setText("Add a comment to the selected text.");
    });
    QObject::connect(place, &Button::toggled, layer, [=](bool enabled) {
        layer->setCommenting(enabled);
        place->setVariant(enabled ? Variant::Default : Variant::Outline);
        status->setText(enabled ? "Choose a line to annotate." : "Pin placement off.");
    });
    QObject::connect(resolved, &Checkbox::toggled, layer, &CommentLayer::setShowResolved);
    QObject::connect(layer, &CommentLayer::activeChanged, place, [=] {
        place->setChecked(false);
        if (layer->drafting()) status->setText("Add a comment to the selected text.");
    });
    const auto posted = [=](const QString& id, const QString&, bool sent) {
        place->setChecked(false);
        if (!sent) {
            status->setText("Draft ready to send locally.");
            layer->reveal(id);
        }
    };
    QObject::connect(layer, &CommentLayer::commentAdded, place, posted);
    QObject::connect(layer, &CommentLayer::replyAdded, place, posted);
    QObject::connect(layer, &CommentLayer::messageEdited, status, [=] { status->setText("Draft ready to send locally."); });
    QObject::connect(layer, &CommentLayer::sendRequested, status, [=](const QStringList& ids) {
        status->setText(QString("%1 thread(s) marked sent locally.").arg(ids.size()));
    });
    QObject::connect(layer, &CommentLayer::resolvedChanged, status, [=](const QString&, bool done) {
        status->setText(done ? "Resolved. Use Show resolved to reopen." : "Reopened.");
    });
    return card;
}
// [/demo:werk-comments]

// [demo:werk-review-thread] Pull request review
QWidget* reviewDemo(QWidget* parent) {
    auto* card = previewCard(parent, "Review · #84", "Filter the discussion and decide what goes into the review.");
    auto* review = new ReviewThread(card);
    review->setFilter(ReviewThread::Filter::All);
    review->setThreads({{"a", "src/schedule.cpp", 42,
                         {{"Mira", "Can we handle a missing date here?", "12 min ago", {}},
                          {"Jo", "Yes, I'll add a fallback.", "5 min ago", {}}}, false, "review://84/a"},
                        {"b", "src/schedule.cpp", 58,
                         {{"Jo", "Updated the test case.", "3 min ago", {}}}, true, "review://84/b"}});
    card->content().addWidget(review);
    card->content().addWidget(new Separator(Qt::Horizontal, card));
    auto* notes = new FindingNotes(card);
    notes->setPath("src/schedule.cpp");
    notes->setFindings({{"dates", notes->path(), 42, 44, "Guard an empty date", "Fall back to today's date before formatting.",
                         "Medium", FindingNotes::Decision::Pending, "date.value_or(today())"}});
    card->content().addWidget(notes);
    auto* status = statusLabel(card, "Choose a file or a finding.");
    card->content().addWidget(status);
    const auto navigate = [=](const QString& path, int line) {
        notes->setPath(path);
        status->setText(path + ":" + QString::number(line));
    };
    QObject::connect(review, &ReviewThread::fileRequested, card, navigate);
    QObject::connect(notes, &FindingNotes::lineRequested, card, navigate);
    QObject::connect(review, &ReviewThread::linkRequested, status, &QLabel::setText);
    QObject::connect(review, &ReviewThread::replyAdded, status, [=] { status->setText("Reply added locally."); });
    QObject::connect(review, &ReviewThread::resolvedChanged, card, [=] {
        status->setText(QString("%1 open threads").arg(review->count(ReviewThread::Filter::Open)));
    });
    QObject::connect(notes, &FindingNotes::decisionChanged, status, [=](const QString&, FindingNotes::Decision decision) {
        status->setText(decision == FindingNotes::Decision::Added ? "1 note added to review" : "No notes staged");
    });
    return card;
}
// [/demo:werk-review-thread]

} // namespace

QWidget* werkEditor(const QString& name, QWidget* parent) {
    if (name == "werk-editor") return documentDemo(parent);
    if (name == "werk-comments") return commentsDemo(parent);
    if (name == "werk-review-thread") return reviewDemo(parent);
    return nullptr;
}

} // namespace gallery
