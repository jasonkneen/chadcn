// SPDX-License-Identifier: MIT
#include <shadcn/werk_layout.hpp>
#include <shadcn/werk_icons.hpp>

#include <QApplication>
#include <QLabel>
#include <QPainter>
#include <QResizeEvent>
#include <QStackedWidget>

#include <algorithm>

namespace gallery {
using namespace shadcn;
namespace {

const Theme& theme(const QWidget& widget) {
    if (const auto* style = qobject_cast<const Style*>(widget.style())) return style->theme();
    if (const auto* style = qobject_cast<const Style*>(QApplication::style())) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

QColor colour(const QWidget& widget, Role role) {
    const auto c = theme(widget).color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}

void setType(QWidget& widget, int pixels, QFont::Weight weight = QFont::Normal) {
    auto font = widget.font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    widget.setFont(font);
}

class LayoutFrame : public QFrame {
public:
    LayoutFrame(QWidget* parent, int cap) : QFrame(parent) {
        setMaximumWidth(cap);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setType(*this, 13);
    }
    QSize sizeHint() const override { return QFrame::sizeHint().expandedTo(minimumSize()); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto radius = theme(*this).radius();
        painter.setPen(colour(*this, Role::Border));
        painter.setBrush(colour(*this, Role::Card));
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    }
};

QLabel* note(QWidget* parent, const QString& text = {}, bool heading = false) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(true);
    label->setMinimumHeight(heading ? 20 : 17);
    label->setForegroundRole(heading ? QPalette::WindowText : QPalette::PlaceholderText);
    setType(*label, heading ? 14 : 12, heading ? QFont::DemiBold : QFont::Normal);
    return label;
}

class SummaryTile final : public QWidget {
public:
    explicit SummaryTile(QWidget* parent) : QWidget(parent) { setFixedSize(32, 32); }
    void setIcon(const QIcon& icon) { icon_ = icon; update(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto radius = std::max(0., theme(*this).radius() - 2);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour(*this, Role::Secondary));
        painter.drawRoundedRect(rect(), radius, radius);
        painter.setPen(colour(*this, Role::SecondaryForeground));
        icon_.paint(&painter, {8, 8, 16, 16});
    }
private:
    QIcon icon_;
};

class ShellFrame final : public LayoutFrame {
public:
    explicit ShellFrame(QWidget* parent) : LayoutFrame(parent, 660) {}
    WindowBar* bar = new WindowBar(this);
    AppRail* rail = new AppRail(this);
    PanelHeader* header = new PanelHeader(this);
    PanelSubTabs* tabs = new PanelSubTabs(header);
protected:
    void resizeEvent(QResizeEvent* event) override {
        LayoutFrame::resizeEvent(event);
        const bool compact = width() - 2 <= 420;
        if (compact == compact_) return;
        compact_ = compact;
        bar->setCompact(compact);
        rail->setCompact(compact);
        tabs->setCompact(compact);
        if (compact) header->content().addWidget(tabs);
        else header->actions().insertWidget(0, tabs);
    }
private:
    bool compact_ = false;
};

// [demo:werk-shell] Workspace shell
QWidget* shell(QWidget* parent) {
    auto* page = new ShellFrame(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    auto* bar = page->bar;
    bar->setSidebarOpen(true);
    bar->setPanelOpen(true);
    auto* machine = new WorkspaceSwitcher(bar);
    machine->setWorkspaces({{"local", "Local", {}, -1, {}, "On this computer"},
                            {"cloud", "Cloud", {}, -1, {}, "Build finished"}});
    bar->content().addStretch();
    bar->content().addWidget(machine);
    bar->content().addStretch();
    layout->addWidget(bar);

    auto* body = new QHBoxLayout;
    body->setSpacing(0);
    body->addStrut(210);
    layout->addLayout(body, 1);
    auto* rail = page->rail;
    rail->setInlineLabels(true);
    rail->setAccessibleName("Projects");
    rail->setItems({{"Atlas", "Atlas"}, {"Studio", "Studio", {}, -1, "Review needed"}, {"Lab", "Lab"}});
    auto* labels = new PanelAction("Show workspace names", werkIcon("list-todo"), rail);
    labels->setCheckable(true);
    rail->footer().addWidget(labels, 0, Qt::AlignHCenter);
    body->addWidget(rail);
    auto* main = new QVBoxLayout;
    main->setSpacing(0);
    body->addLayout(main, 1);
    auto* header = page->header;
    auto* tabs = page->tabs;
    tabs->setAccessibleName("Project panel");
    tabs->addTab("changes", "Changes", 3);
    tabs->addTab("reviews", "Reviews", 1);
    header->actions().addWidget(tabs);
    auto& refresh = header->addAction("Fetch another change", werkIcon("retry"));
    main->addWidget(header);
    auto* summary = new QWidget(page);
    summary->setFocusPolicy(Qt::TabFocus);
    auto* stack = new QVBoxLayout(summary);
    stack->setContentsMargins(8, 20, 8, 20);
    stack->setSpacing(0);
    stack->addStretch();
    auto* tile = new SummaryTile(summary);
    stack->addWidget(tile, 0, Qt::AlignHCenter);
    stack->addSpacing(9);
    auto* detail = note(summary, {}, true);
    auto* location = note(summary);
    detail->setAlignment(Qt::AlignCenter);
    location->setAlignment(Qt::AlignCenter);
    stack->addWidget(detail);
    stack->addSpacing(3);
    stack->addWidget(location);
    stack->addStretch();
    main->addWidget(summary, 1);

    const auto render = [=] {
        const auto project = rail->currentValue();
        const bool changes = tabs->currentValue() == "changes";
        const auto total = tabs->items().at(0).count;
        header->setTitle(project);
        header->setCount(changes ? total : 1);
        bar->panelButton().setToolTip(QString("Toggle panel · %1 changes").arg(total));
        tile->setIcon(!bar->panelOpen() ? werkIcon("eye") : changes ? werkIcon("file") : werkIcon("list-todo"));
        detail->setText(!bar->panelOpen() ? QString("Panel hidden") : changes ?
                        QString("%1 files changed").arg(total) : QString("1 review requested"));
        location->setText(QString("%1 / %2").arg(project, machine->text()));
        summary->setAccessibleName(detail->text());
        summary->setAccessibleDescription(location->text());
    };
    QObject::connect(labels, &Button::toggled, rail, &AppRail::setLabelsVisible);
    QObject::connect(rail, &AppRail::labelsVisibleChanged, labels, &Button::setChecked);
    QObject::connect(bar, &WindowBar::sidebarToggled, rail, &QWidget::setVisible);
    QObject::connect(bar, &WindowBar::panelToggled, header, &QWidget::setVisible);
    QObject::connect(bar, &WindowBar::panelToggled, page, render);
    QObject::connect(rail, &AppRail::currentChanged, &bar->history(), &NavigationHistory::visit);
    QObject::connect(&bar->history(), &NavigationHistory::navigationRequested, rail, &AppRail::setCurrentValue);
    QObject::connect(rail, &AppRail::currentChanged, page, render);
    QObject::connect(machine, &WorkspaceSwitcher::currentChanged, page, render);
    QObject::connect(tabs, &PanelSubTabs::currentChanged, page, render);
    QObject::connect(&refresh, &Button::clicked, page, [=] {
        tabs->setCount("changes", tabs->items().at(0).count + 1);
        tabs->setCurrentValue("changes");
        render();
    });
    bar->history().visit(rail->currentValue());
    render();
    return page;
}
// [/demo:werk-shell]

// [demo:werk-settings] Settings form
QWidget* settings(QWidget* parent) {
    auto* page = new QWidget(parent);
    page->setMaximumWidth(840);
    setType(*page, 13);
    page->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto* header = new PageHeader(page);
    header->setTitle("Workspace settings");
    header->setDescription("Manage this workspace and its notifications.");
    layout->addWidget(header);

    auto* group = new SettingsGroup(page);
    group->setTitle("General");
    group->setHint("Visible to everyone in this workspace.");
    auto& card = group->addCard();
    auto* name = new Input(&card);
    name->setText("Atlas");
    name->setMaxLength(64);
    name->setMaximumWidth(240);
    name->setFixedHeight(33);
    card.addRow("Workspace name").addControl(*name);
    auto* previews = new Switch(&card);
    previews->setChecked(true);
    card.addRow("Thread previews", "Show the latest message in the sidebar.").addControl(*previews);
    layout->addWidget(group);

    auto* section = new SettingsSection(SettingsSection::Placement::Above, page);
    section->setTitle("Notifications");
    section->setHint("Only affects this device.");
    section->setHintToolTip("Local preference");
    auto* alerts = new Switch(section);
    section->addCard().addRow("Review requests", "Notify me when a review is due.").addControl(*alerts);
    layout->addWidget(section);

    auto* actions = new PageActions(page);
    auto& reset = actions->addButton("Reset", Variant::Outline);
    auto& save = actions->addButton("Save changes");
    layout->addWidget(actions);
    actions->setStatus("Editing Atlas");
    const auto update = [=, button = &save](bool saved) {
        const auto value = name->text().trimmed();
        button->setEnabled(!value.isEmpty());
        name->setInvalid(value.isEmpty());
        actions->setStatus(value.isEmpty() ? QString("Enter a workspace name.")
            : QString("%1 %2 · Previews %3 · Alerts %4").arg(saved ? "Saved" : "Editing", value,
                previews->isChecked() ? "on" : "off", alerts->isChecked() ? "on" : "off"));
    };
    QObject::connect(name, &Input::textChanged, actions, [=] { update(false); });
    QObject::connect(previews, &Switch::toggled, actions, [=] { update(false); });
    QObject::connect(alerts, &Switch::toggled, actions, [=] { update(false); });
    QObject::connect(name, &Input::returnPressed, &save, &Button::click);
    QObject::connect(&reset, &Button::clicked, page, [=] {
        name->setText("Atlas");
        previews->setChecked(true);
        alerts->setChecked(false);
        actions->setStatus("Defaults restored");
    });
    QObject::connect(&save, &Button::clicked, page, [=] {
        name->setText(name->text().trimmed());
        update(true);
    });
    return page;
}
// [/demo:werk-settings]

// [demo:werk-mobile] Mobile workspaces
QWidget* mobile(QWidget* parent) {
    auto* page = new LayoutFrame(parent, 420);
    page->setMinimumHeight(287);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(15, 15, 15, 15);
    layout->setSpacing(12);
    auto* pages = new QStackedWidget(page);
    auto* picker = new MobileWorkspaceSwitcher(pages);
    picker->setWorkspaces({{"atlas", "Atlas", {}, 8, "Review needed"}, {"lab", "Lab", {}, 2}});
    auto* inbox = new QWidget(pages);
    auto* messages = new QVBoxLayout(inbox);
    messages->setContentsMargins(0, 0, 0, 0);
    messages->setSpacing(10);
    auto* heading = note(inbox, "Inbox", true);
    heading->setFixedHeight(24);
    messages->addWidget(heading);
    auto* message = new MobileListRow(inbox);
    message->setTitle("Review the release notes");
    message->setDescription("Atlas · Cloud");
    message->setIcon(werkIcon("file"));
    message->setDividerVisible(false);
    message->setDetail("2m");
    message->setAttention("Unread");
    messages->addWidget(message);
    messages->addStretch();
    pages->addWidget(picker);
    pages->addWidget(inbox);
    layout->addWidget(pages, 1);
    const QString prompt = "Choose a workspace or start a thread.";
    auto* status = note(page, prompt);
    layout->addWidget(status);
    auto* nav = new MobileNavigation(page);
    nav->setAccessibleName("Mobile navigation");
    nav->setItems({{"workspaces", "Workspaces", werkIcon("archive")},
                   {"inbox", "Inbox", werkIcon("list-todo"), 1}});
    layout->addWidget(nav);

    auto* sheet = new MobileActionSheet(page);
    sheet->setCloseButtonVisible(false);
    auto* start = &sheet->addAction("new", "New thread", werkIcon("file"), "Start a conversation here");
    auto* read = &sheet->addAction("read", "Mark as read", werkIcon("check"));
    auto* cancel = new Button("Cancel", &sheet->panel());
    cancel->setVariant(Variant::Outline);
    cancel->setButtonSize(ButtonSize::Sm);
    sheet->body().addWidget(cancel);
    QObject::connect(cancel, &Button::clicked, sheet, &MobileActionSheet::reject);
    const auto open = [=](const QString& id) {
        picker->setCurrentValue(id);
        auto& button = picker->row(id)->button();
        sheet->setTitle(button.accessibleName());
        sheet->setDescription(button.accessibleDescription());
        read->setEnabled(id == "atlas" && !picker->workspaces().first().attention.isEmpty());
        sheet->open();
        start->button().setFocus(Qt::PopupFocusReason);
    };
    const auto update = [=](const QString& id, bool newThread) {
        auto items = picker->workspaces();
        for (auto& workspace : items) {
            if (workspace.id != id) continue;
            if (newThread) ++workspace.count;
            else workspace.attention.clear();
            status->setText(newThread ? QString("New thread in %1 · %2 threads").arg(workspace.label).arg(workspace.count)
                                      : "Read: " + workspace.label);
        }
        picker->setWorkspaces(items);
        picker->setCurrentValue(id);
        if (id == "atlas" && !newThread) {
            message->setAttention({});
            message->setDetail("Read");
            nav->setCount("inbox", -1);
        }
    };
    QObject::connect(nav, &MobileNavigation::currentChanged, pages, [=](const QString& id) {
        const bool isInbox = id == "inbox";
        pages->setCurrentIndex(isInbox ? 1 : 0);
        status->setText(!isInbox ? prompt : picker->workspaces().first().attention.isEmpty() ?
                        QString("All caught up.") : QString("1 unread review request."));
    });
    QObject::connect(picker, &MobileWorkspaceSwitcher::activated, sheet, open);
    QObject::connect(message, &MobileListRow::clicked, sheet, [=] { open("atlas"); });
    QObject::connect(picker, &MobileWorkspaceSwitcher::newThreadRequested, page,
                     [=](const QString& id) { update(id, true); });
    QObject::connect(sheet, &MobileActionSheet::triggered, page, [=](const QString& action) {
        update(picker->currentValue(), action == "new");
    });
    QObject::connect(picker, &MobileWorkspaceSwitcher::addRequested, page, [=] {
        auto items = picker->workspaces();
        const auto id = QString("Workspace %1").arg(items.size() + 1);
        items.append({id, id, {}, 0});
        picker->setWorkspaces(items);
        picker->setCurrentValue(id);
        status->setText("Added " + id);
        picker->row(id)->button().setFocus(Qt::OtherFocusReason);
    });
    return page;
}
// [/demo:werk-mobile]

} // namespace

QWidget* werkLayout(const QString& name, QWidget* parent) {
    if (name == "werk-shell") return shell(parent);
    if (name == "werk-settings") return settings(parent);
    if (name == "werk-mobile") return mobile(parent);
    return nullptr;
}

} // namespace gallery
