// SPDX-License-Identifier: MIT
#include <shadcn/knowledge.hpp>
#include <shadcn/data.hpp>
#include <shadcn/rows.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <algorithm>

namespace shadcn {
namespace {
class Columns final : public QBoxLayout {
public:
    explicit Columns(Card* card) : QBoxLayout(TopToBottom) {
        card->content().addLayout(this);
        setSpacing(16);
        card->installEventFilter(this);
    }
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Resize)
            setDirection(static_cast<QResizeEvent*>(event)->size().width() < 600 ? TopToBottom : LeftToRight);
        return false;
    }
};

QLabel* note(QWidget* parent, const QString& text = {}) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

Button* button(QWidget* parent, const QString& name, const QString& icon, bool compact = false) {
    auto* b = new Button(compact ? QString() : name, parent);
    b->setAccessibleName(name);
    b->setIcon(werkIcon(icon));
    b->setButtonSize(compact ? ButtonSize::IconSm : ButtonSize::Sm);
    if (compact) { b->setToolTip(name); b->setVariant(Variant::Ghost); }
    return b;
}

void clearRows(QVBoxLayout* rows) {
    while (auto* item = rows->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
}

const QRegularExpression variable(R"(\{([A-Za-z0-9_-]+)\})");
} // namespace

PromptLibrary::PromptLibrary(QWidget* parent) : Card(parent) {
    auto* columns = new Columns(this);
    picker_ = new Command(this);
    picker_->setEmptyText(tr("No matching templates"));
    picker_->list().setAccessibleName(tr("Templates"));
    picker_->list().setMaximumHeight(160);
    search().setAccessibleName(tr("Search templates"));
    search().setPlaceholderText(tr("Search templates"));
    search().addAction(werkIcon("search"), QLineEdit::LeadingPosition);
    columns->addWidget(picker_, 2, Qt::AlignTop);
    auto* pane = new QVBoxLayout;
    columns->addLayout(pane, 3);
    fields_ = new QVBoxLayout;
    pane->addLayout(fields_);
    preview_ = new Textarea(this);
    preview_->setAccessibleName(tr("Prompt preview"));
    preview_->setReadOnly(true);
    preview_->setTabChangesFocus(true);
    preview_->setFixedHeight(104);
    pane->addWidget(new Label(tr("Preview"), this));
    pane->addWidget(preview_);
    status_ = note(this);
    copy_ = new CopyButton(this);
    copy_->setButtonSize(ButtonSize::IconSm);
    copy_->setLabel(tr("Copy prompt"));
    use_ = button(this, tr("Use prompt"), "arrow-up");
    footer().addWidget(status_, 1);
    footer().addWidget(copy_);
    footer().addWidget(use_);
    connect(&picker_->list(), &QListWidget::currentRowChanged, this, &PromptLibrary::select);
    connect(use_, &Button::clicked, this, [this] { emit used(currentId(), prompt()); });
    setTemplates({});
}

Input& PromptLibrary::search() const { return picker_->search(); }
QString PromptLibrary::currentId() const { return row_ < 0 ? QString() : templates_.at(row_).id; }
QString PromptLibrary::prompt() const { return copy_->copyText(); }

void PromptLibrary::setTemplates(const QList<PromptTemplate>& templates) {
    templates_ = templates;
    QList<CommandEntry> items;
    for (const auto& t : templates)
        items.append({t.title, t.id, {}, {t.body, t.category}, t.category});
    const QSignalBlocker guard(&picker_->list());
    picker_->setItems(items);
    for (int i = 0; i < picker_->list().count(); ++i)
        picker_->list().item(i)->setSizeHint({0, 30});
    select(picker_->list().currentRow());
}

void PromptLibrary::setCurrentId(const QString& id) {
    for (int i = 0; i < templates_.size(); ++i) {
        if (templates_.at(i).id != id) continue;
        if (picker_->list().isRowHidden(i)) search().clear();
        picker_->list().setCurrentRow(i);
        return;
    }
}

void PromptLibrary::select(int row) {
    row_ = row;
    inputs_.clear();
    clearRows(fields_);
    if (row >= 0) {
        const auto& t = templates_.at(row);
        for (const auto& match : variable.globalMatch(t.body)) {
            const auto name = match.captured(1);
            if (inputs_.contains(name)) continue;
            auto* field = new QWidget(this);
            auto* line = new QHBoxLayout(field);
            line->setContentsMargins(0, 0, 0, 0);
            auto* label = new Label(name, field);
            label->setFixedWidth(92);
            label->setWordWrap(true);
            auto* edit = new Input(field);
            edit->setAccessibleName(name);
            edit->setText(t.values.value(name));
            label->setBuddy(edit);
            line->addWidget(label);
            line->addWidget(edit);
            fields_->addWidget(field);
            inputs_.insert(name, edit);
            connect(edit, &Input::textChanged, this, [this, name](const QString& value) {
                templates_[row_].values.insert(name, value);
                render();
            });
            connect(edit, &Input::returnPressed, use_, &Button::click);
        }
    }
    render();
    emit currentChanged(currentId());
}

void PromptLibrary::render() {
    QString text;
    int filled = 0;
    for (auto* input : std::as_const(inputs_)) filled += !input->text().trimmed().isEmpty();
    if (row_ >= 0) {
        const auto& t = templates_.at(row_);
        qsizetype pos = 0;
        for (const auto& match : variable.globalMatch(t.body)) {
            text += t.body.mid(pos, match.capturedStart() - pos);
            const auto value = t.values.value(match.captured(1));
            text += value.trimmed().isEmpty() ? match.captured() : value;
            pos = match.capturedEnd();
        }
        text += t.body.mid(pos);
    }
    ready_ = !text.trimmed().isEmpty() && filled == inputs_.size();
    use_->setEnabled(ready_);
    copy_->setEnabled(!text.isEmpty());
    status_->setText(row_ < 0 ? tr("No template selected") :
        tr("%1/%2 filled · ~%3 tokens").arg(filled).arg(inputs_.size()).arg((text.size() + 3) / 4));
    if (prompt() == text) return;
    preview_->setPlainText(text);
    copy_->setCopyText(text);
    emit promptChanged(text);
}

MemoryPanel::MemoryPanel(QWidget* parent) : Card(parent) {
    auto* filters = new QHBoxLayout;
    search_ = new Input(this);
    search_->setPlaceholderText(tr("Search memories"));
    search_->setAccessibleName(tr("Search memories"));
    search_->addAction(werkIcon("search"), QLineEdit::LeadingPosition);
    scope_ = new Select(this);
    scope_->setAccessibleName(tr("Memory scope"));
    scope_->setMaximumWidth(156);
    filters->addWidget(search_, 1);
    filters->addWidget(scope_);
    content().addLayout(filters);
    rows_ = new QVBoxLayout;
    content().addLayout(rows_);
    status_ = note(this);
    footer().addWidget(status_);
    connect(search_, &Input::textChanged, this, &MemoryPanel::filter);
    connect(scope_, &Select::currentIndexChanged, this, [this] { filter(); emit scopeChanged(scope()); });
    setMemories({});
}

QString MemoryPanel::scope() const { return scope_->currentData().toString(); }
void MemoryPanel::setScope(const QString& value) {
    const int index = value.isEmpty() ? 0 : scope_->findData(value);
    if (index >= 0) scope_->setCurrentIndex(index);
}

void MemoryPanel::setMemories(const QList<MemoryEntry>& memories) {
    entries_ = memories;
    const auto previous = scope();
    const QSignalBlocker guard(scope_);
    scope_->clear();
    scope_->addItem(tr("All scopes"));
    for (const auto& e : memories)
        if (!e.scope.isEmpty() && scope_->findData(e.scope) < 0) scope_->addItem(e.scope, e.scope);
    setScope(previous);
    rebuild();
    if (previous != scope()) emit scopeChanged(scope());
}

void MemoryPanel::rebuild(const QString& editing) {
    clearRows(rows_);
    std::stable_partition(entries_.begin(), entries_.end(), [](const auto& e) { return e.pinned; });
    for (const auto& e : std::as_const(entries_)) {
        auto* row = new QWidget(this);
        rows_->addWidget(row);
        auto* stack = new QVBoxLayout(row);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(6);
        stack->addWidget(new Separator(Qt::Horizontal, row));
        auto* tools = new QHBoxLayout;
        tools->setSpacing(4);
        tools->addWidget(note(row, e.source.isEmpty() ? e.scope : e.scope + " · " + e.source), 1);
        const auto id = e.id;
        if (!editing.isEmpty() && editing == id) {
            auto* edit = new Textarea(row);
            edit->setAccessibleName(tr("Memory text"));
            edit->setPlainText(e.text);
            edit->setTabChangesFocus(true);
            edit->setFixedHeight(80);
            stack->addWidget(edit);
            auto* cancel = button(row, tr("Cancel"), "x", true);
            auto* save = button(row, tr("Save"), "check");
            tools->addWidget(cancel);
            tools->addWidget(save);
            connect(cancel, &Button::clicked, this, [this] { rebuild(); });
            connect(save, &Button::clicked, this, [this, id, edit] { editMemory(id, edit->toPlainText()); });
            connect(edit, &Textarea::textChanged, save, [save, edit] { save->setEnabled(!edit->toPlainText().trimmed().isEmpty()); });
            edit->setFocus();
        } else {
            auto* text = note(row, e.text);
            text->setForegroundRole(QPalette::WindowText);
            stack->addWidget(text);
            auto* pin = button(row, e.pinned ? tr("Unpin") : tr("Pin"), "pin", true);
            if (e.pinned) pin->setVariant(Variant::Secondary);
            auto* edit = button(row, tr("Edit"), "pencil", true);
            auto* remove = button(row, tr("Delete"), "trash", true);
            tools->addWidget(pin);
            tools->addWidget(edit);
            tools->addWidget(remove);
            connect(pin, &Button::clicked, this, [this, id, pinned = e.pinned] { setPinned(id, !pinned); });
            connect(edit, &Button::clicked, this, [this, id] { rebuild(id); });
            connect(remove, &Button::clicked, this, [this, id] { removeMemory(id); });
        }
        stack->addLayout(tools);
    }
    filter();
}

void MemoryPanel::filter() {
    const auto query = search_->text().trimmed();
    int count = 0;
    for (int i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_.at(i);
        const bool match = (scope().isEmpty() || scope() == e.scope) &&
            (e.text + ' ' + e.source + ' ' + e.scope).contains(query, Qt::CaseInsensitive);
        rows_->itemAt(i)->widget()->setVisible(match);
        count += match;
    }
    status_->setText(count ? tr("Showing %1 of %2 memories").arg(count).arg(entries_.size()) : tr("No matching memories"));
}

QStringList MemoryPanel::visibleIds() const {
    QStringList ids;
    for (int i = 0; i < entries_.size(); ++i)
        if (!rows_->itemAt(i)->widget()->isHidden()) ids << entries_.at(i).id;
    return ids;
}

void MemoryPanel::setPinned(const QString& id, bool pinned) {
    auto it = std::ranges::find(entries_, id, &MemoryEntry::id);
    if (it == entries_.end() || it->pinned == pinned) return;
    it->pinned = pinned;
    rebuild();
    emit pinnedChanged(id, pinned);
}

void MemoryPanel::editMemory(const QString& id, const QString& text) {
    auto it = std::ranges::find(entries_, id, &MemoryEntry::id);
    if (it == entries_.end() || text.trimmed().isEmpty()) return;
    const bool changed = it->text != text;
    it->text = text;
    rebuild();
    if (changed) emit memoryEdited(id, text);
}

void MemoryPanel::removeMemory(const QString& id) {
    auto it = std::ranges::find(entries_, id, &MemoryEntry::id);
    if (it == entries_.end()) return;
    entries_.erase(it);
    setMemories(entries_);
    emit memoryRemoved(id);
}

double EvaluationRun::averageScore() const {
    double total = 0;
    for (const auto& c : cases) total += c.score;
    return cases.isEmpty() ? 0 : total / double(cases.size());
}

double EvaluationRun::passPercent() const {
    double points = 0;
    for (const auto& c : cases) points += c.score >= 4 ? 100 : c.score == 3 ? 50 : 0;
    return cases.isEmpty() ? 0 : points / double(cases.size());
}

double EvaluationRun::medianLatencyMs() const {
    if (cases.isEmpty()) return 0;
    QList<int> times;
    for (const auto& c : cases) times << c.latencyMs;
    std::ranges::sort(times);
    return (double(times.at((times.size() - 1) / 2)) + times.at(times.size() / 2)) / 2;
}

namespace {
double result(const EvaluationRun& run, ExperimentCard::Metric metric) {
    if (metric == ExperimentCard::Metric::Latency) return run.medianLatencyMs();
    return metric == ExperimentCard::Metric::Score ? run.averageScore() : run.passPercent();
}

ListView* list(Card* card, const QString& title) {
    auto* view = new ListView(card);
    view->setAccessibleName(title);
    view->setModel(new QStandardItemModel(view));
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setCompact(true);
    return view;
}

QStandardItem* record(const QString& name, const QString& meta, const QString& value, const QString& data) {
    auto* item = new QStandardItem(name);
    item->setData(meta, int(RowRole::Description));
    item->setData(value, int(RowRole::TrailingText));
    item->setData(data, Qt::UserRole);
    return item;
}
} // namespace

ExperimentCard::ExperimentCard(QWidget* parent) : Card(parent) {
    setTitle(tr("Evaluation runs"));
    metric_ = new Select(this);
    metric_->setAccessibleName(tr("Comparison metric"));
    metric_->addItems({tr("Score"), tr("Pass rate"), tr("Latency p50")});
    action().addWidget(metric_);
    auto* columns = new Columns(this);
    comparison_ = list(this, tr("Runs"));
    comparison_->showProgress();
    cases_ = list(this, tr("Test cases"));
    for (auto* view : {comparison_, cases_}) {
        auto* stack = new QVBoxLayout;
        columns->addLayout(stack, 1);
        stack->addWidget(new Label(view->accessibleName(), this));
        stack->addWidget(view);
    }
    detail_ = note(this);
    content().addWidget(detail_);
    choose_ = button(this, tr("Choose winner"), "check");
    footer().addStretch();
    footer().addWidget(choose_);
    connect(metric_, &Select::currentIndexChanged, this, [this] { compare(); emit metricChanged(currentMetric()); });
    connect(comparison_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] {
        inspect();
        emit runChanged(currentRunId());
    });
    connect(cases_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
        detail_->setText(index.data(Qt::UserRole).toString());
    });
    connect(choose_, &Button::clicked, this, [this] { emit winnerChosen(currentRunId()); });
    compare();
}

void ExperimentCard::setRuns(const QList<EvaluationRun>& runs) { runs_ = runs; compare(); }
ExperimentCard::Metric ExperimentCard::currentMetric() const { return Metric(metric_->currentIndex()); }
void ExperimentCard::setMetric(Metric value) { metric_->setCurrentIndex(int(value)); }
QString ExperimentCard::currentRunId() const { return comparison_->currentIndex().data(Qt::UserRole).toString(); }
void ExperimentCard::setCurrentRunId(const QString& id) {
    for (int i = 0; i < runs_.size(); ++i)
        if (runs_.at(i).id == id) { comparison_->setCurrentIndex(comparison_->model()->index(i, 0)); return; }
}

QString ExperimentCard::leaderId() const {
    QString best;
    double high = 0;
    for (const auto& run : runs_) {
        if (run.cases.isEmpty()) continue;
        const auto value = result(run, currentMetric()) * (currentMetric() == Metric::Latency ? -1 : 1);
        if (best.isEmpty() || value > high) { best = run.id; high = value; }
    }
    return best;
}

void ExperimentCard::compare() {
    const auto previous = currentRunId();
    const auto leader = leaderId();
    auto* model = static_cast<QStandardItemModel*>(comparison_->model());
    QSignalBlocker guard(comparison_->selectionModel());
    model->clear();
    double scale = currentMetric() == Metric::Score ? 5 : 100;
    if (currentMetric() == Metric::Latency)
        for (const auto& run : std::as_const(runs_)) scale = std::max(scale, run.medianLatencyMs());
    const auto suffix = currentMetric() == Metric::Score ? tr("/5") : currentMetric() == Metric::PassRate ? tr("%") : tr(" ms");
    setDescription(tr("No recorded results"));
    for (const auto& run : std::as_const(runs_)) {
        const auto value = result(run, currentMetric());
        const auto& base = runs_.first();
        QString meta = tr("%1 cases").arg(run.cases.size());
        if (run.id == base.id) meta += tr(" · Baseline");
        else if (!base.cases.isEmpty() && !run.cases.isEmpty()) {
            const auto delta = value - result(base, currentMetric());
            meta += tr(" · %1 vs base").arg((delta > 0 ? "+" : "") + QString::number(delta, 'f', 1));
        }
        auto* item = record(run.name, meta, run.cases.isEmpty() ? tr("—") : QString::number(value, 'f', 1) + suffix, run.id);
        item->setData(value / scale, int(RowRole::Progress));
        model->appendRow(item);
        if (run.id == leader) setDescription(tr("Leading: %1").arg(run.name));
    }
    comparison_->setFixedHeight(comparison_->rowHeight() * std::min(4, model->rowCount()));
    setCurrentRunId(previous);
    if (!comparison_->currentIndex().isValid()) comparison_->setCurrentIndex(model->index(0, 0));
    guard.unblock();
    inspect();
    if (previous != currentRunId()) emit runChanged(currentRunId());
}

void ExperimentCard::inspect() {
    auto* model = static_cast<QStandardItemModel*>(cases_->model());
    model->clear();
    const int row = comparison_->currentIndex().row();
    if (row >= 0) {
        for (const auto& c : runs_.at(row).cases) {
            const auto verdict = c.score >= 4 ? tr("Pass") : c.score == 3 ? tr("Partial") : tr("Fail");
            model->appendRow(record(c.input, tr("%1 · %2 ms").arg(verdict).arg(c.latencyMs),
                tr("%1/5").arg(c.score), tr("Expected: %1\nOutput: %2").arg(c.expected, c.output)));
        }
    }
    cases_->setFixedHeight(cases_->rowHeight() * std::min(4, model->rowCount()));
    cases_->setCurrentIndex(model->index(0, 0));
    choose_->setEnabled(model->rowCount() > 0);
    if (!model->rowCount()) detail_->setText(tr("No cases in this run."));
}
} // namespace shadcn
