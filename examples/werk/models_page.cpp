// SPDX-License-Identifier: MIT
// Native Werk ModelsTab and ProviderPage. The host owns ACP profiles and sign-in.
#include "shell.hpp"
#include "brands.hpp"

#include <shadcn/overlays.hpp>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTimer>

namespace werkapp {
namespace {

QString countModels(qsizetype n) {
    return QString::number(n) + (n == 1 ? " model" : " models");
}

QString effortLabel(QString value) {
    if (!value.isEmpty()) value[0] = value[0].toUpper();
    return value;
}

AgentProfile profileFor(const Agents& agents, const QString& id) {
    return agents.profile(id);
}

QString profileLabel(const AgentProfile& profile) {
    if (profile.textOnly()) return "OpenAI-compatible · Text only";
    return (profile.kind=="acp-ws" ? "ACP endpoint · " : "ACP CLI · ") + permissionLabel(profile);
}

void avatar(SettingsRow& r, const QString& name, QIcon mark) {
    if (!mark.isNull()) {
        auto* logo = new BrandMark(mark);
        logo->setAccessibleName(name);
        r.leading().addWidget(logo);
        return;
    }
    auto* tile = new Badge(name.left(1).toUpper());
    tile->setVariant(Variant::Secondary);
    tile->setFixedSize(24, 24);
    r.leading().addWidget(tile);
}

Input* searchBox(const QString& label, const QString& query = {}) {
    auto* search = new Input;
    search->setAccessibleName(label);
    search->setPlaceholderText("Search");
    search->setText(query);
    search->setClearButtonEnabled(true);
    search->setMinimumWidth(60);
    search->setFixedHeight(32);
    return search;
}

void confirm(QWidget* owner, const QString& title, const QString& detail, const QString& verb, Action apply) {
    auto* d = new AlertDialog(owner);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setTitle(title);
    d->setDescription(detail);
    d->actionButton().setText(verb);
    d->actionButton().setVariant(Variant::Destructive);
    QObject::connect(d, &Dialog::accepted, owner, std::move(apply));
    d->open();
}

// A fixed profile comes from a Connect row; Add connection offers the same
// profiles in a searchable picker. Never accept launch configuration here.
class ConnectDialog final : public Dialog {
public:
    ConnectDialog(QWidget* owner, Shell& app, const QString& fixed, std::function<void(QString)> connected)
        : Dialog(owner), app_(app), profile_(fixed), connected_(std::move(connected)) {
        setAttribute(Qt::WA_DeleteOnClose);
        setContentWidth(420);
        setTitle(fixed.isEmpty() ? "Add a connection" : "Connect " + profileFor(app.agents, fixed).name);
        setDescription("Werk checks this provider and discovers models without sending a prompt.");
        if (fixed.isEmpty()) {
            picker_ = new SearchSelect;
            picker_->setAccessibleName("Provider");
            picker_->setSearchPlaceholder("Search providers");
            picker_->setPlaceholderText("Choose a provider");
            picker_->setEmptyText("No matching providers");
            content().addWidget(picker_);
            connect(picker_, &SearchSelect::activated, this, [this](const QString& id) {
                selectedMode_.clear();
                profile_ = id;
                updateSummary();
            });
        }
        auto* card = new SettingsCard;
        summary_ = &card->addRow("Provider");
        mode_ = new SettingsSelect;
        mode_->setObjectName("connectionMode");
        mode_->setMaximumWidth(210);
        modeRow_ = &card->addRow("Default permissions");
        modeRow_->addControl(*mode_);
        connect(mode_,&SettingsSelect::activated,this,[this](const QString& mode) {
            selectedMode_=mode;
            submit_->setEnabled(true);
        });
        connect(mode_,&SettingsSelect::valueChanged,this,[this](const QString& mode) {
            for (const auto& choice : mode_->options())
                if (choice.value==mode) modeRow_->setDescription(choice.description);
            arrangePanel();
        });
        content().addWidget(card);
        footer().addWidget(button("Cancel", [this] { reject(); }, Variant::Ghost));
        submit_ = button("Connect", [this] { discover(); }, Variant::Default);
        submit_->setObjectName("connectSubmit");
        footer().addWidget(submit_);
        connect(&app.agents, &Agents::profilesChanged, this, &ConnectDialog::updateSummary);
        connect(&app.models, &ModelStore::changed, this, &ConnectDialog::updateSummary);
        updateSummary();
    }

    void done(int result) override {
        closing_ = true; // Ignore replies even during the dialog's exit animation.
        Dialog::done(result);
    }

private:
    void updateSummary() {
        if (busy_ || closing_) return;
        if (picker_) {
            QList<SettingsSelect::Option> options;
            QString first;
            for (const auto& agent : app_.agents.profiles()) {
                if (!app_.models.connection(agent.id).id.isEmpty()) continue;
                const auto p = profileFor(app_.agents, agent.id);
                SettingsSelect::Option option{p.id, p.name, providerIcon(p.id,p.name), p.problem.isEmpty() ? p.id : p.problem};
                option.enabled = p.problem.isEmpty();
                if (option.enabled && first.isEmpty()) first = p.id;
                options.append(option);
            }
            if (first.isEmpty() && !options.isEmpty()) first = options.first().value;
            if (profile_.isEmpty() || !app_.models.connection(profile_).id.isEmpty() ||
                !profileFor(app_.agents, profile_).problem.isEmpty()) {
                if (profile_ != first) selectedMode_.clear();
                profile_ = first;
            }
            picker_->setOptions(options);
            picker_->setValue(profile_);
            picker_->setEnabled(!options.isEmpty());
        }
        const auto p = profileFor(app_.agents, profile_);
        auto problem = p.problem;
        if (profile_.isEmpty() && app_.agents.problem().isEmpty()) problem = "No available providers to connect.";
        if (!app_.models.connection(profile_).id.isEmpty()) problem = "This provider is already connected.";
        summary_->setTitle(p.name.isEmpty() ? "Provider" : p.name);
        mode_->setEnabled(true);
        mode_->setHeading(p.name + " · Default permissions");
        mode_->setOptions(permissionModes(p));
        mode_->setValue(selectedMode_.isEmpty() ? p.mode : selectedMode_);
        if (mode_->currentLabel().isEmpty()) modeRow_->setDescription("Choose a permission this provider supports.");
        mode_->setPlaceholderText("Choose permission");
        submit_->setText("Connect");
#ifdef Q_OS_WASM
        modeRow_->hide();
#else
        modeRow_->setVisible(p.editableMode() && problem.isEmpty());
#endif
        summary_->setDescription(problem.isEmpty() ? (modeRow_->isHidden() ? profileLabel(p) : p.kind=="acp-ws" ? "ACP endpoint" : "ACP CLI") : problem);
        submit_->setEnabled(problem.isEmpty() && (modeRow_->isHidden() || !mode_->currentLabel().isEmpty()));
        arrangePanel();
    }

    void discover() {
        const auto profile = profile_;
        const auto p = profileFor(app_.agents, profile);
        if (busy_ || closing_ || !p.problem.isEmpty()) return;
        busy_ = true;
        mode_->setEnabled(false);
        submit_->setEnabled(false);
        submit_->setText("Connecting…");
        if (picker_) picker_->setEnabled(false);
        summary_->setDescription("Discovering models…");
        app_.agents.discover(this, profile, [this, guard = QPointer(this), profile, name = p.name]
                             (const QString& error, const QList<Model>& catalog, bool noPermissionMode) {
            if (!guard || closing_) return;
            auto problem = error.isEmpty() ? profileFor(app_.agents, profile).problem : error;
            if (problem.isEmpty() && !app_.models.connection(profile).id.isEmpty())
                problem = "This provider is already connected.";
            if (problem.isEmpty()) problem = app_.models.connectAgent(profile, name, catalog, app_.agents.profile(profile).permissionModes);
            if (problem.isEmpty()) {
                connected_(profile);
                accept();
                return;
            }
            busy_ = false;
            selectedMode_.clear();
            mode_->setEnabled(true);
            submit_->setText("Connect");
            updateSummary();
            if (noPermissionMode && !modeRow_->isHidden()) {
                // Require a second, explicit click; never retry with weaker permissions.
                mode_->setOptions({{"agent-managed","Agent managed"}});
                mode_->setValue("agent-managed");
                mode_->setEnabled(false);
                problem = "This agent does not expose ACP permission modes.";
                submit_->setText("Use agent settings");
                submit_->setEnabled(true);
            }
            summary_->setDescription(problem);
            arrangePanel();
        },mode_->value(),{},app_.workspaceReady() ? app_.workspaceFolder() : QString{});
    }

    Shell& app_;
    QString profile_, selectedMode_;
    std::function<void(QString)> connected_;
    SearchSelect* picker_ = nullptr;
    SettingsRow *summary_, *modeRow_;
    SettingsSelect* mode_;
    Button* submit_;
    bool busy_ = false, closing_ = false;
};

Favorite favoriteFor(const ModelStore& store, const Model& model) {
    for (auto f : store.favorites()) {
        if (f.id != model.id) continue;
        if (f.effort.isEmpty()) f.effort = model.effort;
        return f;
    }
    return {model.id, model.effort, model.contextLimit};
}

// Keep the picker open across changes so several models can be pinned and
// tuned in one visit. The right pane edits the favorite, not the base model.
class FavoritePicker final : public Popover {
public:
    FavoritePicker(Shell& app, QWidget* anchor, QString focus)
        : Popover(anchor), app_(app), focus_(std::move(focus)) {
        setAccessibleName("Choose a model");
        const int width = qBound(280, app.width() - 24, 544);
        setContentWidth(width);
        auto* panes = new QWidget;
        auto* split = row(panes, 6);
        auto* left = new QWidget;
        auto* list = column(left, 4);
        search_ = searchBox("Search models");
        search_->setPlaceholderText("Search models…");
        search_->installEventFilter(this);
        list->addWidget(search_);
        list->addWidget(models_ = werkapp::scroll(new QWidget), 1);
        split->addWidget(left, 1);
        split->addWidget(new Separator(Qt::Vertical));
        split->addWidget(options_ = werkapp::scroll(new QWidget));
        options_->setFixedWidth(width < 430 ? 116 : 182);
        panes->setFixedHeight(qBound(180, app.height() - 134, 364));
        content().setContentsMargins(6, 6, 6, 6);
        content().addWidget(panes);
        content().addWidget(divider());
        content().addWidget(text("↑↓  Move      ↵  Toggle      esc  Close", 12, true));
        connect(search_, &Input::textChanged, this, [this] { active_ = 0; rebuild(); });
        connect(&app.models, &ModelStore::changed, this, &FavoritePicker::schedule);
        rebuild();
        showFor(*anchor, Side::Bottom, 6);
        search_->setFocus(Qt::PopupFocusReason);
    }

protected:
    void hideEvent(QHideEvent* event) override {
        Popover::hideEvent(event);
        deleteLater();
    }
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (obj == search_ && event->type() == QEvent::KeyPress && !items_.isEmpty()) {
            const int key = static_cast<QKeyEvent*>(event)->key();
            if (key == Qt::Key_Up || key == Qt::Key_Down) {
                items_[active_]->setChecked(false);
                active_ = (active_ + (key == Qt::Key_Down ? 1 : -1) + items_.size()) % items_.size();
                items_[active_]->setChecked(true);
                models_->ensureWidgetVisible(items_[active_]);
                return true;
            }
            if (key == Qt::Key_Enter || key == Qt::Key_Return) {
                items_[active_]->click();
                return true;
            }
        }
        return Popover::eventFilter(obj, event);
    }

private:
    void schedule() {
        if (queued_) return;
        queued_ = true;
        QTimer::singleShot(0, this, [this] {
            queued_ = false;
            if (isVisible()) rebuild();
        });
    }

    void save(const Favorite& f, bool pin = true) {
        const auto error = app_.models.setFavorite(f, pin);
        if (!error.isEmpty()) app_.notify("Could not update favorites", error);
    }

    void rebuild() {
        const auto& store = app_.models;
        const auto enabled = store.enabledModels();
        if (enabled.isEmpty()) { hide(); return; }
        if (focus_.isEmpty() && !store.favorites().isEmpty()) focus_ = store.favorites().first().id;
        auto focused = store.model(focus_);
        if (focused.id.isEmpty() || !focused.enabled) focused = enabled.first();
        focus_ = focused.id;
        const auto fav = favoriteFor(store, focused);
        const int limit = fav.contextLimit > 0 ? fav.contextLimit : focused.limit();
        auto* list = new QWidget;
        auto* rows = column(list, 2);
        items_.clear();
        for (const auto& c : store.connections()) {
            bool heading = false;
            for (const auto& m : c.models) {
                if (!m.enabled || !modelMatches(search_->text(), m.name + " " + c.name + " " + m.modelId)) continue;
                if (!heading) rows->addWidget(text(c.name, 12, true, QFont::Medium, true));
                heading = true;
                const auto f = favoriteFor(store, m);
                const auto index = items_.size();
                auto* pick = item(m.name, store.isFavorite(m.id) ? "check" : "", [this, f, index] {
                    const bool pinned = app_.models.isFavorite(f.id);
                    const bool focused = focus_ == f.id;
                    active_ = index;
                    focus_ = f.id;
                    if (!pinned || focused) save(f, !pinned);
                    schedule();
                }, formatWindow(f.contextLimit > 0 ? f.contextLimit : m.limit()));
                if (!store.isFavorite(m.id)) pick->setIcon(modelIcon(m.modelId,m.name,c.id,c.name));
                pick->setCheckable(true);
                if (active_ < 0 && m.id == focus_) active_ = index;
                items_.append(pick);
                rows->addWidget(pick);
            }
        }
        if (items_.isEmpty()) rows->addWidget(text("No model by that name", 12, true, QFont::Normal, true));
        else {
            if (active_ < 0 || active_ >= items_.size()) active_ = 0;
            items_[active_]->setChecked(true);
        }
        rows->addStretch();
        auto* settings = new QWidget;
        auto* choices = column(settings, 2);
        choices->addWidget(text("Reasoning", 12, true, QFont::Medium));
        if (focused.efforts.isEmpty()) choices->addWidget(text("No reasoning setting", 12, true, QFont::Normal, true));
        for (const auto& level : focused.efforts) {
            choices->addWidget(item(effortLabel(level), {}, [this, fav, level] {
                save({fav.id, level, fav.contextLimit});
            }, level == focused.effort ? "Default" : "", level == fav.effort));
        }
        choices->addWidget(divider());
        choices->addWidget(text("Context window", 12, true, QFont::Medium, true));
        for (int n : contextOptions(focused.contextWindow, limit)) {
            // A full-window override must survive a lower cap on the base model.
            choices->addWidget(item(formatWindow(n), {}, [this, fav, n] { save({fav.id, fav.effort, n}); }, {}, n == limit));
        }
        if (store.isFavorite(focus_)) choices->addWidget(button("Remove", [this, fav] { save(fav, false); }, Variant::Ghost));
        choices->addStretch();
        const int scrollPosition = options_->verticalScrollBar()->value();
        models_->setWidget(list);
        options_->setWidget(settings);
        options_->verticalScrollBar()->setValue(scrollPosition);
        if (!items_.isEmpty()) models_->ensureWidgetVisible(items_[active_]);
    }

    Shell& app_;
    QString focus_;
    Input* search_;
    ScrollArea *models_, *options_;
    QList<QAbstractButton*> items_;
    qsizetype active_ = -1;
    bool queued_ = false;
};

class ModelsPage final : public QWidget {
public:
    explicit ModelsPage(Shell& app) : app_(app), page_(settingsLayout("Models", "Manage your providers and model settings.")) {
        column(this, 0)->addWidget(page_.root);
        sections_ = new QVBoxLayout;
        sections_->setSpacing(0);
        page_.body->addLayout(sections_);
        page_.body->addStretch();
        page_.header->actions().addWidget(action("Refresh providers", "retry", [this] { app_.agents.refresh(); }));
        connect(page_.header, &PageHeader::backRequested, this, [this] { navigate({}); });
        connect(&app.models, &ModelStore::changed, this, &ModelsPage::schedule);
        connect(&app.agents, &Agents::profilesChanged, this, &ModelsPage::schedule);
        connect(&app.agents, &Agents::permissionPendingChanged, this, &ModelsPage::schedule);
        render();
        app.agents.refresh();
    }

private:
    // Store mutations can be synchronous inside a select, switch or menu signal.
    // Coalesce them, and keep the anchor alive while its favorite picker is open.
    void schedule() {
        if (queued_) return;
        queued_ = true;
        QTimer::singleShot(0, this, [this] {
            queued_ = false;
            if (!picker_ || !picker_->isVisible()) render();
        });
    }

    void navigate(const QString& profile) {
        if (probe_) probe_->deleteLater();
        probe_ = nullptr;
        open_ = profile;
        query_.clear();
        status_.clear();
        page_.root->verticalScrollBar()->setValue(0);
        schedule();
    }

    void report(const QString& problem) {
        if (problem.isEmpty()) return;
        app_.notify("Could not update model settings", problem);
        schedule();
    }

    SettingsSection* section(const QString& title, const QString& hint = {}) {
        auto* s = new SettingsSection(SettingsGroup::Placement::Beside);
        s->setTitle(title);
        s->setHint(hint);
        s->actions().setAlignment({});
        sections_->addWidget(s);
        return s;
    }

    void render() {
        const auto c = app_.models.connection(open_);
        if (!open_.isEmpty() && c.id.isEmpty()) navigate({});
        while (auto* child = sections_->takeAt(0)) {
            child->widget()->hide();
            child->widget()->deleteLater();
            delete child;
        }
        page_.header->setBackVisible(!open_.isEmpty());
        page_.header->setTitle(open_.isEmpty() ? "Models" : c.name);
        page_.header->setDescription(open_.isEmpty() ? "Manage your providers and model settings." : "");
        if (!open_.isEmpty()) { provider(c); return; }
        const bool hasModels = !app_.models.enabledModels().isEmpty();
        if (hasModels) favorites();
        connections();
        if (hasModels) defaults();
        available();
    }

    // Make the whole row a target, with the trailing button as keyboard buddy.
    void clickable(SettingsRow& r, QAbstractButton* trigger) {
        r.addControl(*trigger);
        r.setCursor(Qt::PointingHandCursor);
        r.installEventFilter(this);
    }
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
            if (auto* r = qobject_cast<SettingsRow*>(obj)) {
                if (auto* trigger = r->findChild<QAbstractButton*>(Qt::FindDirectChildrenOnly)) trigger->click();
                return true;
            }
        }
        return QWidget::eventFilter(obj, event);
    }

    void pickFavorite(QWidget* anchor, const QString& id = {}) {
        picker_ = new FavoritePicker(app_, anchor, id);
        connect(picker_, &QObject::destroyed, this, &ModelsPage::schedule);
    }

    void favorites() {
        auto* s = section("Favorite models", "Pinned at the top of the composer’s model picker.");
        auto* add = button("Add model", {}, Variant::Outline, "plus");
        add->setObjectName("addFavorite");
        connect(add, &Button::clicked, this, [this, add] { pickFavorite(add); });
        s->actions().addStretch();
        s->actions().addWidget(add);
        auto& card = s->addCard();
        int count = 0;
        for (const auto& f : app_.models.favorites()) {
            const auto m = app_.models.model(f.id);
            if (m.id.isEmpty() || !m.enabled) continue;
            ++count;
            const auto name = app_.models.connection(m.connection).name;
            QStringList detail{name};
            const auto effort = f.effort.isEmpty() ? m.effort : f.effort;
            if (!effort.isEmpty()) detail << effortLabel(effort);
            detail << formatWindow(f.contextLimit > 0 ? f.contextLimit : m.limit()) + " context";
            auto& r = card.addRow(m.name, detail.join(" · "));
            avatar(r, name, modelIcon(m.modelId,m.name,m.connection,name));
            clickable(r, action("Configure " + m.name, "chevron-right", [this, anchor = &r, id = m.id] { pickFavorite(anchor, id); }));
            r.addControl(*action("Remove from favorites", "x", [this, f] { report(app_.models.setFavorite(f, false)); }));
        }
        if (count) s->setCount(count);
        else card.addRow("No favorite models yet", "Pin models you reach for often so they stay at the top of the composer picker.");
    }

    void connectProvider(const QString& profile = {}) {
        auto* d = new ConnectDialog(this, app_, profile, [this](const QString& id) { navigate(id); });
        d->open();
    }

    void connections() {
        auto* s = section("Connected", "Open a provider to manage its connection and model settings.");
        s->actions().addStretch();
        if (!app_.models.connections().isEmpty())
            s->actions().addWidget(button("Add connection", [this] { connectProvider(); }, Variant::Outline, "plus"));
        auto& card = s->addCard();
        if (app_.models.connections().isEmpty()) card.addRow("No providers yet", "Connect a provider to see its models in chat.");
        for (const auto& c : app_.models.connections()) {
            const auto p = profileFor(app_.agents, c.id);
            auto& r = card.addRow(c.name, countModels(c.models.size()) + " · " + (p.problem.isEmpty() ? profileLabel(p) : p.problem));
            avatar(r, c.name, providerIcon(c.id,c.name));
            auto* open = action("Open " + c.name, "chevron-right", [this, id = c.id] { navigate(id); });
            open->setObjectName("provider-" + c.id);
            clickable(r, open);
            r.controls().insertWidget(0, new StatusDot(p.problem.isEmpty() ? StatusTone::Good : StatusTone::Warn));
        }
    }

    void defaults() {
        auto& card = section("Default models", "Applies to every workspace from the next message.")->addCard();
        QList<SettingsSelect::Group> groups;
        for (const auto& c : app_.models.connections()) {
            SettingsSelect::Group group{c.name, {}};
            for (const auto& m : c.models) if (m.enabled) group.options.append({m.id, m.name, {}, m.modelId});
            if (!group.options.isEmpty()) groups.append(group);
        }
        auto add = [&](const QString& role, const QString& name, const QString& detail, const QString& automatic) {
            auto* pick = new SettingsSelect;
            pick->setObjectName(role);
            pick->setButtonSize(ButtonSize::Sm);
            pick->setMaximumWidth(228);
            pick->setOptions({{QStringLiteral(""), automatic}});
            pick->setGroups(groups);
            const auto id = app_.models.defaultId(role);
            pick->setValue(id.isEmpty() ? QStringLiteral("") : id);
            pick->setAccessibleName(name);
            connect(pick, &SettingsSelect::valueChanged, this, [this, role](const QString& value) {
                report(app_.models.setDefault(role, value));
            });
            card.addRow(name, detail).addControl(*pick);
        };
        add("defaultModelId", "Default model", "The model new threads start with.", "Automatic");
        add("smallModelId", "Small model", "Quick background jobs, such as naming new threads. Runs with as little reasoning as the model allows.", "Automatic");
        add("subagentModelId", "Subagent model", "What subagents the agent hands research to run on, at that model’s effort.", "Same as thread");
        add("observerModelId", "Memory model", "Condenses long threads into observations in the background. A large context window helps.", "Same as small model");
        add("decisionModelId", "Decision model", "Evaluates risky actions at the lowest reasoning effort. ACP permissions follow the provider.", "Same as small model");
        add("themeModelId", "Theme model", "Edits the CSS draft when you request a change in the theme editor.", "Same as default model");
    }

    using Rows = QList<QPair<SettingsRow*, QString>>;
    void filter(Input* search, const Rows& rows, SettingsRow& empty, const QString& kind) {
        auto apply = [this, rows, empty = &empty, kind](const QString& query) {
            query_ = query;
            bool any = false;
            for (const auto& [r, fields] : rows) {
                const bool match = modelMatches(query, fields);
                r->setVisible(match);
                any |= match;
            }
            if (!rows.isEmpty()) empty->setTitle("No " + kind + " match “" + query.trimmed() + "”.");
            empty->setVisible(!any);
        };
        apply(search->text());
        connect(search, &Input::textChanged, search, apply);
    }

    void available() {
        auto* s = section("Connect a provider", "Sign in through your CLI, or connect a local or remote endpoint.");
        auto* search = searchBox("Search providers", query_);
        s->actions().addWidget(search, 1);
        auto* add = button("Custom provider", [this] {
            addProvider(app_,[this](const QString& id) { query_.clear(); connectProvider(id); });
        }, Variant::Outline, "plus");
        add->setObjectName("addProvider");
        s->actions().addWidget(add);
        auto& card = s->addCard();
        Rows rows;
        for (const auto& agent : app_.agents.profiles()) {
            if (!app_.models.connection(agent.id).id.isEmpty()) continue;
            const auto p = profileFor(app_.agents, agent.id);
            auto& r = card.addRow(p.name, p.problem.isEmpty() ? profileLabel(p) : p.problem);
            avatar(r, p.name, providerIcon(p.id,p.name));
            auto* connect = button("Connect", [this, id = p.id] { connectProvider(id); });
            connect->setObjectName("connect-" + p.id);
            connect->setAccessibleName("Connect " + p.name);
            connect->setEnabled(p.problem.isEmpty());
            r.addControl(*connect);
#ifndef Q_OS_WASM
            if (p.managed) r.addControl(*action("Remove local profile", "trash", [this,p] {
                confirm(this,"Remove “"+p.name+"”?","This removes the saved host profile for desktop and web.","Remove",[this,p] {
                    app_.agents.removeProfile(this,p.id,[this](const QJsonObject& result) { report(result["error"].toString()); });
                });
            }));
#endif
            rows.append({&r, p.name + " " + p.id + " " + profileLabel(p)});
        }
        auto& empty = card.addRow(app_.agents.profiles().isEmpty() ? "No ACP profiles available" : "All providers are connected", app_.agents.problem());
        filter(search, rows, empty, "providers");
    }

    void rename(const QString& profile) {
        auto* d = dialog(this, "Rename provider", {}, 380);
        auto* name = new Input;
        name->setAccessibleName("Name");
        name->setText(app_.models.connection(profile).name);
        d->content().addWidget(name);
        d->footer().addWidget(button("Cancel", [d] { d->reject(); }, Variant::Ghost));
        auto* save = button("Save", [this, d, profile, name] {
            const auto error = app_.models.renameAgent(profile, name->text().trimmed());
            if (error.isEmpty()) d->accept();
            else name->setError(error);
        }, Variant::Default);
        connect(name, &Input::textChanged, save, [save](const QString& value) { save->setEnabled(!value.trimmed().isEmpty()); });
        d->footer().addWidget(save);
        save->setDefault(true);
        d->open();
        name->selectAll();
        name->setFocus();
    }

    // Test never replaces the catalog. Both actions only open a discovery session.
    void probe(bool refresh, const QString& mode = {}) {
        const auto profile = open_;
        if (probe_ || !profileFor(app_.agents, profile).problem.isEmpty()) return;
        probe_ = new QObject(this);
        status_ = !mode.isEmpty() ? "Checking permissions with " + app_.agents.profile(profile).name + "…"
                : refresh ? "Discovering models…" : "Testing connection…";
        schedule();
        app_.agents.discover(probe_, profile, [this, profile, guard = QPointer(probe_), refresh, mode]
                             (const QString& error, const QList<Model>& catalog, bool) {
            if (!guard || probe_ != guard) return;
            probe_->deleteLater();
            probe_ = nullptr;
            const auto c = app_.models.connection(profile);
            if (c.id.isEmpty()) return;
            status_ = error.isEmpty() ? profileFor(app_.agents, profile).problem : error;
            if (status_.isEmpty() && refresh) status_ = app_.models.connectAgent(profile, c.name, catalog, app_.agents.profile(profile).permissionModes);
            if (status_.isEmpty() && !mode.isEmpty()) status_ = "Confirmed · " + permissionLabel(app_.agents.profile(profile));
            if (status_.isEmpty()) status_ = "Connected · " + countModels(catalog.size()) + " discovered";
            schedule();
        },mode,{},app_.workspaceReady() ? app_.workspaceFolder() : QString{});
    }

    void provider(const Connection& c) {
        const auto profile = c.id;
        const auto p = profileFor(app_.agents, profile);
        auto& card = section("Connection", "How Werk reaches " + c.name + ".")->addCard();
        auto& auth = card.addRow(p.name, profileLabel(p));
        avatar(auth, p.name, providerIcon(p.id,p.name));
#ifndef Q_OS_WASM
        if (p.mode=="agent-managed") {
            card.addRow("Permission mode", "The agent controls tool access. Werk cannot enforce permissions or require approval.");
        } else if (p.editableMode()) {
            auto* mode = new SettingsSelect;
            mode->setObjectName("savedProviderMode");
            mode->setHeading(p.name + " · Default permissions");
            mode->setOptions(permissionModes(p));
            mode->setValue(p.mode);
            mode->setMaximumWidth(210);
            mode->setPlaceholderText("Choose permission");
            mode->setEnabled(!probe_ && !app_.agents.changingPermissions(profile) && p.problem.isEmpty());
            if (app_.agents.changingPermissions(profile)) mode->setTriggerLabel("Checking…");
            auto& row = card.addRow("Default permissions", "Used by new threads and threads following this provider.");
            row.addControl(*mode);
            connect(mode,&SettingsSelect::activated,this,[this,original=p.mode](const QString& value) {
                if (value!=original) probe(false,value);
            });
        }
#endif
        auto* test = button("Test", [this] { probe(false); });
        test->setEnabled(!probe_ && p.problem.isEmpty());
        test->setToolTip("Discover models in a new session without sending a prompt.");
        card.addRow("Status", !p.problem.isEmpty() ? p.problem : status_.isEmpty() ? "Connected" : status_).addControl(*test);
        card.addRow("Name", c.name).addControl(*button("Rename", [this, profile] { rename(profile); }));
        auto& remove = card.addRow("Disconnect", "Remove this connection and its saved model settings.");
        remove.addControl(*button("Disconnect", [this, profile, name = c.name] {
            confirm(this, "Disconnect “" + name + "”?", "This removes its models and settings, but keeps the provider available to reconnect.", "Disconnect", [this, profile] {
                const auto error = app_.models.disconnectAgent(profile);
                if (error.isEmpty()) navigate({});
                else report(error);
            });
        }));

        auto* s = section("Models");
        auto* search = searchBox("Search models", query_);
        s->actions().addWidget(search, 1);
        auto* refresh = action("Refresh model catalog", "retry", [this] { probe(true); });
        refresh->setEnabled(test->isEnabled());
        s->actions().addWidget(refresh);
        auto add = [this, profile] { editCustomModel(app_, profile, {}); };
        auto* custom = action("Custom model", "plus", add);
        custom->setObjectName("customModel");
        s->actions().addWidget(custom);
        auto& list = s->addCard();
        Rows rows;
        for (bool customFirst : {true, false}) {
            for (const auto& m : c.models) {
                if (m.custom != customFirst) continue;
                QStringList detail{m.modelId, formatWindow(m.contextWindow) + " context"};
                if (m.custom) detail.prepend("Custom");
                if (m.inputPrice && m.outputPrice)
                    detail << QString("$%1 / $%2 per 1M tokens").arg(*m.inputPrice).arg(*m.outputPrice);
                if (m.tools) detail << "Tools";
                if (m.vision) detail << "Vision";
                if (m.structuredOutput) detail << "Structured output";
                if (!m.efforts.isEmpty()) detail << "Reasoning";
                auto& r = list.addRow(m.name, detail.join(" · "));
                avatar(r, m.name, modelIcon(m.modelId,m.name,c.id,c.name));
                controls(r, m);
                rows.append({&r, m.name + " " + m.modelId});
            }
        }
        auto& empty = list.addRow("No models yet", "Refresh the catalog or add a custom model by its ID.");
        empty.addControl(*button("Add as custom model", add, Variant::Outline, "plus"));
        filter(search, rows, empty, "models");
    }

    void controls(SettingsRow& r, const Model& m) {
        r.controls().setSpacing(5);
        const auto update = [this, id = m.id](auto change) {
            auto current = app_.models.model(id);
            change(current);
            report(app_.models.updateModel(current));
        };
        if (m.enabled && !m.efforts.isEmpty()) {
            auto* effort = new SettingsSelect;
            QList<SettingsSelect::Option> options;
            for (const auto& level : m.efforts) options.append({level, effortLabel(level)});
            effort->setButtonSize(ButtonSize::Sm);
            effort->setMaximumWidth(104);
            effort->setOptions(options);
            effort->setValue(m.effort);
            effort->setAccessibleName(m.name + " reasoning effort");
            connect(effort, &SettingsSelect::valueChanged, effort, [update](const QString& level) {
                update([&](Model& value) { value.effort = level; });
            });
            r.addControl(*effort);
        }
        const auto sizes = contextOptions(m.contextWindow, m.limit());
        if (m.enabled && sizes.size() > 1) {
            auto* context = new SettingsSelect;
            QList<SettingsSelect::Option> options;
            for (int n : sizes) options.append({QString::number(n), formatWindow(n) + " context"});
            context->setButtonSize(ButtonSize::Sm);
            context->setMaximumWidth(86);
            context->setOptions(options);
            context->setValue(QString::number(m.limit()));
            context->setTriggerLabel(formatWindow(m.limit()));
            context->setAccessibleName(m.name + " context window");
            connect(context, &SettingsSelect::valueChanged, context, [update](const QString& size) {
                update([&](Model& value) { value.contextLimit = size.toInt() >= value.contextWindow ? 0 : size.toInt(); });
            });
            r.addControl(*context);
        }
        auto* enabled = toggle(m.enabled, [update](bool on) { update([on](Model& value) { value.enabled = on; }); });
        enabled->setAccessibleName("Enable " + m.name);
        r.addControl(*enabled);
        if (!m.custom) return;
        auto* more = button("⋯", {}, Variant::Ghost);
        more->setFixedWidth(28);
        more->setAccessibleName("More for " + m.name);
        connect(more, &Button::clicked, more, [this, more, m] {
            popMenu(more, {{"Edit", [this, m] { editCustomModel(app_, m.connection, m); }},
                           {"Remove", [this, m] {
                confirm(this, "Remove “" + m.name + "”?", "This removes the custom model and its settings.", "Remove",
                        [this, id = m.id] { report(app_.models.removeModel(id)); });
            }}});
        });
        r.addControl(*more);
    }

    Shell& app_;
    Page page_;
    QVBoxLayout* sections_;
    QString open_, query_, status_;
    QObject* probe_ = nullptr;
    QPointer<FavoritePicker> picker_;
    bool queued_ = false;
};
} // namespace

void connectProvider(Shell& app, QWidget* owner, const QString& profile, std::function<void(QString)> connected) {
    auto* modal = new ConnectDialog(owner,app,profile,std::move(connected));
    modal->open();
}

QWidget* modelsPage(Shell& app) { return new ModelsPage(app); }
} // namespace werkapp
