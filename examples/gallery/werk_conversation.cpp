// SPDX-License-Identifier: MIT
#include <shadcn/werk_conversation.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/werk_tools.hpp>

#include <QHBoxLayout>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>

namespace gallery {
namespace {
using namespace shadcn;

Card* preview(QWidget* parent, const QString& title, Button* action = nullptr) {
    auto* card = new Card(parent);
    card->setAccessibleName(title);
    card->layout()->setContentsMargins(0, 15, 0, 15);
    card->content().setContentsMargins(15, 0, 15, 0);
    auto font = card->font();
    font.setPixelSize(13);
    card->setFont(font);
    auto* header = new QHBoxLayout;
    auto* label = new QLabel(title, card);
    font.setPixelSize(14);
    font.setWeight(QFont::DemiBold);
    label->setFont(font);
    label->setFixedHeight(20);
    header->addWidget(label, 1);
    if (action) header->addWidget(action);
    card->content().addLayout(header);
    return card;
}

// Measure wrapping before the canvas has assigned the card its final width.
class Status final : public QLabel {
public:
    using QLabel::QLabel;
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text()), 17}; }
    int heightForWidth(int width) const override {
        const int lines = qRound(double(QLabel::heightForWidth(width)) / fontMetrics().lineSpacing());
        return qRound(17.4 * std::max(1, lines));
    }
};

QLabel* status(QWidget* parent, const QString& text) {
    auto* result = new Status(parent);
    result->setForegroundRole(QPalette::PlaceholderText);
    result->setTextFormat(Qt::PlainText);
    result->setText(text);
    result->setWordWrap(true);
    auto font = result->font();
    font.setPixelSize(12);
    result->setFont(font);
    result->setMinimumHeight(17);
    return result;
}

class ThreadLayout final : public QHBoxLayout {
public:
    ThreadLayout(QWidget* turns, TopicRail* topics) {
        setContentsMargins(0, 0, 0, 0);
        addWidget(turns);
        addWidget(topics);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        const int rail = itemAt(1)->heightForWidth(width <= 490 ? width : 144);
        auto* turns = itemAt(0);
        const int body = turns->hasHeightForWidth() ? turns->heightForWidth(width <= 490 ? width : width - 158)
                                                    : turns->sizeHint().height();
        return width <= 490 ? rail + 10 + body : std::max(rail, body);
    }
    QSize minimumSize() const override { return {0, 0}; }
    QSize sizeHint() const override { return {610, heightForWidth(610)}; }
    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        const bool stacked = rect.width() <= 490;
        const int w = stacked ? rect.width() : 144;
        const int h = itemAt(1)->heightForWidth(w);
        itemAt(1)->setGeometry({rect.right() + 1 - w, rect.y() + (stacked ? 0 : (rect.height() - h) / 2), w, h});
        itemAt(0)->setGeometry(rect.adjusted(0, stacked ? h + 10 : 0, stacked ? 0 : -158, 0));
    }
};

// [demo:werk-conversation] Edit a turn, revise a proposal and inspect a thread report.
QWidget* conversation(QWidget* parent) {
    auto* card = preview(parent, "Release notes");
    auto* turns = new QWidget(card);
    auto* thread = new QVBoxLayout(turns);
    thread->setContentsMargins(0, 0, 0, 0);
    thread->setSpacing(12);
    auto* topics = new TopicRail(card);
    const auto now = QDateTime::currentDateTime();
    topics->setTopics({{"initial", "Collect changes", 0, now.addDays(-1)},
                       {"draft", "Draft release notes", 3, now.addSecs(-480)},
                       {"publish", "Review and publish", 7, now}});
    topics->setCurrentTurn(3);
    auto* message = new EditableUserMessage("Draft the highlights for this release.", card);
    auto* activity = new ActivityGroup(card);
    activity->setEntries({{"notes", "Read CHANGELOG.md", TraceStatus::Idle, "Found 12 entries.", "Read 1 file", TraceGlyph::File},
                          {"changes", "Compared release branches", TraceStatus::Idle, "Four commits since v1.3.", "compared branches", TraceGlyph::GitCommit}});
    auto* pending = new PendingCard(card);
    auto* info = status(card, "Edit the message or select a topic.");
    const auto propose = [=](const QString& value) {
        auto* change = &pending->setProposal("memory", "Memory", "Save a release preference?", value);
        change->editor().setFixedHeight(71);
        QObject::connect(change, &ProposalCard::targetRequested, info, [=] {
            info->setText("Release preference: " + change->value().trimmed());
        });
    };
    propose("Group changes by feature. Keep the highlights under 150 words.");
    auto* report = new ThreadReportCard(card);
    report->setPreviewLines(2);
    report->setReport("review", "Release review", "The highlights are ready.\nThe examples use the new API.\nOne migration note was added.\nNo broken links were found.");
    thread->addWidget(message);
    thread->addWidget(activity);
    thread->addWidget(pending);
    thread->addWidget(report);
    card->content().addLayout(new ThreadLayout(turns, topics));
    card->content().addWidget(info);
    auto* ask = new Button("Ask a question", card);
    ask->setVariant(Variant::Outline);
    ask->setButtonSize(ButtonSize::Xs);
    ask->setMinimumWidth(97);
    auto* reset = new Button("New proposal", card);
    reset->setButtonSize(ButtonSize::Xs);
    reset->setIcon(werkIcon("plus"));
    reset->setIconSize({14, 14});
    reset->setMinimumWidth(111);
    auto* footer = new detail::ToolRow;
    footer->addWidget(ask);
    footer->addWidget(reset);
    card->content().addLayout(footer);
    QObject::connect(message, &EditableUserMessage::editingChanged, card, [=](bool editing) {
        ask->setEnabled(!editing);
        reset->setEnabled(!editing);
        topics->setEnabled(!editing);
        activity->setEnabled(!editing);
        pending->setEnabled(!editing);
        report->setEnabled(!editing);
    });
    QObject::connect(message, &EditableUserMessage::rewindRequested, card, [=](const QString& text) {
        activity->hide();
        pending->hide();
        report->hide();
        topics->setCurrentTurn(0);
        info->setText("Rewound to: " + text);
    });
    QObject::connect(activity, &ActivityGroup::entryActivated, info, [=](const QString& id) {
        for (const auto& entry : activity->entries())
            if (entry.id == id) info->setText(entry.title + " · " + entry.detail);
    });
    QObject::connect(topics, &TopicRail::jumpRequested, card, [=](int turn) {
        if (turn && activity->isHidden()) {
            topics->setCurrentTurn(0);
            info->setText("This turn was removed when the thread was rewound.");
            return;
        }
        if (turn == 0) message->beginEdit();
        else if (turn == 3) activity->setOpen(true);
        else report->setExpanded(true);
        for (const auto& topic : topics->topics())
            if (topic.turnIndex == turn) info->setText(QString("Jumped to turn %1 · ").arg(turn) + topic.label);
    });
    QObject::connect(report, &ThreadReportCard::openRequested, card, [=] { report->setExpanded(true); });
    QObject::connect(report, &ThreadReportCard::expandedChanged, info, [=](bool expanded) {
        info->setText(expanded ? "Release review · full report" : "Release review · preview");
    });
    QObject::connect(pending, &PendingCard::answered, card, [=](const QString&, bool approved, const QString& note) {
        auto text = approved ? QString("Accepted") : QString("Declined");
        if (!note.isEmpty()) text += " · " + note;
        info->setText(text);
    });
    QObject::connect(ask, &Button::clicked, card, [=] {
        pending->show();
        auto& questions = pending->setQuestions("audience");
        const int audience = questions.addQuestion("Who is this release for?");
        questions.addChoice(audience, "teams", "Teams");
        questions.addChoice(audience, "developers", "Developers");
        info->setText("Choose the release audience.");
    });
    QObject::connect(reset, &Button::clicked, card, [=] {
        activity->show();
        report->show();
        pending->show();
        propose("Group changes by feature.");
        topics->setCurrentTurn(3);
        info->setText("Review the proposed preference.");
    });
    return card;
}
// [/demo:werk-conversation]

// [demo:werk-activity] Browse agent sessions and follow live work.
QWidget* activityDemo(QWidget* parent) {
    auto* card = preview(parent, "Workspace activity");
    auto* line = new ActivityLine(card);
    auto* message = status(card, "Search sessions or select a command.");
    auto* caption = status(line, "Pause");
    caption->setWordWrap(false);
    line->findChild<TraceLine*>()->setTrailingWidget(caption);
    auto* jobs = new JobBar(card);
    const auto setJob = [=](bool running, bool stopped = false) {
        line->setActivity(running ? "Updating preview…" : stopped ? "Preview stopped" : "Preview paused",
                          "Preview deployment", {"Build assets", "Refresh preview"}, "Select to pause or resume.");
        line->setWaiting(!running);
        caption->setText(running ? "Pause" : stopped ? "Restart" : "Resume");
        jobs->setVisible(!stopped);
        if (!stopped) jobs->setJobs({{"preview", "npm run preview", {}, running ? "Ready on :4173" : "Paused", {}}});
    };
    setJob(true);
    auto* work = new QVBoxLayout;
    work->setSpacing(3);
    work->addWidget(line);
    work->addWidget(jobs);
    auto* chips = new detail::ToolRow;
    const auto chip = [=](const QString& text, const QString& icon, const QString& detail) {
        auto* button = new Button(text, card);
        button->setVariant(Variant::Secondary);
        button->setButtonSize(ButtonSize::Xs);
        button->setIcon(werkIcon(icon));
        button->setIconSize({14, 14});
        button->setMinimumWidth(button->sizeHint().width() + 4);
        auto* popup = new Popover(button);
        popup->setContentWidth(340);
        popup->content().addWidget(new Label("Memory updates", popup));
        popup->content().addWidget(status(popup, detail));
        QObject::connect(button, &Button::clicked, popup, [=] { popup->showFor(*button); });
        chips->addWidget(button);
        return button;
    };
    chip("Observed · 3.4s", "brain", "Memory observed at 2.1s · Summary saved in 3.4s.");
    auto* resumed = chip("Resumed · 6.1s", "retry", "Memory resumed at 1m 38s · Refreshed in 6.1s.");
    auto* memory = new MemoryChips(card);
    memory->setEvents({{"latest", MemoryChips::Phase::Failed, -1, -1, false, "The summary could not be saved."}});
    chips->addWidget(memory);
    auto* panel = new AgentSessionPanel(card);
    panel->setScope(AgentSessionPanel::Scope::All);
    const auto now = QDateTime::currentDateTime();
    panel->setSessions({{"Claude Code", "s1", "Make a preview build", now, "apps/site", true, "Review bundle sizes", true, true},
                        {"Codex", "s2", "Refresh the theme", now.addDays(-1), "apps/site", true, "Choose contrast tokens", true, true},
                        {"Codex", "s3", "Write migration guide", now.addDays(-9), "docs/site", false, "Audit the examples", false, true}});
    auto* sync = new SyncProgressBar(card);
    sync->setCompact(true);
    sync->setProgress({"Syncing threads", 3, 8, 4096, 16384, 2});
    card->content().addLayout(work);
    card->content().addLayout(chips);
    card->content().addWidget(panel);
    card->content().addWidget(sync);
    auto* advance = new Button("Sync next thread", card);
    advance->setButtonSize(ButtonSize::Xs);
    advance->setIcon(werkIcon("retry"));
    advance->setIconSize({14, 14});
    advance->setMinimumWidth(129);
    auto* footer = new detail::ToolRow;
    footer->addWidget(message);
    footer->addStretch();
    footer->addWidget(advance);
    card->content().addLayout(footer);
    QObject::connect(line, &ActivityLine::activated, line, [=] {
        setJob(line->isWaiting());
        message->setText(line->isWaiting() ? "Preview paused." : "Preview running.");
    });
    QObject::connect(jobs, &JobBar::showRequested, card, [=] {
        panel->setAgentFilter({});
        panel->setQuery("preview");
    });
    QObject::connect(jobs, &JobBar::stopRequested, card, [=](const QString& id) {
        jobs->removeJob(id);
        setJob(false, true);
        message->setText("Preview stopped.");
    });
    QObject::connect(memory, &MemoryChips::retryRequested, card, [=](const QString&) {
        memory->hide();
        resumed->setFocus();
        message->setText("Summary saved. Select the refresh chip for details.");
    });
    QObject::connect(panel, &AgentSessionPanel::filterChanged, message, [=] {
        const auto n = panel->visibleSessions().size();
        message->setText(panel->query().isEmpty() && panel->agentFilter().isEmpty() ? "Showing all agents."
                         : QString("%1 matching session%2.").arg(n).arg(n == 1 ? "" : "s"));
    });
    QObject::connect(panel, &AgentSessionPanel::refreshRequested, panel, [=] {
        panel->setQuery({});
        panel->setAgentFilter({});
        message->setText("Showing all agents.");
    });
    QObject::connect(panel, &AgentSessionPanel::transcriptRequested, panel, [=](const QString& agent, const QString& id) {
        for (const auto& session : panel->sessions())
            if (session.agent == agent && session.id == id) message->setText(agent + ": " + session.transcript);
    });
    QObject::connect(panel, &AgentSessionPanel::resumeRequested, panel, [=](const QString& agent, const QString& id) {
        message->setText("Resume requested: " + agent + " · " + id);
    });
    QObject::connect(panel, &AgentSessionPanel::importRequested, panel, [=](const QString& agent, const QString& id) {
        message->setText("Continue requested: " + agent + " · " + id);
    });
    QObject::connect(panel, &AgentSessionPanel::revealRequested, panel, [=] { message->setText(panel->currentSession().directory); });
    QObject::connect(advance, &Button::clicked, card, [=] {
        auto update = sync->progress();
        update.done = (update.done + 1) % (update.total + 1);
        update.bytesDone = update.done * 2048;
        update.label = update.done == update.total ? "Sync complete" : "Syncing threads";
        sync->setProgress(update);
        message->setText(update.label + " · " + sync->metricText());
    });
    return card;
}
// [/demo:werk-activity]

// [demo:werk-usage] Filter daily costs and inspect context composition.
QWidget* usageDemo(QWidget* parent) {
    auto* filters = new UsageFilters(parent);
    filters->layout()->removeWidget(&filters->resetButton());
    auto* card = preview(parent, "Usage", &filters->resetButton());
    auto* link = new UsageCard(card);
    using Facet = UsageFilters::Facet;
    filters->setOptions(Facet::Workspace, {{"docs", "Docs"}, {"app", "Desktop"}});
    filters->setOptions(Facet::Bot, {{"editor", "Editor"}, {"reviewer", "Reviewer"}});
    filters->setOptions(Facet::Model, {{"fast", "Fast"}, {"large", "Large"}});
    filters->setOptions(Facet::Kind, {{"reply", "Reply"}, {"summary", "Summary"}});
    auto* chart = new SpendChart(card);
    auto* context = new ContextBreakdown(card);
    const auto renderContext = [=](bool fresh) {
        if (fresh) context->setUsage(6000, 0, 0, 128000, {{"System prompt", 6000, "Instructions", Role::Chart2}});
        else context->setUsage(92000, 3000, 1000, 128000,
                               {{"System prompt", 6000, "Instructions and workspace", Role::Chart2},
                                {"Built-in tools", 12000, "Search, read and edit", Role::Chart3},
                                {"Conversation", 78000, "Messages and tool results", Role::Chart1}});
        auto& chat = context->newChatButton();
        chat.setText(fresh ? "Restore context" : "New chat");
        chat.setAccessibleName(chat.text());
        chat.show();
    };
    renderContext(false);
    auto* info = status(card, "Select a column to inspect spend or choose a context category.");
    card->content().addWidget(link);
    card->content().addWidget(filters);
    card->content().addWidget(chart);
    card->content().addWidget(context);
    card->content().addWidget(info);
    const auto refresh = [=] {
        QList<SpendBucket> days;
        for (int i = 0; i < 7; ++i) {
            const auto date = QDate::currentDate().addDays(i - 6);
            SpendBucket bucket;
            bucket.key = date.toString(Qt::ISODate);
            bucket.label = date.toString("ddd d");
            bucket.axisLabel = date.toString("ddd");
            bucket.current = i == 6;
            for (int j = 0; j < 4; ++j) {
                const bool bot = j >= 2;
                if (!filters->matches(j % 2 ? "docs" : "app", bot ? (j == 2 ? "editor" : "reviewer") : "",
                                      (i + j) % 2 ? "large" : "fast", (i + j) % 3 ? "reply" : "summary")) continue;
                const double cost = .13 * (1 + (i * i + j * 3) % 11);
                bucket.cost += cost;
                bucket.tokens += (i + 2) * 1280;
                bucket.cachedTokens += 350;
                bucket.calls += j + 1;
                auto& units = bot ? bucket.bots : bucket.tasks;
                units.totalCost += cost;
                ++units.count;
                units.calls += j + 1;
                if (bot) bucket.planCost += cost;
            }
            days << bucket;
        }
        link->setDays(days);
        chart->setBuckets(days);
    };
    refresh();
    const auto announce = [=] {
        int tasks = 0, bots = 0;
        QString period = "Last 7 days";
        for (const auto& day : chart->buckets()) {
            if (!chart->selection().isEmpty()) {
                if (chart->selection() != day.key) continue;
                period = day.label;
            }
            tasks += day.tasks.calls;
            bots += day.bots.calls;
        }
        info->setText(tasks + bots ? QString("%1 · %2 task calls · %3 bot calls").arg(period).arg(tasks).arg(bots)
                                   : "Try a different day or clear the filters.");
    };
    QObject::connect(filters, &UsageFilters::filtersChanged, card, [=] { refresh(); announce(); });
    QObject::connect(link, &UsageCard::openRequested, card, [=] {
        if (link->isActive()) chart->clearSelection();
        else chart->setSelection(QDate::currentDate().toString(Qt::ISODate));
    });
    QObject::connect(chart, &SpendChart::selectionChanged, link, [=](const QString& key) {
        link->setActive(key == QDate::currentDate().toString(Qt::ISODate));
        announce();
    });
    QObject::connect(context, &ContextBreakdown::newChatRequested, card, [=] {
        const bool fresh = context->usedTokens() != 6000;
        renderContext(fresh);
        info->setText(fresh ? "New chat · context reset" : "Context restored.");
    });
    QObject::connect(context, &ContextBreakdown::detailsRequested, card, [=] {
        const QLocale number(QLocale::English, QLocale::UnitedStates);
        info->setText(QString("%1 used · %2 free").arg(number.toString(context->usedTokens()), number.toString(context->freeTokens())));
    });
    QObject::connect(context, &ContextBreakdown::sliceActivated, card, [=](int index) {
        const auto slice = context->slices().at(index);
        info->setText(slice.label + " · " + slice.hint);
    });
    return card;
}
// [/demo:werk-usage]

} // namespace

QWidget* werkConversation(const QString& name, QWidget* parent) {
    if (name == "werk-conversation") return conversation(parent);
    if (name == "werk-activity") return activityDemo(parent);
    if (name == "werk-usage") return usageDemo(parent);
    return nullptr;
}

} // namespace gallery
