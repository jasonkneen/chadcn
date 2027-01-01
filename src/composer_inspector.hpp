// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/agent_composer.hpp>
#include "accessibility.hpp"
#include <QBoxLayout>
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QLabel>
#include <QMap>
#include <QSet>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

namespace shadcn::detail {

// Kept outside the stage transform, just like the workspace bar and zoom HUD.
// Operations are requests, not permissions stored in the inspector.
class ComposerInspector final : public QFrame {
public:
    using Panel = AgentComposer::Panel;
    explicit ComposerInspector(AgentComposer& owner) : QFrame(&owner), host(owner) {
        hide();
        setObjectName("composerInspector");
        setAccessibleName(tr("Agent activity and changes"));
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(QStringLiteral(
            "#composerInspector{background:#343434;border:1px solid #535353;border-radius:14px;}"
            "#composerInspector QWidget{color:#eee;font-size:12px;background:transparent;}"
            "#composerInspector QPushButton{border:1px solid #535353;border-radius:7px;padding:7px 9px;color:#ddd;background:#414141;}"
            "#composerInspector QPushButton:hover{background:#505050;}"
            "#composerInspector QPushButton:focus{border-color:#91d5d6;}"
            "#composerInspector QPushButton:checked{background:#454f4f;color:#b5e1e2;}"
            "#composerInspector QPushButton:disabled{color:#919191;}"
            "#composerInspector QPushButton[tab=\"true\"]{border:0;padding:7px 2px;background:transparent;font-size:11px;}"
            "#composerInspector QPushButton[tab=\"true\"]:checked{background:#4c4c4c;color:white;}"
            "#composerInspector QPushButton[primary=\"true\"]{background:#9ad6d7;color:#232323;}"
            "#composerInspector QFrame[entry=\"true\"]{background:#3d3d3d;border:1px solid #505050;border-radius:9px;}"
            "#composerInspector QLabel[muted=\"true\"]{color:#aaa;font-size:11px;}"
            "#composerInspector QLabel[title=\"true\"]{font-size:14px;font-weight:600;}"
            "#composerInspector QLabel[code=\"true\"]{background:#2d2d2d;font-family:monospace;padding:7px;border-radius:5px;}"));
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(12, 13, 12, 13);
        column->setSpacing(10);
        auto* heading = new QHBoxLayout;
        column->addLayout(heading);
        title = label({}, this);
        title->setProperty("title", true);
        heading->addWidget(title, 1);
        auto* close = new QPushButton(QStringLiteral("×"), this);
        close->setFixedSize(28, 28);
        close->setObjectName("closeInspector");
        close->setAccessibleName(tr("Close inspector"));
        connect(close, &QPushButton::clicked, &host, &AgentComposer::closeInspector);
        heading->addWidget(close);
        auto* nav = new QHBoxLayout;
        nav->setSpacing(2);
        column->addLayout(nav);
        for (const auto& name : {tr("Activity"), tr("Changes"), tr("Files"), tr("History")}) {
            auto* button = new QPushButton(this);
            detail::setAccess(*button, detail::Access::Current);
            button->setText(name);
            button->setProperty("tab", true);
            button->setCheckable(true);
            button->setObjectName("composer" + name);
            button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            const auto index = static_cast<Panel>(tabs.size());
            connect(button, &QPushButton::clicked, &host, [this, index] { host.showInspector(index); });
            tabs.append(button);
            nav->addWidget(button, 1);
        }
        scroll = new QScrollArea(this);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        column->addWidget(scroll, 1);
        footer = new QHBoxLayout;
        footer->setSpacing(6);
        column->addLayout(footer);
        opacity = new QGraphicsOpacityEffect(this);
        setGraphicsEffect(opacity);
        refreshTimer.setSingleShot(true);
        connect(&refreshTimer, &QTimer::timeout, this, [this] { populate(false); });
    }

    void showTab(Panel next) {
        const bool first = isHidden() || current != next;
        current = next;
        populate(first);
        show();
        raise();
    }
    void setProgress(double fraction, double alpha) {
        const bool small = host.width() <= 650;
        const int edge = small ? 7 : 16;
        const int top = small ? 51 : 58;
        const int w = std::min(390, host.width() - edge * 2);
        const int x = host.width() - edge - w + qRound((1 - fraction) * (w + 35));
        setGeometry(x, top, w, std::max(0, host.height() - top - edge));
        opacity->setOpacity(alpha);
    }
    void refresh() {
        // Coalesce streamed deltas into one update, preserving the scroll position.
        if (isVisible() && !refreshTimer.isActive()) refreshTimer.start(50);
    }
    void addEvent(const QString& heading, const QString& detail = {}, bool stream = false) {
        if (stream && !activity.isEmpty() && activity.first().first == heading) {
            auto& last = activity.first().second;
            last += detail;
            if (last.size() > 32768) last = last.right(32768);
        } else {
            activity.prepend({heading, detail.left(32768)});
            if (activity.size() > 320) activity.removeLast();
        }
        if (current == Panel::Activity) refresh();
    }
    void clearDecisions() { requests.clear(); pending.clear(); }
    void remember(const QString& prompt, const QString& answer) {
        history.prepend({prompt, answer});
        if (history.size() > 60) history.removeLast();
    }

    Panel current = Panel::Activity;
    QList<QPair<QString, QString>> activity, history;
    QMap<QString, QString> requests;
    QSet<QString> pending;
    QJsonArray changes;
    QStringList files;
    QString fileName, fileContent;
    QString previewPath, original, proposed;
    bool deciding = false;
    void clearPreview() {
        previewPath.clear();
        original.clear();
        proposed.clear();
    }

private:
    static QLabel* label(const QString& text, QWidget* owner, bool muted = false) {
        auto* result = new QLabel(owner);
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        result->setTextInteractionFlags(Qt::TextSelectableByMouse);
        result->setProperty("muted", muted);
        result->setText(text);
        result->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return result;
    }
    static QPushButton* action(QBoxLayout* row, const QString& name, auto callback, bool primary = false) {
        auto* button = new QPushButton(QString(name).replace('&', "&&"));
        button->setAccessibleName(name);
        button->setProperty("primary", primary);
        button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        row->addWidget(button);
        connect(button, &QPushButton::clicked, button, callback);
        return button;
    }
    void populate(bool reset) {
        refreshTimer.stop();
        const QStringList headings{tr("Agent activity"), tr("Review file changes"), tr("Workspace files"), tr("Past requests")};
        title->setText(headings.at(static_cast<int>(current)));
        for (int i = 0; i < tabs.size(); ++i) tabs[i]->setChecked(i == static_cast<int>(current));
        tabs[1]->setText(tr("Changes %1").arg(changes.size()));
        const int previous = reset ? 0 : scroll->verticalScrollBar()->value();
        if (auto* old = scroll->takeWidget()) { old->hide(); old->deleteLater(); }
        while (auto* item = footer->takeAt(0)) {
            item->widget()->hide();
            item->widget()->deleteLater();
            delete item;
        }
        auto* body = new QWidget;
        auto* stack = new QVBoxLayout(body);
        stack->setContentsMargins(0, 0, 4, 0);
        stack->setSpacing(8);
        const auto entry = [=](const QString& name, const QString& content, bool code = false) {
            auto* card = new QFrame(body);
            card->setProperty("entry", true);
            auto* layout = new QVBoxLayout(card);
            layout->setContentsMargins(11, 10, 11, 10);
            layout->setSpacing(6);
            layout->addWidget(label(name, card));
            if (!content.isEmpty()) {
                auto* detail = label(content, card, !code);
                detail->setProperty("code", code);
                layout->addWidget(detail);
            }
            stack->addWidget(card);
            return layout;
        };
        if (current == Panel::Activity) {
            for (auto it = requests.cbegin(); it != requests.cend(); ++it) {
                auto* layout = entry(tr("Approval required"), it.value(), true);
                auto* row = new QHBoxLayout;
                layout->addLayout(row);
                for (bool yes : {false, true}) {
                    auto* b = action(row, yes ? tr("Approve once") : tr("Deny"), [this, id = it.key(), yes] {
                        if (pending.contains(id) || !requests.contains(id)) return;
                        pending.insert(id);
                        emit host.approvalRequested(id, yes);
                        refresh();
                    }, yes);
                    b->setEnabled(!pending.contains(it.key()));
                }
            }
            for (const auto& [name, text] : std::as_const(activity)) entry(name, text);
            if (stack->isEmpty()) entry(tr("Ready"), tr("Send a request to see each agent’s progress here."));
            if (host.running()) action(footer, tr("Stop run"), [this] { host.stop(); });
            if (!changes.isEmpty()) action(footer, tr("Review changes"), [this] { host.showInspector(Panel::Changes); }, true);
        } else if (current == Panel::Changes) {
            if (changes.isEmpty()) entry(tr("No pending changes"), tr("Proposed edits will appear here for review."));
            for (const auto& value : std::as_const(changes)) {
                const auto item = value.toObject();
                const auto path = item.value("path").toString();
                const auto op = item.value("operation").toString(item.value("op").toString());
                auto* layout = entry(op.toUpper() + "  " + path, item.value("diff").toString().left(64000), true);
                const bool expanded = path == previewPath;
                auto* row = new QHBoxLayout;
                layout->addLayout(row);
                action(row, expanded ? tr("Close") : tr("View"), [this, path] {
                    if (previewPath == path) { clearPreview(); populate(false); }
                    else emit host.changePreviewRequested(path);
                });
                for (bool apply : {false, true}) {
                    auto* b = action(row, apply ? tr("Apply") : tr("Discard"), [this, path, apply] {
                        if (deciding || path.isEmpty() || host.running()) return;
                        deciding = true;
                        emit host.changeDecisionRequested(path, apply);
                        refresh();
                    }, apply);
                    b->setEnabled(!deciding && !host.running());
                }
                if (expanded) {
                    auto* tabsRow = new QHBoxLayout;
                    layout->addLayout(tabsRow);
                    auto* code = label(proposed.left(64000), layout->parentWidget());
                    code->setProperty("code", true);
                    layout->addWidget(code);
                    action(tabsRow, tr("Original"), [this, code] { code->setText(original.left(64000)); });
                    action(tabsRow, tr("Proposed"), [this, code] { code->setText(proposed.left(64000)); });
                }
            }
            if (!changes.isEmpty()) {
                for (bool yes : {false, true}) {
                    auto* b = action(footer, yes ? tr("Apply all") : tr("Discard all"), [this, yes] {
                        if (deciding || changes.isEmpty() || host.running()) return;
                        deciding = true;
                        emit host.changesRequested(yes);
                        refresh();
                    }, yes);
                    b->setEnabled(!deciding && !host.running());
                }
            }
        } else if (current == Panel::Files) {
            if (!fileName.isEmpty()) {
                entry(fileName, fileContent.left(64000), true);
                action(footer, tr("Back to files"), [this] { fileName.clear(); populate(true); });
            } else {
                if (files.isEmpty()) entry(tr("Workspace"), tr("No files reported by this session."));
                for (const auto& path : std::as_const(files)) {
                    auto* button = action(stack, path, [this, path] { emit host.fileRequested(path); });
                    button->setToolTip(path.toHtmlEscaped());
                }
            }
        } else {
            if (history.isEmpty()) entry(tr("No past requests"), tr("Completed runs are kept for this session."));
            for (const auto& [name, result] : std::as_const(history)) {
                auto* layout = entry(name, result);
                action(layout, tr("Reuse prompt"), [this, text = name] {
                    host.editor().setPlainText(text);
                    host.closeInspector();
                    host.editor().setFocus();
                });
            }
        }
        if (footer->isEmpty()) {
            if (current != Panel::Activity) action(footer, tr("Return to activity"), [this] { host.showInspector(); });
            else action(footer, tr("Close"), [this] { host.closeInspector(); });
        }
        stack->addStretch();
        scroll->setWidget(body);
        scroll->verticalScrollBar()->setValue(previous);
    }
    AgentComposer& host;
    QLabel* title;
    QScrollArea* scroll;
    QHBoxLayout* footer;
    QList<QPushButton*> tabs;
    QGraphicsOpacityEffect* opacity;
    QTimer refreshTimer;
};
} // namespace shadcn::detail
