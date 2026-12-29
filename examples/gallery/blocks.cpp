// SPDX-License-Identifier: MIT
// Shared by the gallery and its source previews. Keep the demo markers for tools/bundle_sources.py.
#include "demos.hpp"
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>
#include <shadcn/shadcn.hpp>

namespace gallery {
using namespace shadcn;
namespace {

bool isEmail(const QString& text) {
    static const QRegularExpression pattern(QStringLiteral(R"(^\S+@\S+\.\S+$)"));
    return pattern.match(text).hasMatch();
}

// Stack the same widgets at narrow widths, preserving focus and state across resizes.
class ResponsiveRow final : public QWidget {
  public:
    ResponsiveRow(int breakpoint, int gap, QWidget* parent)
        : QWidget(parent), row(new QHBoxLayout(this)), breakpoint_(breakpoint) {
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(gap);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }
    QBoxLayout* const row;

  protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        const auto direction = width() <= breakpoint_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        if (row->direction() != direction) {
            row->setDirection(direction);
            updateGeometry();
        }
    }

  private:
    const int breakpoint_;
};

// [demo:block-sign-in] Sign in
QWidget* signIn(QWidget* parent) {
    auto* card = new Card(parent);
    card->setMaximumWidth(380);
    card->layout()->setContentsMargins(8, 24, 8, 24);
    card->layout()->setSpacing(18);

    auto* form = new Form(card);
    form->content().setSpacing(18);
    auto* email = new Input(form);
    email->setPlaceholderText("m@example.com");
    email->setInputMethodHints(Qt::ImhEmailCharactersOnly | Qt::ImhNoPredictiveText);
    auto* password = new Input(form);
    password->setEchoMode(QLineEdit::Password);
    password->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
    form->addField("Email", email).setValidator([email] {
        return isEmail(email->text()) ? QString() : "Enter an email address, like m@example.com.";
    });
    form->addField("Password", password).setValidator([password] {
        return password->text().size() >= 8 ? QString() : "Use at least 8 characters.";
    });
    auto* submit = new Button("Sign in", form);
    form->content().addWidget(submit);
    card->content().addWidget(form);
    auto* again = new Button("Sign out", card);
    again->setVariant(Variant::Outline);
    card->content().addWidget(again);

    const auto reset = [=] {
        card->setTitle("Sign in to your account");
        card->setDescription("Enter your email below to continue.");
        again->hide();
        submit->setText("Sign in");
        form->setEnabled(true);
        form->show();
    };
    reset();
    QObject::connect(again, &Button::clicked, card, [=] {
        reset();
        email->setFocus();
    });
    QObject::connect(submit, &Button::clicked, form, &Form::submit);
    QObject::connect(email, &Input::returnPressed, form, &Form::submit);
    QObject::connect(password, &Input::returnPressed, form, &Form::submit);
    QObject::connect(form, &Form::submitted, card, [=] {
        // Form only validates locally. Discard the password before simulating the delay.
        password->clear();
        form->setEnabled(false);
        submit->setText("Signing in");
        QTimer::singleShot(900, card, [=] {
            form->hide();
            card->setTitle("Welcome back");
            card->setDescription(QString("Signed in as %1. This demo sends nothing.").arg(email->text()));
            email->clear();
            again->show();
            again->setFocus();
        });
    });
    return card;
}
// [/demo:block-sign-in]

// [demo:block-dashboard] Dashboard
QWidget* dashboard(QWidget* parent) {
    struct Figure { QString name, value, change; };
    struct Range { QStringList labels; QList<double> visits; QList<Figure> figures; };
    static const QList<Range> ranges{
        {{"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"},
         {182, 240, 211, 298, 341, 186, 159},
         {{"Visitors", "1,617", "+12.4%"}, {"Sign-ups", "94", "+3.1%"}, {"Revenue", "$4,310", "-1.8%"}}},
        {{"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"},
         {4100, 5230, 4890, 6120, 7040, 7480},
         {{"Visitors", "34,860", "+28.0%"}, {"Sign-ups", "2,104", "+19.6%"}, {"Revenue", "$98,240", "+22.3%"}}},
    };

    auto* page = new QWidget(parent);
    page->setMaximumWidth(1120);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto* header = new ResponsiveRow(248, 8, page);
    auto* title = new QLabel("Overview", header);
    auto font = title->font();
    font.setPixelSize(15);
    font.setWeight(QFont::DemiBold);
    title->setFont(font);
    header->row->addWidget(title, 1);
    auto* options = new QWidget(header);
    options->setAccessibleName("Range");
    auto* buttons = new QHBoxLayout(options);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(2);
    auto* range = new QButtonGroup(options);
    for (const auto& text : {"7 days", "6 months"}) {
        auto* button = new Button(text, options);
        button->setButtonSize(ButtonSize::Sm);
        button->setVariant(Variant::Ghost);
        button->setCheckable(true);
        QObject::connect(button, &Button::toggled, button, [button](bool checked) {
            button->setVariant(checked ? Variant::Secondary : Variant::Ghost);
        });
        range->addButton(button, buttons->count());
        buttons->addWidget(button);
    }
    header->row->addWidget(options, 0, Qt::AlignRight);
    layout->addWidget(header);

    struct Stat { QLabel* value; Badge* change; };
    QList<Stat> stats;
    auto* figures = new ResponsiveRow(820, 14, page);
    for (const Figure& figure : ranges.first().figures) {
        auto* card = new Card(figures);
        card->layout()->setSpacing(4);
        card->setDescription(figure.name);
        auto* value = new QLabel(card);
        QFont large = value->font();
        large.setPixelSize(24);
        large.setWeight(QFont::DemiBold);
        value->setFont(large);
        auto* change = new Badge({}, card);
        auto* line = new QHBoxLayout;
        line->addWidget(value, 1);
        line->addWidget(change);
        card->content().addLayout(line);
        figures->row->addWidget(card, 1);
        stats.append({value, change});
    }
    layout->addWidget(figures);

    auto* lower = new ResponsiveRow(820, 14, page);
    auto* visitors = new Card(lower);
    visitors->setTitle("Visitors");
    visitors->setDescription("All traffic sources");
    auto* chart = new Chart(visitors);
    chart->setChartType(ChartType::Bar);
    chart->setLegendVisible(false);
    chart->setMinimumSize(0, 210);
    chart->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    visitors->content().addWidget(chart);
    lower->row->addWidget(visitors, 1);

    auto* recent = new Card(lower);
    recent->setTitle("Recent orders");
    auto* table = new DataTable(recent);
    auto* model = new QStandardItemModel(table);
    model->setHorizontalHeaderLabels({"Invoice", "Customer", "Status", "Amount"});
    model->setHeaderData(3, Qt::Horizontal, QVariant(Qt::AlignRight | Qt::AlignVCenter), Qt::TextAlignmentRole);
    // Sorting uses UserRole, so amounts sort as numbers and not as text.
    const auto cell = [](const QString& text, const QVariant& sortValue) {
        auto* item = new QStandardItem(text);
        item->setData(sortValue, Qt::UserRole);
        return item;
    };
    const auto addOrder = [&](const QString& id, const QString& name, const QString& status, int amount) {
        auto* price = cell(QString("$%1.00").arg(amount), amount);
        price->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        model->appendRow({cell(id, id), cell(name, name), cell(status, status), price});
    };
    addOrder("INV-1042", "Ada Park", "Paid", 250);
    addOrder("INV-1041", "Noor Haddad", "Pending", 150);
    addOrder("INV-1040", "Sam Ortiz", "Paid", 350);
    addOrder("INV-1039", "Kit Larsen", "Refunded", 90);
    addOrder("INV-1038", "Ira Novak", "Paid", 420);
    table->setSourceModel(model);
    table->proxy().setSortRole(Qt::UserRole);
    table->setAccessibleName("Recent orders");
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->sortByColumn(0, Qt::DescendingOrder);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setFixedHeight(32);
    table->verticalHeader()->setDefaultSectionSize(38);
    table->setMinimumHeight(table->horizontalHeader()->height() + table->verticalHeader()->length()
                            + table->horizontalScrollBar()->sizeHint().height());
    for (int i = 0; i < model->rowCount(); ++i) {
        const auto index = table->proxy().mapFromSource(model->index(i, 2));
        const auto status = index.data().toString();
        auto* cell = new QWidget(table);
        cell->setAutoFillBackground(true);
        cell->setBackgroundRole(QPalette::Base);
        auto* line = new QHBoxLayout(cell);
        line->setContentsMargins(8, 0, 8, 0);
        auto* badge = new Badge(status, cell);
        badge->setVariant(status == "Paid" ? Variant::Secondary :
                          status == "Refunded" ? Variant::Destructive : Variant::Outline);
        line->addWidget(badge, 0, Qt::AlignLeft);
        table->setIndexWidget(index, cell);
    }
    recent->content().addWidget(table, 1);
    lower->row->addWidget(recent, 1);
    layout->addWidget(lower);

    const auto show = [=](int index) {
        const Range& data = ranges[index];
        for (int i = 0; i < stats.size(); ++i) {
            stats[i].value->setText(data.figures[i].value);
            stats[i].change->setText(data.figures[i].change);
            stats[i].change->setVariant(data.figures[i].change.startsWith('-') ? Variant::Destructive : Variant::Outline);
        }
        QStringList points;
        for (int i = 0; i < data.labels.size(); ++i)
            points.append(QString("%1 %2").arg(data.labels[i]).arg(data.visits[i]));
        chart->setAccessibleName("Visitors: " + points.join(", "));
        chart->setLabels(data.labels);
        (void)chart->setSeries({{"Visitors", data.visits, Role::Primary}});
    };
    QObject::connect(range, &QButtonGroup::idToggled, page, [show](int index, bool checked) {
        if (checked) show(index);
    });
    range->button(0)->setChecked(true);
    return page;
}
// [/demo:block-dashboard]

// [demo:block-team] Team members
void addMember(ItemGroup* list, QLabel* status, const QString& name, const QString& email, const QString& role) {
    auto* item = new Item(list);
    item->setProperty("address", email == "Invited" ? name : email);
    item->layout()->setContentsMargins(0, 0, 0, 0);
    const auto parts = name.split(QRegularExpression(R"([\s@.])"));
    auto* avatar = new Avatar((parts.value(0).left(1) + parts.value(1).left(1)).toUpper(), item);
    avatar->setFixedSize(36, 36);
    item->addLeading(*avatar);

    auto* details = new ResponsiveRow(320, 8, item);
    auto* person = new QVBoxLayout;
    person->setSpacing(2);
    for (const auto& text : {name, email}) {
        auto* label = new QLabel(text, details);
        label->setTextFormat(Qt::PlainText);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (person->count() == 0) {
            auto font = label->font();
            font.setWeight(QFont::Medium);
            label->setFont(font);
        } else {
            label->setForegroundRole(QPalette::PlaceholderText);
        }
        person->addWidget(label);
    }
    details->row->addLayout(person, 1);
    auto* controls = new QWidget(details);
    auto* row = new QHBoxLayout(controls);
    row->setContentsMargins(0, 0, 0, 0);
    auto* select = new Select(controls);
    select->setAccessibleName(QString("Role for %1").arg(name));
    const bool owner = role == "Owner";
    select->addItems(owner ? QStringList{"Owner"} : QStringList{"Editor", "Viewer"});
    select->setCurrentText(role);
    select->setEnabled(!owner);
    row->addWidget(select);
    auto* remove = new Button("×", controls);
    remove->setButtonSize(ButtonSize::Icon);
    remove->setVariant(Variant::Ghost);
    remove->setAccessibleName(QString("Remove %1").arg(name));
    remove->setEnabled(!owner);
    row->addWidget(remove);
    details->row->addWidget(controls, 0, Qt::AlignLeft);
    item->content().addWidget(details);
    list->addItem(*item);

    QObject::connect(select, &Select::currentTextChanged, status, [=](const QString& next) {
        status->setText(QString("%1 is now %2.").arg(name, next.toLower()));
    });
    QObject::connect(remove, &Button::clicked, item, [=] {
        status->setText(QString("%1 was removed.").arg(name));
        list->layout()->removeWidget(item);
        item->hide();
        item->deleteLater();
    });
}

QWidget* team(QWidget* parent) {
    auto* card = new Card(parent);
    card->setMaximumWidth(620);
    card->setTitle("Team members");
    card->setDescription("Invite people and choose what they can do.");

    auto* email = new Input(card);
    email->setPlaceholderText("name@example.com");
    email->setAccessibleName("Email to invite");
    email->setInputMethodHints(Qt::ImhEmailCharactersOnly);
    email->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* invite = new Button("Invite", card);
    auto* row = new QHBoxLayout;
    row->addWidget(email, 1);
    row->addWidget(invite);
    card->content().addLayout(row);

    auto* list = new ItemGroup(card);
    list->layout()->setSpacing(14);
    auto* status = new QLabel(card);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setForegroundRole(QPalette::PlaceholderText);
    status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    addMember(list, status, "Ada Park", "ada@example.com", "Owner");
    addMember(list, status, "Noor Haddad", "noor@example.com", "Editor");
    addMember(list, status, "Sam Ortiz", "sam@example.com", "Viewer");
    card->content().addWidget(list);
    card->content().addWidget(status);

    const auto send = [=] {
        const QString address = email->text().trimmed();
        bool known = false;
        for (int i = 0; i < list->count(); ++i) {
            auto* member = list->layout()->itemAt(i)->widget();
            if (member->property("address").toString().compare(address, Qt::CaseInsensitive) == 0) {
                known = true;
                break;
            }
        }
        const bool valid = isEmail(address);
        email->setInvalid(!valid || known);
        if (!valid) return status->setText("Enter an email address to invite.");
        if (known) return status->setText(QString("%1 is already on the team.").arg(address));
        addMember(list, status, address, "Invited", "Viewer");
        status->setText(QString("%1 was invited as a viewer.").arg(address));
        email->clear();
    };
    QObject::connect(invite, &Button::clicked, card, send);
    QObject::connect(email, &Input::returnPressed, card, send);
    return card;
}
// [/demo:block-team]

// [demo:block-agent-run] Agent run
QWidget* agentRun(QWidget* parent) {
    auto* card = new Card(parent);
    card->setMaximumWidth(620);

    auto* plan = new AgentPlan("Release 1.4.0", card);
    plan->setSpread(true);
    plan->addStep("Read the release notes", TraceStatus::Idle);
    plan->addStep("Update the version", TraceStatus::Running);
    plan->addStep("Publish the package", TraceStatus::Pending);
    plan->setOpen(true);
    card->content().addWidget(plan);

    auto* confirm = new Confirmation(card);
    confirm->setTitle("Allow the agent to run this?");
    confirm->setCommandPreview("npm publish --access public");
    // The prompt already states that approval is required. Let it wrap on phones.
    for (auto* label : confirm->findChildren<QLabel*>(Qt::FindDirectChildrenOnly)) {
        if (qobject_cast<Badge*>(label)) label->hide();
        else label->setWordWrap(true);
    }
    card->content().addWidget(confirm);

    auto* output = new TerminalOutput("npm publish --access public", card);
    output->hide();
    card->content().addWidget(output);
    auto* declined = new QLabel("You declined, so nothing was published.", card);
    declined->setWordWrap(true);
    declined->setForegroundRole(QPalette::PlaceholderText);
    declined->hide();
    card->content().addWidget(declined);
    auto* restart = new Button("Run again", card);
    restart->setButtonSize(ButtonSize::Sm);
    restart->setVariant(Variant::Outline);
    restart->hide();
    card->content().addWidget(restart, 0, Qt::AlignLeft);

    QObject::connect(confirm, &Confirmation::approved, card, [=] {
        confirm->hide();
        plan->setStepStatus(1, TraceStatus::Idle);
        plan->setStepStatus(2, TraceStatus::Running);
        output->setRunning(true);
        output->setOutput("npm notice Publishing to the registry");
        output->setOpen(true);
        output->show();
        QTimer::singleShot(1200, card, [=] {
            output->appendOutput("\n+ demo-package@1.4.0");
            output->setExitCode(0);
            plan->setStepStatus(2, TraceStatus::Idle);
            restart->show();
        });
    });
    QObject::connect(confirm, &Confirmation::denied, card, [=] {
        confirm->hide();
        plan->setStepStatus(1, TraceStatus::Idle);
        plan->setStepStatus(2, TraceStatus::Error);
        declined->show();
        restart->show();
    });
    QObject::connect(restart, &Button::clicked, card, [=] {
        restart->hide();
        declined->hide();
        output->hide();
        plan->setStepStatus(1, TraceStatus::Running);
        plan->setStepStatus(2, TraceStatus::Pending);
        plan->setOpen(true);
        confirm->setState(ConfirmationState::Pending);
        confirm->show();
    });
    return card;
}
// [/demo:block-agent-run]

} // namespace

QWidget* block(const QString& name, QWidget* parent) {
    if (name == "block-sign-in") return signIn(parent);
    if (name == "block-dashboard") return dashboard(parent);
    if (name == "block-team") return team(parent);
    return agentRun(parent);
}
} // namespace gallery
