// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include <QFileDialog>
#include <QFileInfo>
#include <QUrl>
#include <algorithm>

namespace werkapp {
QList<SettingsSelect::Option> permissionModes(const AgentProfile& profile) {
    QList<SettingsSelect::Option> choices;
    if (profile.textOnly()) return choices;
    if (profile.id.isEmpty()) {
        // Registration has not started the custom executable yet. The first
        // connection replaces this list with that adapter's own choices.
        choices = ApprovalsPicker::standardOptions();
        for (auto& choice : choices) if (choice.value=="ask") choice.value="default";
    }
    for (const QJsonValue item : profile.permissionModes) {
        const auto value=item["value"].toString();
        if (value.isEmpty() || value=="agent-managed") continue;
        SettingsSelect::Option choice{value,item["label"].toString(value)};
        choice.description=item["description"].toString();
        choice.danger=item["danger"].toBool();
        choices.append(choice);
    }
    if (profile.id.isEmpty() || profile.mode=="agent-managed")
        choices.append({"agent-managed","Agent managed",{},"Werk cannot enforce tool permissions."});
    for (auto& choice : choices)
        if (choice.value=="yolo" || choice.value=="agent-managed") choice.danger=true;
    return choices;
}
QString permissionLabel(const AgentProfile& profile, const QString& mode) {
    const auto value=mode.isEmpty() ? profile.mode : mode;
    for (const auto& choice : permissionModes(profile)) if (choice.value==value) return choice.label;
    return value.isEmpty() ? QStringLiteral("Unavailable") : value;
}
#ifndef Q_OS_WASM
namespace {
// The desktop stores launch metadata, not API keys. Connecting is a separate
// explicit action: simply saving the profile never runs a user-supplied command.
class ProviderDialog final : public Dialog {
public:
    ProviderDialog(Shell& app, std::function<void(QString)> added) : Dialog(&app), app_(app) {
        setAttribute(Qt::WA_DeleteOnClose);
        setTitle("Add a custom provider");
        setContentWidth(520);
        auto* form = new Form;
        form->content().setSpacing(14);
        kind_->setObjectName("providerKind");
        kind_->setOptions({{"cli","ACP CLI"},{"acp-ws","ACP WebSocket"},{"openai","OpenAI-compatible"},
                           {"ollama","Ollama"},{"lmstudio","LM Studio"}});
        kind_->setValue("cli");
        form->addField("Connection type",kind_);
        name_->setObjectName("providerName");
        name_->setMaxLength(120);
        form->addField("Name",name_);
        auto* executable = new QWidget;
        auto* launch = row(executable);
        command_->setObjectName("providerCommand");
        command_->setPlaceholderText("/absolute/path/to/agent");
        launch->addWidget(command_,1);
        launch->addWidget(button("Browse…",[this] {
            auto* picker = new QFileDialog(this,"Choose an ACP executable");
            picker->setAttribute(Qt::WA_DeleteOnClose);
            picker->setFileMode(QFileDialog::ExistingFile);
            connect(picker,&QFileDialog::fileSelected,command_,&Input::setText);
            picker->open();
        }));
        executable_ = &form->addField("Executable",executable);
        args_->setObjectName("providerArguments");
        args_->setPlaceholderText("acp");
        args_->setFixedHeight(70);
        arguments_ = &form->addField("Arguments",args_);
        arguments_->setDescription("One argument per line, without shell quoting. Do not include secrets.");
        endpoint_->setObjectName("providerEndpoint");
        address_ = &form->addField("Endpoint URL",endpoint_);
        cwd_->setPlaceholderText("/");
        directory_ = &form->addField("Remote working directory",cwd_);
        mode_->setObjectName("providerMode");
        mode_->setOptions(permissionModes());
        mode_->setValue("plan");
        permission_ = &form->addField("Agent permission mode",mode_);
        permission_->setDescription("Werk checks this choice when you connect. Agent managed leaves all permissions to the provider.");
        key_->setObjectName("providerKeyEnv");
        key_->setPlaceholderText("OPENAI_API_KEY");
        apiKey_ = &form->addField("API key environment variable (optional)",key_);
        apiKey_->setDescription("Use the name of a variable set on the host, not the key itself.");
        model_->setObjectName("providerFallbackModel");
        model_->setPlaceholderText("Model ID");
        fallback_ = &form->addField("Model ID (optional)",model_);
        fallback_->setDescription("For endpoints without a /models catalog.");
        content().addWidget(werkapp::scroll(form),1);
        error_->hide();
        content().addWidget(error_);
        footer().addWidget(button("Cancel",[this]{reject();},Variant::Ghost));
        save_->setObjectName("saveProvider");
        footer().addWidget(save_);
        connect(kind_,&SettingsSelect::valueChanged,this,&ProviderDialog::adapt);
        for (auto* field : {name_,command_,endpoint_})
            connect(field,&Input::textChanged,this,&ProviderDialog::validate);
        connect(save_,&Button::clicked,this,&ProviderDialog::save);
        connect(this,&QDialog::accepted,&app,[this,added=std::move(added)] { added(profileId_); });
        adapt();
    }
private:
    QRect panelGeometry() const override {
        auto panel=Dialog::panelGeometry();
        panel.setHeight(std::clamp(height()-32,1,684));
        panel.moveCenter(rect().center());
        return panel;
    }
    void adapt() {
        const auto kind=kind_->value();
        const bool cli=kind=="cli", socket=kind=="acp-ws", http=!cli && !socket;
        executable_->setVisible(cli); arguments_->setVisible(cli); permission_->setVisible(!http);
        address_->setVisible(!cli); directory_->setVisible(socket);
        apiKey_->setVisible(http); fallback_->setVisible(http);
        setDescription(cli ? "Use an ACP program on this Mac or PC. It starts only after you confirm Connect."
                     : socket ? "Connect to an ACP server that accepts JSON-RPC over WebSocket."
                              : "Use a Chat Completions base URL. These connections support text chat, not agent tools.");
        endpoint_->setPlaceholderText(socket ? "wss://host.example/acp" : "https://host.example/v1");
        address_->setDescription(socket ? "Use wss://, or ws:// on loopback." : "Include the API prefix, not /chat/completions.");
        if (name_->text()==preset_) name_->clear();
        preset_=kind=="ollama" ? "Ollama" : kind=="lmstudio" ? "LM Studio" : "";
        if (name_->text().isEmpty()) name_->setText(preset_);
        endpoint_->setText(kind=="ollama" ? "http://127.0.0.1:11434/v1" : kind=="lmstudio" ? "http://127.0.0.1:1234/v1" : "");
        validate();
    }
    void validate() {
        error_->hide();
        const auto target = kind_->value()=="cli" ? command_->text() : endpoint_->text();
        save_->setEnabled(!busy_ && !target.trimmed().isEmpty() && !name_->text().trimmed().isEmpty());
    }
    void save() {
        if (busy_) return;
        const auto kind=kind_->value();
        QJsonObject profile{{"name",name_->text().trimmed()}};
        if (kind=="cli" || kind=="acp-ws") {
            profile["kind"]=kind;
            profile["mode"]=mode_->value();
        } else {
            profile["kind"]="openai";
            profile["apiKeyEnv"]=key_->text().trimmed();
            profile["modelId"]=model_->text().trimmed();
        }
        if (kind=="cli") {
            profile["command"]=command_->text().trimmed();
            profile["args"]=QJsonArray::fromStringList(args_->toPlainText().split('\n',Qt::SkipEmptyParts));
        } else {
            profile["endpoint"]=endpoint_->text().trimmed();
            if (kind=="acp-ws") profile["cwd"]=cwd_->text().trimmed();
        }
        busy_=true;
        save_->setEnabled(false);
        app_.agents.addProfile(this,profile,[this](const QJsonObject& result) {
            busy_=false;
            if (result.contains("error")) {
                error_->setText(result["error"].toString()); error_->show(); save_->setEnabled(true); return;
            }
            profileId_=result["profileId"].toString();
            accept();
        });
    }
    Shell& app_;
    SettingsSelect *kind_=new SettingsSelect, *mode_=new SettingsSelect;
    Input *name_=new Input, *command_=new Input, *endpoint_=new Input, *cwd_=new Input, *key_=new Input, *model_=new Input;
    Textarea* args_=new Textarea;
    Field *executable_, *arguments_, *permission_, *address_, *directory_, *apiKey_, *fallback_;
    QLabel* error_=text({},13,false,QFont::Medium,true);
    Button* save_=button("Save and continue",{},Variant::Default);
    QString profileId_,preset_;
    bool busy_=false;
};
} // namespace
#endif

void addProvider(Shell& app, std::function<void(QString)> added) {
#ifdef Q_OS_WASM
    Q_UNUSED(added);
    auto* d=dialog(&app,"Custom providers","Add a CLI or endpoint in desktop Werk → Settings → Models → Custom provider, then refresh this list. Browsers can only use providers registered on the local host.");
    d->footer().addWidget(button("Refresh providers",[d,&app] { app.agents.refresh(); d->accept(); },Variant::Default));
#else
    auto* d=new ProviderDialog(app,std::move(added));
#endif
    d->open();
}
} // namespace werkapp
