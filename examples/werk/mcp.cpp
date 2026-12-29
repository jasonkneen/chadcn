// SPDX-License-Identifier: MIT
#include "shell.hpp"

#include <shadcn/overlays.hpp>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <algorithm>

namespace werkapp {
namespace {

Input* searchBox(const QString& label, const QString& id, const QString& placeholder = "Search") {
    auto* input = new Input;
    input->setObjectName(id);
    input->setAccessibleName(label);
    input->setPlaceholderText(placeholder);
    input->addAction(icon("search"), QLineEdit::LeadingPosition);
    input->setClearButtonEnabled(true);
    input->setMinimumWidth(60);
    input->setFixedHeight(32);
    return input;
}

QString commandLine(const QJsonObject& server) {
    if (!server.contains("command")) return {};
    static const QRegularExpression needsQuotes(R"([\s"'])");
    QStringList parts{server["command"].toString()};
    for (const auto& arg : server["args"].toArray()) parts << arg.toString();
    for (auto& part : parts) {
        if (part.isEmpty() || part.contains(needsQuotes)) {
            part.replace("\\", "\\\\").replace("\"", "\\\"");
            part = '"' + part + '"';
        }
    }
    return parts.join(' ');
}

#ifndef Q_OS_WASM
// Parse argv, not a shell program. Preserve empty quoted arguments and paths
// with backslashes, including when editing a server originally pasted as JSON.
QString splitCommand(const QString& line, QStringList& parts) {
    QString word;
    QChar quote;
    bool started = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const auto c = line[i];
        if (quote.isNull() && c.isSpace()) {
            if (started) parts << word;
            word.clear();
            started = false;
            continue;
        }
        started = true;
        if (quote.isNull() && (c == '"' || c == '\'')) quote = c;
        else if (!quote.isNull() && c == quote) quote = {};
        else if (quote == '"' && c == '\\' && i + 1 < line.size() &&
                 (line[i+1] == '"' || line[i+1] == '\\')) word += line[++i];
        else word += c;
    }
    if (!quote.isNull()) return "Close the quotation marks in the command.";
    if (started) parts << word;
    if (parts.value(0).trimmed().isEmpty()) return "Enter the command that starts the server.";
    return {};
}

const QRegularExpression variableName(R"(^[A-Za-z_][A-Za-z0-9_]{0,99}\z)");
const QRegularExpression reference(R"(^(?:(?:Bearer|Basic) )?\$\{[A-Za-z_][A-Za-z0-9_]{0,99}\}\z)",
                                   QRegularExpression::CaseInsensitiveOption);
const QRegularExpression credential(R"((?:token|secret|password|passwd|credential|auth|cookie|key|signature))",
                                    QRegularExpression::CaseInsensitiveOption);
const QString secretHint = "Save credentials under Secrets and use ${NAME} instead of a literal value.";

bool literalCredential(const QString& value) {
    static const QRegularExpression token(
        R"((?:\b(?:bearer|basic)\s+(?!\$\{)|\b(?:sk-|gh[pousr]_|github_pat_|xox[baprs]-)[\w-]{8,}|://[^/\s]*@))",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression assignment(
        R"((?:token|secret|password|passwd|credential|auth(?:orization)?|cookie|key|signature)\s*[:=]\s*(.*)$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match = assignment.match(value);
    return value.contains(token) || (match.hasMatch() && !reference.match(match.captured(1)).hasMatch());
}

// Both the hand-written form and JSON imports go through the same checks and
// allowlist. Never send the original snippet or any status fields back to save.
QString addEntry(QJsonArray& entries, const QString& name, const QJsonObject& config) {
    static const QRegularExpression serverName(R"(^[A-Za-z0-9_-]{1,40}\z)");
    static const QRegularExpression headerName(R"(^[!#$%&'*+.^_`|~A-Za-z0-9-]+\z)");
    static const QRegularExpression control(R"([\x00\r\n])");
    if (name.isEmpty()) return "Give the server a name.";
    if (!name.contains(serverName)) return "Server names use letters, digits, - and _ (at most 40).";
    if (literalCredential(name)) return secretHint;
    const bool local = config.contains("command");
    if (local == config.contains("url")) return "Provide either a command or a URL, not both.";
    const QString pairs = local ? "env" : "headers";
    for (auto it = config.begin(); it != config.end(); ++it) {
        if (it.key() == pairs || it.key() == "command" || it.key() == "url" || (local && it.key() == "args")) continue;
        if (it.key() == "type" && (local ? it.value() == "stdio" : it.value() == "http")) continue;
        return "Unsupported configuration field. Use command, args and env, or url and headers.";
    }
    if (config.contains(pairs) && !config[pairs].isObject()) return pairs + " must be an object.";
    const auto values = config[pairs].toObject();
    QSet<QString> keys;
    for (auto it = values.begin(); it != values.end(); ++it) {
        const auto key = it.key();
        if (literalCredential(key)) return secretHint;
        if (!key.contains(local ? variableName : headerName))
            return local ? "Enter a valid environment variable name." : "Enter a valid header name.";
        const auto normalized = local ? key : key.toLower();
        if (keys.contains(normalized)) return "Use each name only once.";
        keys.insert(normalized);
        const auto value = it.value().toString();
        if (!it.value().isString() || value.contains(control)) return "Use a single line of text for each value.";
        if (((!local || key.contains(credential)) && !reference.match(value).hasMatch()) || literalCredential(value))
            return secretHint;
    }
    QJsonObject entry{{"name", name}, {pairs, values}};
    if (local) {
        const auto program = config["command"].toString();
        if (program.trimmed().isEmpty() || program.contains(control)) return "Enter the command that starts the server.";
        if (literalCredential(program)) return secretHint;
        if (config.contains("args") && !config["args"].isArray()) return "args must be an array of strings.";
        const auto args = config["args"].toArray();
        bool needsReference = false;
        for (const auto& arg : args) {
            const auto value = arg.toString();
            if (!arg.isString() || value.contains(control)) return "Use a single line of text for each argument.";
            if ((needsReference && !reference.match(value).hasMatch()) || literalCredential(value)) return secretHint;
            needsReference = (value.startsWith('-') && !value.contains('=') && value.contains(credential)) ||
                             value.compare("Bearer", Qt::CaseInsensitive) == 0 || value.compare("Basic", Qt::CaseInsensitive) == 0;
        }
        if (needsReference) return secretHint;
        entry["command"] = program;
        entry["args"] = args;
    } else {
        const auto address = config["url"].toString().trimmed();
        const QUrl url(address, QUrl::StrictMode);
        const bool loopback = url.host() == "localhost" || url.host() == "127.0.0.1" || url.host() == "::1";
        if (!url.isValid() || url.host().isEmpty() || (url.scheme() != "https" && !(loopback && url.scheme() == "http")))
            return "Enter an HTTPS server URL, or use HTTP on localhost.";
        if (!url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() || literalCredential(address))
            return "Leave credentials, query strings and fragments out of the URL. Use a header with ${NAME}.";
        entry["url"] = address;
    }
    entries.append(entry);
    return {};
}

QString importServers(QJsonArray& entries, const QString& name, const QString& json) {
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError) return "That isn't valid JSON.";
    if (!doc.isObject()) return "Expected a JSON object.";
    auto servers = doc.object();
    if (servers.contains("mcpServers")) {
        if (!servers.value("mcpServers").isObject()) return "mcpServers must be an object.";
        servers = servers.value("mcpServers").toObject();
    } else if (servers.value("command").isString() || servers.value("url").isString()) {
        return addEntry(entries, name, servers);
    }
    if (servers.isEmpty()) return "No servers found in the JSON.";
    for (auto it = servers.constBegin(); it != servers.constEnd(); ++it) {
        if (!it.value().isObject()) return "Expected a configuration object for each server.";
        const auto problem = addEntry(entries, it.key().trimmed(), it.value().toObject());
        if (!problem.isEmpty()) return problem;
    }
    return {};
}

class PairFields final : public QWidget {
public:
    PairFields(bool headers, const QJsonObject& initial) : headers_(headers) {
        auto* layout = column(this);
        layout->addLayout(rows_);
        for (auto it = initial.begin(); it != initial.end(); ++it) append(it.key(), it.value().toString());
        if (initial.isEmpty()) append();
        layout->addWidget(button(headers ? "Add header" : "Add environment variable", [this] {
            append()->setFocus(Qt::TabFocusReason);
        }, Variant::Secondary, "plus"));
    }

    QString read(QJsonObject& result) const {
        for (const auto& pair : fields_) {
            const auto key = pair.key->text().trimmed();
            const auto value = pair.value->text().trimmed();
            if (key.isEmpty() && value.isEmpty()) continue;
            if (key.isEmpty()) return headers_ ? "Give the header a name." : "Give the environment variable a name.";
            if (result.contains(key)) return "Use each name only once.";
            result.insert(key, value);
        }
        return {};
    }
private:
    Input* append(const QString& key = {}, const QString& value = {}) {
        auto* host = new QWidget;
        auto* line = row(host, 8);
        auto field = [line](const QString& label, const QString& initial) {
            auto* input = new Input;
            input->setPlaceholderText(label);
            input->setAccessibleName(label);
            input->setMinimumWidth(48);
            input->setText(initial);
            line->addWidget(input, 1);
            return input;
        };
        auto* k = field(headers_ ? "Name" : "Key", key);
        auto* v = field("Value", value);
        fields_.append(Pair{k,v});
        line->addWidget(action("Remove", "trash", [this, host, k] {
            fields_.removeIf([k](const Pair& p) { return p.key == k; });
            rows_->removeWidget(host);
            host->hide();
            host->deleteLater();
            if (fields_.isEmpty()) append();
        }));
        rows_->addWidget(host);
        return k;
    }
    struct Pair { Input *key, *value; };
    QList<Pair> fields_;
    QVBoxLayout* rows_ = new QVBoxLayout;
    bool headers_;
};

class ServerDialog final : public Dialog {
public:
    ServerDialog(QWidget* owner, bool project, const QJsonObject& server) : Dialog(owner) {
        const auto previous = server["name"].toString();
        setAttribute(Qt::WA_DeleteOnClose);
        setDismissOnOutsideClick(false);
        setContentWidth(512);
        setTitle(previous.isEmpty() ? "Add an MCP server" : "Edit " + previous);
        const QString where = project ? "in this workspace" : "in every workspace";
        setDescription("New local ACP sessions can use its tools " + where +
                       ". Saving tests the connection. Commands run as you on this computer, outside the sandbox. Only add servers you trust.");
        auto* form = new QWidget;
        auto* fields = column(form, 14, 2);
        tabs_->addTab("command", "Command");
        tabs_->addTab("url", "URL");
        if (previous.isEmpty()) tabs_->addTab("json", "Paste JSON");
        tabs_->setCurrentValue(server.contains("url") ? "url" : "command");
        fields->addWidget(tabs_);
        name_->setObjectName("mcpServerName");
        name_->setText(previous);
        name_->setPlaceholderText("github");
        field(fields, "Name", name_, "Letters, digits, - and _ (at most 40). For JSON, only needed for a single unnamed configuration.");
        auto* local = column(local_, 14);
        command_->setObjectName("mcpCommand");
        command_->setPlaceholderText("npx -y @modelcontextprotocol/server-github");
        if (server.contains("command")) command_->setText(commandLine(server));
        field(local, "Command", command_, "Use quotes around arguments with spaces. The command runs without a shell.");
        env_ = new PairFields(false, server["env"].toObject());
        field(local, "Environment variables", env_, "Passed to the command. Write ${NAME} in a value to use a saved secret.");
        fields->addWidget(local_);
        auto* remote = column(remote_, 14);
        url_->setObjectName("mcpUrl");
        url_->setText(server["url"].toString());
        url_->setPlaceholderText("https://mcp.example.com/mcp");
        field(remote, "URL", url_);
        headers_ = new PairFields(true, server["headers"].toObject());
        field(remote, "Headers", headers_, "Optional. Use ${NAME}, for example Authorization with Bearer ${NAME}.");
        fields->addWidget(remote_);
        json_->setObjectName("mcpJson");
        json_->setTabChangesFocus(true);
        json_->setFixedHeight(154);
        json_->setPlaceholderText(R"({ "mcpServers": { "github": { "command": "npx", "args": ["-y", "…"] } } })");
        field(column(import_), "Configuration", json_, "Paste an mcpServers object, a map of servers or a single server's configuration.");
        fields->addWidget(import_);
        fields->addWidget(text(secretHint, 12, true, QFont::Normal, true));
        fields->addWidget(error_);
        fields->addStretch();
        area_ = werkapp::scroll(form);
        content().addWidget(area_, 1);
        footer().addWidget(button("Cancel", [this] { reject(); }, Variant::Ghost));
        save = button(previous.isEmpty() ? "Add server" : "Save", {}, Variant::Default);
        save->setObjectName("mcpSave");
        save->setDefault(true);
        footer().addWidget(save);
        connect(tabs_, &PanelSubTabs::currentChanged, this, &ServerDialog::adapt);
        for (auto* input : {name_, command_, url_}) connect(input, &Input::textChanged, this, &ServerDialog::validate);
        connect(json_, &Textarea::textChanged, this, &ServerDialog::validate);
        adapt();
    }

    void start() {
        open();
        name_->setFocus(Qt::TabFocusReason);
    }
    QString read(QJsonArray& entries) const {
        const auto name = name_->text().trimmed();
        const auto mode = tabs_->currentValue();
        if (mode == "json") return importServers(entries, name, json_->toPlainText());
        QJsonObject pairs;
        const auto problem = (mode == "command" ? env_ : headers_)->read(pairs);
        if (!problem.isEmpty()) return problem;
        if (mode == "url") return addEntry(entries, name, {{"url",url_->text()}, {"headers",pairs}});
        QStringList parts;
        const auto error = splitCommand(command_->text(), parts);
        if (!error.isEmpty()) return error;
        const auto program = parts.takeFirst();
        return addEntry(entries, name, {{"command",program}, {"args",QJsonArray::fromStringList(parts)}, {"env",pairs}});
    }
    void submitting() {
        area_->setEnabled(false);
        save->setEnabled(false);
        save->setText("Connecting…");
        error_->hide();
    }
    void failed(const QString& error) {
        area_->setEnabled(true);
        save->setText(tabs_->button("json") ? "Add server" : "Save");
        validate();
        error_->setText(error);
        error_->show();
        QTimer::singleShot(0, this, [this] { area_->ensureWidgetVisible(error_); });
    }
    Button* save;
private:
    QRect panelGeometry() const override {
        auto r = Dialog::panelGeometry();
        r.setHeight(qBound(1, height()-32, 558));
        r.moveCenter(rect().center());
        return r;
    }
    void field(QVBoxLayout* layout, const QString& title, QWidget* input, const QString& hint = {}) {
        auto* group = new QVBoxLayout;
        group->setSpacing(6);
        auto* heading = new QHBoxLayout;
        heading->setSpacing(4);
        auto* label = text(title, 13, false, QFont::Medium);
        label->setBuddy(input);
        input->setAccessibleName(title);
        heading->addWidget(label);
        if (!hint.isEmpty()) heading->addWidget(new InfoHint(hint));
        heading->addStretch();
        group->addLayout(heading);
        group->addWidget(input);
        layout->addLayout(group);
    }
    void adapt() {
        const auto mode = tabs_->currentValue();
        local_->setVisible(mode == "command");
        remote_->setVisible(mode == "url");
        import_->setVisible(mode == "json");
        validate();
    }
    void validate() {
        error_->hide();
        const auto mode = tabs_->currentValue();
        const auto target = mode == "command" ? command_->text() : url_->text();
        save->setEnabled(area_->isEnabled() && (mode == "json" ? !json_->toPlainText().trimmed().isEmpty() :
                         !name_->text().trimmed().isEmpty() && !target.trimmed().isEmpty()));
    }
    PanelSubTabs* tabs_ = new PanelSubTabs;
    Input *name_ = new Input, *command_ = new Input, *url_ = new Input;
    QWidget *local_ = new QWidget, *remote_ = new QWidget, *import_ = new QWidget;
    PairFields *env_, *headers_;
    Textarea* json_ = new Textarea;
    QLabel* error_ = text({}, 13, false, QFont::Medium, true);
    ScrollArea* area_;
};

void confirm(QWidget* owner, const QString& title, const QString& verb, Action run) {
    auto* d = new AlertDialog(owner);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setTitle(title);
    d->actionButton().setVariant(Variant::Destructive);
    d->actionButton().setText(verb);
    QObject::connect(d, &Dialog::accepted, owner, std::move(run));
    d->open();
}
#endif

// The row and its keyboard-accessible chevron operate the same disclosure.
class Disclosure final : public SettingsRow {
public:
    Disclosure(const QString& title, const QString& subtitle) {
        setTitle(title);
        setDescription(subtitle);
        setCursor(Qt::PointingHandCursor);
        expand_ = action("Show details for " + title, "chevron-right");
        expand_->setCheckable(true);
        addControl(*expand_);
        connect(expand_, &Button::toggled, this, [this, title](bool open) {
            expand_->setIcon(icon(open ? "chevron-down" : "chevron-right"));
            expand_->setLabel((open ? "Hide details for " : "Show details for ") + title);
        });
    }
    PanelAction* trigger() const { return expand_; }
protected:
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) expand_->click();
        else SettingsRow::mouseReleaseEvent(e);
    }
private:
    PanelAction* expand_;
};

QString toolCount(qsizetype count) {
    return QString::number(count) + (count == 1 ? " tool" : " tools");
}

// Keep the directory local: searching names and descriptions never reconnects
// or invokes a tool. Long directories scroll independently of the settings page.
void toolList(QVBoxLayout* layout, const QJsonArray& tools, const QString& server) {
    auto* search = searchBox("Search tools", "mcpToolSearch-" + server, "Search " + toolCount(tools.size()));
    layout->addWidget(search);
    auto* list = new QWidget;
    auto* rows = column(list, 2);
    QList<QPair<QWidget*, QString>> items;
    for (const auto& value : tools) {
        const auto tool = value.toObject();
        const auto name = tool["name"].toString();
        const auto description = tool["description"].toString().trimmed();
        auto* host = new QWidget;
        auto* body = column(host, 2);
        auto* entry = item(name, "wrench", {}, description.simplified());
        entry->setAccessibleDescription(description);
        body->addWidget(entry);
        if (!description.isEmpty()) {
            auto* detail = text(description, 12, false, QFont::Normal, true);
            detail->setContentsMargins(32, 0, 8, 8);
            detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
            detail->hide();
            body->addWidget(detail);
            entry->setCheckable(true);
            QObject::connect(entry, &QAbstractButton::toggled, detail, &QWidget::setVisible);
        }
        rows->addWidget(host);
        items.append({host, name + " " + description});
    }
    auto* empty = text({}, 13, true, QFont::Normal, true);
    rows->addWidget(empty);
    empty->hide();
    if (tools.size() > 8) {
        rows->addStretch();
        auto* area = werkapp::scroll(list);
        area->setFixedHeight(320);
        layout->addWidget(area);
    } else layout->addWidget(list);
    QObject::connect(search, &Input::textChanged, list, [items, empty](const QString& query) {
        const auto words = query.simplified().split(' ', Qt::SkipEmptyParts);
        bool any = false;
        for (const auto& [host, fields] : items) {
            const bool match = std::all_of(words.begin(), words.end(), [&](const QString& word) {
                return fields.contains(word, Qt::CaseInsensitive);
            });
            host->setVisible(match);
            any |= match;
        }
        empty->setText("No tools match “" + query.trimmed() + "”.");
        empty->setVisible(!any);
    });
}

struct Scope {
    QString path;
    SettingsSection* section = nullptr;
    SettingsCard* card = nullptr;
    Input* search = nullptr;
    Button* add = nullptr;
    SettingsRow* empty = nullptr;
    QLabel* message = nullptr;
    QList<QPair<QWidget*, QString>> rows;
    QSet<QString> names;
    int revision = 0;
    bool busy = false;
};

void clearRows(SettingsCard& card, int keepLast = 0) {
    while (card.content().count() > keepLast) {
        auto* child = card.content().takeAt(0);
        child->widget()->hide();
        child->widget()->deleteLater();
        delete child;
    }
}

class McpPanel final : public QObject {
public:
    McpPanel(Shell& app, Page p) : QObject(p.root), app_(app) {
        section(p, global_, false);
#ifndef Q_OS_WASM
        section(p, project_, true);
        secrets(p);
#else
        p.body->addWidget(text("Manage connections and secrets in the desktop app.", 13, true, QFont::Normal, true));
#endif
        connect(&app, &Shell::workspaceChanged, this, &McpPanel::refresh);
        refresh();
    }
private:
    void section(Page p, Scope& scope, bool project) {
        auto* s = scope.section = new SettingsSection(SettingsGroup::Placement::Beside);
        s->setTitle(project ? "Workspace connections" : "Connections");
        if (!project) s->setHint("Every workspace can use these.");
        s->actions().setAlignment({});
        scope.search = searchBox(project ? "Search workspace connections" : "Search connections",
                                 project ? "mcpWorkspaceSearch" : "mcpSearch");
        s->actions().addWidget(scope.search, 1);
#ifndef Q_OS_WASM
        scope.add = button("Custom connection", [this, &scope] { edit(scope, {}); }, Variant::Outline, "plus");
        scope.add->setObjectName(project ? "newWorkspaceMcpServer" : "newMcpServer");
        if (project) scope.add->setAccessibleName("Custom workspace connection");
        s->actions().addWidget(scope.add);
#endif
        scope.card = &s->addCard();
        render(scope, {});
        connect(scope.search, &Input::textChanged, this, [this, &scope] { filter(scope); });
        p.body->addWidget(s);
    }
    void refresh() {
        request(global_, "werk.mcp.list");
#ifndef Q_OS_WASM
        const auto folder = app_.workspaceFolder();
        const bool available = !folder.isEmpty() && QDir::isAbsolutePath(folder);
        project_.section->setVisible(available);
        if (project_.path != folder) {
            ++project_.revision;
            project_.busy = false;
            project_.path = folder;
            project_.search->clear();
            render(project_, {});
        }
        if (!available) return;
        project_.section->setHint("Only “" + app_.workspaceName() + "” can use these.");
        project_.section->setHintToolTip(folder);
        request(project_, "werk.mcp.list");
#endif
    }
    void request(Scope& scope, const QString& method, QJsonObject args = {},
                 std::function<void(const QString&)> complete = {}) {
        if (scope.busy) return;
#ifndef Q_OS_WASM
        if (&scope == &project_ && (scope.path.isEmpty() || scope.path != app_.workspaceFolder())) return;
        args.insert("scope", scope.path);
#endif
        const bool list = method == "werk.mcp.list";
        const bool changed = !list && method != "werk.mcp.test";
        const int revision = ++scope.revision;
        scope.busy = !list;
        scope.card->setEnabled(list);
        if (scope.add) scope.add->setEnabled(list);
        scope.message->setText(list ? "Loading connections…" : changed ? "Saving…" : "Connecting…");
        scope.message->setVisible(!list || scope.rows.isEmpty());
        if (scope.rows.isEmpty()) scope.empty->hide();
#ifndef Q_OS_WASM
        if (&scope == &global_) secrets_->setEnabled(list);
#endif
        serviceRequest(this, method, args, [this, &scope, revision, method, changed, complete](const QJsonObject& view) {
            auto error = view["error"].toString();
            if (error.isEmpty() && !view["servers"].isArray()) error = "Could not load MCP connections.";
            if (method == "werk.mcp.secret.save" && !error.isEmpty()) error = "Could not save the secret.";
            // Replies belong to a specific folder. A previous workspace must
            // never replace the current list, even if its test finishes last.
            if (revision == scope.revision) {
                scope.busy = false;
                scope.card->setEnabled(true);
                if (scope.add) scope.add->setEnabled(true);
#ifndef Q_OS_WASM
                if (&scope == &global_) secrets_->setEnabled(true);
#endif
                if (error.isEmpty()) {
                    if (method == "werk.mcp.save") scope.search->clear();
                    render(scope, view["servers"].toArray());
#ifndef Q_OS_WASM
                    if (&scope == &global_) renderSecrets(view["secrets"].toArray());
#endif
                } else {
                    if (!complete) scope.message->setText(error);
                    scope.message->setVisible(!complete);
                    filter(scope);
                }
                if (complete) complete(error);
            }
            if (changed && error.isEmpty()) emit app_.mcpChanged();
        });
    }
    void filter(Scope& scope) {
        const auto query = scope.search->text().trimmed();
        bool any = false;
        for (const auto& [host, fields] : scope.rows) {
            const bool match = fields.contains(query, Qt::CaseInsensitive);
            host->setVisible(match);
            any |= match;
        }
        scope.empty->setTitle(!query.isEmpty() ? "No connections match “" + query + "”." :
                              scope.path.isEmpty() ? "No connections yet." : "No MCP servers configured for this workspace.");
        scope.empty->setVisible(!any);
    }
    void render(Scope& scope, const QJsonArray& servers) {
        clearRows(*scope.card);
        scope.rows.clear();
        scope.names.clear();
        scope.section->setCount(int(servers.size()));
        for (const auto& value : servers) serverRow(scope, value.toObject());
        scope.empty = &scope.card->addRow({});
        scope.message = text({}, 13, true, QFont::Normal, true);
        scope.message->setContentsMargins(0, 12, 0, 12);
        scope.card->content().addWidget(scope.message);
        scope.message->hide();
        filter(scope);
    }
    void serverRow(Scope& scope, const QJsonObject& server) {
        const auto name = server["name"].toString();
        const auto status = server["status"].toString();
        const bool enabled = server["enabled"].toBool(true) && status != "disabled";
        const bool connected = enabled && status == "connected";
        const bool failed = enabled && status == "error";
        const auto tools = server["tools"].toArray();
        const auto address = server.contains("url") ? server["url"].toString() : commandLine(server);
        const QString label = !enabled ? "Off" : connected ? "Connected" : failed ? "Couldn't connect" : "Saved";
        QStringList subtitle{label};
        if (connected || !tools.isEmpty()) subtitle << toolCount(tools.size());
        if (!address.isEmpty()) subtitle << (address.size() > 62 ? address.left(61) + "…" : address);
        auto* host = new QWidget;
        auto* body = column(host, 0);
        auto* details = new QWidget;
        auto* fields = column(details);
        fields->setContentsMargins(40, 0, 0, 12);
        details->hide();
        auto* r = new Disclosure(name, subtitle.join(" · "));
        r->setObjectName("mcpServer-" + name);
        body->addWidget(r);
        body->addWidget(details);
        auto* tile = action("Details for " + name, server.contains("url") ? "globe" : "terminal");
        tile->setVariant(Variant::Outline);
        tile->setFixedSize(32, 32);
        connect(tile, &Button::clicked, r->trigger(), &Button::click);
        r->leading().addWidget(tile);
        auto* dot = new StatusDot(connected ? StatusTone::Good : failed ? StatusTone::Bad : StatusTone::Idle);
        dot->setAccessibleName(label);
        dot->setToolTip(label);
        r->controls().insertWidget(0, dot);
        const auto error = server["error"].toString();
        if (!error.isEmpty()) fields->addWidget(text(error, 12, false, QFont::Normal, true));
        else if (failed) fields->addWidget(text("Check the address or command, then try again.", 12, true, QFont::Normal, true));
        else if (tools.isEmpty()) fields->addWidget(text(connected ? "No tools reported." : "No tools available.", 12, true));
        connect(r->trigger(), &Button::toggled, details, [fields, details, tools, name, loaded = false](bool open) mutable {
            if (open && !loaded && !tools.isEmpty()) {
                toolList(fields, tools, name);
                loaded = true;
            }
            reveal(details, open);
        });
#ifndef Q_OS_WASM
        auto reconnect = [this, &scope, name] { request(scope, "werk.mcp.test", {{"name",name}}); };
        if (failed) r->addControl(*button("Try again", reconnect));
        auto* more = action("More for " + name, "ellipsis");
        more->setToolTip("More");
        connect(more, &Button::clicked, this, [this, &scope, server, name, more, enabled, reconnect] {
            QList<QPair<QString, Action>> menu;
            menu.append({enabled ? "Disable" : "Enable", [this, &scope, name, enabled] {
                request(scope, "werk.mcp.toggle", {{"name",name}, {"enabled",!enabled}});
            }});
            if (enabled) menu.append({"Reconnect", reconnect});
            menu.append({"Edit", [this, &scope, server] { edit(scope, server); }});
            menu.append({"Remove", [this, &scope, name] {
                confirm(scope.section, "Remove the connection “" + name + "”?", "Remove", [this, &scope, name, path = scope.path] {
                    if (scope.path == path) request(scope, "werk.mcp.remove", {{"name",name}});
                });
            }});
            popMenu(more, menu);
        });
        r->addControl(*more);
#endif
        scope.card->content().addWidget(host);
        scope.rows.append({host, name + " " + address});
        scope.names.insert(name);
    }
#ifndef Q_OS_WASM
    void edit(Scope& scope, const QJsonObject& server) {
        const bool project = &scope == &project_;
        auto* d = new ServerDialog(scope.section, project, server);
        if (project) connect(&app_, &Shell::workspaceChanged, d, &Dialog::reject);
        connect(d->save, &Button::clicked, d, [this, &scope, d, path = scope.path, previous = server["name"].toString()] {
            if (path != scope.path) return d->reject();
            QJsonArray entries;
            const auto problem = d->read(entries);
            if (!problem.isEmpty()) return d->failed(problem);
            auto taken = scope.names;
            taken.remove(previous);
            for (const auto& entry : entries) {
                const auto name = entry.toObject()["name"].toString();
                if (taken.contains(name)) return d->failed("There's already a server named “" + name + "” here. Pick another name.");
                taken.insert(name);
            }
            QJsonObject args{{"entries",entries}};
            if (!previous.isEmpty()) args["previousName"] = previous;
            d->submitting();
            request(scope, "werk.mcp.save", args, [guard = QPointer(d)](const QString& error) {
                if (!guard) return;
                if (error.isEmpty()) guard->accept();
                else guard->failed(error);
            });
        });
        d->start();
    }
    void secrets(Page p) {
        secrets_ = new SettingsSection(SettingsGroup::Placement::Beside);
        secrets_->setTitle("Secrets");
        secrets_->setHint("Tokens for server configs: write ${NAME} in a command argument, environment value or header. Only the name goes in the configuration.");
        secretCard_ = &secrets_->addCard();
        auto& add = secretCard_->addRow("Add a secret", "A name and its value.");
        secretName_ = new Input;
        secretName_->setObjectName("mcpSecretName");
        secretName_->setAccessibleName("Secret name");
        secretName_->setPlaceholderText("GITHUB_TOKEN");
        secretValue_ = new Input;
        secretValue_->setObjectName("mcpSecretValue");
        secretValue_->setAccessibleName("Secret value");
        secretValue_->setPlaceholderText("Value");
        secretValue_->setEchoMode(QLineEdit::Password);
        for (auto* input : {secretName_, secretValue_}) {
            input->setMinimumWidth(64);
            add.addControl(*input);
        }
        auto* save = button("Save", [this] {
            const auto name = secretName_->text().trimmed();
            if (!name.contains(variableName) || literalCredential(name)) {
                secretName_->setError("Use a variable name, not a value: letters, digits and _ (at most 100). Don't start with a digit.");
                return;
            }
            request(global_, "werk.mcp.secret.save", {{"name",name}, {"value",secretValue_->text()}}, [this](const QString& error) {
                if (!error.isEmpty()) return app_.notify(error);
                secretName_->clear();
                secretValue_->setText({});
            });
        }, Variant::Default);
        save->setObjectName("mcpSecretSave");
        save->setEnabled(false);
        for (auto* input : {secretName_, secretValue_}) {
            connect(input, &Input::textChanged, save, [this, save] {
                secretName_->setError({});
                save->setEnabled(!secretName_->text().trimmed().isEmpty() && !secretValue_->text().isEmpty());
            });
            connect(input, &Input::returnPressed, save, &Button::click);
        }
        add.addControl(*save);
        p.body->addWidget(secrets_);
    }
    void renderSecrets(const QJsonArray& names) {
        clearRows(*secretCard_, 1); // Keep the add form, including any unsaved input.
        secrets_->setCount(int(names.size()));
        int index = 0;
        for (const auto& value : names) {
            const auto name = value.toString();
            auto* r = new SettingsRow;
            r->setTitle(name);
            r->setDescription("Saved");
            r->addControl(*action("Delete " + name, "x", [this, name] {
                confirm(secrets_, "Delete the secret " + name + "?", "Delete", [this, name] {
                    request(global_, "werk.mcp.secret.remove", {{"name",name}});
                });
            }));
            secretCard_->content().insertWidget(index++, r);
        }
    }
    Scope project_;
    SettingsSection* secrets_ = nullptr;
    SettingsCard* secretCard_ = nullptr;
    Input *secretName_ = nullptr, *secretValue_ = nullptr;
#endif
    Shell& app_;
    Scope global_;
};
} // namespace

void mcpSettings(Shell& app, Page p) { new McpPanel(app, p); }
} // namespace werkapp
