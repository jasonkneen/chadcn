// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "brands.hpp"
#include <shadcn/data.hpp>
#include <shadcn/navigation.hpp>
#include <QLocale>
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace werkapp {
namespace {

QString reasoningMode(const QStringList& efforts) {
    if (efforts.isEmpty()) return "none";
    if (efforts.contains("on") || efforts.contains("off")) return "toggle";
    return efforts.size() > 3 ? "full" : "basic";
}

QStringList levels(const QString& mode) {
    if (mode == "toggle") return {"off", "on"};
    if (mode == "basic") return {"low", "medium", "high"};
    if (mode == "full") return {"low", "medium", "high", "max"};
    return {};
}

Input* priceInput(QHBoxLayout* prices, const QString& label, std::optional<double> price) {
    auto* field = new QVBoxLayout;
    field->setSpacing(4);
    prices->addLayout(field, 1);
    auto* input = new Input;
    input->setAccessibleName(label);
    input->setInputMethodHints(Qt::ImhFormattedNumbersOnly);
    input->setPlaceholderText("0.00");
    if (price) input->setText(QString::number(*price, 'g', QLocale::FloatingPointShortest));
    auto* caption = new Label(label);
    caption->setBuddy(input);
    caption->setForegroundRole(QPalette::PlaceholderText);
    type(caption, 12);
    field->addWidget(caption);
    auto* group = new InputGroup;
    group->addText("$");
    group->addInput(*input);
    field->addWidget(group);
    return input;
}

QString parsePrices(const QString& input, const QString& output, Model& model) {
    model.inputPrice.reset();
    model.outputPrice.reset();
    if (input.isEmpty() && output.isEmpty()) return {};
    const auto valid = [](const QString& raw, std::optional<double>& price) {
        if (raw.isEmpty()) return true;
        bool ok = false;
        const double n = raw.toDouble(&ok);
        if (!ok || !std::isfinite(n) || n < 0 || n > 10000) return false;
        price = n;
        return true;
    };
    if (!valid(input, model.inputPrice) || !valid(output, model.outputPrice))
        return "Prices are dollars per million tokens, 0 or more.";
    if (!model.inputPrice || !model.outputPrice) return "Enter both the input and output price.";
    return {};
}

class ModelDialog final : public Dialog {
public:
    ModelDialog(Shell& app, const QString& profile, const Model& existing)
        : Dialog(&app), store_(app.models), agents_(app.agents), model_(existing.id.isEmpty() ? Model{} : existing) {
        setAttribute(Qt::WA_DeleteOnClose);
        setContentWidth(576);
        setTitle(editing() ? "Edit " + model_.name : "Add a model");
        if (!editing()) {
            model_.custom = true;
            model_.contextWindow = 128000;
            model_.structuredOutput = true;
        }
        tabs_->addTab("predefined", "Predefined");
        tabs_->addTab("custom", "Custom");
        tabs_->setCurrentValue("custom");
        content().addWidget(tabs_);

        auto* body = new QWidget;
        auto* layout = column(body, 20);
        layout->addWidget(identity_);
        identity_->content().setSpacing(20);
        name_->setObjectName("customName");
        name_->setPlaceholderText("Llama 3.3 70B");
        name_->setText(model_.name);
        identity_->addField("Name", name_);
        id_->setObjectName("customId");
        id_->setPlaceholderText("llama-3.3-70b-instruct");
        id_->setText(model_.modelId);
        id_->setInputMethodHints(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
        identity_->addField("Model ID", id_).setDescription("The provider must accept this exact model ID.");

        layout->addWidget(catalog_);
        auto* list = column(catalog_, 12);
        search_->setPlaceholderText("Search models");
        search_->setAccessibleName("Search models");
        list->addWidget(search_);
        list->addWidget(empty_);
        connect(search_, &Input::textChanged, this, &ModelDialog::filterCatalog);

        auto* credential = new Field("Credential");
        QList<SettingsSelect::Option> options;
        for (const auto& connection : store_.connections()) {
            if (!editing() || connection.id == model_.connection)
                options.append({connection.id, connection.name, providerIcon(connection.id,connection.name)});
        }
        connection_->setOptions(options);
        connection_->setPlaceholderText("No credentials yet");
        connection_->setVariant(Variant::Outline);
        connection_->setEnabled(!options.isEmpty());
        connection_->setValue(editing() ? model_.connection : profile.isEmpty() ? options.value(0).value : profile);
        credential->setControl(connection_);
        credential->setDescription(options.isEmpty() ? "Connect a provider first."
                                                      : "The provider supplies authentication.");
        layout->addWidget(credential);
        layout->addWidget(details_);
        addDetails();
        layout->addStretch();
        content().addWidget(werkapp::scroll(body), 1);
        error_->setVariant(AlertVariant::Destructive);
        error_->hide();
        content().addWidget(error_);
        footer().addWidget(button("Cancel", [this] { reject(); }));
        footer().addWidget(submit_);
        submit_->setObjectName("modelSubmit");
        submit_->setDefault(true);
        connect(submit_, &Button::clicked, this, &ModelDialog::save);
        for (auto* input : {name_, id_, context_, inputPrice_, outputPrice_})
            connect(input, &Input::textChanged, this, &ModelDialog::validate);
        connect(connection_, &SettingsSelect::valueChanged, this, &ModelDialog::changeConnection);
        connect(tabs_, &PanelSubTabs::currentChanged, this, &ModelDialog::changeTab);
        changeConnection();
    }

private:
    // The scroll viewport can shrink independently of the full form's size hint.
    QRect panelGeometry() const override {
        auto panel = Dialog::panelGeometry();
        panel.setHeight(std::clamp(height() - 32, 1, 720));
        panel.moveCenter(rect().center());
        return panel;
    }
    bool editing() const { return !model_.id.isEmpty(); }
    bool predefined() const { return tabs_->currentValue() == "predefined"; }

    void addDetails() {
        details_->content().setSpacing(20);
        context_->setObjectName("customContext");
        context_->setInputMethodHints(Qt::ImhDigitsOnly);
        context_->setText(QString::number(model_.contextWindow));
        contextField_ = &details_->addField("Context window (tokens)", context_);
        reasoning_->setOptions({{"none", "None"}, {"toggle", "On / off"},
                                {"basic", "Low, medium, high"}, {"full", "Low to max"}});
        reasoning_->setVariant(Variant::Outline);
        reasoning_->setValue(reasoningMode(model_.efforts));
        auto* effort = effortField_ = &details_->addField("Reasoning effort", reasoning_);
        if (!editing()) connect(reasoning_, &SettingsSelect::valueChanged, effort, [effort](const QString& mode) {
            effort->setDescription(mode == "none" ? "" : mode == "toggle" ? "Starts at Off." : "Starts at Low.");
        });

        auto* caps = new SettingsCard;
        capabilityField_ = &details_->addField("Capabilities", caps);
        const auto capability = [this, caps](const QString& title, const QString& hint, bool Model::*flag) {
            auto* control = toggle(model_.*flag, [this, flag](bool enabled) { model_.*flag = enabled; });
            caps->addRow(title, hint).addControl(*control);
        };
        capability("Tool calling", "Required for reading files, running commands, and using tools.", &Model::tools);
        capability("Vision (images)", "Send attached images and screenshots to this model.", &Model::vision);
        capability("Structured output (JSON schema)",
                   "Use native JSON schema mode for titles, memory, and structured steps.", &Model::structuredOutput);

        auto* prices = new QWidget;
        auto* pair = row(prices, 8);
        inputPrice_ = priceInput(pair, "Input", model_.inputPrice);
        outputPrice_ = priceInput(pair, "Output", model_.outputPrice);
        priceField_ = &details_->addField("Price per 1M tokens", prices);
    }

    void changeConnection() {
        model_.connection = store_.connection(connection_->value()).id;
        textOnly_ = false;
        for (const auto& p : agents_.profiles()) if (p.id == model_.connection) textOnly_ = p.textOnly();
        capabilityField_->setVisible(!textOnly_);
        effortField_->setVisible(!textOnly_);
        const bool custom = !editing() && !model_.connection.isEmpty() &&
                            model_.connection != "codex" && model_.connection != "claude";
        tabs_->setVisible(custom);
        if (!custom) tabs_->setCurrentValue("custom");
        setDescription(editing() ? "Threads on this model use the changes from their next message."
                      : custom ? "Pick from this connection's catalog, or enter a model ID by hand."
                               : "Enter a model ID that your provider does not list.");
        choices_.clear();
        if (card_) {
            card_->hide();
            card_->deleteLater();
            card_ = nullptr;
        }
        search_->clear();
        changeTab();
    }

    void changeTab() {
        identity_->setVisible(!predefined());
        details_->setVisible(!predefined());
        catalog_->setVisible(predefined());
        if (predefined() && !card_) {
            card_ = new SettingsCard;
            catalog_->layout()->addWidget(card_);
            for (const auto& m : store_.connection(model_.connection).models) {
                if (m.enabled || m.custom) continue;
                auto* check = new Checkbox;
                auto& entry = card_->addRow(m.name, formatWindow(m.contextWindow) + " context");
                entry.addControl(*check);
                choices_.append({m.id, m.name, m.modelId, &entry, check});
                connect(check, &Checkbox::toggled, this, &ModelDialog::validate);
            }
            search_->setVisible(!choices_.isEmpty());
            filterCatalog();
        }
        validate();
        (predefined() ? search_ : name_)->setFocus();
    }

    void filterCatalog() {
        const auto query = search_->text().trimmed();
        bool any = false;
        for (const auto& entry : std::as_const(choices_)) {
            const bool match = modelMatches(query, entry.name + " " + entry.modelId);
            entry.row->setVisible(match);
            any |= match;
        }
        if (card_) card_->setVisible(any);
        empty_->setTitle(choices_.isEmpty() ? "No predefined models" : "No models match.");
        empty_->setDescription(choices_.isEmpty() ? "This connection has no disabled catalog models." : "");
        empty_->setVisible(!any);
    }

    void validate() {
        error_->hide();
        if (predefined()) {
            int count = 0;
            for (const auto& entry : std::as_const(choices_)) count += entry.check->isChecked();
            submit_->setText(count > 1 ? QString("Add %1 models").arg(count) : "Add model");
            submit_->setEnabled(count > 0);
            return;
        }
        model_.name = name_->text().trimmed();
        model_.modelId = id_->text().trimmed();
        model_.contextWindow = context_->text().toInt();
        const bool validContext = model_.contextWindow >= 1000 && model_.contextWindow <= 100'000'000;
        contextField_->setError(validContext ? "" : "Enter 1,000 to 100,000,000 tokens.");
        const auto error = parsePrices(inputPrice_->text().trimmed(), outputPrice_->text().trimmed(), model_);
        priceField_->setError(error);
        priceField_->setDescription(error.isEmpty() ? "Optional. Without one, usage counts tokens but no spend." : "");
        submit_->setText(editing() ? "Save" : "Add model");
        submit_->setEnabled(!model_.connection.isEmpty() && !model_.name.isEmpty() && !model_.modelId.isEmpty()
                            && validContext && error.isEmpty());
    }

    void save() {
        QString error;
        if (predefined()) {
            for (const auto& entry : std::as_const(choices_)) {
                if (!entry.check->isChecked()) continue;
                auto model = store_.model(entry.id);
                model.enabled = true;
                error = store_.updateModel(model);
                if (!error.isEmpty()) break;
                entry.check->setChecked(false);
                entry.check->setEnabled(false);
            }
        } else {
            if (textOnly_) model_.tools = model_.vision = model_.structuredOutput = false;
            model_.efforts = textOnly_ ? QStringList{} : levels(reasoning_->value());
            if (!model_.efforts.contains(model_.effort)) model_.effort = model_.efforts.value(0);
            if (model_.contextLimit >= model_.contextWindow) model_.contextLimit = 0;
            error = editing() ? store_.updateModel(model_) : store_.addModels(model_.connection, {model_});
        }
        if (!error.isEmpty()) {
            error_->setDescription(error);
            error_->show();
            return;
        }
        submit_->setEnabled(false);
        accept();
    }

    struct Choice {
        QString id, name, modelId;
        SettingsRow* row;
        Checkbox* check;
    };
    ModelStore& store_;
    Agents& agents_;
    bool textOnly_ = false;
    Field *capabilityField_, *effortField_;
    Model model_;
    PanelSubTabs* tabs_ = new PanelSubTabs;
    Form *identity_ = new Form, *details_ = new Form;
    Input *name_ = new Input, *id_ = new Input, *context_ = new Input, *inputPrice_, *outputPrice_;
    SettingsSelect *connection_ = new SettingsSelect, *reasoning_ = new SettingsSelect;
    Field *contextField_, *priceField_;
    QWidget* catalog_ = new QWidget;
    Input* search_ = new Input;
    SettingsCard* card_ = nullptr;
    QList<Choice> choices_;
    Empty* empty_ = new Empty;
    Alert* error_ = new Alert;
    Button* submit_ = button("Add model", {}, Variant::Default);
};
} // namespace

void editCustomModel(Shell& app, const QString& profile, const Model& existing) {
    auto* modal = new ModelDialog(app, profile, existing);
    modal->open();
}
} // namespace werkapp
