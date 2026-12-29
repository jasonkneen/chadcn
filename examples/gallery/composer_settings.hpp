// SPDX-License-Identifier: MIT
#pragma once

#include <QBoxLayout>
#include <QDialog>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QUrl>
#include <functional>

namespace gallery {

class ComposerSettings : public QDialog {
public:
    std::function<void(const QJsonObject&)> save, test;
    std::function<void()> clearKey;

    explicit ComposerSettings(QWidget* parent) : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint) {
        setObjectName("settingsOverlay");
        setWindowTitle("Connect your agent");
        setAccessibleName("Agent settings");
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(R"(
            #settingsOverlay { background:rgba(22,22,22,184); }
            #configBox { background:#383838; border:1px solid #585858; border-radius:17px; }
            #qt_scrollarea_viewport, #settingsForm, #fields { background:transparent; }
            QLabel { background:transparent; border:none; color:#ccc; font-size:11px; }
            #brandMark { background:#3e4947; border:1px solid #6a7c7a; border-radius:7px; color:#a9d8d0; font-size:13px; font-weight:700; }
            #configTitle { color:#e6e6e6; font-size:18px; font-weight:600; }
            #configSub { color:#aaa; font-size:12px; }
            #setupInfo { background:#3e4746; border:1px solid #505958; border-radius:8px; padding:10px 12px; color:#c0d3d0; }
            #keyStatus { color:#aaa; }
            #configHelp, #connectionTestStatus { color:#949494; font-size:11px; }
            QLineEdit { background:#2d2d2d; border:1px solid #555; border-radius:8px; padding:0 10px; color:#f2f2f2; font-size:12px; selection-background-color:#527475; }
            QLineEdit:focus { border-color:#9bcfd0; }
            QLineEdit:disabled { color:#949494; }
            QPushButton { background:#484848; border:1px solid #606060; border-radius:8px; padding:0 12px; color:#eee; font-size:12px; }
            QPushButton:hover { background:#5c5c5c; }
            QPushButton:focus { border-color:#9bcfd0; }
            #saveSettings { background:#c8e9e9; border-color:#c8e9e9; color:#203333; font-weight:600; }
            #saveSettings:hover { background:#e2ffff; }
            QPushButton:disabled, #saveSettings:disabled { background:#424242; border-color:#484848; color:#858585; }
            #closeSettings { background:#464646; border:1px solid transparent; border-radius:7px; padding:0; color:#bbb; font-size:17px; }
            #closeSettings:hover, #closeSettings:focus { color:white; background:#535353; }
            QScrollBar:vertical { background:transparent; width:6px; }
            QScrollBar::handle:vertical { background:#606060; border-radius:3px; min-height:24px; }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        )");

        box_ = new QScrollArea(this);
        box_->setObjectName("configBox");
        box_->setWidgetResizable(true);
        box_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* panel = new QWidget;
        panel->setObjectName("settingsForm");
        auto* body = new QVBoxLayout(panel);
        body->setSpacing(0);
        auto label = [](const QString& name, const QString& text) {
            auto* l = new QLabel;
            l->setObjectName(name);
            l->setTextFormat(Qt::PlainText);
            l->setText(text);
            l->setWordWrap(true);
            l->setMinimumWidth(1);
            return l;
        };
        auto button = [](const QString& name, const QString& text) {
            auto* b = new QPushButton(text);
            b->setObjectName(name);
            b->setAutoDefault(false);
            b->setFixedHeight(38);
            b->setCursor(Qt::PointingHandCursor);
            return b;
        };
        auto* top = new QHBoxLayout;
        top->setSpacing(10);
        auto* mark = label("brandMark", "✣");
        mark->setFixedSize(24, 24);
        mark->setAlignment(Qt::AlignCenter);
        top->addWidget(mark);
        top->addWidget(label("configTitle", "Connect your agent"), 1);
        auto* close = button("closeSettings", "×");
        close->setFixedSize(28, 28);
        close->setAccessibleName("Close settings");
        top->addWidget(close);
        body->addLayout(top);
        body->addSpacing(8);
        body->addWidget(label("configSub", "Choose an OpenAI-compatible model and a real folder to work in. Model keys live in the local server's memory, not in this page or a file."));
        body->addSpacing(20);
        body->addWidget(label("setupInfo", "Use an OpenAI API key, or point to an OpenAI-compatible local server such as LM Studio or Ollama. Files are readable by the agents; proposed edits require your approval."));
        body->addSpacing(14);

        fields_ = new QWidget;
        fields_->setObjectName("fields");
        auto* form = new QVBoxLayout(fields_);
        form->setContentsMargins(0, 0, 0, 0);
        form->setSpacing(0);
        body->addWidget(fields_);
        auto field = [&](const QString& name, const QString& title, const QString& hint, const QString& help) {
            auto* input = new QLineEdit;
            input->setObjectName(name);
            input->setAccessibleName(title);
            input->setPlaceholderText(hint);
            input->setFixedHeight(41);
            input->setInputMethodHints(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
            auto* row = new QHBoxLayout;
            row->setSpacing(4);
            auto* caption = label("configLabel", title);
            caption->setBuddy(input);
            row->addWidget(caption);
            if (name == "keyInput") {
                keyStatus_ = label("keyStatus", "(not configured)");
                row->addWidget(keyStatus_);
            }
            row->addStretch();
            form->addSpacing(14);
            form->addLayout(row);
            form->addSpacing(7);
            form->addWidget(input);
            form->addSpacing(6);
            form->addWidget(label("configHelp", help));
            return input;
        };
        baseUrl_ = field("baseUrlInput", "Model API endpoint", "https://api.openai.com/v1",
            "OpenAI: https://api.openai.com/v1 · LM Studio: http://localhost:1234/v1 · Ollama: http://localhost:11434/v1");
        model_ = field("modelInput", "Model name", "gpt-4.1-mini",
            "Use the exact model ID available from your provider. The model must support function/tool calling.");
        key_ = field("keyInput", "API key", "Enter key, or leave blank to keep current key",
            "Local OpenAI-compatible servers can run with no key. This app only listens on 127.0.0.1.");
        key_->setEchoMode(QLineEdit::Password);
        workspace_ = field("workspaceInput", "Workspace directory (absolute path)", "/Users/you/my-project",
            "The folder must already exist. Files outside it, hidden credentials, node_modules and symlinks are blocked.");

        auto* clear = button("clearKeyBtn", "Clear key");
        auto* check = button("testApiBtn", "Test API");
        auto* submit = button("saveSettings", "Save && connect");
        submit->setDefault(true);
        actions_ = new QHBoxLayout;
        actions_->setSpacing(8);
        actions_->addWidget(clear);
        actions_->addStretch();
        actions_->addWidget(check);
        actions_->addStretch();
        actions_->addWidget(submit);
        form->addSpacing(23);
        form->addLayout(actions_);
        status_ = label("connectionTestStatus", {});
        status_->setMinimumHeight(17);
        body->addSpacing(6);
        body->addWidget(status_);
        body->addStretch();
        box_->setWidget(panel);

        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(this, &QDialog::finished, this, [this] { key_->setText({}); });
        connect(clear, &QPushButton::clicked, this, [this] {
            key_->setText({});
            if (clearKey) clearKey();
        });
        connect(check, &QPushButton::clicked, this, [this] {
            if (!test) return;
            setMessage("Testing the entered model endpoint…");
            test(values());
        });
        connect(submit, &QPushButton::clicked, this, [this] {
            const QUrl endpoint(baseUrl_->text().trimmed(), QUrl::StrictMode);
            if (!endpoint.isValid() || endpoint.isRelative()) {
                baseUrl_->setFocus();
                return setMessage("Enter a valid model API endpoint.", true);
            }
            for (auto* input : {model_, workspace_}) {
                if (input->text().trimmed().isEmpty()) {
                    input->setFocus();
                    return setMessage(input->accessibleName() + " is required.", true);
                }
            }
            if (save) save(values());
        });
        if (parent) parent->window()->installEventFilter(this);
        baseUrl_->setFocus();
    }

    void setConfig(const QJsonObject& config) {
        baseUrl_->setText(config["baseUrl"].toString());
        model_->setText(config["model"].toString());
        workspace_->setText(config["workspace"].toString());
        key_->setText({});
        keyStatus_->setText(config["hasKey"].toBool() ? "(configured)" : "(not configured)");
        setMessage({});
    }

    void setMessage(const QString& text, bool error = false) {
        status_->setStyleSheet(error ? "color:#f1b3a6;" : "color:#949494;");
        status_->setText(text);
        if (!text.isEmpty()) box_->ensureWidgetVisible(status_);
    }

    void setBusy(bool busy) { fields_->setEnabled(!busy); }

private:
    QJsonObject values() const {
        QJsonObject data{{"baseUrl", baseUrl_->text().trimmed()}, {"model", model_->text().trimmed()},
                         {"workspace", workspace_->text().trimmed()}};
        if (const auto key = key_->text().trimmed(); !key.isEmpty()) data["apiKey"] = key;
        return data;
    }

    void showEvent(QShowEvent* event) override {
        QDialog::showEvent(event);
        setGeometry(parentWidget() ? parentWidget()->window()->geometry() : screen()->availableGeometry());
    }

    bool eventFilter(QObject* obj, QEvent* event) override {
        if (isVisible() && (event->type() == QEvent::Resize || event->type() == QEvent::Move))
            setGeometry(parentWidget()->window()->geometry());
        return QDialog::eventFilter(obj, event);
    }

    void resizeEvent(QResizeEvent* event) override {
        QDialog::resizeEvent(event);
        const int w = qBound(1, width() - 40, 525);
        const int pad = width() <= 650 ? 16 : 22;
        actions_->setDirection(w < 360 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        auto* layout = box_->widget()->layout();
        layout->setContentsMargins(pad, pad, pad, pad);
        const int h = qMin(height() * 9 / 10, layout->heightForWidth(w - 2) + 2);
        box_->setGeometry((width() - w) / 2, (height() - h) / 2, w, h);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (!box_->geometry().contains(event->position().toPoint())) reject();
        else QDialog::mousePressEvent(event);
    }

    QScrollArea* box_;
    QBoxLayout* actions_;
    QWidget* fields_;
    QLineEdit *baseUrl_, *model_, *workspace_, *key_;
    QLabel *keyStatus_, *status_;
};

} // namespace gallery
