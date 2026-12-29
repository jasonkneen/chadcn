// SPDX-License-Identifier: MIT
// Native first run and empty-workspace home, adapted from n8n Werk.
#include "shell.hpp"
#include "brands.hpp"

#include <QButtonGroup>
#include <QPainter>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QShortcut>
#include <initializer_list>
#include <utility>

namespace werkapp {
namespace {

using Step = OnboardingStepper::Step;

QLabel* caption(const QString& value, int size = 13) {
    return text(value, size, true, QFont::Normal, true);
}

QLabel* heading(const QString& value, int size = 15) {
    return text(value, size, false, QFont::DemiBold, true);
}

// Keep the light anchored to the window as the centered stage scrolls.
class Canvas final : public QWidget {
public:
    Canvas(QWidget* content, int width) {
        auto view = page({}, {}, width);
        view.body->setSpacing(0);
        view.body->addStretch();
        view.body->addWidget(content);
        view.body->addStretch();
        column(this, 0)->addWidget(view.root);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), ink(Role::Sidebar));
        p.scale(width() / 2., 216);
        QRadialGradient glow(1, 0, 1);
        auto tint = ink(Role::Foreground);
        tint.setAlphaF(tint.lightness() > 128 ? .055f : .035f);
        glow.setColorAt(0, tint);
        tint.setAlpha(0);
        glow.setColorAt(1, tint);
        p.fillRect(QRectF(0, 0, 2, 1), glow);
    }
};

class Symbol final : public QWidget {
public:
    explicit Symbol(const QString& glyph, int side = 46) : glyph_(icon(glyph)), logo_(glyph == "logo") {
        setFixedSize(side, side);
        if (logo_) setAccessibleName("n8n Werk");
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(ink(Role::Border));
        p.setBrush(ink(Role::Card));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 12, 12);
        p.setPen(ink(Role::Foreground));
        const int size = logo_ ? 32 : 20;
        glyph_.paint(&p, (width() - size) / 2, (height() - size) / 2, size, size);
    }
private:
    QIcon glyph_;
    bool logo_;
};

void shortcut(QWidget* owner, Qt::Key key, Action action) {
    auto* binding = new QShortcut(QKeySequence(key), owner);
    binding->setContext(Qt::WidgetWithChildrenShortcut);
    binding->setAutoRepeat(false);
    QObject::connect(binding, &QShortcut::activated, owner, std::move(action));
}

// Both entry screens have a selectable rail and a single card. Only the
// selected pane participates in sizing; stack it below the rail on phones.
class StartPanels final : public QWidget {
public:
    explicit StartPanels(int railWidth) : railWidth_(railWidth) {
        split_ = row(this, 16);
        split_->setDirection(QBoxLayout::TopToBottom);
        sidebar_ = new QWidget;
        rail = column(sidebar_, 4);
        auto* card = new Card;
        card->setMinimumHeight(railWidth == 224 ? 310 : 442);
        card->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        panels_ = &card->content();
        panels_->setSpacing(0);
        split_->addWidget(sidebar_);
        split_->addWidget(card);
        tabs_ = new QButtonGroup(this);
        shortcut(this, Qt::Key_Up, [this] { moveTab(-1); });
        shortcut(this, Qt::Key_Down, [this] { moveTab(1); });
    }
    QVBoxLayout* rail;
    QVBoxLayout* add(const QString& name, const QString& glyph) {
        auto* tab = item(name, glyph, {});
        type(tab, 13, QFont::Medium);
        tab->setCheckable(true);
        tabs_->addButton(tab, panels_->count());
        rail->addWidget(tab);
        auto* pane = new QWidget;
        pane->setAccessibleName(name);
        panels_->addWidget(pane);
        const bool first = panels_->count() == 1;
        pane->setVisible(first);
        tab->setChecked(first);
        connect(tab, &QAbstractButton::toggled, pane, &QWidget::setVisible);
        return column(pane, 0);
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        const bool wide = width() >= 660;
        split_->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
        split_->setSpacing(wide && railWidth_ > 224 ? 40 : 16);
        sidebar_->setMaximumWidth(wide ? railWidth_ : QWIDGETSIZE_MAX);
        split_->setStretch(0, wide ? 1000 : 0);
        split_->setStretch(1, wide ? 1 : 0);
        QWidget::resizeEvent(event);
    }
private:
    void moveTab(int delta) {
        const int count = panels_->count();
        auto* tab = tabs_->button((tabs_->checkedId() + delta + count) % count);
        tab->setFocus(Qt::TabFocusReason);
        tab->click();
    }
    int railWidth_;
    QBoxLayout* split_;
    QButtonGroup* tabs_;
    QWidget* sidebar_;
    QVBoxLayout* panels_;
};

QWidget* welcome(Shell& app) {
    auto* body = new QWidget;
    auto* layout = column(body, 0);
    auto* title = heading("Ready when you are", 22);
    auto* summary = caption("Choose how you want to begin.", 14);
    title->setAlignment(Qt::AlignCenter);
    summary->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);
    layout->addSpacing(6);
    layout->addWidget(summary);
    layout->addSpacing(28);
    auto* panels = new StartPanels(224);
    layout->addWidget(panels);
    auto option = [&](const QString& tab, const QString& glyph, const QString& name, const QString& detail,
                      const QString& label, const QString& route) {
        auto* pane = panels->add(tab, glyph);
        pane->addStretch();
        pane->addWidget(new Symbol(glyph), 0, Qt::AlignHCenter);
        pane->addSpacing(16);
        auto* headingLabel = heading(name);
        headingLabel->setAlignment(Qt::AlignCenter);
        pane->addWidget(headingLabel);
        pane->addSpacing(6);
        auto* explanation = caption(detail);
        explanation->setAlignment(Qt::AlignCenter);
        explanation->setMaximumWidth(340);
        pane->addWidget(explanation, 0, Qt::AlignHCenter);
        pane->addSpacing(20);
        auto* open = button(label, [&app, route] { app.go(route); }, Variant::Default, glyph);
        open->setButtonSize(ButtonSize::Lg);
        if (route == "new-workspace") open->setObjectName("createWorkspace");
        pane->addWidget(open, 0, Qt::AlignHCenter);
        if (route == "new-workspace") {
            pane->addSpacing(6);
            auto* start = button("Start thread", [&app] { app.go("new-thread"); }, Variant::Ghost, "messages");
            start->setObjectName("startThread");
            start->setToolTip("Start without a workspace");
            pane->addWidget(start, 0, Qt::AlignHCenter);
        }
        pane->addStretch();
    };
    option("Start with a workspace", "folder-open", "Create a workspace",
           "Keep related files and threads together, or start a thread without a workspace.",
           "Create workspace", "new-workspace");
    option("Import a thread", "arrow-down", "Bring your own notes",
           "Choose a Werk transcript, or use text or Markdown to start a draft. Nothing is sent to an agent.",
           "Import", "import");
    option("Start with a bot", "bot", "Set up a bot",
           "Open Bots to define instructions for work you do often.", "Open Bots", "bots");
    option("Models", "plug", "Connect a provider",
           "Manage your connections and choose the default model for new threads.", "Open Models", "models");
    panels->rail->addStretch();
    return new Canvas(body, 788);
}

struct GuideItem {
    QString glyph, title, detail;
};

// A visual guide to each workflow, not a transcript or a run of an agent.
void feature(StartPanels* panels, const QString& label, const QString& glyph, const QString& title,
             const QString& detail, std::initializer_list<GuideItem> guide) {
    auto* pane = panels->add(label, glyph);
    pane->addWidget(heading(title));
    pane->addSpacing(5);
    pane->addWidget(caption(detail));
    pane->addSpacing(18);
    pane->addWidget(divider());
    pane->addStretch();
    for (const auto& entry : guide) {
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 12, 0, 12);
        line->setSpacing(16);
        line->addWidget(new Symbol(entry.glyph), 0, Qt::AlignVCenter);
        auto* copy = new QVBoxLayout;
        copy->setSpacing(4);
        copy->addWidget(heading(entry.title, 14));
        copy->addWidget(caption(entry.detail));
        line->addLayout(copy, 1);
        pane->addLayout(line);
    }
    pane->addStretch();
}

StartPanels* tour() {
    auto* panels = new StartPanels(264);
    auto* rail = panels->rail;
    rail->addWidget(new Symbol("logo"));
    rail->addSpacing(10);
    rail->addWidget(heading("n8n Werk", 21));
    rail->addWidget(caption("Your daily workspace for agentic work"));
    rail->addSpacing(10);
    rail->addWidget(divider());
    rail->addSpacing(10);
    rail->addWidget(caption("Here is what you can do with n8n Werk", 12));
    feature(panels, "Threads & bots", "messages", "Work in threads and reuse instructions",
            "Keep a conversation focused on one goal. For repeat work, give a bot its own instructions.", {
        {"messages", "Start a thread", "Write a prompt and choose a model. You can start without a workspace."},
        {"folder-open", "Keep the context", "Group conversations about the same project in a workspace."},
        {"bot", "Define a bot", "Open Bots to give a repeatable job a name and instructions."},
    });
    feature(panels, "Workspaces", "folder-open", "Give each project a home",
            "A workspace brings related files and conversations together.", {
        {"folder-open", "Choose a workspace", "Use the workspace switcher to create or select a project."},
        {"file", "Browse files", "Open a document in the Files panel to read it alongside a thread."},
        {"messages", "Return to a conversation", "Select a thread in the sidebar to pick up where you left off."},
    });
    feature(panels, "Memory & notes", "brain", "Keep useful context close",
            "Use the scratchpad for work in progress and Memory for details you want to keep.", {
        {"notebook", "Jot down an idea", "Open the scratchpad to work on a thought before sending it."},
        {"brain", "Save a note", "Add a memory for a preference or convention you want to revisit."},
        {"settings", "Review what you keep", "Edit or remove saved details when they no longer apply."},
    });
    feature(panels, "Tasks", "calendar", "Plan work on a board",
            "Break a goal into tasks and track what still needs attention.", {
        {"plus", "Add a task", "Give the task a title and describe the outcome in its notes."},
        {"check", "Make a checklist", "Add individual steps and check them off as you work."},
        {"grid", "Track progress", "Move the task between stages as its status changes."},
    });
    feature(panels, "Models", "plug", "Choose how your threads run",
            "Connect now or later in Models. You decide which provider to use.", {
        {"plug", "Connect a provider", "Choose a configured agent to discover the models it offers."},
        {"sparkles", "Choose a default", "New threads start with this model. You can switch models per thread."},
        {"settings", "Adjust your setup", "Manage available models and connections in Settings."},
    });
    rail->addStretch();
    rail->addSpacing(12);
    return panels;
}

// The two style cards preview both palettes independently of the active one.
class StylePreview final : public Button {
public:
    explicit StylePreview(bool dark) : Button(dark ? "Dark" : "Light"), dark_(dark) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(174);
        type(this, 13, QFont::Medium);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(.55);
        const auto outline = isChecked() ? Role::Foreground : underMouse() ? Role::Input : Role::Border;
        p.setPen(QPen(ink(outline), isChecked() ? 2 : 1));
        p.drawRoundedRect(rect().adjusted(2, 2, -2, -2), 12, 12);
        const int side = qBound(44, width() / 3, 64);
        const int room = qMax(0, width() - side - 30);
        p.setPen(Qt::NoPen);
        auto box = [&](const QRect& area, const char* dark, const char* light, int radius) {
            p.setBrush(QColor(dark_ ? dark : light));
            p.drawRoundedRect(area, radius, radius);
        };
        box({7, 7, width() - 14, 130}, "#161618", "#fafafa", 8);
        box({7, 7, side, 130}, "#1c1c1f", "#f3f3f5", 8);
        int x = 18;
        for (const auto* color : {"#ff5f57", "#febc2e", "#28c840"}) {
            p.setBrush(QColor(color));
            p.drawEllipse(QPoint(x, 20), 3, 3);
            x += 10;
        }
        box({15, 34, side - 22, 8}, "#34343a", "#d8d8de", 2);
        box({15, 48, side - 28, 6}, "#26262b", "#e5e5ea", 2);
        box({15, 60, side - 18, 6}, "#26262b", "#e5e5ea", 2);
        box({side + 17, 19, room * 2 / 3, 8}, "#3a3a42", "#d4d4dc", 2);
        box({side + 17, 33, room * 9 / 10, 6}, "#242429", "#e7e7ec", 2);
        box({side + 17, 98, room, 28}, "#1f1f23", "#ffffff", 6);
        p.setPen(ink(Role::Foreground));
        p.drawText(16, 159, text());
        if (isChecked()) check_.paint(&p, width() - 30, 147, 14, 14);
    }
private:
    bool dark_;
    QIcon check_ = werkapp::icon("check");
};

// Match provider IDs and their ACP adapters, not display names or protocol
// type: a custom OpenAI-compatible endpoint need not be OpenAI.
enum class Family { Anthropic, OpenAI, Google, Other };
Family family(const QString& id) {
    if (id == "anthropic" || id == "claude") return Family::Anthropic;
    if (id == "openai" || id == "codex") return Family::OpenAI;
    if (id == "google" || id == "gemini") return Family::Google;
    return Family::Other;
}

// The host supplies catalog order, not release dates. Prefer an existing
// default, then the provider's everyday family, then another enabled model.
QString suggestedModel(const Connection& connection, const QString& saved) {
    static const QRegularExpression side("mini|nano|pro|codex|audio|realtime|image|tts|search|preview|latest|chat|oss|-\\d{8}$");
    static const QRegularExpression gpt("^gpt-[\\d.]+(-[a-z]+)?$");
    const auto provider = family(connection.id);
    QString first, everyday, preferred;
    for (const auto& model : connection.models) {
        if (!model.enabled) continue;
        if (model.id == saved) return saved;
        if (first.isEmpty()) first = model.id;
        const auto id = model.modelId.section('/', -1).toLower();
        if (side.match(id).hasMatch()) continue;
        if (everyday.isEmpty()) everyday = model.id;
        if (preferred.isEmpty() && ((provider == Family::Anthropic && id.contains("sonnet")) ||
                                    (provider == Family::OpenAI && gpt.match(id).hasMatch()) ||
                                    (provider == Family::Google && id.startsWith("gemini-") && id.endsWith("-flash"))))
            preferred = model.id;
    }
    if (!preferred.isEmpty()) return preferred;
    return everyday.isEmpty() ? first : everyday;
}

// The stepper de-duplicates labels, but labels are neither unique nor stable.
QString uniqueLabel(const QString& name, const QString& id, QSet<QString>& used) {
    QString label = name.trimmed().isEmpty() ? id : name;
    if (used.contains(label)) label += " · " + id;
    while (used.contains(label)) label += " ·";
    used.insert(label);
    return label;
}

class Setup final : public QWidget {
public:
    explicit Setup(Shell& app) : app_(app) {
        auto* layout = column(this, 0);
        layout->addWidget(tour_);
        start_->setObjectName("setupStart");
        start_->setButtonSize(ButtonSize::Lg);
        start_->setFixedHeight(40);
        start_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        tour_->rail->addWidget(start_);
        tour_->rail->addWidget(leave_);
        connect(start_, &Button::clicked, flow_, &OnboardingStepper::next);
        connect(leave_, &Button::clicked, this, [this] { app_.back(); });
        for (auto key : {Qt::Key_Return, Qt::Key_Enter})
            shortcut(tour_, key, [this] { if (leave_->hasFocus()) leave_->click(); else flow_->next(); });

        form_->setMaximumWidth(496);
        auto* center = new QHBoxLayout;
        center->addStretch(1);
        center->addWidget(form_, 10000);
        center->addStretch(1);
        layout->addLayout(center);
        auto* form = column(form_, 0);
        title_->setAlignment(Qt::AlignCenter);
        detail_->setAlignment(Qt::AlignCenter);
        form->addWidget(title_);
        form->addSpacing(6);
        form->addWidget(detail_);
        form->addSpacing(24);
        auto* previews = row(styles_, 14);
        previews->setContentsMargins(0, 0, 0, 16);
        for (bool dark : {false, true}) {
            auto* preview = new StylePreview(dark);
            const int index = flow_->appearanceSelect().findData(dark ? "dark" : "light");
            connect(preview, &Button::clicked, this, [this, preview, index] {
                flow_->appearanceSelect().setCurrentIndex(index);
                preview->setChecked(true);
            });
            connect(&flow_->appearanceSelect(), &Select::currentIndexChanged, preview,
                    [preview, index](int current) { preview->setChecked(current == index); });
            previews->addWidget(preview, 1);
        }
        form->addWidget(styles_);
        connect(&app_, &Shell::appearanceChanged, this, [this] { syncMode(); });
        connect(&flow_->appearanceSelect(), &Select::currentIndexChanged, this, [this] {
            if (!syncing_ && flow_->currentStep() == Step::Appearance) app_.setMode(flow_->appearance());
        });

        auto* actions = column(connect_, 6);
        actions->setContentsMargins(0, 0, 0, 16);
        auto* choose = button("Connect a provider", [this] {
            app_.agents.refresh();
            connectProfile({});
        }, Variant::Outline, "plug");
        choose->setObjectName("setupConnect");
        actions->addWidget(choose);
#ifndef Q_OS_WASM
        actions->addWidget(button("Add custom provider", [this] {
            addProvider(app_, [owner = QPointer<Setup>(this)](const QString& id) {
                if (owner && owner->isVisible()) owner->connectProfile(id);
            });
        }, Variant::Ghost, "plus"));
#endif
        form->addWidget(connect_);
        flow_->setObjectName("setupSteps");
        flow_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        form->addWidget(flow_);
        // No curated app catalog or agent import scan is available on this host.
        // Leave those catalogs empty so the stepper omits both optional pages.
        connect(&app_.models, &ModelStore::changed, this, [this] { refreshProviders(); });
        connect(&app_.agents, &Agents::profilesChanged, this, [this] { refreshProviders(); });
        connect(&flow_->providerSelect(), &Select::currentIndexChanged, this, [this] {
            if (!syncing_) selectModel({});
        });
        connect(flow_, &OnboardingStepper::currentStepChanged, this, &Setup::showStep);
        flow_->setValidator([this](Step step) { return commitSelection(step); });
        connect(flow_, &OnboardingStepper::completed, &app_, &Shell::finishOnboarding);
        showStep(Step::Welcome);
    }
protected:
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        // The shell caches pages. A return from Settings starts a fresh tour,
        // using the current preferences rather than the previous wizard draft.
        if (flow_->isComplete() || flow_->currentStep() == Step::Welcome) {
            firstConnection_.clear();
            flow_->restart();
        }
        leave_->setVisible(app_.onboardingComplete());
        syncMode();
        refreshProviders();
        if (flow_->currentStep() == Step::Welcome) start_->setFocus();
    }
private:
    void syncMode() {
        QScopedValueRollback<bool> guard(syncing_, true);
        const auto& appearance = app_.appearance();
        auto& modes = flow_->appearanceSelect();
        const auto fixed = appearance.fixedMode();
        modes.setCurrentIndex(modes.findData(fixed.isEmpty() ? appearance.mode : fixed));
        if (flow_->currentStep() == Step::Appearance)
            detail_->setText(!fixed.isEmpty() ? "Changing mode switches to the n8n theme."
                                              : "You can change this anytime in Settings.");
    }
    void connectProfile(const QString& id) {
        // ModelStore publishes a fallback as soon as the first catalog arrives.
        // Only that fallback, never an existing preference, needs a recommendation.
        const bool first = app_.models.defaultId().isEmpty();
        connectProvider(app_, this, id, [owner = QPointer<Setup>(this), first](const QString& connected) {
            if (!owner || !owner->isVisible() || owner->flow_->currentStep() != Step::Provider) return;
            if (first) owner->firstConnection_ = connected;
            owner->refreshProviders(connected);
        });
    }
    // The stepper reserves the provider's default data role for its model list.
    static constexpr int ConnectionRole = Qt::UserRole + 1;
    QString providerId() const { return flow_->providerSelect().currentData(ConnectionRole).toString(); }
    QString modelId() const { return flow_->modelSelect().currentData().toString(); }

    void refreshProviders(const QString& connected = {}) {
        if (syncing_) return;
        QScopedValueRollback<bool> guard(syncing_, true);
        auto& select = flow_->providerSelect();
        const QString previous = providerId();
        const QString previousModel = modelId();
        const auto saved = app_.models.model(app_.models.defaultId());
        QList<OnboardingStepper::Provider> choices;
        QStringList ids;
        QSet<QString> names{select.itemText(0)};
        for (const auto& connection : app_.models.connections()) {
            QStringList models;
            QSet<QString> used{flow_->modelSelect().itemText(0)};
            for (const auto& model : connection.models)
                if (model.enabled) models << uniqueLabel(model.name, model.id, used);
            if (models.isEmpty()) continue;
            ids << connection.id;
            choices.append({uniqueLabel(connection.name, connection.id, names),
                            family(connection.id) == Family::Other ? models : QStringList{}});
        }
        flow_->setProviders(choices);
        for (int i = 0; i < ids.size(); ++i) {
            select.setItemData(i + 1, ids.at(i), ConnectionRole);
            select.setItemIcon(i + 1,providerIcon(ids.at(i),choices.at(i).name));
        }
        QString target = connected.isEmpty() ? previous : connected;
        if (!ids.contains(target)) target = saved.connection;
        if (!ids.contains(target)) target = ids.value(0);
        select.setCurrentIndex(int(ids.indexOf(target)) + 1);
        selectModel(connected.isEmpty() && previous == target ? previousModel : QString{});
    }
    void selectModel(const QString& previous) {
        const auto connection = app_.models.connection(providerId());
        const auto suggested = suggestedModel(connection, connection.id == firstConnection_ ? QString{} : app_.models.defaultId());
        automaticModel_ = suggested;
        auto& models = flow_->modelSelect();
        if (models.count() > 1) {
            int row = 1;
            for (const auto& model : connection.models)
                if (model.enabled) models.setItemData(row++, model.id);
            const int kept = models.findData(previous);
            models.setCurrentIndex(kept > 0 ? kept : models.findData(suggested));
        }
        if (flow_->currentStep() != Step::Provider) return;
        if (connection.id.isEmpty()) {
            detail_->setText(app_.agents.problem().isEmpty()
                ? "Connect a provider to use AI in threads. You can also set this up later in Models."
                : app_.agents.problem());
        } else if (family(connection.id) != Family::Other) {
            detail_->setText("New threads will use " + app_.models.model(suggested).name + ". Change it anytime in Models.");
        } else {
            detail_->setText("Choose a connection, then pick the default model for new threads.");
        }
    }
    QString commitSelection(Step step) {
        if (step != Step::Provider && step != Step::Model) return {};
        const auto id = providerId();
        if (step == Step::Provider && family(id) == Family::Other) return {};
        const auto saved = app_.models.defaultId();
        const auto selected = step == Step::Model ? modelId() : automaticModel_;
        const auto model = app_.models.model(selected);
        if (selected.isEmpty() || !model.enabled || model.connection != id) return "Choose an available model.";
        if (selected == saved) return {};
        QScopedValueRollback<bool> guard(syncing_, true);
        return app_.models.setDefault("defaultModelId", selected);
    }
    void showStep(Step step) {
        tour_->setVisible(step == Step::Welcome);
        form_->setVisible(step != Step::Welcome);
        styles_->setVisible(step == Step::Appearance);
        connect_->setVisible(step == Step::Provider);
        if (step == Step::Welcome) {
            start_->setFocus();
        } else if (step == Step::Appearance) {
            title_->setText("Choose your style");
            syncMode();
            flow_->setFocus();
        } else if (step == Step::Provider) {
            title_->setText("Connect an AI model");
            selectModel(modelId());
        } else if (step == Step::Model) {
            title_->setText("Pick your default model");
            detail_->setText("New threads start with it. Switch per thread anytime.");
        }
    }

    Shell& app_;
    QString firstConnection_, automaticModel_;
    bool syncing_ = false;
    StartPanels* tour_ = tour();
    Button* start_ = button("Get started", {}, Variant::Default);
    Button* leave_ = button("Back", {}, Variant::Ghost);
    QWidget* form_ = new QWidget;
    QLabel* title_ = heading({}, 22);
    QLabel* detail_ = caption({}, 14);
    QWidget* styles_ = new QWidget;
    QWidget* connect_ = new QWidget;
    OnboardingStepper* flow_ = new OnboardingStepper;
};

} // namespace

QWidget* startPage(Shell& app, const QString& id) {
    if (id == "onboarding") return new Canvas(new Setup(app), 1008);
    if (id == "welcome") return welcome(app);
    return nullptr;
}

} // namespace werkapp
