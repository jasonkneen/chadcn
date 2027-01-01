// SPDX-License-Identifier: MIT
// Native adaptation of chadcn/packages/ui/src studio blocks and studio.css.
// Copyright (c) 2026 Jason Kneen
#include <shadcn/studio_blocks.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/overlays.hpp>
#include <shadcn/werk_changes.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>
#include "accessibility.hpp"
#include "focus_ring.hpp"

#include <QClipboard>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QMetaMethod>
#include <QPainter>
#include <QSignalBlocker>
#include <algorithm>
#include <functional>

namespace shadcn {
namespace {
template<class Layout = QVBoxLayout>
Layout* box(QWidget* parent, int spacing = 6, int margin = 0) {
    auto* layout = new Layout(parent);
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(spacing);
    return layout;
}

void clear(QLayout& layout) {
    while (auto* item = layout.takeAt(0)) {
        if (auto* widget = item->widget()) { widget->hide(); widget->deleteLater(); }
        delete item;
    }
}

// The same translucent, rounded panels in both palettes.
class Surface : public QWidget {
public:
    Surface(QWidget* parent, int radius, Role fill = Role::Card)
        : QWidget(parent), radius_(radius), fill_(fill) {}
protected:
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient wash(rect().topLeft(), rect().bottomRight());
        wash.setColorAt(0, detail::ringColor(theme, fill_));
        wash.setColorAt(1, detail::ringColor(theme, Role::Card));
        p.setBrush(wash);
        p.setPen(detail::ringColor(theme, Role::Border));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius_, radius_);
    }
private:
    int radius_;
    Role fill_;
};

Button* action(QBoxLayout* layout, const QString& label, const QString& icon = {}, bool compact = false) {
    auto* button = new Button(compact ? QString{} : label, layout->parentWidget());
    button->setButtonSize(compact ? ButtonSize::Icon : ButtonSize::Sm);
    button->setVariant(compact ? Variant::Secondary : Variant::Ghost);
    button->setAccessibleName(label);
    if (compact) { button->setToolTip(label); button->setProperty("shadcnRadius", 16); }
    if (!icon.isEmpty()) button->setIcon(werkIcon(icon));
    button->setIconSize(compact ? QSize(16, 16) : QSize(14, 14));
    layout->addWidget(button);
    return button;
}

const QList<SettingsSelect::Option> types{
    {"string", "Text", {}, {}, "string"}, {"number", "Number", {}, {}, "number"},
    {"boolean", "Yes / no", {}, {}, "boolean"}, {"integer", "Whole number", {}, {}, "integer"},
    {"enum", "Choice", {}, {}, "enum"}, {"object", "Group", {}, {}, "object"}};
constexpr int depthLimit = 24;

QString validate(const QJsonObject& schema, int depth = 0) {
    if (depth > depthLimit) return "Maximum nesting depth is 24.";
    if (schema["type"] != "object" || !schema["properties"].isObject())
        return "Use an object schema with type: object and a properties object.";
    if (schema.size() != 2 + schema.contains("required"))
        return "Objects support type, properties and required only.";
    const auto properties = schema["properties"].toObject();
    const auto required = schema["required"];
    if (!required.isUndefined() && !required.isArray()) return "Required must be an array.";
    for (const auto& key : required.toArray())
        if (!key.isString() || !properties.contains(key.toString())) return "Required must list existing property names.";
    for (auto it = properties.begin(); it != properties.end(); ++it) {
        const auto name = it.key();
        if (name.trimmed().isEmpty()) return "Property names cannot be blank.";
        auto entry = it.value().toObject();
        if (entry.value("type") == "array") {
            if (entry.size() != 2 || !entry.value("items").isObject())
                return QString("Array %1 requires one items schema.").arg(name);
            entry = entry.value("items").toObject();
        }
        const auto type = entry.value("type").toString();
        if (type == "object") {
            if (auto error = validate(entry, depth + 1); !error.isEmpty()) return error;
        } else if (entry.contains("enum")) {
            if (entry.size() != 2 || type != "string" || !entry.value("enum").isArray())
                return QString("Choice %1 requires a string enum.").arg(name);
            for (const auto& value : entry.value("enum").toArray())
                if (!value.isString()) return QString("Choice %1 must contain strings.").arg(name);
        } else if (entry.size() != 1 || type == "enum" ||
                   std::ranges::none_of(types, [&](const auto& t) { return t.value == type; }))
            return QString("Unsupported type or keyword in %1.").arg(name);
    }
    return {};
}

class JsonEditor final : public CodeEditor {
public:
    explicit JsonEditor(QWidget* parent) : CodeEditor(parent) {
        setAccessibleName("Schema JSON");
        setLanguage(Language::Json);
        setReadOnly(false);
        setTabChangesFocus(false);
        setFixedHeight(180);
        connect(this, &QPlainTextEdit::blockCountChanged, this, [this](int n) {
            setFixedHeight(std::clamp(n * 21, 180, 390));
        });
    }
protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Tab && !event->modifiers()) insertPlainText("  ");
        else CodeEditor::keyPressEvent(event);
    }
};
} // namespace

namespace detail {
// The controls hold the draft, including unnamed rows and temporarily hidden branches.
class SchemaFields final : public QWidget {
    struct Row : Surface {
        explicit Row(QWidget* owner, int depth) : Surface(owner, depth ? 8 : 14, Role::Muted) {}
        Input* name;
        ChipSelect* type;
        Button *array, *required, *remove;
        SchemaFields* nested = nullptr;
    };
public:
    SchemaFields(QWidget* owner, std::function<void()> changed, int depth = 0)
        : QWidget(owner), changed_(std::move(changed)), depth_(depth) {
        list_ = box(this, 7);
        list_->setAlignment(Qt::AlignTop);
        empty_ = new Label("No properties yet.", this);
        list_->addWidget(empty_);
        add_ = action(list_, "Add property", "plus");
        list_->setAlignment(add_, Qt::AlignLeft);
        connect(add_, &Button::clicked, this, [this] {
            append()->name->setFocus();
            tabInLayoutOrder(*this);
            changed_();
        });
    }
    void load(const QJsonObject& schema) {
        for (auto* row : std::as_const(rows_)) { row->hide(); row->deleteLater(); }
        rows_.clear();
        empty_->setVisible(!depth_);
        const auto properties = schema["properties"].toObject();
        const auto required = schema["required"].toArray();
        for (auto it = properties.begin(); it != properties.end(); ++it)
            append(it.key(), it.value().toObject(), required.contains(it.key()));
        for (const auto& value : schema["enum"].toArray()) append(value.toString());
    }
    QJsonObject schema(QString& error) const {
        QJsonObject properties;
        QJsonArray required, choices;
        for (auto* row : rows_) {
            const auto key = row->name->text().trimmed();
            if (key.isEmpty()) continue;
            if (properties.contains(key) || choices.contains(key)) {
                error = QString("Duplicate name: %1").arg(key);
                return {};
            }
            if (choices_) { choices.append(key); continue; }
            const auto type = row->type->value();
            QJsonObject value{{"type", type}};
            if (type == "object" || type == "enum") value = row->nested->schema(error);
            if (row->array->isChecked()) value = {{"type", "array"}, {"items", value}};
            if (row->required->isChecked()) required.append(key);
            properties.insert(key, value);
        }
        if (choices_) return {{"type", "string"}, {"enum", choices}};
        QJsonObject result{{"type", "object"}, {"properties", properties}};
        if (!required.isEmpty()) result.insert("required", required);
        return result;
    }
private:
    Row* append(const QString& key = {}, QJsonObject entry = {}, bool required = false) {
        auto* row = new Row(this, depth_);
        rows_.append(row);
        empty_->hide();
        list_->insertWidget(list_->count() - 1, row);
        auto* column = box(row, 6, depth_ ? 0 : 8);
        auto* line = box<QHBoxLayout>(nullptr, 3);
        column->addLayout(line);
        row->name = new Input(row);
        row->name->setText(key);
        line->addWidget(row->name, 1);
        row->type = new ChipSelect(row);
        row->type->setAccessibleName("Property type");
        row->type->setOptions(depth_ < depthLimit ? types : types.first(5));
        row->type->setMaximumWidth(125);
        line->addWidget(row->type);
        const bool array = entry.value("type") == "array";
        if (array) entry = entry.value("items").toObject();
        row->type->setValue(entry.contains("enum") ? "enum" : entry.value("type").toString("string"));
        auto toggle = [&](const QString& label, const QString& mark, bool checked) {
            auto* b = action(line, label, {}, true);
            b->setFixedSize(28, 28);
            b->setText(mark);
            b->setCheckable(true);
            connect(b, &Button::toggled, b, [b](bool on) { b->setVariant(on ? Variant::Default : Variant::Secondary); });
            b->setChecked(checked);
            connect(b, &Button::toggled, this, changed_);
            return b;
        };
        row->array = toggle("Array", "[ ]", array);
        row->required = toggle("Required", "*", required);
        row->remove = action(line, "Delete property", "trash", true);
        row->remove->setFixedSize(28, 28);
        row->remove->setVariant(Variant::Ghost);
        sync(row, entry);
        connect(row->name, &Input::textChanged, this, changed_);
        connect(row->type, &ChipSelect::valueChanged, this, [this, row] {
            sync(row, {});
            tabInLayoutOrder(*this);
            changed_();
        });
        connect(row->remove, &Button::clicked, row, [this, row] {
            auto remove = [this, row] {
                if (!rows_.removeOne(row)) return;
                row->hide();
                row->deleteLater();
                empty_->setVisible(!depth_ && rows_.isEmpty());
                add_->setFocus();
                changed_();
            };
            if (!row->nested || row->nested->isHidden() || row->nested->rows_.isEmpty()) return remove();
            auto* dialog = new AlertDialog(row);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setTitle("Remove this property?");
            dialog->setDescription("This removes the property and all its nested values.");
            dialog->actionButton().setText("Remove property");
            connect(dialog, &QDialog::accepted, row, remove);
            dialog->open();
        });
        return row;
    }
    void sync(Row* row, const QJsonObject& entry) {
        row->name->setPlaceholderText(choices_ ? "Value" : "Property name");
        row->name->setAccessibleName(choices_ ? "Enum value" : "Property name");
        row->remove->setAccessibleName(choices_ ? "Delete value" : "Delete property");
        row->remove->setToolTip(row->remove->accessibleName());
        row->type->setVisible(!choices_);
        row->array->setVisible(!choices_);
        row->required->setVisible(!choices_);
        const bool choices = row->type->value() == "enum";
        const bool branch = !choices_ && (choices || row->type->value() == "object");
        if (branch && !row->nested) {
            auto* nested = row->nested = new SchemaFields(row, changed_, depth_ + 1);
            nested->list_->setContentsMargins(depth_ < 3 ? 10 : 0, 0, 0, 0);
            row->layout()->addWidget(nested);
            nested->load(entry);
            if (entry.isEmpty()) nested->append();
        }
        if (!row->nested) return;
        auto* nested = row->nested;
        nested->setVisible(branch);
        if (branch && nested->choices_ != choices) {
            nested->choices_ = choices;
            nested->add_->setText(choices ? "Add value" : "Add property");
            nested->add_->setAccessibleName(nested->add_->text());
            for (auto* child : std::as_const(nested->rows_)) nested->sync(child, {});
        }
    }
    std::function<void()> changed_;
    int depth_;
    QVBoxLayout* list_;
    Label* empty_;
    Button* add_;
    QList<Row*> rows_;
    bool choices_ = false;
};
} // namespace detail

SchemaBuilder::SchemaBuilder(QWidget* parent) : QWidget(parent) {
    setAccessibleName("Schema");
    auto* layout = box(this, 12);
    layout->addWidget(new Label("Schema", this));
    auto* tabs = new Tabs(Qt::Horizontal, this);
    layout->addWidget(tabs);
    (void)tabs->addTab("visual", "Visual editor");
    (void)tabs->addTab("code", "Code editor");
    fields_ = new detail::SchemaFields(this, [this] { readFields(); });
    tabs->addContent("visual", *fields_);
    auto* panel = box(&tabs->addContent("code"));
    code_ = new JsonEditor(panel->parentWidget());
    panel->addWidget(code_);
    auto* actions = box<QHBoxLayout>(nullptr);
    panel->addLayout(actions);
    format_ = action(actions, "Format");
    actions->addStretch();
    auto* copy = action(actions, "Copy schema", "copy", true);
    warning_ = new QLabel(this);
    warning_->setWordWrap(true);
    warning_->setTextFormat(Qt::PlainText);
    layout->addWidget(warning_);
    connect(format_, &Button::clicked, this, [this] { code_->setPlainText(json()); });
    connect(copy, &Button::clicked, this, [this, copy] {
        QGuiApplication::clipboard()->setText(code_->toPlainText());
        copy->setIcon(werkIcon("check"));
        copy->setToolTip("Copied");
        QTimer::singleShot(1400, copy, [copy] { copy->setIcon(werkIcon("copy")); copy->setToolTip("Copy schema"); });
    });
    connect(code_, &QPlainTextEdit::textChanged, this, &SchemaBuilder::readCode);
    fields_->load({{"properties", QJsonObject{{"", QJsonObject{}}}}});
    readFields();
}

QString SchemaBuilder::json() const { return QString::fromUtf8(QJsonDocument(schema_).toJson()).trimmed(); }
bool SchemaBuilder::setSchema(const QJsonObject& schema) { return setJson(QString::fromUtf8(QJsonDocument(schema).toJson())); }
bool SchemaBuilder::setJson(const QString& text) { code_->setPlainText(text); return isValid(); }

void SchemaBuilder::readCode() {
    QJsonParseError parse;
    const auto value = QJsonDocument::fromJson(code_->toPlainText().toUtf8(), &parse).object();
    const auto error = parse.error ? parse.errorString() : validate(value);
    if (error.isEmpty()) fields_->load(value);
    commit(value, error);
}
void SchemaBuilder::readFields() {
    QString error;
    const auto value = fields_->schema(error);
    if (error.isEmpty()) {
        QSignalBlocker block(code_);
        code_->setPlainText(QString::fromUtf8(QJsonDocument(value).toJson()).trimmed());
    }
    commit(value, error);
}
void SchemaBuilder::commit(const QJsonObject& value, const QString& error) {
    const bool valid = error.isEmpty(), changed = valid && value != schema_;
    if (valid) schema_ = value;
    warning_->setText(error);
    warning_->setVisible(!valid);
    code_->setAccessibleDescription(error);
    format_->setEnabled(valid);
    if (error_ != error) { error_ = error; emit validationChanged(error); }
    if (changed) emit schemaChanged(value);
}

namespace {
const QMap<QString, QStringList> catalog{
    {"Flow", {"Incident escalation", "Drift auto-remediation", "Prod deploy approvals", "Nightly cost report",
              "Stale stack cleanup", "Jira ticket from failed run", "Secrets rotation", "Onboard new engineer",
              "Weekly compliance export", "Ephemeral env self-service"}},
    {"Block", {"HTTP Endpoint", "Transform", "Condition", "Explode", "Collect", "Schedule", "Sleep", "Memory", "MCP Tool", "Error"}},
    {"Slack", {"Create channel", "Invite users to channel", "Get channel info", "Send message blocks", "Send text message"}},
    {"GitHub", {"Create issue", "Open pull request", "Review pull request", "Merge pull request", "Get repository info"}},
    {"Spacelift", {"Trigger stack run", "Confirm pending run", "Get stack status", "Create new stack", "Discard failed run"}},
    {"Anthropic", {"Draft a prompt", "Summarize thread", "Generate code snippet", "Classify feedback", "Extract action items"}},
    {"ClickUp", {"Create task", "Assign task to member", "Add comment to task", "Set task due date", "Get task status"}},
    {"Cloudflare", {"Purge zone cache", "Create DNS record", "Get zone analytics", "Toggle maintenance mode", "Block IP address"}}};

class ModelButton final : public Button {
public:
    explicit ModelButton(QWidget* parent) : Button({}, parent) {
        setAccessibleName("Choose model");
        setButtonSize(ButtonSize::Xs);
        setVariant(Variant::Ghost);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setIcon(werkIcon("chevron-down"));
        setIconSize({14, 14});
        setTrailingIcon(true);
    }
    void caption(const QString& label) {
        setAccessibleDescription(label);
        setToolTip(label.toHtmlEscaped());
        setText(fontMetrics().elidedText(label, Qt::ElideRight, width() - 32).replace('&', "&&"));
    }
    void resizeEvent(QResizeEvent* event) override { Button::resizeEvent(event); caption(accessibleDescription()); }
};

Command* menuFor(Popover* popup, const QString& label) {
    auto* menu = new Command(popup);
    menu->search().setAccessibleName(label);
    menu->search().setPlaceholderText(label);
    menu->setEmptyText("No matches");
    menu->list().setFixedHeight(220);
    popup->content().addWidget(menu);
    return menu;
}
} // namespace

AIChatBar::AIChatBar(QWidget* parent) : QWidget(parent), picker_(new Popover(this)) {
    setAccessibleName("Chat with AI");
    auto* stack = box(this, 8);
    queued_ = new Surface(this, 20, Role::Muted);
    stack->addWidget(queued_);
    auto* list = box(queued_, 4, 10);
    fold_ = action(list, "Queued", "chevron-down");
    fold_->setCheckable(true);
    detail::setAccess(*fold_, detail::Access::Fold);
    queueRows_ = box(nullptr);
    list->addLayout(queueRows_);
    connect(fold_, &Button::toggled, this, &AIChatBar::refreshQueue);
    queued_->hide();
    auto* panel = new Surface(this, 25);
    stack->addWidget(panel);
    auto* body = box(panel, 5, 11);
    chips_ = new QWidget(panel);
    box(chips_, 4);
    body->addWidget(chips_);
    chips_->hide();
    editor_ = new Textarea(panel);
    editor_->setAccessibleName("Message");
    editor_->setProperty("shadcnEmbedded", true);
    new detail::FocusRing(*editor_, true);
    editor_->setFixedHeight(48);
    editor_->installEventFilter(this);
    body->addWidget(editor_);
    auto* toolbar = box<QHBoxLayout>(nullptr, 4);
    body->addLayout(toolbar);
    auto* files = action(toolbar, "Add files", "plus", true);
    connect(files, &Button::clicked, this, [this] {
        auto* dialog = new QFileDialog(this, "Attach files or voice notes");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setFileMode(QFileDialog::ExistingFiles);
        dialog->setNameFilter("All files (*);;Audio (*.mp3 *.m4a *.wav *.webm *.ogg)");
        connect(dialog, &QFileDialog::filesSelected, this, &AIChatBar::addFiles);
        dialog->open();
    });
    mode_ = new ChipSelect(panel);
    mode_->setAccessibleName("Chat mode");
    mode_->setVariant(Variant::Secondary);
    mode_->setOptions({{"Plan", "Plan"}, {"Ask", "Ask"}, {"Build", "Build"}});
    mode_->setValue("Build");
    toolbar->addWidget(mode_);
    model_ = new ModelButton(panel);
    toolbar->addWidget(model_, 1);
    connect(model_, &Button::clicked, this, &AIChatBar::showModels);
    context_ = action(toolbar, "Add context", {}, true);
    context_->setText("@");
    context_->setVariant(Variant::Ghost);
    connect(context_, &Button::clicked, this, [this] { showContext(); });
    send_ = action(toolbar, "Send message", "arrow-up", true);
    connect(send_, &Button::clicked, this, [this] {
        if (busy_ && editor_->toPlainText().trimmed().isEmpty() && chips_->isHidden()) {
            queue_.clear();
            setBusy(false);
            emit stopRequested();
        } else submit();
    });
    connect(editor_, &Textarea::textChanged, this, [this] {
        refresh();
        if (editor_->toPlainText().endsWith('@') && editor_->hasFocus()) showContext();
    });
    banner_ = new Surface(this, 24, Role::Accent);
    stack->addWidget(banner_);
    auto* banner = box<QHBoxLayout>(banner_, 2, 8);
    auto* benefits = action(banner, "See Pro benefits");
    banner->addStretch();
    auto* upgrade = action(banner, "Upgrade");
    upgrade->setVariant(Variant::Secondary);
    connect(benefits, &Button::clicked, this, [this] {
        auto* preview = new Dialog(this);
        preview->setAttribute(Qt::WA_DeleteOnClose);
        preview->setTitle("Pro preview");
        preview->setDescription("This is a local showcase. Connect upgradeRequested to your own plans or checkout.");
        preview->open();
    });
    connect(upgrade, &Button::clicked, this, [this, benefits] {
        if (isSignalConnected(QMetaMethod::fromSignal(&AIChatBar::upgradeRequested))) emit upgradeRequested();
        else benefits->click();
    });
    connect(action(banner, "Dismiss upgrade", "x", true), &Button::clicked, banner_, &QWidget::hide);
    const QStringList all{"Low", "Medium", "High", "Max"}, high = all.mid(1);
    setModels({{"kimi-k3", "Kimi K3", "High", all}, {"gpt-56-terra", "GPT-5.6 Terra", "Medium", all},
               {"gpt-56-sol", "GPT-5.6 Sol", "Medium", all}, {"sonnet-5", "Sonnet 5", "High", high},
               {"opus-48", "Opus 4.8", "High", high}, {"fable-5", "Fable 5", "High", high}});
    selectModel("fable-5");
}

void AIChatBar::setModels(const QList<Model>& models) {
    picker_->hide();
    models_ = models;
    if (models.isEmpty()) { selection_.automatic = true; selection_.model.clear(); selection_.effort.clear(); refresh(); }
    else if (!selectModel(selection_.model, selection_.effort)) selectModel(models.first().id);
}
bool AIChatBar::selectModel(const QString& id, const QString& effort) {
    for (const auto& model : std::as_const(models_)) if (model.id == id) {
        if (!effort.isEmpty() && !model.efforts.contains(effort)) return false;
        selection_.automatic = false;
        selection_.model = id;
        selection_.effort = effort.isEmpty() ? model.effort : effort;
        refresh();
        return true;
    }
    return false;
}
void AIChatBar::showModels() {
    clear(picker_->content());
    auto* menu = menuFor(picker_, "Search models");
    auto* automatic = new Switch(picker_);
    automatic->setAccessibleName("Auto model");
    automatic->setChecked(selection_.automatic);
    auto* top = new QWidget(picker_);
    auto* line = box<QHBoxLayout>(top);
    line->addWidget(new Label("Auto", top));
    line->addWidget(automatic);
    picker_->content().insertWidget(0, top);
    connect(automatic, &Switch::toggled, this, [this](bool on) { selection_.automatic = on; refresh(); });
    auto* choices = new QWidget(picker_);
    picker_->content().addWidget(choices);
    auto* efforts = box<QHBoxLayout>(choices, 3);
    connect(&menu->list(), &QListWidget::currentRowChanged, choices, [this, efforts](int index) {
        clear(*efforts);
        if (index < 0) return;
        const auto model = models_.value(index);
        for (const auto& level : model.efforts) {
            auto* b = action(efforts, level);
            b->setButtonSize(ButtonSize::Xs);
            b->setAccessibleName(model.name + ": " + level);
            if (!selection_.automatic && selection_.model == model.id && selection_.effort == level) b->setVariant(Variant::Secondary);
            connect(b, &Button::clicked, this, [this, model, level] { selectModel(model.id, level); picker_->hide(); });
        }
    });
    QList<CommandEntry> entries;
    int current = 0;
    for (const auto& model : std::as_const(models_)) {
        const bool active = model.id == selection_.model && !selection_.automatic;
        if (active) current = static_cast<int>(entries.size());
        entries.append({model.name, model.id, {}, {}, active ? selection_.effort : model.effort});
    }
    menu->setItems(entries);
    menu->list().setCurrentRow(current);
    connect(menu, &Command::triggered, this, [this](const QVariant& id) { selectModel(id.toString()); picker_->hide(); });
    picker_->setContentWidth(285);
    picker_->showFor(*model_, Side::Top);
    menu->search().setFocus();
}
void AIChatBar::showContext(const QString& category) {
    picker_->hide();
    clear(picker_->content());
    const QStringList kinds{"Flow", "Block", "App"};
    if (!category.isEmpty()) {
        auto* back = action(&picker_->content(), category, "chevron-left");
        connect(back, &Button::clicked, this, [this, kinds, category] { showContext(kinds.contains(category) ? "" : "App"); });
    }
    auto* menu = menuFor(picker_, "Search context");
    QList<CommandEntry> entries;
    if (category.isEmpty()) {
        for (const auto& kind : kinds) entries.append({kind});
        for (const auto& app : QStringList{"ClickUp", "Cloudflare", "Slack"})
            if (!installed_.contains(app)) entries.append({app, app, "Available apps", {}, "Install"});
    } else for (const auto& item : category == "App" ? installed_ : catalog.value(category)) entries.append({item});
    menu->setItems(entries);
    connect(menu, &Command::triggered, this, [this, kinds, category](const QVariant& value) {
        const QString label = value.toString();
        if (category == "App" || (category.isEmpty() && kinds.contains(label))) return showContext(label);
        picker_->hide();
        if (category.isEmpty()) {
            installed_.append(label);
            editor_->setPlainText("Install " + label + " app");
        } else {
            addContext({kinds.contains(category) ? category : "App", label});
            if (editor_->toPlainText().endsWith('@')) {
                editor_->moveCursor(QTextCursor::End);
                editor_->textCursor().deletePreviousChar();
            }
        }
        editor_->setFocus();
    });
    picker_->setContentWidth(262);
    picker_->showFor(*context_, Side::Top);
    menu->search().setFocus();
}

void AIChatBar::setUpgradeVisible(bool visible) { banner_->setVisible(visible); }
void AIChatBar::addContext(const Context& item) {
    for (const auto& current : std::as_const(selection_.context)) if (current.label == item.label) return;
    selection_.context.append(item);
    refreshChips();
}
void AIChatBar::addFiles(const QStringList& paths) { selection_.files.append(paths); refreshChips(); }
void AIChatBar::refreshChips() {
    clear(*chips_->layout());
    auto chip = [this](const QString& label, qsizetype index, bool file) {
        auto* b = action(static_cast<QVBoxLayout*>(chips_->layout()), fontMetrics().elidedText(label, Qt::ElideRight, 170).replace('&', "&&"), "x");
        b->setAccessibleName("Remove " + label);
        b->setVariant(Variant::Secondary);
        connect(b, &Button::clicked, this, [this, index, file] {
            if (file) selection_.files.removeAt(index);
            else selection_.context.removeAt(index);
            refreshChips();
        });
    };
    for (qsizetype i = 0; i < selection_.context.size(); ++i) chip("@ " + selection_.context.at(i).label, i, false);
    for (qsizetype i = 0; i < selection_.files.size(); ++i) chip(QFileInfo(selection_.files.at(i)).fileName(), i, true);
    chips_->setVisible(chips_->layout()->count() != 0);
    refresh();
}
AIChatBar::Message AIChatBar::draft() const {
    auto message = selection_;
    message.text = editor_->toPlainText().trimmed();
    message.mode = mode_->value();
    return message;
}
void AIChatBar::refresh() {
    QString label = "Auto";
    if (!selection_.automatic) for (const auto& model : std::as_const(models_))
        if (model.id == selection_.model) label = model.name + "  " + selection_.effort;
    static_cast<ModelButton*>(model_)->caption(label.trimmed());
    model_->setEnabled(!models_.isEmpty());
    editor_->setPlaceholderText(busy_ ? "Add a follow-up" : "Plan, Build, Automate / @ for context");
    const bool empty = editor_->toPlainText().trimmed().isEmpty() && chips_->isHidden();
    send_->setEnabled(busy_ || !empty);
    send_->setIcon(werkIcon(busy_ && empty ? "square" : "arrow-up"));
    send_->setAccessibleName(!busy_ ? "Send message" : empty ? "Stop generation" : "Queue message");
    send_->setToolTip(send_->accessibleName());
}
bool AIChatBar::eventFilter(QObject* object, QEvent* event) {
    if (object == editor_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !(key->modifiers() & Qt::ShiftModifier)) {
            if (!key->isAutoRepeat()) submit();
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}
void AIChatBar::submit() {
    const auto message = draft();
    if (message.text.isEmpty() && message.context.isEmpty() && message.files.isEmpty()) return;
    picker_->hide();
    editor_->clear();
    selection_.files.clear();
    selection_.context.clear();
    refreshChips();
    if (busy_) { queue_.append(message); refreshQueue(); }
    else emit submitted(message);
}
void AIChatBar::setBusy(bool busy) {
    busy_ = busy;
    refresh();
    refreshQueue();
    while (!busy_ && !queue_.isEmpty()) {
        const auto next = queue_.takeFirst();
        refreshQueue();
        emit submitted(next);
    }
}
void AIChatBar::refreshQueue() {
    clear(*queueRows_);
    queued_->setVisible(!queue_.isEmpty());
    fold_->setIcon(werkIcon(fold_->isChecked() ? "chevron-right" : "chevron-down"));
    fold_->setText(QString("Queued   %1").arg(queue_.size()));
    fold_->setAccessibleName(QString("Queued %1").arg(queue_.size()));
    if (fold_->isChecked()) return;
    for (qsizetype i = 0; i < queue_.size(); ++i) {
        auto* row = new QWidget(queued_);
        queueRows_->addWidget(row);
        auto* line = box<QHBoxLayout>(row);
        line->addWidget(new Spinner(row));
        const auto& text = queue_.at(i).text;
        auto* label = new Label(text.isEmpty() ? "Attachment" : text.simplified(), row);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        line->addWidget(label, 1);
        connect(action(line, "Edit queued message", "pencil", true), &Button::clicked, this, [this, i] {
            selection_ = queue_.takeAt(i);
            mode_->setValue(selection_.mode);
            editor_->setPlainText(selection_.text);
            editor_->setFocus();
            refreshChips();
            refreshQueue();
        });
        connect(action(line, "Remove queued message", "x", true), &Button::clicked, this, [this, i] {
            queue_.removeAt(i);
            refreshQueue();
        });
    }
}

namespace {
class UsageMeter final : public QProgressBar {
public:
    using QProgressBar::QProgressBar;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const double step = width() / 37.;
        for (int i = 0; i < 37; ++i) {
            p.setBrush(detail::ringColor(detail::ringTheme(*this), i < qRound(value() * .37) ? Role::Primary : Role::Muted));
            p.drawRoundedRect(QRectF(i * step, 0, step - 2, height()), 2, 2);
        }
    }
};
} // namespace

AITodoList::AITodoList(QWidget* parent) : QWidget(parent) {
    setAccessibleName("Tasks");
    auto* panel = new Surface(this, 19, Role::Muted);
    box(this)->addWidget(panel);
    auto* column = box(panel, 6, 12);
    auto* head = box<QHBoxLayout>(nullptr, 4);
    column->addLayout(head);
    toggle_ = action(head, "Tasks", "chevron-down");
    toggle_->setCheckable(true);
    detail::setAccess(*toggle_, detail::Access::Fold);
    connect(toggle_, &Button::toggled, this, &AITodoList::setFolded);
    head->addStretch();
    usage_ = action(head, "Usage");
    usage_->setVariant(Variant::Secondary);
    usage_->setButtonSize(ButtonSize::Xs);
    auto* popup = new Popover(this);
    popup->setContentWidth(258);
    auto* title = new Label({}, popup);
    auto* meter = new UsageMeter(popup);
    meter->setFixedHeight(24);
    meter->setAccessibleName("Usage");
    popup->content().addWidget(title);
    popup->content().addWidget(meter);
    popup->content().addWidget(new Label("Resets in 2 hr 21 min", popup));
    connect(usage_, &Button::clicked, this, [=, this] {
        title->setText(QString("Your usage limits      %1%").arg(percent_));
        meter->setValue(percent_);
        popup->showFor(*usage_, Side::Top);
    });
    count_ = new Badge({}, panel);
    head->addWidget(count_);
    rows_ = new QWidget(panel);
    box(rows_, 4);
    column->addWidget(rows_);
    clock_.setInterval(100);
    connect(&clock_, &QTimer::timeout, this, [this] { elapsed_ += clock_.interval(); play(); });
    setTasks({{"install", {{"Install"}, {"Slack", true}, {"app"}}},
              {"channel", {{"Create channel", true}, {"design-team"}}},
              {"invite", {{"Invite users to channel", true}, {"Pat Wasik"}}}});
}
void AITodoList::setTasks(const QList<Task>& tasks) { tasks_ = tasks; restart(); }
void AITodoList::setAutoPlay(bool enabled) { if (autoPlay_ != enabled) { autoPlay_ = enabled; restart(); } }
void AITodoList::restart() {
    clock_.stop();
    finished_ = false;
    setFolded(false);
    elapsed_ = done_ = 0;
    visible_ = autoPlay_ ? 0 : static_cast<int>(tasks_.size());
    setUsage(0, 0);
    render();
    play();
}
void AITodoList::showEvent(QShowEvent* event) { QWidget::showEvent(event); play(); }
void AITodoList::hideEvent(QHideEvent* event) { clock_.stop(); QWidget::hideEvent(event); }
void AITodoList::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange) play();
}
void AITodoList::play() {
    if (!isVisible() || !autoPlay_ || finished_) return;
    const auto* style = Style::resolve(*this);
    const bool reduced = style && style->motion() == MotionPolicy::Reduced;
    const int n = static_cast<int>(tasks_.size());
    const int shown = reduced ? n : std::min(n, (elapsed_ + 500) / 1100);
    const int done = reduced ? n : std::clamp((elapsed_ - 1600) / 2800, 0, n);
    if (visible_ != shown || done_ != done) { visible_ = shown; done_ = done; render(); }
    const int seconds = std::max(0, (std::min(elapsed_, 1600 + n * 2800) - 600) / 1000);
    setUsage(seconds, std::min(1100, seconds * 122));
    if (n && !reduced && elapsed_ < 2800 + n * 2800) {
        if (!clock_.isActive()) clock_.start();
        return;
    }
    clock_.stop();
    finished_ = true;
    if (!reduced) setFolded(true);
    emit completed();
}
void AITodoList::setCompletedCount(int count) {
    clock_.stop();
    autoPlay_ = false;
    visible_ = static_cast<int>(tasks_.size());
    done_ = std::clamp(count, 0, visible_);
    render();
    const bool notify = !finished_ && done_ == visible_;
    finished_ = done_ == visible_;
    if (notify) emit completed();
}
void AITodoList::setFolded(bool folded) {
    if (folded_ == folded) return;
    folded_ = folded;
    toggle_->setChecked(folded);
    toggle_->setIcon(werkIcon(folded ? "chevron-right" : "chevron-down"));
    rows_->setVisible(!folded && visible_ > 0);
    emit foldedChanged(folded);
}
void AITodoList::setUsage(int seconds, int tokens, int percent) {
    percent_ = std::clamp(percent, 0, 100);
    const auto text = tokens >= 1000 ? QString::number(tokens / 1000., 'f', 1) + "k" : QString::number(std::max(0, tokens));
    usage_->setText(QString("%1s · %2 tokens").arg(std::max(0, seconds)).arg(text));
    usage_->setAccessibleName(usage_->text() + " — show usage limits");
}
void AITodoList::render() {
    count_->setText(done_ == tasks_.size() ? "Completed" : QString("%1/%2").arg(done_).arg(visible_));
    count_->updateGeometry();
    clear(*rows_->layout());
    rows_->setVisible(!folded_ && visible_ > 0);
    for (int i = 0; i < visible_; ++i) {
        auto* row = new QWidget(rows_);
        rows_->layout()->addWidget(row);
        auto* line = box<QHBoxLayout>(row, 6);
        row->setMinimumHeight(32);
        if (i < done_) {
            auto* check = new Label({}, row);
            check->setPixmap(werkIcon("circle-check").pixmap(16, 16));
            check->setAccessibleName("Completed");
            line->addWidget(check);
        } else line->addWidget(new Spinner(row));
        for (const auto& part : tasks_.at(i).parts) {
            auto* label = new Label((part.chip ? "# " : "") + part.value, row);
            auto font = label->font();
            font.setPixelSize(12);
            font.setStrikeOut(i < done_);
            label->setFont(font);
            label->setEnabled(i >= done_);
            label->setWordWrap(true);
            label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
            if (part.chip) {
                auto* chip = new Surface(row, 6, Role::Accent);
                box(chip, 0, 4)->addWidget(label);
                line->addWidget(chip);
            } else line->addWidget(label);
        }
        line->addStretch();
    }
}
} // namespace shadcn
