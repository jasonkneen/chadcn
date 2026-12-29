// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "brands.hpp"
#include "cpp_artifact.hpp"
#include <shadcn/inline_artifact.hpp>
#include <shadcn/werk_icons.hpp>

#include <QJsonDocument>
#include <QKeyEvent>
#include <QListWidget>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextCursor>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace werkapp {
namespace {

QLabel* note(const QString& value) {
    auto* label = text(value, 13, true, QFont::Normal, true);
    label->setTextFormat(Qt::PlainText);
    label->setMinimumWidth(1);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    return label;
}

void clearRows(QVBoxLayout* layout, int from = 0) {
    while (layout->count() > from) {
        auto* child = layout->takeAt(from);
        if (auto* widget = child->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete child;
    }
}

// A usage_update describes the session window. Only the end-of-turn usage
// describes this prompt's token counts and cost; never charge the window again.
void recordUsage(Turn& turn, const QJsonObject& usage) {
    const auto count = [&usage](const QStringList& keys, qint64 previous) {
        for (const auto& key : keys) {
            const auto n = usage.value(key).toInteger(-1);
            if (n >= 0) return n;
        }
        return previous;
    };
    turn.inputTokens = count({"inputTokens", "input_tokens", "prompt_tokens"}, turn.inputTokens);
    turn.outputTokens = count({"outputTokens", "output_tokens", "completion_tokens"}, turn.outputTokens);
    const auto cost = usage.value("cost");
    const auto currency = cost.toObject().value("currency").toString(usage.value("currency").toString());
    const double amount = cost.isObject() ? cost.toObject().value("amount").toDouble(-1) : cost.toDouble(-1);
    // The store has a single cost field, not an exchange rate or a currency column.
    if (amount >= 0 && std::isfinite(amount) && (currency.isEmpty() || currency.compare("USD", Qt::CaseInsensitive) == 0)) {
        turn.cost = amount;
        turn.hasCost = true;
    }
}

QString modelName(const Shell& app, const QString& id) {
    if (id.isEmpty()) return "Model not recorded";
    const auto model = app.models.model(id);
    if (model.name.isEmpty()) return id;
    const auto provider = app.models.connection(model.connection).name;
    return provider.isEmpty() ? model.name : model.name + " · " + provider;
}

QIcon familyIcon(const Shell& app, const Model& m) {
    const auto provider = app.models.connection(m.connection).name;
    auto mark = modelIcon(m.modelId, m.name, m.connection, provider);
    if (mark.isNull()) mark = providerIcon(m.connection, provider);
    return mark.isNull() ? icon("sparkles") : mark;
}

class ModelMark final : public QWidget {
    QIcon logo_;
public:
    explicit ModelMark(QIcon logo) : logo_(std::move(logo)) {
        setFixedSize(16, 16);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(ink(Role::Foreground));
        logo_.paint(&painter, rect());
    }
};

struct Usage {
    qint64 input = 0, output = 0;
    int turns = 0, costs = 0;
    double cost = 0;

    void add(const Turn& turn) {
        ++turns;
        input += turn.inputTokens;
        output += turn.outputTokens;
        if (turn.hasCost) {
            cost += turn.cost;
            ++costs;
        }
    }
    QString detail() const {
        if (!input && !output && !costs) return "No usage reported";
        QStringList parts;
        if (input) parts << QString::number(input) + " input tokens";
        if (output) parts << QString::number(output) + " output tokens";
        if (costs) parts << "$" + QString::number(cost, 'g', 8);
        return parts.join("  ·  ");
    }
    QString count() const { return turns == 1 ? "1 turn" : QString("%1 turns").arg(turns); }
};

// Both pages are cached by the shell. Read the active thread and its saved
// turns again when shown, including after navigating between open tabs.
class HistoryView final : public QObject {
    Shell& app_;
    ScrollArea* root_;
    QVBoxLayout* rows_;
    Input* query_ = nullptr;
    QString range_ = "All time";
    QTimer refresh_;

    ModelMark* modelMark(const QString& id) const {
        auto m = app_.models.model(id);
        if (m.modelId.isEmpty()) m.modelId = id;
        return new ModelMark(familyIcon(app_, m));
    }
    void addModel(const QString& id, bool muted = false) {
        auto* host = new QWidget;
        auto* line = row(host);
        line->addWidget(modelMark(id));
        const auto label = modelName(app_, id);
        auto* name = muted ? note(label) : text(label, 14, false, QFont::Medium, true);
        name->setTextFormat(Qt::PlainText);
        name->setMinimumWidth(1);
        line->addWidget(name, 1);
        rows_->addWidget(host);
    }
    void usage() {
        Usage total;
        QMap<QString, Usage> models, threads;
        const auto now = QDateTime::currentDateTime();
        const auto filter = query_->text().trimmed();
        for (const auto& thread : app_.threads()) {
            if (thread.workspace != app_.workspaceId()) continue;
            const bool match = thread.title.contains(filter, Qt::CaseInsensitive);
            for (const auto& turn : thread.turns) {
                const auto when = turn.created.toLocalTime();
                if (range_ != "All time" && !when.isValid()) continue;
                if (range_ == "Today" && when.date() != now.date()) continue;
                if (range_ == "Last 24 hours" && when < now.addSecs(-24 * 3600)) continue;
                if (range_ == "Last 7 days" && when < now.addDays(-7)) continue;
                if (range_ == "Last 30 days" && when < now.addDays(-30)) continue;
                if (range_ == "Last 90 days" && when < now.addDays(-90)) continue;
                if (!match && !modelName(app_, turn.modelId).contains(filter, Qt::CaseInsensitive)) continue;
                total.add(turn);
                models[turn.modelId].add(turn);
                threads[thread.id].add(turn);
            }
        }
        if (!total.turns) {
            rows_->addWidget(note(filter.isEmpty() && range_ == "All time"
                ? "No turns recorded in this workspace yet." : "No turns match these filters."));
            return;
        }
        rows_->addWidget(text(total.count(), 18, false, QFont::DemiBold));
        rows_->addWidget(note(total.detail()));
        rows_->addWidget(note("Only figures reported by providers are included. Missing counts and costs are not estimated."));
        rows_->addWidget(divider());
        rows_->addWidget(text("Models", 15, false, QFont::DemiBold));
        for (auto it = models.cbegin(); it != models.cend(); ++it) {
            addModel(it.key());
            rows_->addWidget(note(it->count() + "  ·  " + it->detail()));
        }
        rows_->addWidget(divider());
        rows_->addWidget(text("Threads", 15, false, QFont::DemiBold));
        for (const auto& thread : app_.threads()) {
            const auto it = threads.constFind(thread.id);
            if (it == threads.cend()) continue;
            rows_->addWidget(item(thread.title, "messages", [this, id = thread.id] { app_.go(id); }, it->count()));
            rows_->addWidget(note(it->detail()));
        }
    }

    void context() {
        const auto thread = app_.thread(app_.activeThread());
        if (!thread.id.isEmpty()) {
            rows_->addWidget(item(thread.title, "messages", [this, id = thread.id] { app_.go(id); }));
            if (!thread.modelId.isEmpty()) addModel(thread.modelId, true);
            if (thread.contextLimit > 0)
                rows_->addWidget(note(QString("Configured context limit: %1 tokens").arg(thread.contextLimit)));
        }
        if (thread.turns.isEmpty()) {
            rows_->addWidget(note("No turns to inspect. Send a message in a thread to see its reported usage here."));
        } else {
            rows_->addWidget(note("Turn totals are not the size of the active context. The composer shows live window usage when the agent reports it."));
            for (auto it = thread.turns.crbegin(); it != thread.turns.crend(); ++it) {
                Usage stats;
                stats.add(*it);
                auto* fold = new TraceCollapsible(modelName(app_, it->modelId));
                fold->trigger().line().setTrailingWidget(modelMark(it->modelId));
                fold->setSpread(true);
                if (it->created.isValid()) fold->setDescription(it->created.toLocalTime().toString(Qt::TextDate));
                fold->addContentWidget(*note(it->prompt));
                fold->addContentWidget(*note(stats.detail()));
                if (!it->error.isEmpty()) fold->addContentWidget(*note(it->error));
                fold->setOpen(it == thread.turns.crbegin());
                rows_->addWidget(fold);
            }
        }
        rows_->addWidget(divider());
        rows_->addWidget(item("Usage", "grid", [this] { app_.go("usage"); }));
    }
    void render() {
        refresh_.stop();
        clearRows(rows_);
        if (query_) usage();
        else context();
    }
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == root_ && event->type() == QEvent::Show) render();
        return QObject::eventFilter(object, event);
    }
public:
    HistoryView(Shell& app, const Page& p, bool report) : QObject(p.root), app_(app), root_(p.root) {
        if (report) {
            auto* period = choice({"All time", "Today", "Last 24 hours", "Last 7 days", "Last 30 days", "Last 90 days"},
                                  range_, [this](const QString& value) { range_ = value; render(); });
            period->setAccessibleName("Usage period");
            p.body->addWidget(period, 0, Qt::AlignLeft);
            query_ = new Input;
            query_->setPlaceholderText("Filter threads or models…");
            query_->setAccessibleName("Filter threads or models");
            query_->setClearButtonEnabled(true);
            p.body->addWidget(query_);
            connect(query_, &Input::textChanged, this, &HistoryView::render);
        }
        auto* content = new QWidget;
        rows_ = column(content, 10);
        p.body->addWidget(content);
        p.body->addStretch();
        refresh_.setSingleShot(true);
        refresh_.setInterval(150);
        connect(&refresh_, &QTimer::timeout, this, &HistoryView::render);
        const auto changed = [this] { if (root_->isVisible()) refresh_.start(); };
        connect(&app_, &Shell::threadsChanged, this, changed);
        connect(&app_, &Shell::workspaceChanged, this, changed);
        connect(&app_.models, &ModelStore::changed, this, changed);
        root_->installEventFilter(this);
    }
};

class ContextRing final : public Button {
    int percent_ = -1;
public:
    ContextRing() {
        setButtonSize(ButtonSize::IconSm);
        setVariant(Variant::Ghost);
    }
    void display(int percent, const QString& label) {
        percent_ = percent;
        setAccessibleName(label);
        setToolTip(label);
        update();
    }
protected:
    void paintEvent(QPaintEvent* event) override {
        Button::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF circle(width() / 2. - 7, height() / 2. - 7, 14, 14);
        p.setPen(QPen(ink(Role::Border), 2.5));
        p.drawEllipse(circle);
        if (percent_ <= 0) return;
        p.setPen(QPen(ink(Role::Foreground), 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(circle, 90 * 16, -qRound(percent_ * 57.6));
    }
};

class Composer final : public QWidget {
    Shell& app_;
    QString threadId_, workspaceId_, folder_, branch_;
    Model selected_;
    ContextBreakdown* context_ = new ContextBreakdown;
    ContextRing* ring_ = new ContextRing;
    ModelSelector* models_ = new ModelSelector;
    ApprovalsPicker* approvals_ = new ApprovalsPicker;
    WorkspaceLine* line_ = new WorkspaceLine;
    Button *more_, *favorite_;
    Popover* picker_;
    MentionPicker* mentions_;
    SkillPicker* slash_;
    QJsonArray agentCommands_;
    ChipSelect* reasoning_ = new ChipSelect;
    QLabel* limit_ = text({}, 12, true);

    bool live() const { return !selected_.id.isEmpty(); }
    QString sendKey() const { return app_.preferences.value("sendKey", "Enter").toString(); }
    void updateHint() {
        const auto key = sendKey();
        prompt->editor().setToolTip(key == "Enter" ? "Enter to send · Shift+Enter for a new line"
                                                  : key + " to send · Enter for a new line");
    }
    void highlightSelection() {
        auto& list = picker_->findChild<Command*>()->list();
        for (int i = 0; i < list.count(); ++i) {
            auto* entry = list.item(i);
            if (!entry->isHidden() && entry->data(Qt::UserRole).toString() == selected_.id) {
                list.setCurrentItem(entry);
                list.scrollToItem(entry);
                break;
            }
        }
    }
    void select(const QString& id, const QString& effort) {
        const auto error = app_.models.selectModel(threadId_, id, effort);
        if (!error.isEmpty()) {
            app_.notify("Could not select model", error);
            refreshModels();
        }
    }
    void updatePermissions() {
        const auto provider=app_.agents.profile(selected_.connection);
        const auto current=provider.modeFor(threadId_);
        const bool pending=app_.agents.changingPermissions(provider.id);
        const bool follows=!threadId_.isEmpty() && !provider.threadModes.contains(threadId_);
        const auto label=permissionLabel(provider,current);
        const auto scope=threadId_.isEmpty() ? "Provider default" : follows ? "Following provider" : "This thread";
        auto choices=permissionModes(provider);
        if (!threadId_.isEmpty() && provider.threadModes.contains(threadId_))
            choices.prepend({"inherit","Use provider default",{},permissionLabel(provider)});
        const QSignalBlocker quiet(approvals_);
        approvals_->setHeading(provider.name + (threadId_.isEmpty() ? " · Default permissions" :
            follows ? " · Following provider" : " · This thread"));
        approvals_->setOptions(choices);
        approvals_->setValue(current);
        approvals_->setTriggerLabel(pending ? "Checking…" : label);
        approvals_->setTriggerIcon(current=="yolo" ? werkIcon("shield",ink(Role::Destructive)) :
                                   icon(current=="plan" ? "list-todo" : current=="accept-writes" ? "pencil" : "shield"));
        const auto summary=QString("%1 · %2 · %3").arg(provider.name,scope,pending ? "Checking permissions…" : label);
        approvals_->setAccessibleName("Permissions · "+summary);
        approvals_->setToolTip(summary.toHtmlEscaped());
        approvals_->setEnabled(canChangePermissions(provider));
    }
    bool canChangePermissions(const AgentProfile& provider) const {
#ifdef Q_OS_WASM
        Q_UNUSED(provider);
        return false;
#else
        return live() && provider.editableMode() && provider.problem.isEmpty() && provider.mode!="agent-managed"
            && !prompt->isBusy() && !app_.agents.changingPermissions(provider.id);
#endif
    }
    void choosePermission(const QString& value) {
        const auto provider=app_.agents.profile(selected_.connection);
        const auto requested=value=="inherit" ? QString{} : value;
        // Keep the confirmed selection visible until this provider acknowledges
        // the change. Picker activation never answers a pending tool request.
        updatePermissions();
        if (!canChangePermissions(provider)) return;
        // Selecting the inherited value explicitly pins it for this thread.
        if (provider.modeFor(threadId_)==requested &&
            (threadId_.isEmpty() || provider.threadModes.contains(threadId_))) return;
        app_.agents.discover(this,provider.id,[this, name=provider.name](const QString& error, const QList<Model>&, bool) {
            if (!error.isEmpty()) app_.notify(name+" permissions unchanged",error);
            updatePermissions();
            adapt();
        },requested,threadId_,agentFolder());
    }
    void refreshModels() {
        // Updating the options also synchronizes effort. Never write a model
        // selection just because another thread or provider changed.
        const QSignalBlocker quiet(models_), quietReasoning(reasoning_);
        const auto next = app_.models.selected(threadId_);
        if (next.id != selected_.id) resetContext();
        selected_ = next;
        QStringList favorites;
        QMap<QString, Favorite> pins;
        for (const auto& pin : app_.models.favorites()) {
            favorites << pin.id;
            pins.insert(pin.id, pin);
        }
        QList<ModelOption> options;
        QHash<QString, QIcon> logos;
        for (auto model : app_.models.enabledModels()) {
            if (model.id == selected_.id) model = selected_;
            else if (const auto pin = pins.constFind(model.id); pin != pins.cend()) {
                if (!pin->effort.isEmpty()) model.effort = pin->effort;
                if (pin->contextLimit > 0) model.contextLimit = pin->contextLimit;
            }
            const auto provider = app_.models.connection(model.connection).name;
            logos.insert(model.id, familyIcon(app_, model));
            QStringList detail{model.effort};
            if (model.limit() > 0) detail << formatWindow(model.limit());
            detail.removeAll(QString{});
            options.append({model.id, model.name, provider, model.efforts, model.effort, detail.join(" · "),
                            {model.tools, model.vision, !model.efforts.isEmpty(), model.structuredOutput}});
        }
        models_->setFavoriteModels(favorites);
        models_->setModels(options);
        models_->setCurrentModel(selected_.id);
        models_->setCurrentEffort(selected_.effort);
        models_->setSearchEnabled(live());
        // ModelSelector rebuilds the command rows when the selection or favorites change.
        auto& list = picker_->findChild<Command*>()->list();
        list.setIconSize({16, 16});
        for (int i = 0; i < list.count(); ++i) {
            auto* entry = list.item(i);
            const auto id = entry->data(Qt::UserRole).toString();
            if (!id.isEmpty()) entry->setIcon(logos.value(id));
        }
        models_->modelButton().setIcon(live() ? logos.value(selected_.id) : icon("plus"));
        if (!live()) models_->modelButton().setMenu(nullptr);
        else if (picker_->isVisible()) highlightSelection();
        QList<SettingsSelect::Option> levels;
        for (const auto& level : selected_.efforts) levels.append({level, level});
        reasoning_->setOptions(levels);
        reasoning_->setValue(selected_.effort);
        reasoning_->setEnabled(!levels.isEmpty());
        limit_->setVisible(live() && selected_.limit() > 0);
        if (live() && selected_.limit() > 0) {
            limit_->setText("Context · " + formatWindow(selected_.limit()));
            limit_->setToolTip(QString("Configured limit: %1 tokens").arg(selected_.limit()));
        }
        const bool pinned = app_.models.isFavorite(selected_.id);
        favorite_->setText(pinned ? "★ Favorite" : "☆ Favorite");
        favorite_->setToolTip(pinned ? "Remove from favorites" : "Save this model, effort and context");
        favorite_->setAccessibleName(favorite_->toolTip());
        updatePermissions();
        setBusy(prompt->isBusy());
        adapt();
    }
    QString workspaceLabel() const {
        if (live()) {
            const auto provider = app_.agents.profile(selected_.connection);
            if (provider.textOnly()) return provider.name + " · Text only";
            if (provider.kind == "acp-ws") return provider.name + " · Remote ACP";
            const auto path = agentFolder();
            if (!path.isEmpty()) return path;
        }
        for (const auto& workspace : app_.workspaces())
            if (workspace.id == workspaceId_) return workspace.name;
        return {};
    }
    void refreshCommands() {
        QList<CompletionEntry> entries{
            {"cpp", "cpp", "Commands", "Write a C++ artifact and render it in this thread"},
            {"canvas", "canvas", "Commands", "Create an editable node canvas", {}, {}, "/cpp Build an interactive canvas with nodes and edges: "},
            {"sketch", "sketch", "Commands", "Create a freehand sketch canvas", {}, {}, "/cpp Create a freehand sketch canvas with capture to chat. "},
            {"shadcn", "shadcn", "Skills", "Use the current shadcn-cpp library, including installed controls"}
        };
        const auto action = [&entries](const QString& command, const QString& route, const QString& description) {
            entries.append({"open:" + route, command, "Commands", description, {}, {}, QStringLiteral("")});
        };
        action("new", "new-thread", "Start a new thread");
        action("model", "models", "Connect a provider or manage models");
        action("context", "context", "View this thread’s context");
        action("usage", "usage", "View usage");
        action("changes", "changes", "View Git changes");
        action("files", "explorer", "Explore workspace files");
        action("terminal", "terminal", "Open the workspace terminal");
        action("skills", "skills", "Manage saved skills");
        action("mcp", "mcp", "Manage MCP connections");
        action("settings", "settings", "Open settings");
        const auto skills = app_.preferences.value("skills").toMap();
        for (auto it = skills.cbegin(); it != skills.cend(); ++it) {
            const auto value = it.value().toString();
            if (!value.trimmed().isEmpty())
                entries.append({"skill:" + it.key(), it.key(), "Skills", value.simplified().left(120), {}, {}, value});
        }
        for (const QJsonValue entry : agentCommands_) {
            auto name = entry["name"].toString().trimmed();
            if (name.startsWith('/')) name.remove(0,1);
            if (name.isEmpty() || name.contains('\n')) continue;
            entries.append({"agent:" + name, name, "Agent commands", entry["description"].toString(),
                            entry["input"].toObject()["hint"].toString(), name});
        }
        slash_->setEntries(entries);
    }
    void refreshMentions() {
        QList<CompletionEntry> entries;
        if (workspaceId_ == app_.workspaceId()) {
            for (const auto& path : app_.documents.keys()) entries.append({path, path, "Files"});
        }
        mentions_->setEntries(entries);
    }
    void mention() {
        if (workspaceId_ != app_.workspaceId() || app_.documents.isEmpty()) {
            app_.go("explorer");
            return;
        }
        auto& editor = prompt->editor();
        editor.setFocus();
        auto cursor = editor.textCursor();
        const bool space = cursor.position() > 0 && !editor.document()->characterAt(cursor.position() - 1).isSpace();
        cursor.insertText(space ? " @" : "@");
        editor.setTextCursor(cursor);
    }
    void more() {
        popMenu(more_, {
            {"Write a C++ artifact", [this] {
                auto draft = prompt->text();
                if (!draft.startsWith("/cpp ")) prompt->setText("/cpp " + draft);
                prompt->editor().moveCursor(QTextCursor::End);
                prompt->editor().setFocus();
            }},
            {"Browser", [this] { app_.go("browser"); }},
            {"Explorer", [this] { app_.go("explorer"); }},
            {"Changes", [this] { app_.go("changes"); }},
            {"Context details", [this] { app_.go("context"); }},
            {"Usage", [this] { app_.go("usage"); }},
            {"Workspace settings", [this] { app_.go("workspace"); }},
            {live() ? "Models" : "Connect a provider", [this] { app_.go("models"); }},
            {"Settings", [this] { app_.go("settings"); }}
        });
    }
    void adapt() {
        const int w = width();
        auto& trigger = models_->modelButton();
        auto& effort = models_->effortButton();
        approvals_->setVisible(live() && !app_.agents.profile(selected_.connection).textOnly());
        const auto permission = approvals_->value();
        const bool shortName = permission=="default" || permission=="ask" || permission=="read-only" ||
                               permission=="auto" || permission=="accept-writes";
        const bool compact = w<500 && permission!="yolo" && permission!="plan" && !(shortName && w>=266);
        if (approvals_->iconOnly()!=compact) approvals_->setIconOnly(compact);
        approvals_->setButtonSize(compact ? ButtonSize::IconSm : w<360 ? ButtonSize::Xs : ButtonSize::Sm);
        const auto modelSize = w<360 ? ButtonSize::Sm : ButtonSize::Default;
        const auto actionSize = w<300 ? ButtonSize::IconXs : ButtonSize::IconSm;
        prompt->attachButton().setButtonSize(actionSize);
        prompt->sendButton().setButtonSize(actionSize);
        more_->setButtonSize(actionSize);
        ring_->setVisible(w >= 392);
        const auto margins = prompt->layout()->contentsMargins();
        const auto metrics = button_metrics(modelSize);
        const int labelInsets = qCeil(metrics.padding + metrics.iconPadding + metrics.gap) + 6;
        int available = w - margins.left() - margins.right() - labelInsets - trigger.iconSize().width();
        const std::array<Button*, 5> controls{&prompt->attachButton(), approvals_, more_, ring_, &prompt->sendButton()};
        for (auto* b : controls) if (!b->isHidden()) available -= b->sizeHint().width() + 2;
        const int effortWidth = effort.sizeHint().width() + 6;
        effort.setVisible(!selected_.efforts.isEmpty() && w >= 520 && available - effortWidth >= 120);
        if (!effort.isHidden()) available -= effortWidth;
        QString label = live() ? selected_.name : "Connect a provider";
        // Claude's recommended model is literally named "Default (recommended)".
        // Identify it by provider so it can't be mistaken for the access level.
        if (selected_.connection=="claude" && selected_.name=="Default (recommended)")
            label = w<500 ? "Claude" : "Claude · Recommended";
        auto labelFont = trigger.font();
        labelFont.setWeight(QFont::Medium);
        const QFontMetrics fm(labelFont);
        // A recognizable provider icon is clearer than a one-letter model
        // name. Keep the full permission label available on small screens.
        const bool iconOnly = live() && (w<300 || available<42) && !trigger.icon().isNull();
        trigger.setButtonSize(iconOnly ? actionSize : modelSize);
        trigger.setText(iconOnly ? QString{} : fm.elidedText(label, Qt::ElideRight, std::max(24, available)));
        QStringList detail{label};
        if (live()) {
            detail << app_.models.connection(selected_.connection).name << selected_.effort;
            if (selected_.limit() > 0) detail << formatWindow(selected_.limit());
        }
        detail.removeAll(QString{});
        trigger.setAccessibleName(live() ? "Model: " + label : label);
        trigger.setToolTip(detail.join(" · ").toHtmlEscaped());
        picker_->setContentWidth(std::clamp(w, 240, 400));
        const auto name = workspaceLabel();
        const auto branch = w < 410 ? QString{} : fm.elidedText(branch_, Qt::ElideRight, w / 4);
        const int space = std::max(60, w - 116 - fm.horizontalAdvance(branch));
        line_->setWorkspace(fm.elidedText(name, Qt::ElideMiddle, space), branch);
        line_->setToolTip(name.toHtmlEscaped());
        line_->setAccessibleName("Workspace: " + name);
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == &prompt->editor()) {
            if (event->type() == QEvent::FocusIn) updateHint();
            if (event->type() == QEvent::KeyPress) {
                const auto* key = static_cast<QKeyEvent*>(event);
                if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && sendKey() != "Enter" &&
                    !(key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) {
                    prompt->editor().insertPlainText("\n");
                    return true;
                }
            }
        }
        return QWidget::eventFilter(object, event);
    }
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        adapt();
    }
public:
    PromptInput* const prompt = new PromptInput;
    Composer(Shell& app, const Thread& thread, const QString& id)
        : app_(app), threadId_(id == "new-thread" ? QString{} : id),
          workspaceId_(id == "new-thread" ? app.workspaceId() : thread.workspace), branch_(thread.branch) {
        for (const auto& workspace : app.workspaces())
            if (workspace.id == workspaceId_) folder_ = workspace.folder;
        if (workspaceId_ == app.workspaceId()) {
            if (folder_.isEmpty()) folder_ = app.workspaceFolder();
            if (branch_.isEmpty()) branch_ = app.workspaceBranch();
        }
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto* dock = column(this, 6);
        dock->addWidget(context_);
        dock->addWidget(prompt);
        dock->addWidget(line_);
        resetContext();
        connect(context_, &ContextBreakdown::detailsRequested, this, [this] { app_.go("context"); });
        connect(context_, &ContextBreakdown::newChatRequested, this, [this] { app_.go("new-thread"); });
        connect(context_, &ContextBreakdown::sliceActivated, this, [this] { app_.go("context"); });
        connect(ring_, &Button::clicked, this, [this](bool open) {
            if (ring_->isCheckable()) reveal(context_, open);
            else app_.go("context");
        });
        connect(line_, &WorkspaceLine::workspaceRequested, this, [this] { app_.go("workspace"); });
        connect(line_, &WorkspaceLine::branchRequested, this, [this] { app_.go("changes"); });
        connect(line_, &WorkspaceLine::changesRequested, this, [this] { app_.go("changes"); });
        connect(line_, &WorkspaceLine::terminalRequested, this, [this] { app_.go("terminal"); });

        prompt->setObjectName("werkPrompt");
        prompt->setPlaceholder(thread.turns.isEmpty() ? "Describe a task…" : "Ask a follow-up…");
        prompt->editor().setAccessibleName("Message");
        type(&prompt->editor(), 14);
        prompt->editor().installEventFilter(this);
        updateHint();
        connect(&app, &Shell::preferencesChanged, this, &Composer::updateHint);
        connect(&app, &Shell::appearanceChanged, this, &Composer::adapt);
        // Install last so an open completion list gets first refusal on Enter.
        mentions_ = new MentionPicker(prompt);
        refreshMentions();
        mentions_->attach(prompt->editor());
        slash_ = new SkillPicker(prompt);
        slash_->setObjectName("werkSlashCommands");
        slash_->setAccessibleName("Commands and skills");
        refreshCommands();
        slash_->attach(prompt->editor());
        connect(&app, &Shell::preferencesChanged, this, &Composer::refreshCommands);
        connect(slash_, &SkillPicker::picked, this, [this](const QString& id) {
            if (id.startsWith("open:")) app_.go(id.mid(5));
        });
        connect(&app, &Shell::filesChanged, this, &Composer::refreshMentions);
        connect(&app, &Shell::workspaceChanged, this, &Composer::refreshMentions);
        connect(prompt, &PromptInput::attachRequested, this, &Composer::mention);
        auto& attach = prompt->attachButton();
        attach.setVariant(Variant::Ghost);
        attach.setAccessibleName("Mention a workspace file path");
        attach.setToolTip("Mention a path with @ · File contents are not attached");
        prompt->sendButton().setButtonSize(ButtonSize::IconSm);
        connect(&prompt->editor(), &Textarea::textChanged, this, [this] { prompt->sendButton().setText({}); });
        connect(prompt, &PromptInput::submitted, this, [this] { prompt->sendButton().setText({}); });

        models_->setEfforts({});
        models_->setModels({});
        models_->setSearchEnabled(true);
        models_->setEffortLabelVisible(true);
        models_->modelButton().setObjectName("composerModel");
        picker_ = models_->findChild<Popover*>(QString{}, Qt::FindDirectChildrenOnly);
        picker_->setAccessibleName("Model and reasoning");
        picker_->content().setSpacing(0);
        picker_->content().addWidget(divider());
        auto* settings = new QWidget;
        auto* details = row(settings, 6, 6);
        reasoning_->setHeading("Reasoning effort");
        reasoning_->setAccessibleName("Reasoning effort");
        reasoning_->setPlaceholderText("No reasoning setting");
        reasoning_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        reasoning_->setButtonSize(ButtonSize::Xs);
        connect(reasoning_, &ChipSelect::activated, models_, &ModelSelector::setCurrentEffort);
        details->addWidget(reasoning_, 1);
        details->addWidget(limit_);
        picker_->content().addWidget(settings);
        auto* footer = new QWidget;
        auto* actions = row(footer, 4, 6);
        favorite_ = button({}, [this] {
            const bool pin = !app_.models.isFavorite(selected_.id);
            const auto error = app_.models.setFavorite({selected_.id, selected_.effort, selected_.limit()}, pin);
            if (!error.isEmpty()) app_.notify("Could not update favorites", error);
        }, Variant::Ghost);
        actions->addWidget(favorite_);
        actions->addStretch();
        actions->addWidget(button("Add model…", [this] { picker_->hide(); app_.go("models"); }, Variant::Ghost, "plus"));
        picker_->content().addWidget(divider());
        picker_->content().addWidget(footer);
        connect(&models_->modelButton(), &Button::clicked, this, [this] {
            if (!live()) app_.go("models");
            else highlightSelection();
        });
        for (auto* field : {&models_->modelButton(), &models_->effortButton()}) {
            field->setVariant(Variant::Ghost);
            field->setButtonSize(ButtonSize::Default);
        }
        models_->modelButton().setIconSize({16, 16});
        models_->effortButton().setIcon(icon("chevron-down"));
        models_->effortButton().setIconSize({12, 12});
        models_->effortButton().setLayoutDirection(Qt::RightToLeft);
        connect(models_, &ModelSelector::modelChanged, this, [this](const QString& id) {
            select(id, models_->currentEffort());
        });
        connect(models_, &ModelSelector::effortChanged, this, [this](const QString& effort) {
            if (models_->currentModel() == selected_.id && live()) select(selected_.id, effort);
        });
        approvals_->setObjectName("composerPermissions");
        approvals_->setIconOnly(true);
        approvals_->setButtonSize(ButtonSize::IconSm);
        approvals_->setVariant(Variant::Ghost);
        connect(approvals_, &SettingsSelect::activated, this, &Composer::choosePermission);
        connect(&app.agents, &Agents::permissionPendingChanged, this, [this] {
            updatePermissions();
            adapt();
        });
        more_ = button({}, [this] { more(); }, Variant::Ghost, "ellipsis");
        more_->setAccessibleName("More composer actions");
        more_->setButtonSize(ButtonSize::IconSm);
        more_->setToolTip(more_->accessibleName());
        auto& toolbar = prompt->toolbar();
        toolbar.setSpacing(2);
        toolbar.insertWidget(1, models_);
        toolbar.insertWidget(2, approvals_);
        prompt->addToolbarWidget(*more_);
        prompt->addToolbarWidget(*ring_);
        connect(&app.models, &ModelStore::changed, this, &Composer::refreshModels);
        connect(&app.agents, &Agents::profilesChanged, this, &Composer::refreshModels);
        refreshModels();
    }
    void setAgentCommands(const QJsonArray& commands) {
        agentCommands_ = commands;
        refreshCommands();
    }
    Model model() const { return selected_; }
    QString agentFolder() const {
        if (app_.agents.profile(selected_.connection).kind != "cli") return {};
#ifndef Q_OS_WASM
        if (!folder_.isEmpty()) return folder_;
#endif
        return app_.agents.workspace();
    }
    void setBusy(bool busy) {
        prompt->setBusy(busy);
        auto& send = prompt->sendButton();
        send.setText({});
        send.setIcon(icon(busy ? "square" : "arrow-up"));
        send.setToolTip(busy ? "Stop response" : live() ? "Send to " + selected_.name : "Connect a provider to send");
        models_->setEnabled(!busy);
        approvals_->setEnabled(canChangePermissions(app_.agents.profile(selected_.connection)));
    }
    void setUsage(int used, int window) {
        if (used < 0) return;
        const auto label = window > 0 ? QString("Context · %1 / %2 tokens").arg(used).arg(window)
                                      : QString("Context · %1 tokens used · Limit unknown").arg(used);
        context_->setUsage(used, 0, 0, window, {{"Used", used, label, Role::Chart1}});
        ring_->setCheckable(true);
        ring_->display(window > 0 ? context_->percent() : -1, label);
    }
    void resetContext() {
        context_->hide();
        ring_->setChecked(false);
        ring_->setCheckable(false);
        ring_->display(-1, "Context details · Window usage not reported");
    }
};

AssistantMessage* reply(const QString& markdown) {
    auto* message = new AssistantMessage;
    message->setObjectName("werkReply");
    message->setProperty("shadcnCompactLists",true);
    message->setAccessibleName("Agent response");
    // Inherit the UI font so new and restored messages follow Appearance.
    message->setActionsVisible(false);
    message->setMarkdown(markdown);
    message->setMinimumWidth(1);
    return message;
}

using ArtifactEdit = std::function<void(const QString&, QJsonObject)>;

// Only the Markdown after the last complete fence is mutable. Never rebuild a
// card (or lose its editor, running ticket or result) when more tokens arrive.
class ReplyBody {
    QVBoxLayout* body_;
    ArtifactEdit changed_;
    AssistantMessage* tail_ = nullptr;
    QString pending_;
    int ordinal_ = 0;

    void prose(const QString& text) {
        if (text.trimmed().isEmpty()) {
            if (!tail_) return;
            body_->removeWidget(tail_);
            tail_->hide();
            tail_->deleteLater();
            tail_ = nullptr;
        } else if (tail_) tail_->setMarkdown(text);
        else {
            tail_ = reply(text);
            body_->addWidget(tail_);
        }
    }
public:
    ReplyBody(QVBoxLayout* body, ArtifactEdit changed) : body_(body), changed_(std::move(changed)) {}
    void append(const QString& text, const QJsonObject& saved, bool autoRun = false) {
        pending_ += text;
        qsizetype pos = 0;
        for (const auto& fence : cppFences(pending_, ordinal_)) {
            prose(pending_.mid(pos, fence.start - pos).trimmed());
            tail_ = nullptr;
            const auto key = QString::number(ordinal_++);
            auto* card = cppArtifact(fence, saved.value(key).toObject(), [changed = changed_, key](QJsonObject data) {
                changed(key, std::move(data));
            });
            QObject::connect(card,&InlineArtifact::captureRequested,card,
                [changed=changed_,key,file=fence.name](const QString& kind,const QJsonObject& snapshot) {
                    changed(key,{{"capture",kind},{"file",file},{"snapshot",snapshot}});
                });
            body_->addWidget(card);
            if (autoRun) card->run();
            pos = fence.end;
        }
        if (pos) pending_.remove(0, pos);
        prose(pending_);
    }
    void endPart() {
        pending_.clear();
        tail_ = nullptr;
    }
};

// Session events belong only to the current turn. Tool output, permissions
// and reasoning remain separate from the text saved as the assistant reply.
class LiveTurn final : public QWidget {
    Shell& app_;
    AgentSession& session_;
    QVBoxLayout* body_ = new QVBoxLayout;
    ReplyBody reply_;
    QLabel* status_ = note("Working…");
    Reasoning* thought_ = nullptr;
    QTimer flush_;
    QString buffer_, messageId_;
    QHash<QString, ToolCall*> tools_;
    QHash<QString, QWidget*> requests_;
    bool stopping_ = false, hasReply_ = false, separate_ = false;

    void flush() {
        flush_.stop();
        if (buffer_.isEmpty()) return;
        if (thought_) thought_->appendReasoningText(buffer_);
        else reply_.append(buffer_, {}, !stopping_ && session_.running() && app_.preferences.value("autoRenderCpp", true).toBool());
        buffer_.clear();
    }
    void endPart() {
        flush();
        reply_.endPart();
        if (thought_) thought_->setStreaming(false);
        thought_ = nullptr;
        messageId_.clear();
        separate_ = hasReply_;
    }
    QString chunk(const QJsonObject& data, bool thinking) {
        const auto part = data["content"].toObject();
        const auto value = part["text"].toString();
        if (part["type"] != "text" || value.isEmpty()) return {};
        const auto id = data["messageId"].toString();
        if (thinking != bool(thought_) || (!messageId_.isEmpty() && !id.isEmpty() && id != messageId_)) endPart();
        if (!id.isEmpty()) messageId_ = id;
        if (thinking && !thought_) {
            thought_ = new Reasoning;
            thought_->setStreaming(true);
            thought_->setMinimumWidth(1);
            body_->addWidget(thought_);
        }
        buffer_ += value;
        // A delimiter can straddle any number of chunks, even at EOF. Process
        // it on receipt while the turn is live; batch ordinary prose as before.
        if (!thinking && (value.contains('`') || value.contains('~'))) flush();
        else if (!flush_.isActive()) flush_.start();
        if (thinking) return {};
        hasReply_ = true;
        // Saved replies omit tools and thoughts. Don't join two Markdown parts
        // onto one line (in particular a closing fence and the next message).
        return std::exchange(separate_, false) ? "\n\n" + value : value;
    }
    static QString toolText(const QJsonValue& value) {
        if (value.isObject()) return QString::fromUtf8(QJsonDocument(value.toObject()).toJson()).trimmed();
        if (value.isArray()) return QString::fromUtf8(QJsonDocument(value.toArray()).toJson()).trimmed();
        return value.toString();
    }
    ToolCall* tool(const QJsonObject& data) {
        // Updates are patches: omitted fields must not erase the original input.
        const auto id = data["toolCallId"].toString();
        auto*& step = tools_[id];
        if (!step) {
            endPart();
            step = new ToolCall("Tool");
            step->setMinimumWidth(1);
            body_->addWidget(step);
        }
        const auto title = data["title"].toString(data["name"].toString());
        if (!title.isEmpty()) step->setToolName(title.section('\n', 0, 0));
        const auto input = toolText(data["rawInput"]);
        if (!input.isEmpty()) step->setInput(input);
        QStringList output;
        for (const QJsonValue& part : data["content"].toArray()) {
            if (part["type"] == "content" && part["content"]["type"] == "text") output << part["content"]["text"].toString();
            else if (part["type"] == "diff") output << part["path"].toString() + "\n" + part["newText"].toString();
        }
        if (output.isEmpty()) {
            const auto raw = toolText(data["rawOutput"]);
            if (!raw.isEmpty()) output << raw;
        }
        if (!output.isEmpty()) step->setOutput(output.join("\n\n"));
        const auto state = data["status"].toString();
        if (state == "completed") step->setPartState(ai::ToolUIPartState::OutputAvailable);
        else if (state == "failed") step->setPartState(ai::ToolUIPartState::OutputError);
        else if (state == "in_progress") step->setPartState(ai::ToolUIPartState::InputAvailable);
        else if (state == "pending") step->setPartState(ai::ToolUIPartState::InputStreaming);
        return step;
    }
    void closeRequests() {
        for (auto* actions : std::as_const(requests_)) {
            actions->setEnabled(false);
            actions->hide();
        }
    }
public:
    LiveTurn(Shell& app, AgentSession& session, ArtifactEdit changed)
        : app_(app), session_(session), reply_(body_, std::move(changed)) {
        auto* layout = column(this, 8);
        body_->setSpacing(10);
        layout->addLayout(body_);
        layout->addWidget(status_);
        flush_.setSingleShot(true);
        flush_.setInterval(32);
        connect(&flush_, &QTimer::timeout, this, &LiveTurn::flush);
    }
    QString receive(const QJsonObject& data) {
        const auto type = data["sessionUpdate"].toString();
        if (type == "agent_message_chunk") return chunk(data, false);
        if (type == "agent_thought_chunk") chunk(data, true);
        else if (type == "tool_call" || type == "tool_call_update") tool(data);
        return {};
    }
    void permission(const QJsonObject& data) {
        const auto request = data["requestId"].toVariant().toString();
        if (stopping_ || requests_.contains(request)) return;
        endPart();
        const auto call = data["toolCall"].toObject();
        auto* step = tool(call);
        step->setPartState(ai::ToolUIPartState::ApprovalRequested);
        step->setOpen(true);
        auto* actions = new QWidget;
        requests_.insert(request, actions);
        auto* options = column(actions, 4);
        auto* title = text("Allow this action?\n" + call["title"].toString(step->toolName()), 13, false, QFont::Medium, true);
        title->setTextFormat(Qt::PlainText);
        title->setMinimumWidth(1);
        title->setTextInteractionFlags(Qt::TextSelectableByMouse);
        options->addWidget(title);
        // Only an explicit click on a one-time option can answer this request.
        // Never infer a grant from position, label, picker policy or missing choices.
        for (const QJsonValue& entry : data["options"].toArray()) {
            const auto kind = entry["kind"].toString();
            const auto option = entry["optionId"].toString();
            if (request.isEmpty() || option.isEmpty() || (kind != "allow_once" && kind != "reject_once")) continue;
            const bool allow = kind == "allow_once";
            const QString label = allow ? "Allow once" : "Reject once";
            auto* choose = button(label, [this, actions, request, option, allow, step] {
                if (!actions->isEnabled() || !session_.running()) return;
                actions->setEnabled(false);
                actions->hide();
                step->setOpen(false);
                step->setPartState(allow ? ai::ToolUIPartState::ApprovalResponded : ai::ToolUIPartState::OutputDenied);
                session_.answer(request, option);
            }, allow ? Variant::Secondary : Variant::Outline);
            choose->setToolTip(entry["name"].toString(label).toHtmlEscaped());
            options->addWidget(choose);
        }
        if (options->count() == 1)
            options->addWidget(note("No one-time options available. Stop the response to cancel."));
        body_->addWidget(actions);
    }
    void cancel() {
        if (stopping_) return;
        stopping_ = true;
        closeRequests();
        status_->setText("Stopping…");
        session_.cancel();
    }
    void finish(const QString& error) {
        stopping_ = true;
        endPart();
        closeRequests();
        for (auto* step : std::as_const(tools_)) {
            if (step->state() == ToolCallState::Completed || step->state() == ToolCallState::Error) continue;
            step->setSummary("Stopped");
            step->setState(ToolCallState::Error);
        }
        if (!error.isEmpty()) status_->setText(error);
        else if (!body_->count()) status_->setText("The agent finished without a message.");
        else status_->hide();
    }
};

Checkpoint* sessionMarker(bool upcoming) {
    const auto caption = upcoming ? QStringLiteral("Next message starts a new session · Earlier messages won’t be sent")
                                  : QStringLiteral("New session · Earlier messages weren’t sent");
    auto* marker = new Checkpoint(caption);
    marker->setObjectName(upcoming ? "nextSessionMarker" : "sessionBoundary");
    marker->setStatusOnly(true);
    marker->setAccessibleName(caption);
    // The scroll area's stylesheet can override fonts inherited from a frame.
    type(&marker->captionLabel(), 11, QFont::Normal);
    // Keep the separator clear of wrapped text without leaving a gap when hidden.
    marker->setContentsMargins(0, upcoming ? 16 : 0, 0, 4);
    return marker;
}

class Conversation final : public QWidget {
    Shell& app_;
    QString id_, draftKey_, cliWorkspace_;
    QList<Turn> turns_;
    AgentSession session_{this};
    LiveTurn* current_ = nullptr;
    bool followStream_ = false;
    Page transcript_ = page({}, {}, 820);
    QVBoxLayout* rows_;
    Composer* composer_;
    QHBoxLayout* dock_;
    QLabel* greetingMark_ = nullptr;
    Checkpoint* fresh_ = sessionMarker(true);

    void scrollToEnd() {
        QTimer::singleShot(0, this, [this] {
            auto* bar = transcript_.root->verticalScrollBar();
            bar->setValue(bar->maximum());
        });
    }
    void saveDraft() {
        const auto draft = composer_->prompt->text();
        if (id_ != "new-thread") {
            app_.setDraft(id_, draft);
            return;
        }
        if (draft.isEmpty()) app_.preferences.remove(draftKey_);
        else app_.preferences[draftKey_] = draft;
        app_.scheduleSave();
    }
    void setDraft(const QString& draft) {
        auto* prompt = composer_->prompt;
        prompt->setText(draft);
        prompt->editor().moveCursor(QTextCursor::End);
    }
    ArtifactEdit artifactEdit(qsizetype index) {
        // Reject callbacks from a turn that was rewound and replaced, even if
        // the new turn occupies the same position in the list.
        const QPointer<QWidget> host=rows_->itemAt(int(index))->widget();
        return [this,host,index](const QString& key,QJsonObject value) {
            if (!host || index>=turns_.size() || rows_->indexOf(host)!=index) return;
            if (value.contains("capture")) {
                const auto kind=value["capture"].toString();
                const auto snapshot=value["snapshot"].toObject();
                const auto data=QJsonDocument(snapshot).toJson(QJsonDocument::Compact);
                if (data.size()>64000) { app_.notify("Capture too large", "Simplify the drawing or graph before attaching it."); return; }
                auto pending=app_.preferences.value(commentsKey_).toList();
                const auto captureId=QString::number(index)+":"+key+":"+kind;
                const auto detail=kind=="Graph" ? QString("%1 nodes · %2 connections").arg(snapshot["nodes"].toArray().size()).arg(snapshot["edges"].toArray().size())
                                                : QString("%1 strokes").arg(snapshot["strokes"].toArray().size());
                QVariantMap attachment{{"artifact",kind},{"captureId",captureId},{"file",value["file"].toString()},
                                       {"excerpt",QString::fromUtf8(data)},{"comment",detail}};
                pending.removeIf([&](const QVariant& v){return v.toMap().value("captureId").toString()==captureId;});
                pending.append(attachment);
                app_.preferences[commentsKey_]=pending;
                app_.scheduleSave();
                refreshComments();
                composer_->prompt->editor().setFocus();
                app_.notify(kind+" attached", "Included with your next message.");
                return;
            }
            turns_[index].artifacts.insert(key,value);
            app_.setTurns(id_,turns_);
        };
    }
    QString commentsKey_;
    QWidget* pendingComments_=nullptr;
    static QString lineLabel(const QVariantMap& entry) {
        if (entry.contains("artifact")) return entry.value("artifact").toString()+" · "+entry.value("file").toString();
        return entry.value("file").toString()+":"+entry.value("line").toString();
    }
    static QString commentsText(const QVariantList& entries, bool forModel=false) {
        QStringList parts;
        for (const auto& value : entries) {
            const auto entry=value.toMap();
            if (entry.contains("artifact")) {
                auto summary=lineLabel(entry)+" · "+entry.value("comment").toString();
                if (forModel) summary+="\n"+entry.value("excerpt").toString();
                parts << summary;
            } else parts << lineLabel(entry)+"\n> "+entry.value("excerpt").toString()+"\n"+entry.value("comment").toString();
        }
        return parts.join("\n\n");
    }
    void refreshComments() {
        auto* layout=static_cast<QVBoxLayout*>(pendingComments_->layout());
        clearRows(layout);
        const auto comments=app_.preferences.value(commentsKey_).toList();
        pendingComments_->setVisible(!comments.isEmpty());
        for (const auto& value : comments) {
            const auto entry=value.toMap();
            auto* chip=new QWidget;
            chip->setObjectName(entry.contains("artifact") ? "artifactContextChip" : "fileCommentChip");
            auto* bar=row(chip,4);
            const auto path=entry.contains("artifact") ? QString{} : entry.value("file").toString();
            auto* label=item(lineLabel(entry)+" · "+entry.value("comment").toString().simplified(),"code",[this,path] {
                if (app_.documents.contains(path)) app_.go("file:"+path);
            });
            label->setToolTip(commentsText({value}).toHtmlEscaped());
            bar->addWidget(label,1);
            auto* remove=action(entry.contains("artifact") ? "Remove capture" : "Remove comment","x",[this,value] {
                auto current=app_.preferences.value(commentsKey_).toList();
                current.removeOne(value);
                if (current.isEmpty()) app_.preferences.remove(commentsKey_);
                else app_.preferences[commentsKey_]=current;
                app_.scheduleSave(); refreshComments();
            });
            remove->setObjectName("removeFileComment");
            bar->addWidget(remove);
            layout->addWidget(chip);
        }
    }
    void updateHistory() {
        QStringList prompts;
        for (const auto& turn : std::as_const(turns_)) prompts << turn.prompt;
        composer_->prompt->setHistory(prompts);
    }
    void updateNotice() {
        fresh_->setVisible(!turns_.isEmpty() && !current_ &&
                           (session_.profile().isEmpty() || session_.profile() != composer_->model().connection));
    }
    void finished(const QString& error) {
        if (!current_) return;
        current_->finish(error);
        current_ = nullptr;
        turns_.last().error = error;
        app_.setTurns(id_, turns_);
        composer_->setBusy(false);
        if (session_.profile().isEmpty()) composer_->resetContext();
        updateNotice();
        if (!cliWorkspace_.isEmpty() && cliWorkspace_ == app_.workspaceId()) app_.refreshFiles();
    }
    void resetSession(const QString& reason) {
        finished(reason);
        session_.reset();
        composer_->resetContext();
        updateNotice();
    }
    QVBoxLayout* addTurn(const QString& prompt, bool fresh = false) {
        auto* host = new QWidget;
        auto* body = column(host, 12);
        if (fresh) body->addWidget(sessionMarker(false));
        auto* user = new EditableUserMessage(prompt);
        body->addWidget(user);
        rows_->addWidget(host);
        connect(user, &EditableUserMessage::rewindRequested, this, [this, host, user](const QString& edited) {
            const int index = rows_->indexOf(host);
            if (index < 0) return;
            if (!composer_->prompt->text().isEmpty()) {
                user->setText(turns_.at(index).prompt);
                app_.notify("Clear the current draft before rewinding.");
                return;
            }
            // Rewind edits the draft, not the agent's history. Only Send may
            // dispatch the revision, even if the previous session was live.
            resetSession("Rewound");
            clearRows(rows_, index);
            turns_.resize(index);
            app_.setTurns(id_, turns_);
            updateHistory();
            updateNotice();
            setDraft(edited);
            composer_->prompt->editor().setFocus();
            scrollToEnd();
        });
        return body;
    }
    void submit(const QString& prompt) {
        const auto message = prompt.trimmed();
        if (message.isEmpty() || current_ || session_.running()) return;
        // PromptInput clears the editor before emitting submitted.
        if (!app_.workspaceReady()) {
            setDraft(prompt);
            app_.notify("Choose a Git workspace to send", "Your draft is saved. Open a Git repository or initialize this workspace, then send again.");
            app_.go("workspace");
            return;
        }
        const auto model = composer_->model();
        if (model.id.isEmpty()) {
            setDraft(prompt);
            app_.notify("Connect a provider to send", "Your draft is saved. Return to the thread to send it.");
            app_.go("models");
            return;
        }
        if (app_.agents.changingPermissions(model.connection)) {
            setDraft(prompt);
            app_.notify("Checking permissions", "Your draft is saved. Send after the provider confirms the change.");
            return;
        }
        if (id_ == "new-thread") {
            app_.sendNewThread(message, model);
            if (app_.current() == id_) setDraft(prompt);
            return;
        }
        if (!composer_->prompt->text().isEmpty()) setDraft({});
        session_.setWorkspace(composer_->agentFolder());
        const bool fresh = !turns_.isEmpty() && session_.profile() != model.connection;
        if (fresh) composer_->resetContext();
        fresh_->hide();
        Turn turn;
        turn.prompt = message;
        turn.fileComments=app_.preferences.take(commentsKey_).toList();
        if (!turn.fileComments.isEmpty()) emit app_.fileCommentsChanged();
        turn.modelId = model.id;
        turn.created = QDateTime::currentDateTimeUtc();
        turns_.append(turn);
        app_.setTurns(id_, turns_);
        auto* body = addTurn(message, fresh);
        if (!turn.fileComments.isEmpty()) body->addWidget(note(commentsText(turn.fileComments)));
        current_ = new LiveTurn(app_, session_, artifactEdit(turns_.size() - 1));
        body->addWidget(current_);
        composer_->setBusy(true);
        followStream_ = true;
        scrollToEnd();
        // Startup can fail synchronously. Install the turn before starting ACP.
        const auto request = message.startsWith("/cpp ") || message.startsWith("/cpp\n")
            ? cppArtifactRequest(message.mid(4).trimmed()) : message;
        const auto profile = app_.agents.profile(model.connection);
        cliWorkspace_ = profile.kind == "cli" ? app_.workspaceId() : QString{};
        const auto attached = turn.fileComments.isEmpty() ? QString{} : "\n\nAttached context:\n" + commentsText(turn.fileComments,true);
        session_.send(model, request + attached, profile.modeFor(id_), id_);
    }
    void greet() {
        auto* host = new QWidget;
        auto* layout = column(host, 10);
        layout->addStretch();
        greetingMark_ = new QLabel;
        greetingMark_->setPixmap(icon("logo").pixmap(88));
        layout->addWidget(greetingMark_, 0, Qt::AlignCenter);
        const auto name = app_.workspaceName();
        auto* title = text(name.isEmpty() ? "New thread" : name, 20, false, QFont::Normal, true);
        title->setTextFormat(Qt::PlainText);
        title->setAlignment(Qt::AlignCenter);
        title->setMinimumWidth(1);
        layout->addWidget(title);
        auto* setup = button("Connect a provider", [this] { app_.go("models"); }, Variant::Outline, "plus");
        layout->addWidget(setup, 0, Qt::AlignCenter);
        const auto update = [this, setup] { setup->setVisible(composer_->model().id.isEmpty()); };
        connect(&app_.models, &ModelStore::changed, setup, update);
        update();
        layout->addStretch();
        transcript_.body->addWidget(host, 1);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (greetingMark_) greetingMark_->setVisible(height() >= 420);
        const int gutter = transcript_.root->verticalScrollBar()->sizeHint().width();
        const int usable = width() - gutter;
        const int inset = usable < 520 ? 12 : std::max(24, (usable - 820) / 2 + 24);
        dock_->setContentsMargins(inset, 4, inset + gutter, usable < 520 ? 8 : 14);
    }
public:
    Conversation(Shell& app, const QString& id) : app_(app), id_(id), draftKey_("new-thread:" + app.workspaceId()) {
        const auto thread = app.thread(id);
        turns_ = thread.turns;
        composer_ = new Composer(app, thread, id);
        connect(&session_, &AgentSession::commandsChanged, composer_, &Composer::setAgentCommands);
        auto* layout = column(this, 0);
        transcript_.body->setSpacing(0);
        if (id == "new-thread") greet();
        auto* messages = new QWidget;
        rows_ = column(messages, 24);
        transcript_.body->addWidget(messages, 0, Qt::AlignTop);
        transcript_.body->addWidget(fresh_);
        if (id != "new-thread") transcript_.body->addStretch(1);
        layout->addWidget(transcript_.root, 1);
        auto* dock = new QWidget;
        dock_ = row(dock, 0);
        commentsKey_="fileComments/"+app.workspaceId()+"/"+id;
        auto* composeArea=new QWidget;
        auto* stack=column(composeArea,4);
        pendingComments_=new QWidget;
        column(pendingComments_,2);
        stack->addWidget(pendingComments_);
        stack->addWidget(composer_);
        dock_->addWidget(composeArea,1);
        connect(&app,&Shell::fileCommentsChanged,this,&Conversation::refreshComments);
        refreshComments();
        layout->addWidget(dock);

        // Rendering saved turns never creates an ACP session or submits a prompt.
        for (const auto& turn : std::as_const(turns_)) {
            auto* body = addTurn(turn.prompt);
            if (!turn.fileComments.isEmpty()) body->addWidget(note(commentsText(turn.fileComments)));
            if (!turn.reply.isEmpty())
                ReplyBody(body, artifactEdit(rows_->count() - 1)).append(turn.reply, turn.artifacts);
            if (!turn.error.isEmpty()) body->addWidget(note(turn.error));
        }
        updateHistory();
        updateNotice();
        const auto draft = id == "new-thread" ? app.preferences.value(draftKey_).toString() : thread.prompt;
        if (!draft.isEmpty()) setDraft(draft);
        if (!turns_.isEmpty()) scrollToEnd();
        connect(&composer_->prompt->editor(), &Textarea::textChanged, this, &Conversation::saveDraft);
        connect(composer_->prompt, &PromptInput::submitted, this, &Conversation::submit);
        connect(composer_->prompt, &PromptInput::stopRequested, this, [this] { if (current_) current_->cancel(); });
        connect(&session_, &AgentSession::update, this, [this](const QJsonObject& data) {
            if (!current_) return;
            if (data["sessionUpdate"] == "usage_update") {
                composer_->setUsage(data["used"].toInt(-1), data["size"].toInt());
                return;
            }
            const auto chunk = current_->receive(data);
            if (chunk.isEmpty()) return;
            turns_.last().reply += chunk;
            app_.setTurns(id_, turns_);
        });
        connect(&session_, &AgentSession::usage, this, [this](const QJsonObject& usage) {
            if (!current_) return;
            recordUsage(turns_.last(), usage);
            app_.setTurns(id_, turns_);
        });
        connect(&session_, &AgentSession::permission, this, [this](const QJsonObject& data) {
            if (!current_) return;
            current_->permission(data);
            scrollToEnd();
        });
        connect(&session_, &AgentSession::finished, this, &Conversation::finished);
        connect(&app, &Shell::mcpChanged, this, [this] {
            resetSession("MCP connections changed. Start a new turn to reconnect.");
        });
        connect(&app.agents, &Agents::profilesChanged, this, [this] {
            const auto id = session_.profile();
            if (session_.running() && !id.isEmpty() && !session_.permissionMode().isEmpty() &&
                app_.agents.profile(id).modeFor(id_) != session_.permissionMode()) resetSession("Provider permission mode changed.");
        });
        connect(&app.models, &ModelStore::changed, this, [this] {
            const auto profile = session_.profile();
            if (!profile.isEmpty() && app_.models.connection(profile).id.isEmpty())
                resetSession("The provider was disconnected.");
            else updateNotice();
        });
        auto* bar = transcript_.root->verticalScrollBar();
        connect(bar, &QScrollBar::rangeChanged, this, [this, bar, previous = 0](int, int maximum) mutable {
            if (followStream_ && bar->value() >= previous - 2) bar->setValue(maximum);
            previous = maximum;
        });
    }
    void first(const QString& prompt) {
        if (!id_.startsWith("thread-") || !turns_.isEmpty() || prompt.trimmed().isEmpty()) return;
        submit(prompt);
        updateHistory();
    }
};

} // namespace

void submitFirst(QWidget* conversation, const QString& prompt) {
    if (auto* page = dynamic_cast<Conversation*>(conversation)) page->first(prompt);
}

QWidget* conversationPage(Shell& app, const QString& id) {
    if (id == "context" || id == "usage") {
        const auto p = page(id == "usage" ? "Usage" : "Context");
        new HistoryView(app, p, id == "usage");
        return p.root;
    }
    return new Conversation(app, id);
}

} // namespace werkapp
