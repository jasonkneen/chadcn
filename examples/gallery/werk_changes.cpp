// SPDX-License-Identifier: MIT
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_icons.hpp>

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QVBoxLayout>

namespace gallery {
namespace {
using namespace shadcn;

Button* resetButton(QWidget* parent) {
    auto* reset = new Button(QStringLiteral("Reset"), parent);
    reset->setButtonSize(ButtonSize::Sm);
    reset->setFixedHeight(24);
    auto font = reset->font();
    font.setPixelSize(12);
    reset->setFont(font);
    reset->setVariant(Variant::Ghost);
    reset->setIcon(werkIcon("retry"));
    reset->setIconSize({14, 14});
    return reset;
}

QLabel* note(QWidget* parent, const QString& text) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    auto font = label->font();
    font.setPixelSize(12);
    label->setFont(font);
    label->setForegroundRole(QPalette::PlaceholderText);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}

void diffDemo(QWidget* page, QVBoxLayout* layout) {
    const auto path = QStringLiteral("src/greeting.cpp");
    const auto before = QStringLiteral("QString greet(QString name) {\n"
                                      "    return name;\n"
                                      "}\n");
    auto* tools = new QHBoxLayout;
    tools->setSpacing(8);
    auto* title = new QLabel(QStringLiteral("Edit the working copy"), page);
    auto titleFont = title->font();
    titleFont.setPixelSize(14);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    title->setWordWrap(true);
    tools->addWidget(title, 1);
    auto* mode = new DiffLayout(page);
    tools->addWidget(mode);
    layout->addLayout(tools);
    auto* editor = new CodeEditor(page);
    editor->setFilePath(path);
    editor->setAccessibleName(QStringLiteral("Working copy"));
    const auto working = QStringLiteral("QString greet(QString name) {\n"
                                        "    if (name.isEmpty()) return \"Hello\";\n"
                                        "    return \"Hello, \" + name;\n"
                                        "}\n");
    editor->setLanguage(CodeEditor::Language::PlainText);
    editor->setPlainText(working);
    editor->setFixedHeight(5 * 20 + 18);
    layout->addWidget(editor);
    auto* card = new ChangeCard(page);
    layout->addWidget(card);
    auto* footer = new QHBoxLayout;
    footer->setSpacing(8);
    footer->addWidget(note(page, QStringLiteral("Select a working line to edit it.")), 1);
    auto* revert = new Button(QStringLiteral("Revert"), page);
    revert->setVariant(Variant::Outline);
    revert->setButtonSize(ButtonSize::Xs);
    auto* reset = resetButton(page);
    footer->addWidget(revert);
    footer->addWidget(reset);
    layout->addLayout(footer);
    QObject::connect(revert, &Button::clicked, editor, [=] { editor->setPlainText(before); });
    QObject::connect(reset, &Button::clicked, editor, [=] { editor->setPlainText(working); });
    const auto update = [=] {
        card->setChange(path, before, editor->toPlainText());
        card->setViewed(false);
    };
    update();
    QObject::connect(editor, &CodeEditor::textChanged, card, update);
    QObject::connect(mode, &DiffLayout::modeChanged, &card->viewer(), &DiffViewer::setMode);
    QObject::connect(card, &ChangeCard::openRequested, editor, [editor] { editor->setFocus(); });
    QObject::connect(&card->viewer(), &DiffViewer::lineActivated, editor, [editor](int, int line) {
        if (!line || !editor->goToLine(line)) return;
        auto cursor = editor->textCursor();
        cursor.select(QTextCursor::LineUnderCursor);
        editor->setTextCursor(cursor);
        editor->setFocus();
    });
}

Card* box(QWidget* parent) {
    auto* card = new Card(parent);
    card->layout()->setContentsMargins(0, 15, 0, 15);
    card->content().setContentsMargins(15, 0, 15, 0);
    card->content().setSpacing(12);
    return card;
}

// CSS auto-fit: two equal panels when each has at least 265px, otherwise stack.
class GitPanels final : public QWidget {
public:
    explicit GitPanels(QWidget* parent) : QWidget(parent), panels_(new QHBoxLayout(this)) {
        panels_->setContentsMargins(0, 0, 0, 0);
        panels_->setSpacing(12);
        panels_->setSizeConstraint(QLayout::SetNoConstraint);
    }
    QSize minimumSizeHint() const override { return {0, panels_->minimumSize().height()}; }
    void addPanel(QWidget* panel) { panels_->addWidget(panel, 1, Qt::AlignTop); }
protected:
    void resizeEvent(QResizeEvent* event) override {
        const bool stack = event->size().width() < 2 * 265 + 12;
        const auto direction = stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        if (direction != panels_->direction()) {
            panels_->setDirection(direction);
            for (int i = 0; i < panels_->count(); ++i) panels_->setStretch(i, stack ? 0 : 1);
            updateGeometry();
        }
        QWidget::resizeEvent(event);
    }
private:
    QBoxLayout* panels_;
};

void gitDemo(QWidget* page, QVBoxLayout* layout) {
    auto* top = box(page);
    auto* branches = new BranchPicker(top);
    branches->setBranches({{QStringLiteral("main"), true, {}}, {QStringLiteral("feat/search"), false, {}},
                           {QStringLiteral("docs"), false, QStringLiteral("Website")}}, QStringLiteral("feat/search"));
    branches->setDirtyCount(2);
    auto* bar = new ChangesBar(top);
    bar->setLeadingWidget(branches);
    bar->setChanges(2, 24, 6);
    bar->setUnpushed(1);
    top->content().addWidget(bar);
    auto* files = box(top);
    files->layout()->setContentsMargins(0, 11, 0, 11);
    files->content().setContentsMargins(11, 0, 11, 0);
    files->content().setSpacing(8);
    const auto fileRow = [files](const QString& path, int added, int removed) {
        auto* row = new QHBoxLayout;
        auto* file = new QLabel(path, files);
        auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        font.setPixelSize(12);
        file->setFont(font);
        file->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        row->addWidget(file, 1);
        auto* stat = new DiffStat(files);
        stat->setCounts(added, removed);
        row->addWidget(stat);
        files->content().addLayout(row);
    };
    fileRow(QStringLiteral("src/search.cpp"), 18, 4);
    fileRow(QStringLiteral("tests/search.cpp"), 6, 2);
    top->content().addWidget(files);
    files->hide();
    auto* controls = new QHBoxLayout;
    controls->setSpacing(8);
    auto* running = new Checkbox(QStringLiteral("Agent running"), top);
    auto* busy = new Checkbox(QStringLiteral("Busy"), top);
    auto checkFont = top->font();
    checkFont.setPixelSize(12);
    for (auto* check : {running, busy}) {
        check->setFont(checkFont);
        controls->addWidget(check);
    }
    auto* reset = resetButton(top);
    controls->addStretch();
    controls->addWidget(reset);
    top->content().addLayout(controls);
    layout->addWidget(top);
    auto* panels = new GitPanels(page);
    auto* history = box(panels);
    auto* timeline = new CommitTimeline(history);
    history->content().addWidget(timeline);
    const auto now = QDateTime::currentDateTimeUtc();
    timeline->setCommits({{QStringLiteral("0ee27f6"), QStringLiteral("Keyboard search"), QStringLiteral("Ari"), now.addSecs(-300), {}},
                          {QStringLiteral("b8b2b17"), QStringLiteral("Index documents"), QStringLiteral("Sam"), now.addDays(-1),
                           {QStringLiteral("origin/main")}}}, QStringLiteral("origin/main"));
    panels->addPanel(history);
    auto* pr = new PullRequestCard(panels);
    PullRequestCard::PullRequest request;
    request.number = 42;
    request.title = QStringLiteral("Search");
    request.branch = QStringLiteral("feat/search");
    request.base = QStringLiteral("main");
    request.author = QStringLiteral("ari");
    request.review = PullRequestCard::Review::Required;
    request.url = QUrl(QStringLiteral("https://example.org/pull/42"));
    request.checks = {{QStringLiteral("Build"), ChecksList::Status::Passed, {}, 28, {}},
                      {QStringLiteral("Tests"), ChecksList::Status::Failed, {}, 45, {}}};
    pr->setPullRequest(request);
    pr->setExpanded(true);
    panels->addPanel(pr);
    layout->addWidget(panels);
    const auto initial = QStringLiteral("Local preview · No changes leave this page.");
    auto* status = note(page, initial);
    layout->addWidget(status);
    const auto preview = [status](const QString& text) { status->setText(QStringLiteral("Local preview · ") + text); };
    QObject::connect(running, &Checkbox::toggled, bar, &ChangesBar::setRunning);
    QObject::connect(busy, &Checkbox::toggled, bar, &ChangesBar::setBusy);
    QObject::connect(busy, &Checkbox::toggled, branches, &BranchPicker::setBusy);
    const auto initialBranches = branches->branches();
    const auto initialCommits = timeline->commits();
    QObject::connect(reset, &Button::clicked, page, [=] {
        bar->cancelCommit();
        running->setChecked(false);
        busy->setChecked(false);
        branches->setBranches(initialBranches, request.branch);
        branches->setDirtyCount(2);
        bar->setChanges(2, 24, 6);
        bar->setUnpushed(1);
        files->hide();
        bar->setReviewExpanded(false);
        timeline->setFilter({});
        timeline->setCommits(initialCommits, QStringLiteral("origin/main"));
        pr->setPullRequest(request);
        pr->setExpanded(true);
        pr->checksList().setCollapsed(false);
        status->setText(initial);
    });
    QObject::connect(branches, &BranchPicker::switchRequested, page, [=](const QString& name, BranchPicker::SwitchAction) {
        branches->setCurrentBranch(name);
        preview(QStringLiteral("Switch to ") + name);
    });
    QObject::connect(branches, &BranchPicker::createRequested, page, [=](const QString& name) {
        auto items = branches->branches();
        items.append({name, false, {}});
        branches->setBranches(items, name);
        preview(QStringLiteral("Create ") + name);
    });
    QObject::connect(branches, &BranchPicker::worktreeRequested, page, [=](const QString& name) {
        preview(QStringLiteral("New worktree ") + name);
    });
    QObject::connect(branches, &BranchPicker::goToWorktreeRequested, page, [=](const QString& name) {
        preview(QStringLiteral("Go to worktree ") + name);
    });
    QObject::connect(timeline, &CommitTimeline::commitActivated, page, preview);
    QObject::connect(timeline, &CommitTimeline::refreshRequested, page, [=] { preview(QStringLiteral("Refresh commits")); });
    QObject::connect(bar, &ChangesBar::commitRequested, page, [=](const QString& text) {
        preview(QStringLiteral("Commit: ") + text);
    });
    QObject::connect(bar, &ChangesBar::agentCommitRequested, page, [=] { preview(QStringLiteral("Agent commit")); });
    QObject::connect(bar, &ChangesBar::pushRequested, page, [=] { preview(QStringLiteral("Push one commit")); });
    QObject::connect(bar, &ChangesBar::reviewRequested, page, [=] {
        files->setVisible(files->isHidden());
        bar->setReviewExpanded(!files->isHidden());
        preview(QStringLiteral("Review two changed files"));
    });
    QObject::connect(pr, &PullRequestCard::openRequested, page, [=](const QUrl& url) { preview(url.toString()); });
    QObject::connect(&pr->checksList(), &ChecksList::fixRequested, page, [=](int index) {
        auto checks = pr->checksList().checks();
        checks[index].status = ChecksList::Status::Pending;
        pr->checksList().setChecks(checks);
        preview(QStringLiteral("Requested a fix for ") + checks.at(index).name);
    });
}

void conflictsDemo(QWidget* page, QVBoxLayout* layout) {
    auto* resolver = new shadcn::ConflictResolver(page);
    resolver->setConflict(QStringLiteral("src/settings.ts"),
                          QStringLiteral("export const config = {\n"
                                         "<<<<<<< HEAD\n    limit: 25,\n=======\n    limit: 50,\n>>>>>>> main\n"
                                         "    compact: true,\n"
                                         "<<<<<<< HEAD\n    order: 'recent',\n=======\n    order: 'name',\n>>>>>>> main\n"
                                         "};\n"));
    resolver->editor().setLanguage(CodeEditor::Language::PlainText);
    resolver->editor().setFixedHeight(14 * 20 + 18);
    layout->addWidget(resolver);
    const auto help = QStringLiteral("Choose a side or edit directly. Undo restores a choice.");
    auto* status = note(page, help);
    layout->addWidget(status);
    QObject::connect(resolver, &shadcn::ConflictResolver::resultChanged, page, [=] {
        status->setText(resolver->canResolve() ? QStringLiteral("Review the result, then mark resolved.") : help);
    });
    QObject::connect(resolver, &shadcn::ConflictResolver::resolveRequested, page, [=](const QString& path) {
        status->setText(QStringLiteral("Resolved locally · ") + path + QStringLiteral(" · Reset to try again"));
    });
}
} // namespace

QWidget* werkChanges(const QString& name, QWidget* parent) {
    if (name != u"werk-diff" && name != u"werk-git" && name != u"werk-conflicts") return nullptr;
    auto* page = new QWidget(parent);
    auto font = page->font();
    font.setPixelSize(13);
    page->setFont(font);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    if (name == u"werk-diff") diffDemo(page, layout);
    else if (name == u"werk-git") gitDemo(page, layout);
    else conflictsDemo(page, layout);
    return page;
}
} // namespace gallery
