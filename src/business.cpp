// SPDX-License-Identifier: MIT
#include <shadcn/business.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>
#include <shadcn/navigation.hpp>
#include <shadcn/werk_icons.hpp>

#include "focus_ring.hpp"
#include "kept_colour.hpp"

#include <QApplication>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace shadcn {
namespace {
using Stage = CrmPipeline::Stage;
using Deal = CrmPipeline::Deal;
using Folder = MailWorkspace::Folder;
using Message = MailWorkspace::Message;

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

template<class T>
qsizetype indexOf(const QList<T>& items, const QString& id) {
    const auto it = std::ranges::find(items, id, &T::id);
    return it == items.cend() ? -1 : it - items.cbegin();
}

template<class T>
bool uniqueIds(const QList<T>& items) {
    QSet<QString> ids;
    for (const auto& item : items) {
        if (item.id.trimmed().isEmpty() || ids.contains(item.id)) return false;
        ids.insert(item.id);
    }
    return true;
}

bool address(const QString& email) {
    static const QRegularExpression pattern(QStringLiteral("^[^\\s@]+@[^\\s@]+$"));
    return pattern.match(email).hasMatch();
}

QLabel* text(QWidget* parent, const QString& value = {}, int size = 13, bool bold = false) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(value);
    auto font = label->font();
    font.setPixelSize(size);
    font.setWeight(bold ? QFont::DemiBold : QFont::Normal);
    label->setFont(font);
    auto policy = label->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Ignored);
    label->setSizePolicy(policy);
    if (!bold) detail::keepColour(*label, *parent, QPalette::WindowText, [](const QWidget& owner) {
        return detail::ringColor(detail::ringTheme(owner), Role::MutedForeground);
    });
    return label;
}

Button* makeButton(QWidget* parent, const QString& caption, Variant variant, const QString& icon = {}) {
    auto* result = new Button(caption, parent);
    result->setVariant(variant);
    result->setButtonSize(caption.isEmpty() ? ButtonSize::IconSm : ButtonSize::Sm);
    if (!icon.isEmpty()) {
        result->setIcon(werkIcon(icon));
        result->setIconSize(caption.isEmpty() ? QSize(16, 16) : QSize(14, 14));
    }
    return result;
}

Button* tool(QWidget* parent, const QString& name, const QString& icon) {
    auto* result = makeButton(parent, {}, Variant::Ghost, icon);
    result->setAccessibleName(name);
    result->setToolTip(name);
    return result;
}

QVBoxLayout& inset(Card* card) {
    card->layout()->setContentsMargins(0, 15, 0, 15);
    auto& box = card->content();
    box.setContentsMargins(15, 0, 15, 0);
    box.setSpacing(12);
    return box;
}

class Surface final : public QWidget {
  public:
    using QWidget::QWidget;
    bool target = false;
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(detail::ringColor(theme, target ? Role::Accent : Role::Muted));
        p.setPen(target ? QPen(detail::ringColor(theme, Role::Primary), 2) : QPen(Qt::NoPen));
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), theme.radius(), theme.radius());
    }
};

// Native button activation, with plain, wrapping lines instead of an HTML label.
class Tile final : public QAbstractButton {
  public:
    Tile(QWidget* parent, const QString& first, const QString& second, const QString& last,
         bool mail = false, bool unread = false) : QAbstractButton(parent), dot(unread) {
        setAccessibleName(first + ", " + second + ", " + last);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        auto* box = new QVBoxLayout(this);
        const int pad = mail ? 16 : 12;
        box->setContentsMargins(pad, pad, pad, pad);
        box->setSpacing(mail ? 8 : 6);
        auto* line = shadcn::text(this, first, 14, true);
        if (dot) line->setContentsMargins(0, 0, 14, 0);
        box->addWidget(line);
        box->addWidget(shadcn::text(this, second, mail ? 15 : 12, mail));
        if (!last.isEmpty()) box->addWidget(shadcn::text(this, last, 13, !mail));
        for (auto* label : findChildren<QLabel*>()) label->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    bool selected = false;
    bool dot;
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) click();
        else QAbstractButton::keyPressEvent(event);
    }
    void paintEvent(QPaintEvent*) override {
        const auto& theme = detail::ringTheme(*this);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(detail::ringColor(theme, selected || underMouse() ? Role::Accent : Role::Card));
        const auto edge = hasFocus() ? Role::Ring : selected ? Role::Primary : Role::Border;
        p.setPen(QPen(detail::ringColor(theme, edge), hasFocus() ? 2 : 1));
        p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), theme.radius(), theme.radius());
        if (dot) {
            p.setPen(Qt::NoPen);
            p.setBrush(detail::ringColor(theme, Role::Primary));
            p.drawEllipse(QPoint(isRightToLeft() ? 20 : width() - 20, 24), 4, 4);
        }
    }
};

// Shared workspace chrome. The title bar stays in reach while the list,
// conversation and editor share a single vertical scroll surface.
class Workspace : public Card {
  public:
    Workspace(QWidget* parent, const QString& brand, const QString& primary, int sideThreshold)
        : Card(parent), threshold(sideThreshold) {
        auto* outer = new QVBoxLayout(parent);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->addWidget(this);
        setMinimumHeight(560);
        layout()->setContentsMargins(0, 1, 0, 1);
        content().setContentsMargins(1, 0, 1, 0);
        split = new QBoxLayout(QBoxLayout::LeftToRight);
        split->setSpacing(0);
        content().addLayout(split);
        rail = new Surface(this);
        nav = new QBoxLayout(QBoxLayout::TopToBottom, rail);
        nav->setSpacing(6);
        title = text(rail, brand, 19, true);
        team = text(rail, tr("Acme Studio\nTeam workspace"), 12);
        team->setContentsMargins(0, 8, 0, 14);
        nav->addWidget(title);
        nav->addWidget(team);
        nav->addStretch();
        account = new QWidget(rail);
        auto* user = new QHBoxLayout(account);
        user->setContentsMargins(0, 0, 0, 0);
        user->addWidget(new Avatar("JL", account));
        user->addWidget(text(account, tr("Jordan Lee\nWorkspace admin"), 11), 1);
        nav->addWidget(account);
        split->addWidget(rail);

        auto* main = new QVBoxLayout;
        main->setSpacing(0);
        split->addLayout(main, 1);
        auto* bar = new QHBoxLayout;
        bar->setContentsMargins(14, 12, 14, 12);
        bar->setSpacing(8);
        location = text(this, {}, 12);
        bar->addWidget(location, 1);
        search = new Input(this);
        search->setAccessibleName(tr("Search %1").arg(brand));
        search->setPlaceholderText(tr("Search…"));
        search->setClearButtonEnabled(true);
        search->addAction(werkIcon("search"), QLineEdit::LeadingPosition);
        bar->addWidget(search);
        toggle = tool(this, tr("Toggle details panel"), "panel-right");
        toggle->hide();
        bar->addWidget(toggle);
        main->addLayout(bar);
        main->addWidget(new Separator(Qt::Horizontal, this));
        scroll = new ScrollArea(this);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        main->addWidget(scroll, 1);
        auto* page = new QWidget;
        body = new QVBoxLayout(page);
        body->setSpacing(14);
        body->setAlignment(Qt::AlignTop);
        scroll->setWidget(page);
        page->setAutoFillBackground(false);
        heading = new QBoxLayout(QBoxLayout::LeftToRight);
        heading->setSpacing(10);
        auto* intro = new QVBoxLayout;
        intro->setSpacing(5);
        headline = text(page, {}, 22, true);
        summary = text(page);
        intro->addWidget(headline);
        intro->addWidget(summary);
        heading->addLayout(intro, 1);
        create = makeButton(page, primary, Variant::Default, "plus");
        heading->addWidget(create);
        body->addLayout(heading);
        status = new QWidget(page);
        auto* notice = new QHBoxLayout(status);
        notice->setContentsMargins(0, 0, 0, 0);
        feedback = text(status);
        undo = makeButton(status, tr("Undo delete"), Variant::Outline);
        undo->hide();
        auto* dismiss = tool(status, tr("Dismiss notification"), "x");
        notice->addWidget(feedback, 1);
        notice->addWidget(undo);
        notice->addWidget(dismiss);
        connect(dismiss, &Button::clicked, status, &QWidget::hide);
        status->hide();
        body->addWidget(status);

        editor = new Card(page);
        auto& fields = inset(editor);
        editTitle = text(editor, {}, 16, true);
        fields.addWidget(editTitle);
        form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setSpacing(10);
        fields.addLayout(form);
        auto* buttons = new QHBoxLayout;
        save = makeButton(editor, tr("Save"), Variant::Default);
        cancel = makeButton(editor, tr("Cancel"), Variant::Outline);
        buttons->addWidget(save);
        buttons->addWidget(cancel);
        buttons->addStretch();
        fields.addLayout(buttons);
        editor->hide();
        body->addWidget(editor);

        panes = new QBoxLayout(QBoxLayout::RightToLeft);
        panes->setSpacing(14);
        body->addLayout(panes);
        panel = new Card(page);
        auto& contents = inset(panel);
        auto* top = new QHBoxLayout;
        panelTitle = text(panel, {}, 16, true);
        closePanel = tool(panel, tr("Close details panel"), "x");
        top->addWidget(panelTitle, 1);
        top->addWidget(closePanel);
        contents.addLayout(top);
        panes->addWidget(panel, 0, Qt::AlignTop);
        panel->hide();
        listing = new QWidget(page);
        rows = new QVBoxLayout(listing);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(10);
        rows->setAlignment(Qt::AlignTop);
        panes->addWidget(listing, 1, Qt::AlignTop);
    }

    QSize sizeHint() const override { return {980, 680}; }
    Button* section(const QString& name, const QString& icon) {
        auto* item = makeButton(rail, name, Variant::Ghost, icon);
        nav->insertWidget(nav->count() - 2, item);
        sections.append(item);
        return item;
    }
    void current(int index) {
        for (int i = 0; i < sections.size(); ++i)
            sections[i]->setVariant(i == index ? Variant::Secondary : Variant::Ghost);
        location->setText(tr("Acme Studio   /   %1").arg(sections.at(index)->text()));
    }
    void field(const QString& name, QWidget* input) {
        auto* label = new Label(name, editor);
        label->setBuddy(input);
        input->setAccessibleName(name);
        form->addRow(label, input);
    }
    void editing(bool open) {
        editor->setVisible(open);
        create->setVisible(!open);
        listing->setVisible(!open);
        if (open) panel->hide();
        topOfPage();
    }
    void showNotice(const QString& value) {
        feedback->setText(value);
        status->setVisible(!value.isEmpty());
    }
    void topOfPage() { scroll->verticalScrollBar()->setValue(0); }

    void resizeEvent(QResizeEvent* event) override {
        Card::resizeEvent(event);
        const bool compact = width() < 720;
        const bool phone = width() < 530;
        split->setDirection(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        nav->setDirection(compact ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
        rail->setMinimumWidth(compact ? 0 : 160);
        rail->setMaximumWidth(compact ? QWIDGETSIZE_MAX : 160);
        const int pad = compact ? 8 : 12;
        nav->setContentsMargins(pad, pad, pad, pad);
        title->setVisible(!phone);
        team->setVisible(!compact);
        account->setVisible(!compact);
        location->setVisible(!phone);
        search->setMaximumWidth(phone ? QWIDGETSIZE_MAX : 210);
        const int gap = phone ? 12 : 20;
        body->setContentsMargins(gap, gap, gap, gap);
        heading->setDirection(phone ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        form->setRowWrapPolicy(phone ? QFormLayout::WrapAllRows : QFormLayout::WrapLongRows);
        wide = width() >= threshold;
        panes->setDirection(wide ? QBoxLayout::RightToLeft : QBoxLayout::TopToBottom);
        panel->setMinimumWidth(wide ? 240 : 0);
        panel->setMaximumWidth(wide ? 240 : QWIDGETSIZE_MAX);
    }

    Input* search;
    Button *create, *toggle, *undo, *save, *cancel, *closePanel;
    QLabel *headline, *summary, *editTitle, *panelTitle;
    Card *editor, *panel;
    QWidget* listing;
    QVBoxLayout* rows;
    bool wide = false;
  private:
    int threshold;
    QWidget *rail, *account, *status;
    QLabel *title, *team, *location, *feedback;
    QList<Button*> sections;
    QBoxLayout *split, *nav, *heading, *panes;
    QVBoxLayout* body;
    QFormLayout* form;
    ScrollArea* scroll;
};

QStringList stages() {
    return {CrmPipeline::tr("Discovery"), CrmPipeline::tr("Proposal"), CrmPipeline::tr("Won")};
}

QString amount(qint64 cents, bool formatted = true) {
    static const QLocale usd(QLocale::English, QLocale::UnitedStates);
    QString result = formatted ? "$" + usd.toString(cents / 100) : QString::number(cents / 100);
    if (cents % 100) result += QStringLiteral(".%1").arg(cents % 100, 2, 10, QChar('0'));
    return result;
}

qint64 parseAmount(const QString& value) {
    static const QRegularExpression decimal(QStringLiteral("^([0-9]+)(?:\\.([0-9]{1,2}))?$"));
    const auto match = decimal.match(value.trimmed());
    if (!match.hasMatch()) return -1;
    bool ok = false;
    const auto cents = (match.captured(1) + match.captured(2).leftJustified(2, '0')).toLongLong(&ok);
    return ok ? cents : -1;
}

bool validDeals(const QList<Deal>& deals) {
    qint64 total = 0;
    for (const auto& deal : deals) {
        if (deal.name.trimmed().isEmpty() || deal.cents < 0 || deal.cents > std::numeric_limits<qint64>::max() - total
            || deal.stage < Stage::Discovery || deal.stage > Stage::Won) return false;
        total += deal.cents;
    }
    return uniqueIds(deals);
}

QString contact(const Deal& deal) {
    return deal.person.isEmpty() ? CrmPipeline::tr("No contact assigned") : deal.person;
}
} // namespace

class CrmPipeline::View final : public Workspace {
  public:
    explicit View(CrmPipeline* parent) : Workspace(parent, tr("Relations"), tr("Add deal"), 1000), crm(parent) {
        auto* pipeline = section(tr("Pipeline"), "split-horizontal");
        auto* people = section(tr("Contacts"), "panel-right");
        connect(pipeline, &Button::clicked, this, [this] { crm->setContactsVisible(false); });
        connect(people, &Button::clicked, this, [this] { crm->setContactsVisible(true); });
        connect(search, &Input::textChanged, this, [this] { refresh(); });
        connect(create, &Button::clicked, this, [this] { edit({}); });
        connect(undo, &Button::clicked, crm, &CrmPipeline::undoDelete);

        board = new QWidget(listing);
        columns = new QBoxLayout(QBoxLayout::LeftToRight, board);
        columns->setContentsMargins(0, 0, 0, 0);
        columns->setSpacing(12);
        rows->addWidget(board);
        for (const auto& name : stages()) {
            auto* lane = new Surface(board);
            lane->setAccessibleName(tr("%1 deals").arg(name));
            lane->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            auto* box = new QVBoxLayout(lane);
            box->setContentsMargins(10, 12, 10, 12);
            box->setSpacing(10);
            auto* header = new QHBoxLayout;
            header->addWidget(text(lane, name, 13, true), 1);
            auto* count = new Badge({}, lane);
            count->setVariant(Variant::Outline);
            header->addWidget(count);
            box->addLayout(header);
            auto* stack = new QVBoxLayout;
            stack->setSpacing(10);
            box->addLayout(stack);
            auto* empty = text(lane, tr("No deals in this stage"), 12);
            empty->setAlignment(Qt::AlignCenter);
            empty->setMinimumHeight(60);
            box->addWidget(empty);
            auto* add = makeButton(lane, tr("Add to %1").arg(name), Variant::Ghost, "plus");
            connect(add, &Button::clicked, this, [this, laneStage = Stage(lanes.size())] {
                Deal draft;
                draft.stage = laneStage;
                edit(draft);
            });
            box->addWidget(add);
            box->addStretch();
            lanes.append({lane, stack, count, empty});
            columns->addWidget(lane, 1);
        }
        help = text(listing, tr("Drag cards between stages or use Alt + Left / Right. Enter opens deal details."), 12);
        rows->addWidget(help);
        noContacts = text(listing, tr("No matching contacts."));
        rows->addWidget(noContacts);
        company = new Input(editor);
        person = new Input(editor);
        email = new Input(editor);
        value = new Input(editor);
        stage = new Select(editor);
        stage->addItems(stages());
        notes = new Textarea(editor);
        notes->setTabChangesFocus(true);
        field(tr("Company"), company);
        field(tr("Contact name"), person);
        field(tr("Email"), email);
        field(tr("Value (USD)"), value);
        field(tr("Stage"), stage);
        field(tr("Notes"), notes);
        connect(company, &Input::textChanged, this, [this] { save->setEnabled(!company->text().trimmed().isEmpty()); });
        connect(save, &Button::clicked, this, [this] {
            const auto cents = parseAmount(value->text());
            const auto mail = email->text().trimmed();
            email->setInvalid(!mail.isEmpty() && !address(mail));
            value->setInvalid(cents < 0);
            if (email->isInvalid() || value->isInvalid()) {
                showNotice(email->isInvalid() ? tr("Check the email address.") : tr("Enter a non-negative USD amount, e.g. 250.50."));
                (email->isInvalid() ? email : value)->setFocus();
                return;
            }
            Deal deal{draftId.isEmpty() ? newId() : draftId, company->text().trimmed(), person->text().trimmed(),
                      mail, cents, Stage(stage->currentIndex()), notes->toPlainText()};
            if (!crm->saveDeal(deal)) showNotice(tr("Check the company and pipeline total."));
        });
        connect(cancel, &Button::clicked, this, [this] { editing(false); refresh(); });
        panel->setAccessibleName(tr("Selected deal"));
        auto& side = panel->content();
        side.addWidget(contactName = text(panel));
        side.addWidget(contactEmail = text(panel));
        contactEmail->setTextInteractionFlags(Qt::TextSelectableByMouse);
        side.addWidget(price = text(panel, {}, 17, true));
        side.addWidget(text(panel, tr("Stage"), 12));
        choice = new Select(panel);
        choice->setAccessibleName(tr("Deal stage"));
        choice->addItems(stages());
        side.addWidget(choice);
        side.addWidget(memo = text(panel));
        memo->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* modify = makeButton(panel, tr("Edit deal"), Variant::Default, "pencil");
        auto* remove = makeButton(panel, tr("Delete deal"), Variant::Outline, "trash");
        side.addWidget(modify);
        side.addWidget(remove);
        connect(choice, &Select::activated, this, [this](int index) { crm->moveDeal(chosen, Stage(index)); });
        connect(modify, &Button::clicked, this, [this] { edit(records.at(indexOf(records, chosen))); });
        connect(remove, &Button::clicked, this, [this] { crm->removeDeal(chosen); });
        connect(closePanel, &Button::clicked, this, [this] { crm->selectDeal({}); });
        refresh();
    }

    void edit(const Deal& deal) {
        draftId = deal.id;
        editTitle->setText(draftId.isEmpty() ? tr("New deal") : tr("Edit deal"));
        save->setText(draftId.isEmpty() ? tr("Create deal") : tr("Save deal"));
        company->setText(deal.name);
        save->setEnabled(!deal.name.trimmed().isEmpty());
        person->setText(deal.person);
        email->setText(deal.email);
        email->setInvalid(false);
        value->setText(amount(deal.cents, false));
        value->setInvalid(false);
        stage->setCurrentIndex(int(deal.stage));
        notes->setPlainText(deal.notes);
        editing(true);
        company->setFocus();
    }

    void rebuild() {
        for (auto* tile : cards) {
            tile->hide();
            tile->deleteLater();
        }
        cards.clear();
        for (const auto& deal : std::as_const(records)) {
            auto* tile = contacts ? new Tile(listing, contact(deal), deal.name, deal.email)
                                  : new Tile(board, deal.name, contact(deal), amount(deal.cents));
            if (contacts) rows->addWidget(tile);
            else {
                tile->setCursor(Qt::OpenHandCursor);
                tile->setAccessibleDescription(help->text());
                tile->installEventFilter(this);
                lanes.at(int(deal.stage)).stack->addWidget(tile);
            }
            connect(tile, &Tile::clicked, this, [this, id = deal.id] { crm->selectDeal(id); });
            cards.append(tile);
        }
        refresh();
    }

    void refresh() {
        current(contacts ? 1 : 0);
        headline->setText(contacts ? tr("Contacts") : tr("Your next great partnership"));
        board->setVisible(!contacts);
        help->setVisible(!contacts);
        const auto query = search->text().trimmed();
        int counts[3]{};
        total = 0;
        qint64 won = 0;
        bool any = false;
        for (qsizetype i = 0; i < records.size(); ++i) {
            const auto& deal = records.at(i);
            total += deal.cents;
            if (deal.stage == Stage::Won) won += deal.cents;
            const bool match = (deal.name + ' ' + deal.person + ' ' + deal.email).contains(query, Qt::CaseInsensitive);
            if (match) {
                ++counts[int(deal.stage)];
                any = true;
            }
            auto* tile = cards.at(i);
            tile->selected = deal.id == chosen;
            tile->setVisible(match);
            tile->update();
        }
        noContacts->setVisible(contacts && !any);
        for (int i = 0; i < lanes.size(); ++i) {
            lanes.at(i).count->setText(QString::number(counts[i]));
            lanes.at(i).empty->setVisible(!counts[i]);
        }
        summary->setText(tr("%1 opportunities · %2 pipeline value · %3 won").arg(records.size()).arg(amount(total), amount(won)));
        const auto index = indexOf(records, chosen);
        panel->setVisible(index >= 0 && editor->isHidden());
        if (index < 0) return;
        const auto& deal = records.at(index);
        panelTitle->setText(deal.name);
        contactName->setText(contact(deal));
        contactEmail->setText(deal.email);
        contactEmail->setVisible(!deal.email.isEmpty());
        price->setText(amount(deal.cents));
        choice->setCurrentIndex(int(deal.stage));
        memo->setText(deal.notes.isEmpty() ? tr("No notes yet.") : deal.notes);
    }

    void resizeEvent(QResizeEvent* event) override {
        Workspace::resizeEvent(event);
        const bool stack = width() < 600;
        columns->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        for (int i = 0; i < lanes.size(); ++i) {
            lanes.at(i).surface->setMinimumHeight(stack ? 0 : 345);
            columns->setStretch(i, stack ? 0 : 1);
        }
    }

    // Keep drag ownership inside this board. Qt's implicit mouse grab also
    // handles synthesized touch presses, without a blocking native drag loop.
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* tile = static_cast<Tile*>(watched);
        const auto i = cards.indexOf(tile);
        if (i < 0) return false;
        const auto& deal = records.at(i);
        if (event->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->modifiers() == Qt::AltModifier && (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right)) {
                const int delta = (key->key() == Qt::Key_Right) != isRightToLeft() ? 1 : -1;
                crm->moveDeal(deal.id, Stage(int(deal.stage) + delta));
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            origin = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
        } else if (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const auto pos = mouse->globalPosition().toPoint();
            const bool release = event->type() == QEvent::MouseButtonRelease;
            if (!dragging && (release || !tile->isDown() || (pos - origin).manhattanLength() < QApplication::startDragDistance())) return false;
            dragging = !release;
            tile->setCursor(release ? Qt::OpenHandCursor : Qt::ClosedHandCursor);
            int target = -1;
            for (int j = 0; j < lanes.size(); ++j) {
                auto* lane = lanes.at(j).surface;
                if (lane->rect().contains(lane->mapFromGlobal(pos))) target = j;
                lane->target = !release && j == target;
                lane->update();
            }
            if (release) {
                tile->setDown(false);
                if (target >= 0) crm->moveDeal(deal.id, Stage(target));
            }
            return true;
        }
        return false;
    }

    CrmPipeline* crm;
    QList<Deal> records;
    QString chosen, draftId;
    Deal deleted;
    qint64 total = 0;
    bool contacts = false;
    struct Lane { Surface* surface; QVBoxLayout* stack; Badge* count; QLabel* empty; };
    QList<Lane> lanes;
    QList<Tile*> cards;
    QWidget* board;
    QBoxLayout* columns;
    QLabel *help, *noContacts, *contactName, *contactEmail, *price, *memo;
    Input *company, *person, *email, *value;
    Select *stage, *choice;
    Textarea* notes;
    QPoint origin;
    bool dragging = false;
};

CrmPipeline::CrmPipeline(QWidget* parent) : QWidget(parent), view_(new View(this)) { setAccessibleName(tr("CRM pipeline")); }
QList<Deal> CrmPipeline::deals() const { return view_->records; }
qint64 CrmPipeline::totalCents() const { return view_->total; }
QString CrmPipeline::selectedId() const { return view_->chosen; }
void CrmPipeline::setSearch(const QString& query) { view_->search->setText(query); }
void CrmPipeline::setContactsVisible(bool visible) {
    if (visible == view_->contacts) return;
    view_->contacts = visible;
    view_->editing(false);
    view_->rebuild();
}

bool CrmPipeline::setDeals(const QList<Deal>& deals) {
    if (!validDeals(deals)) return false;
    if (deals == view_->records) return true;
    view_->records = deals;
    view_->chosen.clear();
    view_->deleted = {};
    view_->undo->hide();
    view_->showNotice({});
    view_->editing(false);
    view_->rebuild();
    emit dealsChanged();
    return true;
}

bool CrmPipeline::saveDeal(const Deal& deal) {
    auto items = view_->records;
    const auto i = indexOf(items, deal.id);
    if (i < 0) items.append(deal);
    else items[i] = deal;
    if (!validDeals(items)) return false;
    view_->records = items;
    view_->chosen = deal.id;
    if (view_->deleted.id == deal.id) {
        view_->deleted = {};
        view_->undo->hide();
    }
    view_->showNotice((i < 0 ? tr("%1 created") : tr("%1 updated")).arg(deal.name));
    view_->editing(false);
    view_->rebuild();
    emit dealsChanged();
    return true;
}

bool CrmPipeline::selectDeal(const QString& id) {
    if (!id.isEmpty() && indexOf(view_->records, id) < 0) return false;
    view_->chosen = id;
    view_->editing(false);
    view_->refresh();
    return true;
}

bool CrmPipeline::moveDeal(const QString& id, Stage stage) {
    const auto i = indexOf(view_->records, id);
    if (i < 0 || stage < Stage::Discovery || stage > Stage::Won || view_->records.at(i).stage == stage) return false;
    auto& deal = view_->records[i];
    deal.stage = stage;
    if (!view_->contacts) {
        auto* tile = view_->cards.at(i);
        const bool focus = tile->hasFocus();
        view_->lanes.at(int(stage)).stack->addWidget(tile);
        if (focus) tile->setFocus();
    }
    view_->showNotice(tr("%1 moved to %2").arg(deal.name, stages().at(int(stage))));
    view_->refresh();
    const auto movedId = deal.id;
    emit dealMoved(movedId, stage);
    emit dealsChanged();
    return true;
}

bool CrmPipeline::removeDeal(const QString& id) {
    const auto i = indexOf(view_->records, id);
    if (i < 0) return false;
    view_->deleted = view_->records.takeAt(i);
    if (view_->chosen == view_->deleted.id) view_->chosen.clear();
    view_->editing(false);
    view_->showNotice(tr("%1 deleted").arg(view_->deleted.name));
    view_->undo->show();
    view_->rebuild();
    emit dealsChanged();
    return true;
}

bool CrmPipeline::undoDelete() {
    const Deal deal = view_->deleted;
    if (deal.id.isEmpty() || !saveDeal(deal)) return false;
    view_->showNotice(tr("%1 restored").arg(deal.name));
    return true;
}

namespace {
QString threadKey(const Message& message) {
    return message.threadId.isEmpty() ? message.id : message.threadId;
}

QString correspondent(const Message& message) {
    if (message.folder == Folder::Sent) return MailWorkspace::tr("To %1").arg(message.email);
    return message.name.isEmpty() ? message.email : message.name;
}
} // namespace

class MailWorkspace::View final : public Workspace {
  public:
    explicit View(MailWorkspace* parent) : Workspace(parent, tr("Postbox"), tr("Compose"), 760), mail(parent) {
        auto* inbox = section(tr("Inbox"), "folder-open");
        auto* sent = section(tr("Sent"), "arrow-up");
        auto* archive = section(tr("Archive"), "archive");
        connect(inbox, &Button::clicked, this, [this] { mail->setFolder(Folder::Inbox); });
        connect(sent, &Button::clicked, this, [this] { mail->setFolder(Folder::Sent); });
        connect(archive, &Button::clicked, this, [this] { mail->setFolder(Folder::Archive); });
        connect(search, &Input::textChanged, this, [this] { refresh(); });
        connect(create, &Button::clicked, mail, &MailWorkspace::compose);
        toggle->show();
        connect(toggle, &Button::clicked, this, [this] {
            if (!panel->isHidden()) mail->selectMessage({});
            else for (const auto& message : std::as_const(records)) {
                if (matches(message)) { mail->selectMessage(message.id); break; }
            }
        });
        connect(closePanel, &Button::clicked, this, [this] { mail->selectMessage({}); });
        recipient = new Input(editor);
        subject = new Input(editor);
        bodyText = new Textarea(editor);
        bodyText->setMinimumHeight(160);
        bodyText->setTabChangesFocus(true);
        field(tr("To"), recipient);
        field(tr("Subject"), subject);
        field(tr("Message"), bodyText);
        editor->content().addWidget(text(editor, tr("Local mailbox only. No email will be delivered."), 12));
        auto validate = [this] {
            save->setEnabled(address(recipient->text().trimmed()) && !subject->text().trimmed().isEmpty()
                             && !bodyText->toPlainText().trimmed().isEmpty());
        };
        connect(recipient, &Input::textChanged, this, validate);
        connect(subject, &Input::textChanged, this, validate);
        connect(bodyText, &Textarea::textChanged, this, validate);
        connect(save, &Button::clicked, this, [this] { submit(); });
        connect(cancel, &Button::clicked, this, [this] { editing(false); refresh(); });
        panelTitle->setText(tr("Message"));
        auto& side = panel->content();
        side.addWidget(senderName = text(panel));
        side.addWidget(topic = text(panel, {}, 17, true));
        side.addWidget(messageBody = text(panel));
        messageBody->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* respond = makeButton(panel, tr("Reply"), Variant::Outline, "pencil");
        mark = makeButton(panel, tr("Mark as read"), Variant::Ghost);
        file = makeButton(panel, tr("Archive"), Variant::Ghost, "archive");
        modify = makeButton(panel, tr("Edit message"), Variant::Ghost, "pencil");
        for (auto* item : {respond, mark, file, modify}) side.addWidget(item);
        connect(respond, &Button::clicked, this, [this] { mail->reply(chosen); });
        connect(mark, &Button::clicked, this, [this] {
            const auto i = indexOf(records, chosen);
            if (i >= 0) mail->setUnread(chosen, !records.at(i).unread);
        });
        connect(file, &Button::clicked, this, [this] { mail->setArchived(chosen, folder == Folder::Inbox); });
        connect(modify, &Button::clicked, this, [this] { composeMessage(&records.at(indexOf(records, chosen)), true); });
        side.addWidget(history = text(panel));
        history->setTextInteractionFlags(Qt::TextSelectableByMouse);
        refresh();
    }

    bool matches(const Message& message) const {
        if (message.folder != folder) return false;
        const auto query = search->text().trimmed();
        return message.name.contains(query, Qt::CaseInsensitive) || message.email.contains(query, Qt::CaseInsensitive)
            || message.subject.contains(query, Qt::CaseInsensitive) || message.body.contains(query, Qt::CaseInsensitive);
    }

    void refresh() {
        current(int(folder));
        headline->setText(folder == Folder::Inbox ? tr("Inbox") : folder == Folder::Sent ? tr("Sent messages") : tr("Archive"));
        while (auto* item = rows->takeAt(0)) {
            item->widget()->hide();
            item->widget()->deleteLater();
            delete item;
        }
        unread = 0;
        const Message* selected = nullptr;
        for (const auto& message : std::as_const(records)) {
            if (message.unread && message.folder == Folder::Inbox) ++unread;
            if (!matches(message)) continue;
            auto preview = message.body.simplified();
            if (preview.size() > 130) preview = preview.left(129) + tr("…");
            auto* row = new Tile(listing, correspondent(message), message.subject, preview, true, message.unread);
            row->selected = chosen == message.id;
            if (row->selected) selected = &message;
            if (message.unread) row->setAccessibleDescription(tr("Unread"));
            connect(row, &Tile::clicked, this, [this, id = message.id] { mail->selectMessage(id); });
            rows->addWidget(row);
        }
        summary->setText(tr("%1 unread messages").arg(unread));
        toggle->setEnabled(rows->count() > 0 && editor->isHidden());
        if (!rows->count()) rows->addWidget(text(listing, !search->text().isEmpty() ? tr("No matching messages.")
            : folder == Folder::Sent ? tr("No sent messages. Compose your first message.") : tr("No messages here.")));
        if (!selected) chosen.clear();
        panel->setVisible(selected && editor->isHidden() && (!previewOnly || wide));
        if (!selected) return;
        const bool outgoing = folder == Folder::Sent;
        senderName->setText(correspondent(*selected) + (outgoing ? QString{} : "\n" + selected->email));
        topic->setText(selected->subject);
        messageBody->setText(selected->body);
        mark->setVisible(!outgoing);
        mark->setText(selected->unread ? tr("Mark as read") : tr("Mark as unread"));
        file->setVisible(!outgoing);
        file->setText(folder == Folder::Archive ? tr("Move to Inbox") : tr("Archive"));
        modify->setVisible(outgoing);
        QStringList previous;
        for (const auto& other : std::as_const(records)) {
            if (other.id != chosen && threadKey(other) == threadKey(*selected))
                previous << correspondent(other) + "\n" + other.subject + "\n" + other.body;
        }
        history->setVisible(!previous.isEmpty());
        history->setText(tr("In this conversation\n\n") + previous.join("\n\n"));
    }

    void resizeEvent(QResizeEvent* event) override {
        Workspace::resizeEvent(event);
        if (previewOnly) panel->setVisible(wide && !chosen.isEmpty() && editor->isHidden());
    }

    void composeMessage(const Message* source, bool modifyCopy) {
        editingId = modifyCopy ? source->id : QString{};
        thread = source ? threadKey(*source) : QString{};
        editTitle->setText(modifyCopy ? tr("Edit sent message") : source ? tr("Reply") : tr("New message"));
        save->setText(modifyCopy ? tr("Save changes") : tr("Send"));
        save->setIcon(werkIcon(modifyCopy ? "check" : "arrow-up"));
        save->setIconSize({14, 14});
        save->setEnabled(false);
        recipient->setText(source ? source->email : QString{});
        QString title = source ? source->subject : QString{};
        if (source && !modifyCopy && !title.startsWith("Re:", Qt::CaseInsensitive)) title.prepend("Re: ");
        subject->setText(title);
        bodyText->setPlainText(modifyCopy ? source->body : QString{});
        editing(true);
        toggle->setEnabled(false);
        if (source) bodyText->setFocus();
        else recipient->setFocus();
    }

    void submit() {
        const auto to = recipient->text().trimmed();
        const bool edit = !editingId.isEmpty();
        Message message{edit ? editingId : newId(), to, to, subject->text().trimmed(), bodyText->toPlainText(),
                        false, Folder::Sent, thread};
        if (edit) records[indexOf(records, editingId)] = message;
        else records.prepend(message);
        folder = Folder::Sent;
        chosen = message.id;
        previewOnly = false;
        const QSignalBlocker blocked(search);
        search->clear();
        editing(false);
        showNotice(edit ? tr("Local copy updated.") : tr("Added to Sent. No email was delivered."));
        refresh();
        emit mail->messagesChanged();
        if (!edit) emit mail->messageAddedToSent(message.id);
    }

    MailWorkspace* mail;
    QList<Message> records;
    Folder folder = Folder::Inbox;
    int unread = 0;
    bool previewOnly = false;
    QString chosen, editingId, thread;
    Input *recipient, *subject;
    Textarea* bodyText;
    QLabel *senderName, *topic, *messageBody, *history;
    Button *mark, *file, *modify;
};

MailWorkspace::MailWorkspace(QWidget* parent) : QWidget(parent), view_(new View(this)) { setAccessibleName(tr("Mail workspace")); }
QList<Message> MailWorkspace::messages() const { return view_->records; }
int MailWorkspace::unreadCount() const { return view_->unread; }
QString MailWorkspace::selectedId() const { return view_->chosen; }
Folder MailWorkspace::folder() const { return view_->folder; }
void MailWorkspace::setSearch(const QString& query) { view_->search->setText(query); }
void MailWorkspace::compose() { view_->composeMessage(nullptr, false); }

bool MailWorkspace::setMessages(const QList<Message>& messages) {
    if (!uniqueIds(messages)) return false;
    for (const auto& message : messages)
        if (message.folder < Folder::Inbox || message.folder > Folder::Archive) return false;
    if (messages == view_->records) return true;
    view_->records = messages;
    view_->chosen.clear();
    for (const auto& message : messages) {
        if (view_->matches(message)) { view_->chosen = message.id; break; }
    }
    view_->previewOnly = true;
    view_->editing(false);
    view_->showNotice({});
    view_->refresh();
    emit messagesChanged();
    return true;
}

void MailWorkspace::setFolder(Folder folder) {
    if (folder < Folder::Inbox || folder > Folder::Archive) return;
    view_->folder = folder;
    view_->chosen.clear();
    view_->editing(false);
    view_->refresh();
}

bool MailWorkspace::selectMessage(const QString& id) {
    const auto i = indexOf(view_->records, id);
    if (!id.isEmpty() && i < 0) return false;
    view_->chosen = id;
    view_->previewOnly = false;
    view_->editing(false);
    if (i >= 0) {
        const auto& message = view_->records.at(i);
        view_->folder = message.folder;
        if (!view_->matches(message)) {
            const QSignalBlocker blocked(view_->search);
            view_->search->clear();
        }
        if (message.unread) return setUnread(id, false);
    }
    view_->refresh();
    return true;
}

bool MailWorkspace::setUnread(const QString& id, bool unread) {
    const auto i = indexOf(view_->records, id);
    if (i < 0 || view_->records.at(i).folder == Folder::Sent) return false;
    view_->records[i].unread = unread;
    view_->refresh();
    emit messagesChanged();
    return true;
}

bool MailWorkspace::setArchived(const QString& id, bool archived) {
    const auto i = indexOf(view_->records, id);
    if (i < 0 || view_->records.at(i).folder == Folder::Sent) return false;
    view_->records[i].folder = archived ? Folder::Archive : Folder::Inbox;
    view_->showNotice(archived ? tr("Message archived") : tr("Message moved to Inbox"));
    view_->refresh();
    emit messagesChanged();
    return true;
}

bool MailWorkspace::reply(const QString& id) {
    const auto i = indexOf(view_->records, id);
    if (i < 0) return false;
    view_->composeMessage(&view_->records.at(i), false);
    return true;
}

} // namespace shadcn
