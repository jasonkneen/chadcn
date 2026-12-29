// SPDX-License-Identifier: MIT
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>

#include <QPainter>

namespace gallery {
namespace {
using namespace shadcn;

class ReadyBadge final : public Badge {
public:
    explicit ReadyBadge(QWidget* parent) : Badge(QChar(0x2003) + tr("Ready"), parent) {
        setVariant(Variant::Secondary);
        setAccessibleName(tr("Ready"));
    }
protected:
    void paintEvent(QPaintEvent* event) override {
        Badge::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(QColor("#16a34a"));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRectF(8, (height() - 7) / 2., 7, 7));
    }
};

QWidget* controls(QWidget* parent) {
    auto* card = new Card(parent);
    card->layout()->setContentsMargins(15, 15, 15, 15);
    auto& stack = card->content();
    stack.setContentsMargins(0, 0, 0, 0);
    stack.setSpacing(12);
    auto row = [&stack] {
        auto* layout = new QHBoxLayout;
        layout->setSpacing(8);
        stack.addLayout(layout);
        return layout;
    };
    auto label = [card](const QString& text, int pixels = 13, QFont::Weight weight = QFont::Normal) {
        auto* line = new QLabel(text, card);
        line->setTextFormat(Qt::PlainText);
        auto font = line->font();
        font.setPixelSize(pixels);
        font.setWeight(weight);
        line->setFont(font);
        return line;
    };
    auto* header = row();
    header->addWidget(label(QObject::tr("Run settings"), 14, QFont::DemiBold));
    header->addStretch();
    header->addWidget(new ReadyBadge(card));
    auto* result = label(QObject::tr("Choose settings, then preview the run."), 12);
    result->setWordWrap(true);
    result->setMinimumHeight(18);
    result->setForegroundRole(QPalette::PlaceholderText);
    result->setAccessibleName(QObject::tr("Last interaction"));

    auto field = [&](const QString& name, SettingsSelect* picker) {
        picker->setAccessibleName(name);
        picker->setVariant(Variant::Outline);
        auto* line = row();
        line->addWidget(label(name));
        line->addStretch();
        line->addWidget(picker);
    };
    auto* target = new SearchSelect(card);
    target->setSearchPlaceholder(QObject::tr("Filter workspaces…"));
    target->setPopupAlign(PopupAlign::End);
    target->setGroups({
        {QObject::tr("Recent"), {{"local", "Local", {}, "On this computer"},
                                 {"docs", "Documentation", {}, "Writer’s sandbox"}}},
        {QObject::tr("Shared"), {{"design", "Design", {}, "Component library"},
                                 {"demo", "Demo", {}, "Gallery examples"}}}
    });
    target->setValue("local");
    field(QObject::tr("Workspace"), target);
    QObject::connect(target, &SearchSelect::activated, result, [=] {
        result->setText(QObject::tr("Workspace: %1").arg(target->currentLabel()));
    });

    auto* access = new SettingsSelect(card);
    access->setPopupAlign(PopupAlign::Start);
    access->setOptions({{"read", "Read only", {}, "View files without editing"},
                        {"ask", "Ask to edit", {}, "Confirm each change"}});
    access->setGroups({{"Advanced", {{"all", "Full access", {}, "No confirmation before editing"}}}});
    access->setValue("read");
    field(QObject::tr("Access"), access);
    QObject::connect(access, &SettingsSelect::activated, result, [=] {
        result->setText(QObject::tr("Access: %1").arg(access->currentLabel()));
    });

    auto* mode = new ChipSelect(card);
    mode->setAccessibleName(QObject::tr("Mode"));
    mode->setVariant(Variant::Secondary);
    mode->setOptions({{"draft", "Draft", {}, "Prepare changes"}, {"review", "Review", {}, "Check changes"}});
    mode->setValue("draft");
    auto* hint = new InfoHint(QObject::tr("Draft prepares changes. Review checks them."), card);
    hint->setLabel(QObject::tr("About mode"));
    auto* cost = new CostTag(0.084, card);
    cost->setSubscription(true);
    cost->setHint(QObject::tr("Estimated cost, included in the plan. Click for a breakdown."));
    cost->setVariant(Variant::Secondary);
    cost->setIcon({});
    cost->setText(QObject::tr("%1 · Plan").arg(cost->text()));
    QObject::connect(cost, &CostTag::clicked, result, [=] {
        result->setText(QObject::tr("Estimated: $0.03 input + $0.05 output. Included in the plan."));
    });
    QObject::connect(mode, &ChipSelect::activated, result, [=] {
        result->setText(QObject::tr("Mode: %1").arg(mode->currentLabel()));
    });
    auto* toolbar = row();
    toolbar->addWidget(mode);
    toolbar->addWidget(hint);
    toolbar->addStretch();
    toolbar->addWidget(cost);

    auto* link = new LinkChip(QUrl("#werk-controls"), QObject::tr("Run settings"), card);
    auto* copy = new CopyButton(link->url().toString(), card);
    copy->setLabel(QObject::tr("Copy link"));
    copy->setButtonSize(ButtonSize::Xs);
    copy->setText(QObject::tr("Copy link"));
    QObject::connect(link, &LinkChip::activated, result, [=](const QUrl& url) {
        result->setText(QObject::tr("Requested: %1").arg(url.toString()));
    });
    QObject::connect(copy, &CopyButton::copiedChanged, copy, [copy](bool copied) {
        copy->setText(copied ? QObject::tr("Copied") : QObject::tr("Copy link"));
    });
    QObject::connect(copy, &CopyButton::copied, result, [=] { result->setText(QObject::tr("Link copied.")); });
    auto* links = row();
    links->addWidget(link);
    links->addWidget(copy);
    links->addStretch();
    stack.addWidget(result);

    auto* run = new SplitMenu(QObject::tr("Preview"), card);
    run->setItems({{"Preview once", "Use these settings just this time"},
                   {"Show settings", "Inspect the current choices"}});
    const auto summary = [=] {
        return QStringList{target->currentLabel(), access->currentLabel(), mode->currentLabel()}.join(" · ");
    };
    QObject::connect(run, &SplitMenu::primaryTriggered, result, [=] {
        result->setText(QObject::tr("Preview: %1").arg(summary()));
    });
    QObject::connect(run, &SplitMenu::itemTriggered, result, [=](int index) {
        result->setText(index == 0 ? QObject::tr("One-time preview: %1").arg(summary()) : summary());
    });
    auto* footer = row();
    footer->addWidget(new KeyHint("↓", QObject::tr("Options"), card));
    footer->addStretch();
    footer->addWidget(run);
    return card;
}

void notices(QVBoxLayout& layout, QWidget* parent) {
    auto* saved = new Notice(QObject::tr("Draft saved · 2 files"), parent);
    saved->setTone(NoticeTone::Done);
    saved->setDuration(12000);
    layout.addWidget(saved);

    auto* pending = new Notice(parent);
    auto resetCheck = [pending] {
        pending->setTitle(QObject::tr("Checking the draft"));
        pending->setTone(NoticeTone::Busy);
        pending->setLines({QObject::tr("Waiting for a decision on two changes.")});
        pending->setActions({{"Approve", Variant::Default}, {"Cancel", Variant::Ghost}});
    };
    resetCheck();
    QObject::connect(pending, &Notice::actionTriggered, pending, [=](int action) {
        pending->setTone(action == 0 ? NoticeTone::Done : NoticeTone::Info);
        pending->setTitle(action == 0 ? QObject::tr("Draft approved") : QObject::tr("Check cancelled"));
        pending->setLines({});
        pending->setActions({});
    });
    layout.addWidget(pending);

    auto* conflict = new Notice(QObject::tr("Two files need attention"), parent);
    conflict->setTone(NoticeTone::Warning);
    conflict->setConflicts({"notes/brief.md", "notes/outline.md"});
    conflict->setLines({QObject::tr("Both copies changed. Review each version before merging.")});
    conflict->setActions({{"Review", Variant::Default,
                           {{"Compare", "Show the conflict details"}, {"Defer", "Hide until replay"}}},
                          {"Skip", Variant::Ghost}});
    QObject::connect(conflict, &Notice::actionTriggered, conflict, [=](int action) {
        if (action == 1) conflict->dismiss();
        else conflict->setDetailsExpanded(true);
    });
    QObject::connect(conflict, &Notice::menuItemTriggered, conflict, [=](int, int item) {
        if (item == 0) conflict->setDetailsExpanded(true);
        else conflict->dismiss();
    });
    layout.addWidget(conflict);

    auto* replay = new Button(QObject::tr("Replay notices"), parent);
    replay->setIcon(werkIcon("retry"));
    replay->setVariant(Variant::Outline);
    replay->setButtonSize(ButtonSize::Sm);
    layout.addWidget(replay, 0, Qt::AlignLeading);
    QObject::connect(replay, &Button::clicked, parent, [=] {
        resetCheck();
        conflict->setDetailsExpanded(false);
        saved->restartCountdown();
        saved->show();
        pending->show();
        conflict->show();
    });
}
} // namespace

QWidget* werkControls(const QString& name, QWidget* parent) {
    if (name != QStringLiteral("werk-notices")) return controls(parent);
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    notices(*layout, page);
    return page;
}

} // namespace gallery
