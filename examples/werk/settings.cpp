// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "brands.hpp"
#include "feature_flags.hpp"
#include "typography.hpp"

#include <shadcn/overlays.hpp>
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
#include <shadcn/gpu.hpp>
#endif
#include <QButtonGroup>
#include <QCoreApplication>
#ifndef Q_OS_WASM
#include <QDesktopServices>
#include <QUrl>
#endif
#include <QGridLayout>
#include <QKeySequence>
#include <QPainter>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSysInfo>
#include <algorithm>

namespace werkapp {
namespace {

SettingsSection* section(Page p, const QString& title, const QString& hint = {}) {
    auto* s = new SettingsSection(SettingsGroup::Placement::Beside);
    s->setTitle(title);
    s->setHint(hint);
    p.body->addWidget(s);
    return s;
}

Button* linkTo(Shell& app, const QString& label, const QString& dest, const QString& glyph = {}) {
    return button(label, [&app, dest] { app.go(dest); }, Variant::Outline, glyph);
}

void savePreference(Shell& app, const QString& key, const QVariant& value) {
    if (app.preferences.value(key) == value) return;
    app.preferences[key] = value;
    app.scheduleSave();
}

// The same miniature window illustrates the color scheme and the two rail layouts.
class PreviewTile final : public NavigationButton {
public:
    enum Kind { Theme, Icons, Names };
    PreviewTile(Shell& app, Kind kind, const QString& label, const QString& id = {})
        : app_(app), kind_(kind), theme_(id) {
        setText(label);
        setAccessibleName(label);
        setCursor(Qt::PointingHandCursor);
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (kind != Theme) setMaximumWidth(158);
        type(this, 13, QFont::Medium);
    }
    QSize sizeHint() const override { return {150, 103}; }
    QSize minimumSizeHint() const override { return {84, 103}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto look = app_.appearance();
        if (kind_ == Theme) look = app_.userThemes.resolve(theme_, look.mode);
        const auto palette = themeFor(look);
        const auto swatch = [&palette](Role role) {
            const auto c = palette.color(role);
            return QColor::fromRgbF(float(c.r), float(c.g), float(c.b));
        };
        const auto accent = swatch(Role::SidebarPrimary);
        p.setPen(QPen(ink(Role::Border), 1));
        if (focusVisible()) p.setBrush(ink(Role::SidebarAccent));
        else if (isChecked() || underMouse()) p.setBrush(ink(Role::Accent));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 9, 9);
        p.setPen(ink(focusVisible() ? Role::SidebarAccentForeground : Role::Foreground));
        const int labelWidth = width() - (isChecked() ? 34 : 18);
        auto label = text();
        if (label.startsWith("Brutal ") && validTheme(theme_) && fontMetrics().horizontalAdvance(label) > labelWidth)
            label.remove(0, 7);
        p.drawText(QRect(9, 76, labelWidth, 21), Qt::AlignVCenter,
                   fontMetrics().elidedText(label, Qt::ElideRight, labelWidth));
        if (isChecked()) werkapp::icon("check").paint(&p, width()-23, 79, 14, 14);
        p.translate(7, 7);
        const int w = width()-14;
        auto box = [&](int x, int y, int width, int height, int radius, QColor fill) {
            p.setBrush(fill);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(x, y, width, height, radius, radius);
        };
        box(0, 0, w, 64, 6, swatch(Role::Sidebar));
        auto line = swatch(Role::Foreground);
        const auto& surface = palette.surfaces();
        if (kind_ == Theme && surface.normal.specified) {
            // Scale the actual palette, corner radii and offset shadows into
            // the preview. The sidebar and selected row share the live roles.
            const auto shadow = [](const shadcn::HardShadow& s) {
                return QColor::fromRgbF(float(s.color.r), float(s.color.g), float(s.color.b), float(s.color.a));
            };
            const int side = std::clamp(w / 5, 16, 27);
            const int right = w - 9;
            const int radius = qRound(palette.largeRadius() * .5);
            const int stroke = std::clamp(qRound(surface.frameWidth * .6), 1, 2);
            auto raised = [&](int x, int y, int width, int height, int r, int edge, QColor fill, const auto& s) {
                if (s.specified) box(x + qRound(s.x * .6), y + qRound(s.y * .6), width, height, r, shadow(s));
                box(x, y, width, height, r, swatch(Role::Border));
                box(x+edge, y+edge, width-2*edge, height-2*edge, std::max(0, r-edge), fill);
            };
            raised(side, 6, right-side, 52, radius, stroke, swatch(Role::Card), surface.lg);
            box(4, 10, side-8, 9, 2, swatch(Role::SidebarAccent));
            box(side/2-2, 12, 4, 5, 1, swatch(Role::SidebarAccentForeground));
            line.setAlpha(139);
            for (int y : {26, 38}) box(side/2-2, y, 4, 4, 1, line);
            const int space = right - side - 16;
            box(side+8, 15, std::min(45, space), 5, 2, line);
            line.setAlpha(60);
            box(side+8, 25, std::min(70, space), 4, 2, line);
            const int button = std::min(29, space);
            raised(right-button-8, 37, button, 12, qRound(palette.smallRadius() * .6), 1, accent, surface.sm);
            return;
        }
        const int side = kind_ == Names ? 40 : 32;
        box(side, 8, w-side, 56, 5, swatch(Role::Card));
        line.setAlpha(102);
        box(side+8, 16, qMin(40, w-side-12), 6, 3, line);
        line.setAlpha(51);
        box(side+8, 28, qMin(64, w-side-12), 6, 3, line);
        if (kind_ == Theme) box(w-36, 44, 28, 12, 6, accent);
        line.setAlpha(80);
        for (int i = 0; i < 3; ++i) {
            if (kind_ == Theme) box(8, 8+i*12, 6, 6, 3, line);
            else {
                const int y = 8 + i*(kind_ == Names ? 18 : 16);
                box(side/2-5, y, 10, 10, 3, i == 0 ? accent : line);
                if (kind_ == Names) box(10, y+12, 20, 2, 1, line);
            }
        }
    }
private:
    Shell& app_;
    Kind kind_;
    QString theme_;
};

class ThemeTiles final : public QWidget {
public:
    explicit ThemeTiles(Shell& app) {
        auto* group = new QButtonGroup(this);
        auto policy = sizePolicy();
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        auto add = [this, &app, group](const QString& id, const QString& name) {
            auto* tile = new PreviewTile(app, PreviewTile::Theme, name, id);
            tile->setObjectName("theme-" + id);
            tile->setToolTip(name.toHtmlEscaped());
            tile->setParent(this);
            group->addButton(tile);
            tiles_ << tile;
            connect(tile, &QAbstractButton::clicked, this, [&app, id] { app.setTheme(id); });
            auto sync = [tile, &app, id] {
                tile->setChecked(id == app.appearance().theme);
                tile->update();
            };
            connect(&app, &Shell::appearanceChanged, tile, sync);
            sync();
            tile->show();
        };
        for (const auto& theme : themes) add(theme.id, theme.name);
        auto refresh = [this, &app, add] {
            const auto& user = app.userThemes.items();
            const auto first = qsizetype(themes.size());
            // Preserve keyboard focus and scroll position on colour-only edits.
            qsizetype i = 0;
            while (i < user.size() && first+i < tiles_.size() &&
                   tiles_[first+i]->objectName() == "theme-" + user[i].id) {
                tiles_[first+i]->update();
                ++i;
            }
            while (tiles_.size() > first+i) delete tiles_.takeLast();
            for (; i < user.size(); ++i) add(user[i].id, user[i].name);
            arrange();
            updateGeometry();
        };
        connect(&app.userThemes, &UserThemes::changed, this, refresh);
        refresh();
    }
    // A hidden page may still have the grid from its previous width. Measure
    // the incoming width, not the last number of rows laid out on screen.
    int heightForWidth(int w) const override {
        const int cols = columns(w);
        const int rows = (int(tiles_.size()) + cols - 1) / cols;
        return rows * (tileHeight() + gap) - gap;
    }
    QSize sizeHint() const override {
        const int w = 4 * tiles_.first()->sizeHint().width() + 3 * gap;
        return {w, heightForWidth(w)};
    }
    QSize minimumSizeHint() const override {
        return {2 * tiles_.first()->minimumSizeHint().width() + gap, heightForWidth(480)};
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        arrange();
        QWidget::resizeEvent(event);
    }
private:
    void arrange() {
        const int cols = columns(width());
        const int h = tileHeight();
        for (int i = 0; i < tiles_.size(); ++i) {
            const int col = i % cols;
            const int x = col * (width() + gap) / cols;
            const int right = (col + 1) * (width() + gap) / cols - gap;
            const QRect cell(x, i / cols * (h + gap), right - x, h);
            tiles_[i]->setGeometry(QStyle::visualRect(layoutDirection(), rect(), cell));
        }
    }
    static constexpr int gap = 12;
    static int columns(int w) { return w >= 480 ? 4 : 2; }
    int tileHeight() const { return tiles_.first()->sizeHint().height(); }
    QList<PreviewTile*> tiles_;
};

QVBoxLayout* previews(SettingsCard& card, const QString& title, const QString& hint) {
    auto* host = new QWidget;
    auto* layout = column(host, 3);
    layout->setContentsMargins(0, 15, 0, 15);
    card.content().addWidget(host);
    layout->addWidget(text(title, 13, false, QFont::Medium));
    layout->addWidget(text(hint, 13, true, QFont::Normal, true));
    layout->addSpacing(8);
    return layout;
}

void editor(Shell& app, Page p) {
    auto& look = section(p, "Appearance", "Choose the colors for windows and panels.")->addCard();
    auto* themeList = previews(look, "Theme", "Apply a theme across Werk.");
    themeList->addWidget(new ThemeTiles(app));
    auto* actions = new QHBoxLayout;
    auto* create = button("Create theme", [&app] { editTheme(app, true); }, Variant::Outline, "plus");
    create->setObjectName("createTheme");
    auto* edit = button("Edit theme", [&app] { editTheme(app, false); }, Variant::Ghost);
    edit->setObjectName("editTheme");
    actions->addWidget(create);
    actions->addWidget(edit);
    actions->addStretch();
#ifdef Q_OS_WASM
    auto* folder = action("Add example themes", "folder", [&app] {
        const auto error = app.userThemes.installStarters();
        if (!error.isEmpty()) app.notify("Could not add example themes", error);
    });
#else
    auto* folder = action("Open themes folder", "folder", [&app] {
        const auto error = app.userThemes.installStarters();
        if (!error.isEmpty()) return app.notify("Could not open themes", error);
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(UserThemes::directory())))
            app.notify("Could not open themes", UserThemes::directory());
    });
#endif
    folder->setObjectName("openThemesFolder");
    actions->addWidget(folder);
    themeList->addLayout(actions);
    auto* mode = new SettingsSelect;
    mode->setObjectName("themeMode");
    mode->setOptions({{"system", "System"}, {"light", "Light"}, {"dark", "Dark"}});
    mode->setButtonSize(ButtonSize::Sm);
    auto& modeRow = look.addRow("Mode");
    modeRow.addControl(*mode);
    auto sync = [&app, mode, &modeRow] {
        const QSignalBlocker guard(mode);
        const auto& selected = app.appearance();
        const auto fixed = selected.fixedMode();
        mode->setValue(fixed.isEmpty() ? selected.mode : fixed);
        mode->setEnabled(fixed.isEmpty());
        modeRow.setDescription(fixed.isEmpty() ? QString("System follows your device’s light or dark setting.")
            : QString("This theme is %1 only. Choose a two-mode theme to switch.").arg(fixed));
    };
    QObject::connect(mode, &SettingsSelect::valueChanged, &app, &Shell::setMode);
    QObject::connect(&app, &Shell::appearanceChanged, mode, sync);
    sync();

    addTypographySettings(app,look);
    auto& rail = section(p, "Sidebar", "Choose how workspaces appear in the desktop sidebar.")->addCard();
    auto* tiles = new QHBoxLayout;
    tiles->setSpacing(12);
    tiles->setAlignment(Qt::AlignLeft);
    previews(rail, "Workspace rail", "Show just the icons or add a name under each icon.")->addLayout(tiles);
    auto* group = new QButtonGroup(&rail);
    for (bool names : {false, true}) {
        auto* tile = new PreviewTile(app, names ? PreviewTile::Names : PreviewTile::Icons,
                                     names ? "Icons and names" : "Icons only");
        tiles->addWidget(tile);
        group->addButton(tile);
        tile->setChecked(app.railNames() == names);
        QObject::connect(tile, &QAbstractButton::clicked, tile, [&app, names] {
            app.setRailNames(names);
            savePreference(app, "railNames", names);
        });
    }

    auto& composer = section(p, "Composer", "Choose how to submit a message.")->addCard();
    auto& send = composer.addRow("Send message");
    const auto modifier = QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText);
    auto* key = new SettingsSelect;
    key->setObjectName("sendKey");
    key->setButtonSize(ButtonSize::Sm);
    key->setOptions({{"Enter", "Enter"}, {"Ctrl+Enter", modifier}});
    send.addControl(*key);
    auto describe = [&send, modifier](const QString& value) {
        send.setDescription(value == "Enter" ? "Press Enter to send, Shift+Enter for a new line."
                                             : QString("Press %1 to send, Enter for a new line.").arg(modifier));
    };
    key->setValue(app.preferences.value("sendKey", "Enter").toString() == "Enter" ? "Enter" : "Ctrl+Enter");
    describe(key->value());
    QObject::connect(key, &SettingsSelect::valueChanged, key, [&app, describe](const QString& value) {
        describe(value);
        savePreference(app, "sendKey", value);
    });
}

void accessibility(Shell& app, Page p) {
    auto& motion = section(p, "Motion", "Limit movement when navigating Werk.")->addCard();
    auto* reduced = toggle(app.reducedMotion(), [&app](bool enabled) {
        app.setReducedMotion(enabled);
        savePreference(app, "reducedMotion", enabled);
    });
    reduced->setObjectName("reducedMotion");
    motion.addRow("Reduce motion", "Skip transitions when opening and closing panels.").addControl(*reduced);
    QObject::connect(&app, &Shell::appearanceChanged, reduced, [&app, reduced] {
        const QSignalBlocker guard(reduced);
        reduced->setChecked(app.reducedMotion());
    });
    auto& keyboard = section(p, "Keyboard", "Use Tab and Shift+Tab to move between controls.")->addCard();
    keyboard.addRow("Keyboard shortcuts", "Look up commands by name or key.")
        .addControl(*linkTo(app, "View shortcuts", "shortcuts"));
}

void shortcuts(Shell& app, Page p) {
    // Keep this read-only catalog in step with Shell::buildShortcuts in dialogs.cpp.
    QList<ShortcutEntry> catalog;
    QString category = "Navigation";
    auto add = [&](const QString& label, const QString& keys) {
        catalog.append({label, label, QKeySequence(keys), category, {}});
    };
    add("Command palette", "Ctrl+K");
    add("Quick open", "Ctrl+P");
    add("Find", "Ctrl+F");
    add("Open settings", "Ctrl+,");
    add("Back", "Alt+Left");
    add("Forward", "Alt+Right");
    add("Dismiss or return", "Esc");
    category = "Tabs and panels";
    add("New thread", "Ctrl+N");
    add("New artefact", "Ctrl+T");
    add("Toggle sidebar", "Ctrl+B");
    add("Toggle panel", "Ctrl+J");
    add("Toggle terminal", "Ctrl+`");
    add("Show files", "Ctrl+Shift+E");
    add("Show changes", "Ctrl+Shift+G");

    p.body->addWidget(divider());
    p.body->addSpacing(20);
    auto* map = new KeyboardMap(app.mobile() ? KeyboardMap::Layout::Compact : KeyboardMap::Layout::Full);
    auto* list = new ShortcutList;
    list->setFixedHeight(430);
    map->setShortcuts(catalog);
    list->setShortcuts(catalog);
    p.body->addWidget(map);
    p.body->addSpacing(16);
    p.body->addWidget(list);
    QObject::connect(map, &KeyboardMap::selectedKeyChanged, list, &ShortcutList::setKeyFilter);
    QObject::connect(map, &KeyboardMap::clearRequested, list, &ShortcutList::clearFilters);
    QObject::connect(list, &ShortcutList::filtersCleared, map, &KeyboardMap::clearSelection);
    QObject::connect(list, &ShortcutList::previewChanged, map, &KeyboardMap::setPreview);
    QObject::connect(map, &KeyboardMap::shortcutPressed, map, &KeyboardMap::setPreview);
}

void terminal(Shell& app, Page p) {
    auto& card = section(p, "Terminal tab", "Shell launch settings are unavailable in this build.")->addCard();
    const auto keys = QKeySequence("Ctrl+`").toString(QKeySequence::NativeText);
    card.addRow("Workspace terminal", QString("Use %1 to switch between the terminal and your conversation.").arg(keys))
        .addControl(*linkTo(app, "Open terminal", "terminal", "terminal"));
}

void clearRows(SettingsCard& card) {
    while (auto* item = card.content().takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
}

void agent(Shell& app, Page p) {
    auto* providers = section(p, "Model providers", "Saved connections and their configured permissions. Availability is checked when you connect.");
    providers->actions().addWidget(linkTo(app, "Manage models", "models"));
    auto& card = providers->addCard();
    auto refresh = [&app, providers, &card] {
        clearRows(card);
        const auto& connections = app.models.connections();
        providers->setCount(int(connections.size()));
        if (!app.agents.problem().isEmpty()) card.addRow("Provider service unavailable", app.agents.problem());
        if (connections.isEmpty()) card.addRow("No saved connections", "Open Models to configure a provider.");
        for (const auto& connection : connections) {
            const auto profile = app.agents.profile(connection.id);
            int enabled = 0;
            for (const auto& model : connection.models) if (model.enabled) ++enabled;
            QString detail = QString("%1 of %2 models enabled").arg(enabled).arg(connection.models.size());
            if (profile.id.isEmpty()) detail += " · Profile unavailable";
            else if (!profile.problem.isEmpty()) detail += " · " + profile.problem;
            else if (profile.textOnly()) detail += " · Text only";
            else detail += " · Permissions: " + permissionLabel(profile);
            auto& row=card.addRow(connection.name, detail);
            const auto logo=providerIcon(connection.id,connection.name);
            if (!logo.isNull()) row.leading().addWidget(new BrandMark(logo));
        }
    };
    QObject::connect(&app.models, &ModelStore::changed, providers, refresh);
    QObject::connect(&app.agents, &Agents::profilesChanged, providers, refresh);
    refresh();

    auto& teams = section(p, "Bot teams")->addCard();
    QStringList levels;
    for (int level = 1; level <= 10; ++level) levels.append(QString::number(level));
    const auto depth = app.preferences.value("botTeamMaxDepth", 4).toInt();
    auto* limit = choice(levels, QString::number(std::clamp(depth, 1, 10)), [&app](const QString& level) {
        savePreference(app, "botTeamMaxDepth", level.toInt());
    });
    limit->setAccessibleName("Maximum team depth");
    limit->setObjectName("botTeamMaxDepth");
    teams.addRow("Maximum team depth", "Count top-level bots as level 1. Lowering the limit won’t change existing teams.")
        .addControl(*limit);
}

// A skill is plain text, never a command, a folder to scan, or an automatic send.
class SkillSection final : public SettingsSection {
public:
    explicit SkillSection(Shell& app) : app_(app), card_(addCard()) {
        setTitle("Prompt templates");
        setHint("Save prompts on this device. A new draft opens in your workspace for review before you send it.");
        actions().addWidget(button("New skill", [this] { edit({}); }, Variant::Outline, "plus"));
        connect(&app_, &Shell::workspaceChanged, this, &SkillSection::refresh);
        refresh();
    }
private:
    QVariantMap skills() const { return app_.preferences.value("skills").toMap(); }
    void store(const QVariantMap& updated) {
        savePreference(app_, "skills", updated);
        refresh();
    }
    void refresh() {
        clearRows(card_);
        const auto templates = skills();
        setCount(int(templates.size()));
        if (templates.isEmpty()) {
            card_.addRow("No skills yet", "Create a skill to reuse a prompt across threads.");
            return;
        }
        if (!app_.hasWorkspace()) {
            card_.addRow("A workspace is needed for drafts").addControl(*linkTo(app_, "New workspace", "new-workspace"));
        }
        for (auto it = templates.cbegin(); it != templates.cend(); ++it) {
            const QString name = it.key();
            const auto prompt = it.value().toString();
            auto summary = prompt.simplified();
            if (summary.size() > 120) summary = summary.left(120) + "…";
            auto& row = card_.addRow(name, summary);
            auto* draft = button("New draft", [this, prompt] { app_.startThread(prompt); });
            draft->setAccessibleName("New draft from " + name);
            draft->setEnabled(app_.hasWorkspace());
            row.addControl(*draft);
            auto* change = button("Edit", [this, name] { edit(name); }, Variant::Ghost);
            change->setAccessibleName("Edit " + name);
            row.addControl(*change);
            row.addControl(*action("Delete " + name, "trash", [this, name] { remove(name); }));
        }
    }
    void edit(const QString& original) {
        auto* d = dialog(&app_, original.isEmpty() ? "New skill" : "Edit skill", "Enter a name and a reusable prompt.");
        d->setDismissOnOutsideClick(false);
        auto field = [d](const QString& label, QWidget* input) {
            auto* caption = text(label, 13, false, QFont::Medium);
            caption->setBuddy(input);
            input->setAccessibleName(label);
            d->content().addWidget(caption);
            d->content().addWidget(input);
        };
        auto* name = new Input;
        name->setMaxLength(80);
        name->setText(original);
        field("Name", name);
        auto* prompt = new Textarea;
        prompt->setTabChangesFocus(true);
        prompt->setFixedHeight(130);
        prompt->setPlainText(skills().value(original).toString());
        field("Prompt", prompt);
        auto* error = text({}, 13, true);
        d->content().addWidget(error);
        d->footer().addWidget(button("Cancel", [d] { d->reject(); }, Variant::Ghost));
        auto* save = button("Save", [this, d, name, prompt, original] {
            auto updated = skills();
            const auto key = name->text().trimmed();
            if (key != original && updated.contains(key)) return;
            if (!original.isEmpty()) updated.remove(original);
            updated.insert(key, prompt->toPlainText());
            d->accept();
            store(updated);
        }, Variant::Default);
        d->footer().addWidget(save);
        auto validate = [this, name, prompt, original, error, save] {
            const auto key = name->text().trimmed();
            const bool duplicate = key != original && skills().contains(key);
            error->setText(duplicate ? "A skill with this name already exists." : "");
            save->setEnabled(!duplicate && !key.isEmpty() && !prompt->toPlainText().trimmed().isEmpty());
        };
        connect(name, &Input::textChanged, d, validate);
        connect(prompt, &Textarea::textChanged, d, validate);
        validate();
        d->open();
        name->setFocus(Qt::TabFocusReason);
    }
    void remove(const QString& name) {
        auto* d = new AlertDialog(&app_);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->setTitle("Delete skill?");
        d->setDescription(QString("Remove “%1” from this device? Existing drafts will not change.").arg(name));
        d->actionButton().setText("Delete");
        d->actionButton().setVariant(Variant::Destructive);
        connect(d, &Dialog::accepted, this, [this, name] {
            auto updated = skills();
            updated.remove(name);
            store(updated);
        });
        d->open();
    }
    Shell& app_;
    SettingsCard& card_;
};

void skills(Shell& app, Page p) {
    auto& builtIn=section(p,"Built-in skills","Updated from the installed library when a UI request is sent.")->addCard();
    builtIn.addRow("/shadcn · shadcn-cpp controls", "Use existing components first. /canvas makes node graphs; /sketch makes a drawing surface.")
        .addControl(*button("Use in draft",[&app]{app.startThread("/shadcn ");},Variant::Outline));
    p.body->addWidget(new SkillSection(app));
}

void mods(Shell& app, Page p) {
    auto& card = section(p, "Extensions", "Installing and running mods is unavailable in this build.")->addCard();
    card.addRow("Reusable instructions", "Create a local prompt template without installing an extension.")
        .addControl(*linkTo(app, "Open skills", "skills"));
}

void cloud(Shell& app, Page p) {
    auto& account = section(p, "Cloud account", "Sign-in, cloud sync and device pairing are unavailable in this build.")->addCard();
    account.addRow("Not connected", "Werk stores your workspaces and preferences locally. Model providers are configured separately.")
        .addControl(*linkTo(app, "Manage models", "models"));
    auto* local = section(p, "Local workspaces", "Work on this device without a cloud account.");
    auto& active = local->addCard().addRow("Current workspace");
    active.addControl(*linkTo(app, "New workspace", "new-workspace", "plus"));
    auto refresh = [&app, local, &active] {
        local->setCount(int(app.workspaces().size()));
        active.setDescription(app.hasWorkspace() ? app.workspaceName() : "No workspace selected");
    };
    QObject::connect(&app, &Shell::workspaceChanged, local, refresh);
    refresh();
}

void updates(Shell& app, Page p) {
    auto& build = section(p, "This installation", "Automatic update checks are unavailable. Get updates from the source you installed from.")->addCard();
    const auto version = QCoreApplication::applicationVersion();
    build.addRow(QCoreApplication::applicationName(), version.isEmpty() ? "Version not specified" : version);
    build.addRow("Qt runtime", QString::fromLatin1(qVersion()));
#if defined(WERK_GPU) && defined(Q_OS_MACOS)
    auto& renderer = build.addRow("UI renderer");
    // This page can be the launch screen, before the first frame is submitted.
    const auto refresh = [&app, &renderer] {
        const auto stats = shadcn::gpu::controlStatistics(app);
        const QString name = stats.backend == shadcn::gpu::Backend::Metal ? "Metal · 3cpp" : "QPainter";
        if (renderer.accessibleDescription() != name) renderer.setDescription(name);
        renderer.setToolTip(stats.error);
    };
    refresh();
    QTimer::singleShot(50, &renderer, refresh);
#else
    Q_UNUSED(app);
    build.addRow("UI renderer", "QPainter");
#endif
    build.addRow("Platform", QSysInfo::prettyProductName() + " · " + QSysInfo::buildCpuArchitecture());
}

void flags(Shell& app, Page p) {
    auto& card = section(p, "Experimental", "These features are currently in experimental mode and the experience isn't polished yet.")->addCard();
    for (const auto& flag : experiments) {
        const QString id = flag.id;
        auto* control = toggle(app.flagEnabled(id), [&app,id](bool on) { app.setFlag(id,on); });
        control->setAccessibleName(flag.title);
        control->setObjectName("flag-" + id);
        QString description = flag.description;
        if (id == "voiceControl" || id == "mods")
            description += " This build saves the preference but does not include the runtime.";
        card.addRow(flag.title, description).addControl(*control);
        QObject::connect(&app, &Shell::flagsChanged, control, [&app,control,id] {
            const QSignalBlocker guard(control);
            control->setChecked(app.flagEnabled(id));
        });
    }
}

void advanced(Shell& app, Page p) {
    auto& cpp = section(p, "Inline artifacts", "New C++ responses only. Saved transcripts never run automatically.")->addCard();
    auto* run = toggle(app.preferences.value("autoRenderCpp",true).toBool(),[&app](bool on) {
        app.preferences["autoRenderCpp"] = on; app.scheduleSave();
    });
    run->setAccessibleName("Automatically render C++ artifacts");
    cpp.addRow("Automatically render C++ artifacts", "Compile in the isolated FTL WebAssembly worker as soon as a code block is complete.").addControl(*run);
    auto& data = section(p, "Import", "Bring a conversation into Werk.")->addCard();
    data.addRow("Import transcript", "Choose the transcript you want to import.")
        .addControl(*linkTo(app, "Import…", "import"));
    auto& setup = section(p, "Setup", "Revisit the first-run steps.")->addCard();
    setup.addRow("Run setup again", "Open onboarding without resetting your data.")
        .addControl(*linkTo(app, "Open setup", "onboarding"));
}
} // namespace

QWidget* settingsPage(Shell& app, const QString& id) {
    if (id == "models") return modelsPage(app);
    struct Tab {
        const char *id, *title, *description;
        void (*populate)(Shell&, Page);
    };
    static constexpr Tab tabs[] = {
        {"settings", "Editor", "Customize how Werk looks and how you write messages.", editor},
        {"accessibility", "Accessibility", "Adjust motion and explore keyboard navigation.", accessibility},
        {"terminal-settings", "Terminal", "Access the terminal from your workspace.", terminal},
        {"shortcuts", "Keyboard shortcuts", "Select a key or search for a command to find its shortcut.", shortcuts},
        {"agent", "Agent", "Review the providers available to your conversations.", agent},
        {"mcp", "MCP", "Model Context Protocol servers and agent tools.", mcpSettings},
        {"skills", "Skills", "Turn your own prompts into reusable drafts.", skills},
        {"mods", "Mods", "Extensions and local customization.", mods},
        {"cloud", "Account & Cloud", "Review cloud access and local workspaces.", cloud},
        {"updates", "Updates", "Check the application and runtime versions on this device.", updates},
        {"flags", "Feature flags", "Experimental features in this installation.", flags},
        {"advanced", "Advanced", "Import a transcript or revisit setup.", advanced},
    };
    for (const auto& tab : tabs) {
        if (id != tab.id) continue;
        auto p = settingsLayout(tab.title, tab.description);
        tab.populate(app, p);
        p.body->addStretch();
        return p.root;
    }
    return nullptr;
}
} // namespace werkapp
