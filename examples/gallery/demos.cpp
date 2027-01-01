// SPDX-License-Identifier: MIT
#include "demos.hpp"
#include "host.hpp"
#include <QApplication>
#include <QFile>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QLabel>
#include <QMap>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
#include <QRhiWidget>
#include <shadcn/gpu.hpp>
#endif
#include <QStandardItemModel>
#include <QUrl>
#include <QVBoxLayout>
#include <array>
#include <functional>
#ifdef SHADCN_GALLERY_MEDIA
#include <shadcn/media.hpp>
#endif
#include <shadcn/shadcn.hpp>

namespace gallery {
using namespace shadcn;

QWidget* werkControls(const QString&, QWidget*);
QWidget* werkLayout(const QString&, QWidget*);
QWidget* werkSearch(const QString&, QWidget*);
QWidget* werkFiles(const QString&, QWidget*);
QWidget* werkEditor(const QString&, QWidget*);
QWidget* werkChanges(const QString&, QWidget*);
QWidget* werkComposer(const QString&, QWidget*);
QWidget* werkConversation(const QString&, QWidget*);
QWidget* werkTools(const QString&, QWidget*);
QWidget* werkTasks(const QString&, QWidget*);

namespace {
using DemoFactory = QWidget* (*)(const QString&, QWidget*);
const QMap<QString, DemoFactory> werkDemos{
    {"werk-controls", werkControls}, {"werk-notices", werkControls},
    {"werk-shell", werkLayout}, {"werk-settings", werkLayout}, {"werk-mobile", werkLayout},
    {"werk-find", werkSearch}, {"werk-quick-open", werkSearch}, {"werk-content-search", werkSearch},
    {"werk-panes", werkFiles}, {"werk-files", werkFiles}, {"werk-image-viewer", werkFiles},
    {"werk-editor", werkEditor}, {"werk-comments", werkEditor}, {"werk-review-thread", werkEditor},
    {"werk-diff", werkChanges}, {"werk-git", werkChanges}, {"werk-conflicts", werkChanges},
    {"werk-composer", werkComposer}, {"werk-models", werkComposer}, {"werk-voice", werkComposer},
    {"werk-conversation", werkConversation}, {"werk-activity", werkConversation},
    {"werk-usage", werkConversation}, {"werk-terminal", werkTools}, {"werk-keyboard", werkTools},
    {"werk-tools", werkTools}, {"werk-board", werkTasks}, {"werk-schedule", werkTasks},
    {"werk-onboarding", werkTasks},
};

// Web previews fill the grid column, up to the individual example's maximum.
// The host uses the same width rules as the controls instead of centering a
// minimum-size widget between two stretches (which compressed tab strips).
class WerkCanvas final : public QWidget {
public:
    WerkCanvas(const QString& name, DemoFactory create, QWidget* parent)
        : QWidget(parent) {
        content_ = create(name, this);
        static const QMap<QString, int> caps{
            {"werk-controls", 470}, {"werk-notices", 470}, {"werk-quick-open", 470},
            {"werk-shell", 660}, {"werk-settings", 840}, {"werk-mobile", 420},
            {"werk-editor", 650}, {"werk-comments", 650}, {"werk-review-thread", 650},
            {"werk-composer", 540}, {"werk-models", 540}, {"werk-voice", 540},
            {"werk-conversation", 640}, {"werk-activity", 640}, {"werk-usage", 640},
        };
        content_->setMaximumWidth(caps.value(name, 812));
        content_->installEventFilter(this);
        setObjectName(name);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    }
    QSize minimumSizeHint() const override { return {1, 1}; }
    QSize sizeHint() const override { return {868, heightForWidth(868)}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override {
        const int pad = padding(w);
        return std::max(318, contentHeight(w) + 2 * pad);
    }
protected:
    void resizeEvent(QResizeEvent*) override { arrange(); }
    bool eventFilter(QObject* target, QEvent* event) override {
        if (target == content_ && event->type() == QEvent::LayoutRequest)
            QCoreApplication::postEvent(this, new QEvent(QEvent::LayoutRequest));
        return QWidget::eventFilter(target, event);
    }
    bool event(QEvent* event) override {
        const bool handled = QWidget::event(event);
        if (content_ && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show)) {
            arrange();
            updateGeometry();
        }
        return handled;
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), palette().window());
        if (const auto* style = qobject_cast<const Style*>(QApplication::style())) {
            const auto c = style->theme().color(Role::Muted);
            p.fillRect(rect(), QColor::fromRgbF(float(c.r), float(c.g), float(c.b), .4f));
        }
    }
private:
    static int padding(int w) { return w < 470 ? 10 : std::min(28, qRound((w + 292) * .024)); }
    int contentWidth(int w) const {
        return std::clamp(w - 2 * padding(w), 1, content_->maximumWidth());
    }
    int contentHeight(int w) const {
        const int preferred = content_->hasHeightForWidth() ? content_->heightForWidth(contentWidth(w)) : content_->sizeHint().height();
        return std::max({preferred, content_->minimumSizeHint().height(), content_->minimumHeight()});
    }
    void arrange() {
        const int w = contentWidth(width());
        const int h = contentHeight(width());
        content_->setGeometry((width() - w) / 2, std::max(0, (height() - h) / 2), w, h);
    }
    QWidget* content_ = nullptr;
};
} // namespace

QStringList components() {
    QStringList names{"alert-dialog",  "badge",        "button",     "card",         "checkbox",
                      "dialog",        "drawer",       "hover-card", "input",        "label",
                      "popover",       "progress",     "separator",  "sheet",        "skeleton",
                      "switch",        "tooltip",      "alert",      "aspect-ratio", "avatar",
                      "breadcrumb",    "button-group", "empty",      "input-group",  "item",
                      "kbd",           "radio-group",  "slider",     "spinner",      "textarea",
                      "toggle",        "toggle-group", "calendar",   "chart",        "combobox",
                      "command",       "date-picker",  "field",      "form",         "input-otp",
                      "native-select", "select",       "table",      "data-table",
                      "accordion", "collapsible", "tabs", "scroll-area", "resizable",
                      "sidebar", "navigation-menu", "menubar", "dropdown-menu", "context-menu",
                      "carousel", "pagination", "direction", "toast", "sonner", "attachment",
                      "bubble", "message", "message-scroller", "questionnaire", "marker", "button-ripple",
                      "heatmap", "list-view", "tree-view", "prose",
                      "shimmer", "code-block", "trace",
                      "ai-chain-of-thought", "ai-chat", "ai-checkpoint", "ai-confirmation",
                      "ai-context", "ai-file-tree", "ai-inline-citation", "ai-message",
                      "ai-message-queue", "ai-model-selector", "ai-plan", "ai-prompt-input", "ai-queue",
                      "ai-reasoning", "ai-sources", "ai-stack-trace", "ai-subagent",
                      "ai-suggestion", "ai-task", "ai-terminal", "ai-test-results", "ai-tool",
                      "scroll-fade", "typography",
                      "ai-artifact", "ai-audio-player", "ai-canvas", "ai-commit",
                      "ai-environment-variables", "ai-image", "ai-jsx-preview", "ai-mic-selector",
                      "ai-agent", "ai-open-in-chat", "ai-package-info", "ai-persona", "ai-sandbox",
                      "ai-schema-display", "ai-snippet", "ai-speech-input", "ai-transcription",
                      "ai-voice-selector", "ai-web-preview", "themes",
                      "block-agent-run", "block-dashboard", "block-sign-in", "block-team"};
    names.append(werkDemos.keys());
    names.sort();
#ifdef SHADCN_GALLERY_MEDIA
    // The player is an optional component, so it only joins the gallery when the media
    // library is part of the build.
    names.append(QStringLiteral("video-player"));
#endif
    return names;
}
namespace {
/// A Lucide icon in the colour of the text beside it.
class LineIcon final : public QIconEngine {
  public:
    explicit LineIcon(std::function<void(QPainter&)> mark) : mark_(std::move(mark)) {}
    QIconEngine* clone() const override { return new LineIcon(mark_); }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode, QIcon::State) override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(rect.topLeft());
        painter->scale(rect.width() / 24.0, rect.height() / 24.0);
        painter->setPen(QPen(painter->pen().color(), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        mark_(*painter);
        painter->restore();
    }

  private:
    std::function<void(QPainter&)> mark_;
};
QIcon circleIcon(std::function<void(QPainter&)> mark) {
    return QIcon(new LineIcon([mark = std::move(mark)](QPainter& p) {
        p.drawEllipse(QPointF(12, 12), 10, 10);
        mark(p);
    }));
}

#ifdef SHADCN_GALLERY_MEDIA
/// Where the sample the gallery plays comes from.
///
/// The browser resolves the name against the page that loaded the gallery, so the live
/// preview needs nothing but the file beside the WebAssembly build. A native build reads
/// the committed asset directly, and says so rather than failing when it is absent.
#ifdef Q_OS_WASM
QUrl mediaSample() { return QUrl(QStringLiteral("shadow-sample.mp4")); }
#elif defined(SHADCN_GALLERY_MEDIA_ASSET)
QUrl mediaSample() {
    const auto bundled = QCoreApplication::applicationDirPath() + "/../Resources/shadow-sample.mp4";
    if (QFile::exists(bundled)) return QUrl::fromLocalFile(bundled);
    const QFile sample(QStringLiteral(SHADCN_GALLERY_MEDIA_ASSET));
    return sample.exists() ? QUrl::fromLocalFile(sample.fileName()) : QUrl();
}
#else
QUrl mediaSample() { return {}; }
#endif
#endif

/// The player is an optional component, so a gallery built without the media library
/// says so instead of failing to link.
QWidget* mediaPlayer(QWidget* host) {
#ifdef SHADCN_GALLERY_MEDIA
    auto* player = new VideoPlayer(host);
    player->setFixedSize(640, 360);
    player->setSource(mediaSample());
    return player;
#else
    return new QLabel("Video player: build with SHADCN_BUILD_MEDIA=ON", host);
#endif
}
} // namespace

QWidget* demo(const QString& name, QWidget* parent) {
    if (const auto factory = werkDemos.value(name)) return new WerkCanvas(name, factory, parent);
#ifdef Q_OS_WASM
    // Keep the stage texture outside the controls' own palettes.
    class PreviewStage final : public QWidget {
    public:
        using QWidget::QWidget;
        void paintEvent(QPaintEvent*) override {
            QPainter paint(this);
            paint.setRenderHint(QPainter::Antialiasing);
            const bool dark = palette().window().color().lightness() < 128;
            QPainterPath shape;
            shape.addRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 14, 14);
            paint.fillPath(shape, dark ? QColor("#20201f") : QColor("#f8f8f5"));
            paint.setPen(dark ? QColor("#41413f") : QColor("#deded9"));
            paint.drawPath(shape);
            paint.setPen(Qt::NoPen);
            paint.setBrush(dark ? QColor("#393938") : QColor("#deded8"));
            for (int y = 12; y < height() - 8; y += 18)
                for (int x = 12; x < width() - 8; x += 18)
                    paint.drawEllipse(QPointF(x, y), .85, .85);
        }
    };
    auto* canvas = new PreviewStage(parent);
#else
    auto* canvas = new QWidget(parent);
#endif
    canvas->setAutoFillBackground(true);
    auto* outer = new QHBoxLayout(canvas);
    outer->setContentsMargins(32, 32, 32, 32);
    auto* host = new QWidget(canvas);
    auto* layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);
    if (name == "block-dashboard") {
        // Responsive rows ignore their width hint. Centering gives them zero width.
        outer->addWidget(host, 1, Qt::AlignVCenter);
    } else {
        outer->addStretch();
        outer->addWidget(host, 0, Qt::AlignCenter);
        outer->addStretch();
    }
    if (name == "button") {
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        auto* button = new Button("Button", host);
        button->setVariant(Variant::Outline);
        row->addWidget(button);
        auto* icon = new Button({}, host);
        icon->setButtonSize(ButtonSize::IconSm);
        icon->setVariant(Variant::Outline);
        icon->setAccessibleName("Move up");
        icon->setIcon(QIcon(new LineIcon([](QPainter& p) {
            p.drawLine(12, 19, 12, 5);
            p.drawPolyline(QPolygonF{{5, 12}, {12, 5}, {19, 12}});
        })));
        row->addWidget(icon);
        layout->addLayout(row);
    } else if (name.startsWith("block-")) {
        layout->addWidget(block(name, host));
    } else if (name == "button-ripple") {
        auto* button = new Button("Click anywhere", host);
        button->setVariant(Variant::Outline);
        button->setRippleEnabled(true);
        layout->addWidget(button);
    } else if (name == "card") {
        auto* card = new Card(host);
        card->setTitle("Create project");
        card->setDescription("Start a new project in one click.");
        card->setFixedWidth(350);
        auto* label = new Label("Name", card);
        auto* input = new Input(card);
        input->setPlaceholderText("Project name");
        label->setBuddy(input);
        card->content().addWidget(label);
        card->content().addWidget(input);
        auto* cancel = new Button("Cancel", card);
        cancel->setVariant(Variant::Outline);
        card->footer().addWidget(cancel);
        card->footer().addStretch();
        card->footer().addWidget(new Button("Create", card));
        layout->addWidget(card);
    } else if (name == "input") {
        auto* input = new Input(host);
        input->setPlaceholderText("Email");
        input->setAccessibleName("Email");
        input->setFixedWidth(320);
        layout->addWidget(input);
    } else if (name == "badge") {
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        const std::array variants{Variant::Default, Variant::Secondary, Variant::Outline,
                                  Variant::Destructive};
        const std::array labels{"Badge", "Secondary", "Outline", "Destructive"};
        for (std::size_t i = 0; i < variants.size(); ++i) {
            auto* b = new Badge(labels[i], host);
            b->setVariant(variants[i]);
            row->addWidget(b);
        }
        layout->addLayout(row);
    } else if (name == "checkbox") {
        auto* check = new Checkbox("Accept terms and conditions", host);
        check->setChecked(true);
        layout->addWidget(check);
    } else if (name == "label") {
        auto* label = new Label("Email address", host);
        auto* input = new Input(host);
        input->setPlaceholderText("you@example.com");
        input->setFixedWidth(320);
        label->setBuddy(input);
        layout->addWidget(label);
        layout->addWidget(input);
    } else if (name == "switch") {
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        auto* control = new Switch(host);
        auto* label = new Label("Airplane mode", host);
        label->setBuddy(control);
        row->addWidget(control);
        row->addWidget(label);
        layout->addLayout(row);
    } else if (name == "separator") {
        host->setFixedWidth(280);
        auto* title = new Label("shadcn/ui", host);
        layout->addWidget(title);
        layout->addWidget(new QLabel("Components for your next application.", host));
        layout->addWidget(new Separator(Qt::Horizontal, host));
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel("Blog", host));
        row->addWidget(new Separator(Qt::Vertical, host));
        row->addWidget(new QLabel("Docs", host));
        row->addWidget(new Separator(Qt::Vertical, host));
        row->addWidget(new QLabel("Source", host));
        layout->addLayout(row);
    } else if (name == "progress") {
        auto* progress = new Progress(host);
        progress->setAccessibleName("Download progress");
        progress->setFixedWidth(320);
        progress->setValue(60);
        layout->addWidget(progress);
    } else if (name == "skeleton") {
        host->setFixedWidth(280);
        auto* first = new Skeleton(host);
        first->setFixedHeight(32);
        layout->addWidget(first);
        auto* second = new Skeleton(host);
        second->setFixedWidth(200);
        layout->addWidget(second);
        layout->addWidget(new Skeleton(host));
    } else if (name == "dialog" || name == "alert-dialog" || name == "sheet" || name == "drawer") {
        Dialog* dialog = name == "alert-dialog" ? static_cast<Dialog*>(new AlertDialog(canvas))
                         : name == "sheet"  ? static_cast<Dialog*>(new Sheet(Side::Right, canvas))
                         : name == "drawer" ? static_cast<Dialog*>(new Drawer(canvas))
                                            : new Dialog(canvas);
        dialog->setTitle(name == "alert-dialog" ? "Are you sure?" : "Edit profile");
        dialog->setDescription(name == "alert-dialog"
                                   ? "This action cannot be undone."
                                   : "Make changes to your profile here. Save when you are done.");
        if (name != "alert-dialog") {
            auto* label = new Label("Name", &dialog->panel());
            auto* input = new Input(&dialog->panel());
            input->setText("Alex Morgan");
            label->setBuddy(input);
            dialog->content().addWidget(label);
            dialog->content().addWidget(input);
            auto* save = new Button("Save changes", &dialog->panel());
            dialog->footer().addWidget(save);
            QObject::connect(save, &Button::clicked, dialog, &Dialog::accept);
        }
        auto* button = new Button(name == "alert-dialog" ? "Delete account" : "Edit profile", host);
        button->setVariant(Variant::Outline);
        layout->addWidget(button);
        QObject::connect(button, &Button::clicked, dialog, &Dialog::open);
    } else if (name == "popover" || name == "hover-card" || name == "tooltip") {
        auto* button = new Button(name == "hover-card" ? "@shadcn"
                                  : name == "tooltip"  ? "Hover"
                                                       : "Open popover",
                                  host);
        button->setVariant(Variant::Outline);
        layout->addWidget(button);
        if (name == "tooltip") {
            auto* tip = new Tooltip("Add to library", canvas);
            tip->attach(*button);
            canvas->setProperty("capturePopup", QVariant::fromValue<QObject*>(tip));
            canvas->setProperty("captureAnchor", QVariant::fromValue<QObject*>(button));
        } else {
            Popover* popup = name == "hover-card" ? static_cast<Popover*>(new HoverCard(canvas))
                                                  : new Popover(canvas);
            canvas->setProperty("capturePopup", QVariant::fromValue<QObject*>(popup));
            canvas->setProperty("captureAnchor", QVariant::fromValue<QObject*>(button));
            auto* title = new Label(name == "hover-card" ? "shadcn/ui" : "Dimensions", popup);
            popup->content().addWidget(title);
            auto* description =
                new QLabel(name == "hover-card" ? "Components for building interfaces."
                                                : "Set the dimensions for the layer.",
                           popup);
            description->setWordWrap(true);
            popup->content().addWidget(description);
            if (name == "hover-card")
                static_cast<HoverCard*>(popup)->attach(*button);
            else
                QObject::connect(button, &Button::clicked, popup,
                                 [popup, button] { popup->showFor(*button); });
        }
    } else if (name == "alert") {
        auto* success = new Alert(host);
        success->setFixedWidth(380);
        success->setIcon(circleIcon([](QPainter& p) { p.drawPolyline(QPolygonF({{9, 12}, {11, 14}, {15, 10}})); }));
        success->setTitle("Payment successful");
        success->setDescription(
            "Your payment of $29.99 has been processed. A receipt has been sent to your email address.");
        layout->addWidget(success);

        auto* info = new Alert(host);
        info->setFixedWidth(380);
        info->setIcon(circleIcon([](QPainter& p) {
            p.drawLine(12, 16, 12, 12);
            p.drawPoint(12, 8);
        }));
        info->setTitle("New feature available");
        info->setDescription(
            "We've added dark mode support. You can enable it in your account settings.");
        layout->addWidget(info);
    } else if (name == "avatar") {
        auto* group = new AvatarGroup(host);
        for (const auto& initials : {"CN", "AM", "JD"})
            group->addAvatar(*new Avatar(initials, group));
        group->setOverflowCount(2);
        layout->addWidget(group);
    } else if (name == "aspect-ratio") {
        auto* aspect = new AspectRatio(16.0 / 9.0, host);
        aspect->setFixedWidth(320);
        auto* label = new QLabel("16 : 9", aspect);
        label->setAlignment(Qt::AlignCenter);
        label->setAutoFillBackground(true);
        label->setBackgroundRole(QPalette::AlternateBase);
        aspect->setWidget(*label);
        layout->addWidget(aspect);
    } else if (name == "breadcrumb") {
        auto* trail = new Breadcrumb(host);
        trail->addLink("Home");
        trail->addSeparator();
        trail->addLink("Components");
        trail->addSeparator();
        trail->addPage("Breadcrumb");
        layout->addWidget(trail);
    } else if (name == "button-group") {
        auto* group = new ButtonGroup(Qt::Horizontal, host);
        for (const auto* text : {"Previous", "1", "2", "3", "Next"}) {
            auto* button = new Button(text, group);
            button->setVariant(Variant::Outline);
            group->addButton(*button);
        }
        layout->addWidget(group);
    } else if (name == "input-group") {
        auto* group = new InputGroup(host);
        group->setFixedWidth(340);
        group->addText("https://");
        auto* input = new Input(group);
        input->setPlaceholderText("example.com");
        input->setAccessibleName("Website");
        group->addInput(*input);
        group->addButton("Go");
        layout->addWidget(group);
    } else if (name == "empty") {
        auto* empty = new Empty(host);
        empty->setFixedWidth(380);
        empty->setTitle("No projects yet");
        empty->setDescription("Create your first project to get started.");
        empty->addWidget(*new Button("Create project", empty));
        layout->addWidget(empty);
    } else if (name == "item") {
        auto* item = new Item(host);
        item->setFixedWidth(400);
        item->setVariant(ItemVariant::Outline);
        item->setTitle("Alex Morgan");
        item->setDescription("alex@example.com");
        item->addLeading(*new Avatar("AM", item));
        auto* button = new Button("Follow", item);
        button->setVariant(Variant::Outline);
        item->addTrailing(*button);
        layout->addWidget(item);
    } else if (name == "kbd") {
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel("Press", host));
        auto* group = new KbdGroup(host);
        group->addKey("Ctrl");
        group->addKey("K");
        row->addWidget(group);
        row->addWidget(new QLabel("to search", host));
        layout->addLayout(row);
    } else if (name == "radio-group") {
        auto* group = new RadioGroup(host);
        for (const auto* text : {"Default", "Comfortable", "Compact"})
            group->addItem(*new RadioGroupItem(text, group), text);
        group->setCheckedValue("Comfortable");
        layout->addWidget(group);
    } else if (name == "slider") {
        auto* slider = new Slider(host);
        slider->setFixedWidth(320);
        slider->setValues({25, 75});
        slider->setAccessibleName("Price range");
        layout->addWidget(slider);
    } else if (name == "spinner") {
        auto* row = new QHBoxLayout;
        row->addWidget(new Spinner(host));
        row->addWidget(new QLabel("Loading...", host));
        layout->addLayout(row);
    } else if (name == "textarea") {
        auto* text = new Textarea(host);
        text->setFixedSize(340, 100);
        text->setPlaceholderText("Type your message here.");
        text->setAccessibleName("Message");
        layout->addWidget(text);
    } else if (name == "toggle") {
        auto* toggle = new Toggle("B", host);
        toggle->setVariant(ToggleVariant::Outline);
        toggle->setAccessibleName("Bold");
        auto font = toggle->font();
        font.setBold(true);
        toggle->setFont(font);
        toggle->setChecked(true);
        layout->addWidget(toggle);
    } else if (name == "toggle-group") {
        auto* group = new ToggleGroup(Qt::Horizontal, host);
        group->setMode(ToggleGroupMode::Multiple);
        for (const auto* text : {"Bold", "Italic", "Underline"}) {
            auto* toggle = new Toggle(text, group);
            toggle->setVariant(ToggleVariant::Outline);
            group->addToggle(*toggle, text);
        }
        group->setCheckedValues({"Bold"});
        layout->addWidget(group);
    } else if (name == "calendar") {
        auto* calendar = new Calendar(host);
        calendar->setSelectedDate(QDate(2026, 9, 22));
        layout->addWidget(calendar);
    } else if (name == "date-picker") {
        // Upstream's own demo starts with no date selected, showing the muted
        // "Pick a date" placeholder state rather than a pre-filled value.
        auto* picker = new DatePicker(host);
        layout->addWidget(picker);
    } else if (name == "select" || name == "native-select" || name == "combobox") {
        NativeSelect* select = name == "combobox" ? static_cast<NativeSelect*>(new Combobox(host))
                               : name == "select" ? static_cast<NativeSelect*>(new Select(host))
                                                  : new NativeSelect(host);
        select->setFixedWidth(240);
        select->addItems({"Apple", "Banana", "Blueberry", "Grapes", "Pineapple"});
        select->setCurrentIndex(-1);
        select->setPlaceholderText("Select a fruit");
        select->setAccessibleName("Fruit");
        if (auto* combo = qobject_cast<Combobox*>(select))
            combo->setPlaceholderText("Search fruit...");
        layout->addWidget(select);
    } else if (name == "command") {
        auto* command = new Command(host);
        command->setFixedWidth(340);
        command->addGroup("Suggestions");
        command->addItem("Calendar");
        command->addItem("Search files");
        command->addItem("Settings");
        layout->addWidget(command);
    } else if (name == "field") {
        auto* field = new Field("Email", host);
        field->setFixedWidth(340);
        auto* input = new Input(field);
        input->setPlaceholderText("you@example.com");
        field->setControl(input);
        field->setDescription("We will use this address to contact you.");
        layout->addWidget(field);
    } else if (name == "form") {
        auto* form = new Form(host);
        form->setFixedWidth(340);
        auto* input = new Input(form);
        input->setPlaceholderText("alex");
        auto& field = form->addField("Username", input);
        field.setDescription("This is your public display name.");
        field.setValidator([input] {
            return input->text().size() < 2 ? QString("Use at least 2 characters.") : QString{};
        });
        auto* submit = new Button("Submit", form);
        form->content().addWidget(submit, 0, Qt::AlignLeft);
        QObject::connect(submit, &Button::clicked, form, &Form::submit);
        layout->addWidget(form);
    } else if (name == "input-otp") {
        auto* code = new InputOTP(6, host);
        code->setCode("123");
        layout->addWidget(code);
        layout->addWidget(new QLabel("Enter your verification code.", host));
    } else if (name == "table" || name == "data-table") {
        Table* table =
            name == "data-table" ? static_cast<Table*>(new DataTable(host)) : new Table(host);
        table->setFixedSize(440, 148);
        table->setAccessibleName("Invoices");
        auto* model = new QStandardItemModel(table);
        model->setHorizontalHeaderLabels({"Invoice", "Status", "Method", "Amount"});
        model->appendRow({new QStandardItem("INV001"), new QStandardItem("Paid"),
                          new QStandardItem("Credit Card"), new QStandardItem("$250.00")});
        model->appendRow({new QStandardItem("INV002"), new QStandardItem("Pending"),
                          new QStandardItem("PayPal"), new QStandardItem("$150.00")});
        model->appendRow({new QStandardItem("INV003"), new QStandardItem("Paid"),
                          new QStandardItem("Bank Transfer"), new QStandardItem("$350.00")});
        model->setHeaderData(3, Qt::Horizontal, QVariant(Qt::AlignRight | Qt::AlignVCenter), Qt::TextAlignmentRole);
        for (int row = 0; row < model->rowCount(); ++row)
            model->item(row, 3)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (auto* data = qobject_cast<DataTable*>(table)) {
            data->setSourceModel(model);
            data->resizeColumnToContents(2);
            data->setRowSelectionEnabled(true);
            auto* filter = new Input(host);
            filter->setPlaceholderText("Filter invoices...");
            QObject::connect(filter, &Input::textChanged, data,
                             [data](const QString& text) { data->setFilter(text); });
            layout->addWidget(filter);
            layout->addWidget(table);

            // "N of M row(s) selected." plus Previous/Next, matching upstream's
            // data-table footer. There is only one page of rows here, so both
            // buttons stay disabled the way upstream disables them with nowhere
            // left to page to.
            auto* footer = new QHBoxLayout;
            footer->setSpacing(8);
            auto* count = new TableCaption({}, host);
            count->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            footer->addWidget(count, 1);
            for (const auto* text : {"Previous", "Next"}) {
                auto* page = new Button(text, host);
                page->setVariant(Variant::Outline);
                page->setButtonSize(ButtonSize::Sm);
                page->setEnabled(false);
                footer->addWidget(page);
            }
            const auto show = [data, count] {
                count->setText(QStringLiteral("%1 of %2 row(s) selected.")
                                   .arg(data->checkedRowCount()).arg(data->model()->rowCount()));
            };
            QObject::connect(data, &DataTable::rowCheckedChanged, count, show);
            QObject::connect(filter, &Input::textChanged, count, show);
            show();
            layout->addLayout(footer);
        } else {
            table->setModel(model);
            table->resizeColumnToContents(2);
            auto* whole = new QVBoxLayout;
            whole->setSpacing(0);
            whole->addWidget(table);
            layout->addLayout(whole);
            // The footer is part of the table itself (upstream's <TableFooter> is
            // a <tfoot> row), so it comes right after the body; the caption is
            // styled caption-side: bottom in upstream's own table.css, so it
            // renders last, below everything else.
            auto* footer = new TableFooter(host);
            footer->setText("Total");
            footer->addWidget(*new QLabel("$750.00", footer));
            whole->addWidget(footer);
            auto* caption = new TableCaption("A list of your recent invoices.", host);
            layout->addWidget(caption);
        }
    } else if (name == "accordion") {
        auto* accordion = new Accordion(host);
        accordion->setFixedWidth(400);
        auto& first = accordion->addItem("Is it accessible?");
        auto* answer = new QLabel("Use the arrow keys to move between sections.", &first);
        answer->setWordWrap(true);
        first.content().addWidget(answer);
        first.setExpanded(true);
        accordion->addItem("Is it styled?").content().addWidget(new QLabel("The theme follows shadcn/ui."));
        accordion->addItem("Is it animated?").content().addWidget(new QLabel("Motion respects your application settings."));
        layout->addWidget(accordion);
    } else if (name == "collapsible") {
        auto* section = new Collapsible("3 repositories", host);
        section->setFixedWidth(340);
        for (const auto* text : {"@shadcn/ui", "@shadcn/ui/templates", "@shadcn/ui/blocks"})
            section->content().addWidget(new QLabel(text, section));
        section->setOpen(true);
        layout->addWidget(section);
    } else if (name == "tabs") {
        auto* tabs = new Tabs(Qt::Horizontal, host);
        tabs->setFixedWidth(360);
        for (const auto* nameValue : {"Account", "Password"}) {
            (void)tabs->addTab(nameValue, nameValue);
            auto* card = new Card(tabs);
            card->setTitle(nameValue);
            card->setDescription("Make changes to your account here.");
            auto* input = new Input(card);
            input->setPlaceholderText(nameValue == QString("Account") ? "Name" : "Current password");
            card->content().addWidget(input);
            card->footer().addWidget(new Button("Save changes", card));
            tabs->addContent(nameValue, *card);
        }
        layout->addWidget(tabs);
    } else if (name == "scroll-area") {
        auto* scroll = new ScrollArea(host);
        scroll->setFixedSize(280, 210);
        scroll->setAccessibleName("Tags");
        auto* contents = new QWidget;
        auto* rows = new QVBoxLayout(contents);
        rows->addWidget(new Label("Tags", contents));
        for (int i = 1; i <= 30; ++i) {
            rows->addWidget(new QLabel(QString("v1.2.0-beta.%1").arg(i), contents));
            rows->addWidget(new Separator(Qt::Horizontal, contents));
        }
        scroll->setWidget(contents);
        layout->addWidget(scroll);
    } else if (name == "resizable") {
        auto* panels = new ResizablePanelGroup(Qt::Horizontal, host);
        panels->setFixedSize(400, 190);
        for (const auto* text : {"One", "Two", "Three"}) {
            auto* panel = new Card(panels);
            auto* label = new Label(text, panel);
            label->setAlignment(Qt::AlignCenter);
            panel->content().addWidget(label);
            panels->addPanel(*panel);
        }
        panels->setPanelSizes({140, 120, 140});
        layout->addWidget(panels);
    } else if (name == "sidebar") {
        auto* provider = new SidebarProvider(host);
        provider->setFixedSize(500, 240);
        auto* sidebar = new Sidebar(provider);
        sidebar->setExpandedWidth(180);
        sidebar->header().addWidget(new Label("Workspace", sidebar));
        (void)sidebar->addMenuButton("Home", true);
        (void)sidebar->addMenuButton("Inbox");
        (void)sidebar->addMenuButton("Calendar");
        // A footer item, so the rail shows both places a control can live. The
        // footer is for a control that acts on the whole application; the navigation
        // above is for the pages.
        (void)sidebar->addFooterMenuButton("Settings");
        provider->addSidebar(*sidebar);
        provider->content().addWidget(new SidebarTrigger(provider), 0, Qt::AlignLeft);
        provider->content().addWidget(new Label("Your workspace", provider));
        provider->content().addStretch();
        layout->addWidget(provider);
    } else if (name == "navigation-menu") {
        auto* navigation = new NavigationMenu(host);
        (void)navigation->addLink("Home");
        (void)navigation->addMenu("Components", "components");
        auto* contents = new QWidget(navigation);
        auto* links = new QVBoxLayout(contents);
        links->addWidget(new Label("Components", contents));
        links->addWidget(new QLabel("Buttons, inputs and layouts.", contents));
        navigation->setMenuContent("components", *contents);
        (void)navigation->addLink("Documentation");
        layout->addWidget(navigation);
    } else if (name == "menubar") {
        auto* menus = new Menubar(host);
        for (const auto* title : {"File", "Edit", "View", "Profile"}) {
            auto* menu = menus->addMenu(title);
            menu->addAction("New tab");
            menu->addAction("New window");
            menu->addSeparator();
            menu->addAction("Close");
        }
        // A centered RTL QMenuBar can report just its overflow button as
        // the preferred width. Reserve room for the four styled actions.
        if (menus->isRightToLeft()) {
            int width = 8;
            for (auto* action : menus->actions())
                width += menus->fontMetrics().horizontalAdvance(action->text()) + 20;
            menus->setMinimumWidth(width);
        }
        layout->addWidget(menus);
    } else if (name == "dropdown-menu") {
        auto* button = new Button("Open menu", host);
        button->setVariant(Variant::Outline);
        auto* menu = new DropdownMenu(button);
        menu->addLabel("My account");
        menu->addSeparatorLine();
        menu->addItem("Profile");
        menu->addItem("Settings");
        menu->addCheckboxItem("Notifications", true);
        button->setMenu(menu);
        layout->addWidget(button);
    } else if (name == "context-menu") {
        auto* target = new Card(host);
        target->setFixedSize(300, 180);
        auto* text = new QLabel("Right click here", target);
        text->setAlignment(Qt::AlignCenter);
        target->content().addWidget(text);
        auto* menu = new ContextMenu(target);
        menu->addItem("Back");
        menu->addItem("Forward");
        menu->addItem("Reload");
        menu->attach(*target);
        layout->addWidget(target);
    } else if (name == "carousel") {
        auto* carousel = new Carousel(Qt::Horizontal, host);
        carousel->setFixedSize(350, 210);
        for (int i = 1; i <= 5; ++i) {
            auto* card = new Card(carousel);
            auto* number = new Label(QString::number(i), card);
            auto font = number->font(); font.setPixelSize(30); number->setFont(font);
            number->setAlignment(Qt::AlignCenter);
            card->content().addWidget(number);
            carousel->addSlide(*card);
        }
        layout->addWidget(carousel);
    } else if (name == "pagination") {
        auto* pages = new Pagination(host);
        pages->setPageCount(10);
        pages->setCurrentPage(3);
        layout->addWidget(pages);
    } else if (name == "direction") {
        auto* direction = new DirectionProvider(Direction::RightToLeft, host);
        auto* row = new QHBoxLayout;
        row->addWidget(new Button("First", direction));
        row->addWidget(new Button("Second", direction));
        row->addWidget(new Button("Third", direction));
        direction->content().addLayout(row);
        direction->content().addWidget(new QLabel("Right to left layout", direction));
        layout->addWidget(direction);
    } else if (name == "toast") {
        auto* toast = new Toast(1, "Event has been created", "Tuesday, September 22 at 9:00 AM", host);
        toast->setDuration(0);
        toast->setActionText("Undo");
        toast->setFixedWidth(380);
        layout->addWidget(toast);
    } else if (name == "sonner") {
        auto* notifications = new Sonner(host);
        notifications->setFixedWidth(380);
        notifications->addToast("Changes saved", "Your settings are up to date.", ToastType::Success, 0);
        layout->addWidget(notifications);
        auto* button = new Button("Show notification", host);
        button->setVariant(Variant::Outline);
        QObject::connect(button, &Button::clicked, notifications, [notifications] {
            notifications->showToast("Event has been created", "You can undo this change.", ToastType::Default, 4000, "Undo");
        });
        layout->addWidget(button, 0, Qt::AlignCenter);
    } else if (name == "attachment") {
        auto* attachment = new Attachment(host);
        attachment->setFixedWidth(340);
        attachment->setTitle("Design brief.pdf");
        attachment->setDescription("PDF document · 2.4 MB");
        (void)attachment->addAction("Open");
        layout->addWidget(attachment);
    } else if (name == "bubble") {
        host->setFixedWidth(380);
        auto* question = new Bubble("How can I get started?", host);
        question->setVariant(BubbleVariant::Secondary);
        question->setAlign(BubbleAlign::End);
        layout->addWidget(question);
        layout->addWidget(new Bubble("Add a component and make it your own.", host));
    } else if (name == "message") {
        auto* message = new Message(host);
        message->setFixedWidth(380);
        auto* avatar = new Avatar("AM", message);
        message->setAvatar(*avatar);
        message->addHeader(*new Label("Alex Morgan", message));
        message->setText("The design looks good. Let's build it.");
        message->addFooter(*new QLabel("10:42 AM", message));
        layout->addWidget(message);
    } else if (name == "message-scroller") {
        auto* scroller = new MessageScroller(host);
        scroller->setFixedSize(400, 220);
        for (const auto* text : {"Hi Alex, is the project ready?", "Yes. The components are in place.", "Can you send me a preview?", "Here it is. Let me know what you think."}) {
            auto* message = new Message(scroller);
            message->setText(text);
            scroller->addWidget(*message);
        }
        layout->addWidget(scroller);
    } else if (name == "questionnaire") {
        auto* questions = new Questionnaire(host);
        questions->setFixedWidth(420);
        const int index = questions->addQuestion("What would you like to build?", "Choose a starting point.");
        questions->addChoice(index, "desktop", "Desktop application", "A native interface for your users.");
        questions->addChoice(index, "tool", "Developer tool", "A focused tool for your workflow.");
        questions->setAnswer(index, {"desktop"});
        layout->addWidget(questions);
    } else if (name == "marker") {
        host->setFixedWidth(360);
        auto* marker = new Marker("Today", host);
        marker->setVariant(MarkerVariant::Separator);
        layout->addWidget(marker);
    } else if (name == "video-player") {
        layout->addWidget(mediaPlayer(host));
    } else if (name == "chart") {
        auto* chart = new Chart(host);
        chart->setFixedSize(480, 240);
        chart->setLabels({"Jan", "Feb", "Mar", "Apr", "May", "Jun"});
        (void)chart->setSeries({{"Desktop", {186, 305, 237, 273, 209, 214}, Role::Chart1},
                                {"Mobile", {80, 200, 120, 190, 130, 140}, Role::Chart3}});
        layout->addWidget(chart);
    } else if (name == "heatmap") {
        auto* heatmap = new Heatmap(host);
        heatmap->setAccessiblePrefix(QStringLiteral("Watched minutes"));
        // Twelve weeks ending on a Saturday, with a mix of quiet and busy days
        // and a few empty ones, so every level and the empty state are visible.
        QList<HeatmapDay> days;
        const auto last = QDate(2026, 3, 14);
        for (int week = 11; week >= 0; --week) {
            for (int day = 0; day < 7; ++day) {
                const auto date = last.addDays(-week * 7 - (6 - day));
                if ((week * 7 + day) % 11 == 3) continue;
                const auto level = (week * 3 + day * 5) % 5;
                days.append({date, static_cast<double>(level) * 24.0});
            }
        }
        (void)heatmap->setDays(days);
        heatmap->setMaximum(96);
        layout->addWidget(heatmap);
    } else if (name == "list-view") {
        // A course list: the shapes a library actually fills rows with, and one
        // heading row among them so the heading treatment is visible.
        auto* list = new ListView(host);
        list->setFixedSize(400, 320);
        list->setAccessibleName("Lessons");
        list->setCompactBelow(260);
        auto* model = new QStandardItemModel(list);
        const auto row = [](const QString& title, const QString& description,
                            const QString& trailing) {
            auto* item = new QStandardItem(title);
            item->setData(description, static_cast<int>(RowRole::Description));
            item->setData(trailing, static_cast<int>(RowRole::TrailingText));
            return item;
        };
        auto* heading = new QStandardItem(QStringLiteral("In progress"));
        heading->setData(true, static_cast<int>(RowRole::Heading));
        heading->setFlags(Qt::ItemIsEnabled);
        model->appendRow(heading);
        model->appendRow(row(QStringLiteral("Systems 101"), QStringLiteral("Lesson 4 of 12"), QStringLiteral("41%")));
        model->appendRow(row(QStringLiteral("Signals 201"), QStringLiteral("Lesson 2 of 9"), QStringLiteral("22%")));
        model->appendRow(row(QStringLiteral("Probability 150"), QStringLiteral("Lesson 11 of 14"), QStringLiteral("79%")));
        model->appendRow(row(QStringLiteral("Linear Algebra"), QStringLiteral("Lesson 1 of 20"), QStringLiteral("5%")));
        model->appendRow(row(QStringLiteral("Compilers 310"), QStringLiteral("Lesson 7 of 8"), QStringLiteral("88%")));
        list->setModel(model);
        list->setCurrentIndex(model->index(2, 0));
        layout->addWidget(list);
    } else if (name == "tree-view") {
        // A course outline: a branch with children, a branch that is collapsed, a
        // heading, and a leaf, so expansion, indentation and the heading treatment
        // are all visible at once.
        auto* outline = new TreeView(host);
        outline->setFixedSize(400, 300);
        outline->setAccessibleName("Course outline");
        auto* model = new QStandardItemModel(outline);
        model->setHorizontalHeaderLabels({});
        const auto lesson = [](const QString& title, const QString& trailing) {
            auto* item = new QStandardItem(title);
            item->setData(trailing, static_cast<int>(RowRole::TrailingText));
            return item;
        };
        auto* heading = new QStandardItem(QStringLiteral("Systems 101"));
        heading->setData(true, static_cast<int>(RowRole::Heading));
        heading->setFlags(Qt::ItemIsEnabled);
        model->appendRow(heading);
        auto* first = new QStandardItem(QStringLiteral("01 Introduction"));
        first->appendRow(lesson(QStringLiteral("Overview"), QStringLiteral("12:04")));
        first->appendRow(lesson(QStringLiteral("What a system is"), QStringLiteral("18:22")));
        model->appendRow(first);
        auto* second = new QStandardItem(QStringLiteral("02 Signals"));
        second->appendRow(lesson(QStringLiteral("Amplitude"), QStringLiteral("09:41")));
        second->appendRow(lesson(QStringLiteral("Frequency"), QStringLiteral("21:07")));
        model->appendRow(second);
        outline->setModel(model);
        // Row 0 is the heading, so the first branch is row 1. Expanding the wrong
        // row is silent, and the demo then shows two collapsed branches.
        outline->expand(model->index(1, 0));
        layout->addWidget(outline);
    } else if (name == "prose") {
        // A lesson body: a heading, prose, a list, code and a link, so the type
        // scale and the block spacing are both visible.
        auto* prose = new Prose(host);
        prose->setFixedSize(420, 320);
        prose->setAccessibleName("Lesson 4");
        prose->setHtml(QStringLiteral(
            "<h1>Lesson 4</h1>"
            "<p>A system takes an input, does something to it, and produces an "
            "output. The middle part is where the interesting decisions live, and "
            "it is the part most systems are bad at describing.</p>"
            "<h2>In this lesson</h2>"
            "<ul><li>What an input and an output are</li>"
            "<li>Why the middle is the hard part</li>"
            "<li>One worked example</li></ul>"
            "<p>The worked example, in short:</p>"
            "<pre><code>signal -&gt; process -&gt; response</code></pre>"
            "<p>Read <a href=\"#\">the notes for lesson 3</a> first if you have not.</p>"));
        layout->addWidget(prose);
    } else if (name == "shimmer") {
        auto* s1 = new ShimmerLabel(QStringLiteral("Generating response..."), host);
        s1->setMinimumWidth(260);
        auto* s2 = new ShimmerLabel(QStringLiteral("Analyzing repository structure"), host);
        s2->setDuration(1200);
        s2->setMinimumWidth(260);
        auto* s3 = new ShimmerLabel(QStringLiteral("Response complete (shimmer once)"), host);
        s3->setPlayOnce(true);
        s3->setMinimumWidth(260);
        layout->addWidget(s1);
        layout->addWidget(s2);
        layout->addWidget(s3);
    } else if (name == "code-block") {
        // [demo:code-block] Code block
        auto* block = new CodeBlock(host);
        block->setFixedWidth(520);
        block->setTitle(QStringLiteral("src/button.cpp"));
        block->setLineNumbersVisible(true);
        block->setLines({
            {QStringLiteral("// Render primary shadcn button"), CodeBlockLineVariant::Default},
            {QStringLiteral("Button btn(\"Continue\", &window);"), CodeBlockLineVariant::Default},
            {QStringLiteral("btn.setVariant(Variant::Default);"), CodeBlockLineVariant::Removed},
            {QStringLiteral("btn.setVariant(Variant::Outline);"), CodeBlockLineVariant::Added},
            {QStringLiteral("btn.setButtonSize(ButtonSize::Sm);"), CodeBlockLineVariant::Highlighted},
            {QStringLiteral("layout.addWidget(&btn);"), CodeBlockLineVariant::Default},
        }, QStringLiteral("cpp"));
        block->footer().setText(QStringLiteral("C++23 · Qt 6"));
        layout->addWidget(block);
        // [/demo:code-block]
    } else if (name == "trace") {
        // [demo:trace] Trace
        auto* trace = new Trace(host);
        trace->setFixedWidth(480);
        trace->addLine(QStringLiteral("Read CMakeLists.txt"), TraceStatus::Idle, TraceGlyph::FileCode, QStringLiteral("42 ms"));
        auto& step = trace->addCollapsible(QStringLiteral("Searching shadcn-ui/ui registry"), TraceStatus::Running, TraceGlyph::Search, QStringLiteral("2 files"));
        step.setOpen(true);
        auto* inner = new Trace(&step);
        inner->addLine(QStringLiteral("code-block.tsx"), TraceStatus::Idle, TraceGlyph::File);
        inner->addLine(QStringLiteral("trace.tsx"), TraceStatus::Idle, TraceGlyph::File);
        step.addContentWidget(*inner);
        trace->addLine(QStringLiteral("Build failed on missing header"), TraceStatus::Error, TraceGlyph::Alert);
        trace->addLine(QStringLiteral("Run verification suite"), TraceStatus::Pending, TraceGlyph::Circle);
        layout->addWidget(trace);
        // [/demo:trace]
    } else if (name == "ai-reasoning") {
        auto* r = new Reasoning(host);
        r->setFixedWidth(480);
        r->setDurationSeconds(4);
        r->setReasoningText(QStringLiteral(
            "Let's inspect the CMake configuration first, confirm Qt 6.8+ Widgets is found, "
            "and check whether Trace and CodeBlock can share the existing FocusRing helper."));
        r->setOpen(true);
        layout->addWidget(r);
    } else if (name == "ai-tool") {
        auto* tool = new ToolCall(QStringLiteral("read_file"), host);
        tool->setFixedWidth(500);
        tool->setState(ToolCallState::Completed);
        tool->setSummary(QStringLiteral("12 lines"));
        tool->setInput(QStringLiteral("{\n  \"path\": \"include/shadcn/ai.hpp\"\n}"), QStringLiteral("json"));
        tool->setOutput(QStringLiteral("class CodeBlock : public QFrame { ... };"), QStringLiteral("cpp"));
        tool->setOpen(true);
        layout->addWidget(tool);
    } else if (name == "ai-chain-of-thought") {
        auto* cot = new ChainOfThought(QStringLiteral("Searched 3 files and planned edit"), host);
        cot->setFixedWidth(480);
        cot->addStep(QStringLiteral("Inspected upstream shadcn/ui main"), TraceStatus::Idle, QStringLiteral("1.2s"), TraceGlyph::Globe, QStringLiteral("docs"));
        cot->addStep(QStringLiteral("Compared component inventory"), TraceStatus::Idle, QStringLiteral("0.4s"), TraceGlyph::Search, QStringLiteral("63 items"));
        cot->addStep(QStringLiteral("Implementing CodeBlock and Trace"), TraceStatus::Running);
        cot->setOpen(true);
        layout->addWidget(cot);
    } else if (name == "ai-plan") {
        auto* plan = new AgentPlan(QStringLiteral("Sync with shadcn/ui"), host);
        plan->setFixedWidth(480);
        plan->setPlanDescription(QStringLiteral("Port the latest upstream primitives and AI Elements patterns to native Qt."));
        plan->addStep(QStringLiteral("Audit upstream component registry"), TraceStatus::Idle);
        plan->addStep(QStringLiteral("Implement Shimmer, CodeBlock and Trace"), TraceStatus::Idle);
        plan->addStep(QStringLiteral("Implement all 21 AI Elements"), TraceStatus::Running);
        plan->addStep(QStringLiteral("Run CTest and screenshot checks"), TraceStatus::Pending);
        plan->setOpen(true);
        layout->addWidget(plan);
    } else if (name == "ai-queue") {
        auto* queue = new AgentQueue(host);
        queue->setFixedWidth(384);
        queue->addTodo(QStringLiteral("Add a dark variant to the theme tokens"), true);
        queue->addTodo(QStringLiteral("Read the theme from a cookie"), true);
        const int current = queue->addTodo(QStringLiteral("Add a toggle to the settings page"));
        queue->addTodo(QStringLiteral("Check contrast on the charts"));
        queue->setTodoStatus(current, TraceStatus::Running);
        layout->addWidget(queue);
    } else if (name == "ai-message-queue") {
        auto* chat = new Chat(host);
        chat->setFixedSize(560, 420);
        chat->setQueueing(true);
        chat->addUserMessage(QStringLiteral("Move the settings page to the new form components."));
        auto& reply = chat->addAssistantMessage(QStringLiteral("I'll start with the profile section, then the notification settings."));
        reply.setActionsVisible(false);
        chat->setStatus(ai::ChatStatus::Streaming);
        chat->queue().setSendAction(QStringLiteral("Steer"), QStringLiteral("Add this to what the agent is doing now"));
        chat->queue().append({QStringLiteral("Keep the old route working until the release"), {}});
        chat->queue().append({QStringLiteral("Update the default logo to this png."), {QStringLiteral("logo.png")}});
        chat->queue().append({QStringLiteral("Then add tests for the notification settings, including the case where every channel is off"), {}});
        QObject::connect(chat, &Chat::steerRequested, chat, [chat](const QString& text) { chat->addUserMessage(text); });
        QObject::connect(&chat->promptInput(), &PromptInput::stopRequested, chat, [chat] { chat->setStatus(ai::ChatStatus::Ready); });
        QObject::connect(chat, &Chat::messageSubmitted, chat, [chat] { chat->setStatus(ai::ChatStatus::Streaming); });
        layout->addWidget(chat);
    } else if (name == "ai-task") {
        auto* task = new AgentTask(QStringLiteral("Update CMake build graph"), host);
        task->setFixedWidth(460);
        task->addStep(QStringLiteral("Register src/ai_primitives.cpp"), TraceStatus::Idle);
        task->addStep(QStringLiteral("Register src/ai_elements.cpp"), TraceStatus::Idle);
        task->addStep(QStringLiteral("Link shadcn_ai_test"), TraceStatus::Running);
        task->setOpen(true);
        layout->addWidget(task);
    } else if (name == "ai-subagent") {
        auto* sub = new Subagent(QStringLiteral("Registry Auditor"), host);
        sub->setFixedWidth(480);
        sub->setRoleBadge(QStringLiteral("research"));
        sub->setState(TraceStatus::Idle);
        sub->addStep(QStringLiteral("Fetched radix/ui component list"), TraceStatus::Idle, QStringLiteral("63 files"));
        sub->addStep(QStringLiteral("Diffed against examples/gallery/demos.cpp"), TraceStatus::Idle);
        sub->setResult(QStringLiteral("Missing primitives: code-block, trace, shimmer. Missing patterns: 21 AI Elements."));
        sub->setOpen(true);
        layout->addWidget(sub);
    } else if (name == "ai-sources") {
        auto* sources = new Sources(host);
        sources->setFixedWidth(460);
        sources->addSource(QStringLiteral("Code Block | ui.shadcn.com"), QUrl(QStringLiteral("https://ui.shadcn.com/docs/components/radix/code-block")));
        sources->addSource(QStringLiteral("Trace | ui.shadcn.com"), QUrl(QStringLiteral("https://ui.shadcn.com/docs/components/radix/trace")));
        sources->addSource(QStringLiteral("AI Elements | ui.shadcn.com"), QUrl(QStringLiteral("https://ui.shadcn.com/docs/ai-elements")));
        sources->setOpen(true);
        layout->addWidget(sources);
    } else if (name == "ai-terminal") {
        auto* term = new TerminalOutput(QStringLiteral("ctest --test-dir build"), host);
        term->setFixedWidth(500);
        term->setOutput(QStringLiteral("Test project build\n1/5 Test #1: rail_item ... Passed\n2/5 Test #2: rows ........ Passed\n3/5 Test #3: sidebar ..... Passed\n4/5 Test #4: tabs_list ... Passed\n5/5 Test #5: ai .......... Passed"));
        term->setExitCode(0);
        term->setOpen(true);
        layout->addWidget(term);
    } else if (name == "ai-stack-trace") {
        auto* st = new StackTrace(host);
        st->setFixedWidth(384);
        st->setError(QStringLiteral("TypeError"), QStringLiteral("Cannot read properties of undefined (reading 'email')"));
        st->addFrame({QStringLiteral("seedUsers"), QStringLiteral("prisma/seed.ts"), 27, 34, false});
        st->addFrame({QStringLiteral("main"), QStringLiteral("prisma/seed.ts"), 51, 9, false});
        st->addFrame({QStringLiteral("Module._compile"), QStringLiteral("node:internal/modules/cjs/loader"), 1554, 14, true});
        st->addFrame({QStringLiteral("Object.transformer"), QStringLiteral("node_modules/tsx/dist/register.cjs"), 3, 1104, true});
        st->addFrame({QStringLiteral("Module.load"), QStringLiteral("node:internal/modules/cjs/loader"), 1289, 32, true});
        st->addFrame({QStringLiteral("process.processTicksAndRejections"), QStringLiteral("node:internal/process/task_queues"), 105, 5, true});
        layout->addWidget(st);
    } else if (name == "ai-test-results") {
        auto* tr = new TestResults(host);
        tr->setFixedWidth(500);
        const int s1 = tr->addSuite(QStringLiteral("CodeBlock"));
        tr->addTest(s1, QStringLiteral("renders line numbers"), TestStatus::Passed, QStringLiteral("4ms"));
        tr->addTest(s1, QStringLiteral("copies text to clipboard"), TestStatus::Passed, QStringLiteral("2ms"));
        const int s2 = tr->addSuite(QStringLiteral("Trace"));
        tr->addTest(s2, QStringLiteral("toggles collapsible row"), TestStatus::Passed, QStringLiteral("3ms"));
        tr->addTest(s2, QStringLiteral("shows error state"), TestStatus::Failed, QStringLiteral("5ms"),
                    QStringLiteral("Expected TraceStatus::Error, got TraceStatus::Idle"));
        tr->setOpen(true);
        layout->addWidget(tr);
    } else if (name == "ai-confirmation") {
        auto* confirm = new Confirmation(host);
        confirm->setFixedWidth(480);
        confirm->setTitle(QStringLiteral("Run build script?"));
        confirm->setDescription(QStringLiteral("This tool wants to configure and compile the native gallery."));
        confirm->setCommandPreview(QStringLiteral("cmake -S . -B build -G Ninja && cmake --build build"));
        layout->addWidget(confirm);
    } else if (name == "ai-context") {
        auto* ctx = new ContextUsage(host);
        ctx->setUsage(8420, 1260, 980, 128000);
        layout->addWidget(ctx, 0, Qt::AlignCenter);
        auto* hint = new QLabel(QStringLiteral("Hover or focus the button to inspect token usage."), host);
        hint->setAlignment(Qt::AlignCenter);
        layout->addWidget(hint);
    } else if (name == "ai-checkpoint") {
        auto* cp = new Checkpoint(QStringLiteral("Button renamed to Action"), host);
        cp->setFixedWidth(440);
        layout->addWidget(cp);
    } else if (name == "ai-prompt-input") {
        auto* prompt = new PromptInput(host);
        prompt->setFixedWidth(500);
        prompt->setPlaceholder(QStringLiteral("Ask the agent to change your code..."));
        prompt->addAttachment(QStringLiteral("ai.hpp"), QStringLiteral("Header"));
        auto* selector = new ModelSelector(prompt);
        prompt->addToolbarWidget(*selector);
        layout->addWidget(prompt);
    } else if (name == "ai-model-selector") {
        auto* selector = new ModelSelector(host);
        layout->addWidget(selector, 0, Qt::AlignCenter);
    } else if (name == "ai-suggestion") {
        auto* bar = new SuggestionBar(host);
        bar->setSuggestions({
            QStringLiteral("Explain this code"),
            QStringLiteral("Write unit tests"),
            QStringLiteral("Summarize changes"),
        });
        layout->addWidget(bar);
    } else if (name == "ai-inline-citation") {
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel(QStringLiteral("AI Elements are built on Trace and Code Block."), host));
        auto* cite = new InlineCitation(host);
        cite->setSources({
            {QStringLiteral("AI Elements Overview"), QUrl(QStringLiteral("https://ui.shadcn.com/docs/ai-elements")),
             QStringLiteral("Patterns for building agentic interfaces from shadcn/ui components.")},
        });
        row->addWidget(cite);
        layout->addLayout(row);
    } else if (name == "ai-file-tree") {
        auto* tree = new FileTree(host);
        tree->setFixedWidth(360);
        tree->addFile(QStringLiteral("include/shadcn/ai.hpp"), FileChangeStatus::Added);
        tree->addFile(QStringLiteral("include/shadcn/shadcn.hpp"), FileChangeStatus::Modified);
        tree->addFile(QStringLiteral("src/ai_primitives.cpp"), FileChangeStatus::Added);
        tree->addFile(QStringLiteral("src/ai_elements.cpp"), FileChangeStatus::Added);
        tree->addFile(QStringLiteral("CMakeLists.txt"), FileChangeStatus::Modified);
        layout->addWidget(tree);
    } else if (name == "ai-message") {
        auto* msg = new AssistantMessage(host);
        msg->setFixedWidth(500);
        auto* r = new Reasoning(msg);
        r->setDurationSeconds(2);
        r->setReasoningText(QStringLiteral("Checked the latest shadcn/ui commit and identified CodeBlock and Trace."));
        msg->addTraceWidget(*r);
        msg->setMarkdown(QStringLiteral(
            "## Summary\n\n"
            "Added **CodeBlock**, **Trace**, and all 21 AI Elements in `<shadcn/ai.hpp>`.\n\n"
            "- Wrote [primes.cpp](https://ui.shadcn.com/docs)\n"
            "- Ran the test suite\n\n"
            "| Range | Count |\n"
            "| --- | --- |\n"
            "| 2-99 | 25 |\n"
            "| 100-199 | 21 |\n\n"
            "```cpp\n"
            "std::println(\"Primes below {}: {}\", limit, count);\n"
            "```\n\n"
            "Use `cmake --build build` to rebuild."));
        layout->addWidget(msg);
    } else if (name == "ai-chat") {
        auto* chat = new Chat(host);
        chat->setFixedSize(540, 440);
        chat->contextUsage().setUsage(8420, 1260, 980, 128000);
        chat->suggestions().setSuggestions({QStringLiteral("Add a test"), QStringLiteral("Show diff")});
        chat->addUserMessage(QStringLiteral("Bring chadcn up to date with the latest AI components."));
        auto& reply = chat->addAssistantMessage();
        auto* tool = new ToolCall(QStringLiteral("sync_registry"), &reply);
        tool->setState(ToolCallState::Completed);
        tool->setSummary(QStringLiteral("21 patterns"));
        tool->setOutput(QStringLiteral("Added ShimmerLabel, CodeBlock, Trace, and AI Elements."), QStringLiteral("text"));
        reply.addTraceWidget(*tool);
        reply.setMarkdown(QStringLiteral("Done! Added `CodeBlock`, `Trace`, and all 21 **AI Elements** patterns to `shadcn::widgets`."));
        chat->addCheckpoint(QStringLiteral("AI components added"));
        layout->addWidget(chat);
    } else if (name == "scroll-fade") {
        auto* area = new ScrollArea(host);
        area->setFixedSize(360, 180);
        area->setAccessibleName("Items");
        auto* list = new QWidget(area);
        auto* lv = new QVBoxLayout(list);
        for (int i = 1; i <= 14; ++i)
            lv->addWidget(new QLabel(QStringLiteral("Scrollable item %1").arg(i), list));
        area->setWidget(list);
        auto* fade = new ScrollFade(area);
        fade->attach(*area, Qt::Vertical);
        layout->addWidget(area);
    } else if (name == "typography") {
        auto* typo = new Typography(host);
        typo->setFixedWidth(480);
        typo->addH1(QStringLiteral("Typography Scale"));
        typo->addLead(QStringLiteral("A calm, legible hierarchy for native C++ interfaces."));
        typo->addH2(QStringLiteral("Design Principles"));
        typo->addParagraph(QStringLiteral("Every text element derives its color from the active theme roles."));
        typo->addBlockquote(QStringLiteral("Good typography disappears into the content."));
        typo->addInlineCode(QStringLiteral("shadcn::Typography"));
        typo->addList({QStringLiteral("Consistent sizing"), QStringLiteral("Automatic theme reactivity")});
        layout->addWidget(typo);
    } else if (name == "ai-artifact") {
        // [demo:ai-artifact] Inline C++ artifact
        auto* art = new InlineArtifact(host);
        art->setMaximumWidth(540);
        art->setSource(QStringLiteral("#include <print>\nint main() {\n  std::print(\"<div><h2>Sum</h2><Badge>{}</Badge></div>\", 6 * 7);\n}"));
        QObject::connect(art, &InlineArtifact::runRequested, art, [art](quint64 ticket, const QString& source) {
            request(art, "compile", {{"source", source}}, [art, ticket](const QJsonObject& result) {
                art->finish(ticket, {result["stdout"].toString(),
                    (result["diagnostics"].toString() + '\n' + result["stderr"].toString()).trimmed(),
                    result["error"].toString(), result["exitCode"].toInt(-1),
                    result["compileMs"].toDouble(-1), result["runMs"].toDouble(-1)});
            });
        });
        layout->addWidget(art);
        // [/demo:ai-artifact]
    } else if (name == "ai-audio-player") {
        auto* player = new AudioPlayer(host);
        player->setDurationSeconds(145.0);
        player->setCurrentTimeSeconds(42.0);
        layout->addWidget(player);
    } else if (name == "ai-canvas") {
        // [demo:ai-canvas] Canvas
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setStretch(1, 1);
        outer->setAlignment(host, {});
        layout->addWidget(workflow(host));
        // [/demo:ai-canvas]
    } else if (name == "ai-commit") {
        auto* commit = new Commit(host);
        commit->setFixedWidth(480);
        commit->setHash(QStringLiteral("4233ed19a7c0"));
        commit->setMessage(QStringLiteral("feat: trace, code block and ai elements"));
        commit->setAuthor(QStringLiteral("shadcn"));
        commit->setTimestamp(QStringLiteral("Oct 2026"));
        commit->addFile(QStringLiteral("include/shadcn/ai.hpp"), FileChangeStatus::Added, 620, 0);
        commit->addFile(QStringLiteral("CMakeLists.txt"), FileChangeStatus::Modified, 8, 2);
        commit->setOpen(true);
        layout->addWidget(commit);
    } else if (name == "ai-environment-variables") {
        auto* env = new EnvironmentVariables(host);
        env->setFixedWidth(460);
        env->addVariable(QStringLiteral("OPENAI_API_KEY"), QStringLiteral("sk-demo-123456"), true, true);
        env->addVariable(QStringLiteral("MODEL_NAME"), QStringLiteral("gpt-5"), false, false);
        layout->addWidget(env);
    } else if (name == "ai-image") {
        auto* img = new GeneratedImage(host);
        img->setFixedWidth(360);
        QPixmap px(320, 160);
        px.fill(QColor(QStringLiteral("#1e293b")));
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(QStringLiteral("#38bdf8")));
        p.drawEllipse(QPointF(160, 80), 48, 48);
        p.setBrush(QColor(QStringLiteral("#818cf8")));
        p.drawEllipse(QPointF(190, 70), 28, 28);
        p.end();
        img->setPixmap(px);
        img->setPrompt(QStringLiteral("Minimal geometric blue sphere on slate background"));
        layout->addWidget(img);
    } else if (name == "ai-jsx-preview") {
        const auto sample = QStringLiteral(R"jsx(<div className="rounded-lg border bg-card p-6 shadow-sm">
  <div className="flex items-center gap-4 mb-4">
    <div className="h-12 w-12 rounded-full bg-primary/10 flex items-center justify-center">
      <span className="text-primary text-xl font-bold">AI</span>
    </div>
    <div>
      <h2 className="text-lg font-semibold">AI-Generated Component</h2>
      <p className="text-sm text-muted-foreground">Rendered from JSX string</p>
    </div>
  </div>
  <div className="space-y-3">
    <p className="text-sm">This component was dynamically rendered from a JSX string. The JSXPreview component supports streaming mode, automatically closing unclosed tags as content arrives.</p>
    <div className="flex gap-2">
      <span className="inline-flex items-center rounded-full bg-blue-100 px-2.5 py-0.5 text-xs font-medium text-blue-800">React</span>
      <span className="inline-flex items-center rounded-full bg-green-100 px-2.5 py-0.5 text-xs font-medium text-green-800">Streaming</span>
      <span className="inline-flex items-center rounded-full bg-purple-100 px-2.5 py-0.5 text-xs font-medium text-purple-800">Dynamic</span>
    </div>
  </div>
  <div className="mt-4 pt-4 border-t">
    <div className="flex justify-between items-center">
      <span className="text-xs text-muted-foreground">Generated just now</span>
      <button className="px-3 py-1.5 text-sm bg-primary text-primary-foreground rounded-md hover:bg-primary/90 transition-colors">
        Learn more
      </button>
    </div>
  </div>
</div>)jsx");
        auto* replay = new Button(QStringLiteral("Simulate Streaming"), host);
        replay->setVariant(Variant::Outline);
        replay->setButtonSize(ButtonSize::Sm);
        layout->addWidget(replay, 0, Qt::AlignLeft);
        auto* jsx = new JsxPreview(host);
        jsx->setFixedWidth(600);
        jsx->setMinimumHeight(260);
        jsx->setJsx(sample);
        layout->addWidget(jsx);
        auto* clock = new QTimer(jsx);
        clock->setInterval(30);
        QObject::connect(replay, &QPushButton::clicked, jsx, [=] {
            replay->setEnabled(false);
            replay->setText(QStringLiteral("Streaming..."));
            jsx->setStreaming(true);
            jsx->setJsx({});
            clock->start();
        });
        QObject::connect(clock, &QTimer::timeout, jsx, [=] {
            jsx->setJsx(sample.left(jsx->jsx().size() + 15));
            if (jsx->jsx().size() < sample.size()) return;
            clock->stop();
            jsx->setStreaming(false);
            replay->setText(QStringLiteral("Simulate Streaming"));
            replay->setEnabled(true);
        });
    } else if (name == "ai-mic-selector") {
        auto* mic = new MicSelector(host);
        mic->setFixedWidth(384);
        layout->addWidget(mic);
    } else if (name == "ai-open-in-chat") {
        auto* open = new OpenInChat(host);
        open->setPrompt(QStringLiteral("Explain how chadcn maps Radix slots to Qt layouts."));
        layout->addWidget(open, 0, Qt::AlignCenter);
    } else if (name == "ai-package-info") {
        auto* pkg = new PackageInfo(host);
        pkg->setFixedWidth(400);
        pkg->setPackage(QStringLiteral("chadcn"), QStringLiteral("0.1.1"), QStringLiteral("0.2.0"), PackageChangeType::Minor);
        pkg->setDescription(QStringLiteral("Adds Trace, CodeBlock, AI SDK UI core and full AI Elements parity."));
        pkg->addDependency(QStringLiteral("Qt6::Widgets"), QStringLiteral("6.8+"));
        layout->addWidget(pkg);
    } else if (name == "ai-persona") {
        // [demo:ai-persona] Persona
        auto* orb = new Persona(host);
        orb->setFixedSize(176, 176);
        layout->addWidget(orb, 0, Qt::AlignHCenter);
        auto* states = new ButtonGroup(Qt::Horizontal, host);
        QList<Button*> buttons;
        for (const auto& label : {QStringLiteral("Idle"), QStringLiteral("Listening"), QStringLiteral("Thinking"),
                                  QStringLiteral("Speaking"), QStringLiteral("Asleep")}) {
            auto* button = new Button(label, states);
            button->setButtonSize(ButtonSize::Sm);
            button->setVariant(buttons.isEmpty() ? Variant::Default : Variant::Outline);
            states->addButton(*button);
            buttons.append(button);
        }
        for (qsizetype i = 0; i < buttons.size(); ++i) {
            QObject::connect(buttons[i], &Button::clicked, orb, [orb, buttons, i] {
                orb->setState(static_cast<PersonaState>(i));
                for (qsizetype j = 0; j < buttons.size(); ++j)
                    buttons[j]->setVariant(i == j ? Variant::Default : Variant::Outline);
            });
        }
        layout->addWidget(states, 0, Qt::AlignHCenter);
        // [/demo:ai-persona]
    } else if (name == "ai-sandbox") {
        auto* states = new QHBoxLayout;
        states->setSpacing(8);
        layout->addLayout(states);
        layout->setSpacing(16);
        auto* sandbox = new Sandbox(QStringLiteral("primes.py"), host);
        sandbox->setFixedWidth(576);
        layout->addWidget(sandbox);
        QList<Button*> buttons;
        for (const char* label : {"input-streaming", "input-available", "output-available", "output-error"}) {
            buttons.append(new Button(QString::fromLatin1(label), host));
            buttons.last()->setButtonSize(ButtonSize::Sm);
            states->addWidget(buttons.last());
        }
        states->addStretch();
        const auto show = [sandbox, buttons](int chosen) {
            for (int i = 0; i < buttons.size(); ++i)
                buttons[i]->setVariant(i == chosen ? Variant::Default : Variant::Outline);
            using enum ai::ToolUIPartState;
            sandbox->setToolState(std::array{InputStreaming, InputAvailable, OutputAvailable, OutputError}.at(static_cast<std::size_t>(chosen)));
            sandbox->setCode(chosen == 0 ? QStringLiteral("# Generating code...") : QStringLiteral(R"(import math

def calculate_primes(limit):
    sieve = [True] * (limit + 1)
    sieve[0] = sieve[1] = False

    for i in range(2, int(math.sqrt(limit)) + 1):
        if sieve[i]:
            for j in range(i * i, limit + 1, i):
                sieve[j] = False

    return [i for i, is_prime in enumerate(sieve) if is_prime]

print(calculate_primes(50)))"));
            sandbox->setOutput(chosen == 2 ? QStringLiteral("[2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47]")
                               : chosen == 3 ? QStringLiteral("NameError: name 'limits' is not defined\n  File \"primes.py\", line 4")
                                             : QString(),
                               chosen == 3);
        };
        for (int i = 0; i < buttons.size(); ++i)
            QObject::connect(buttons[i], &QPushButton::clicked, sandbox, [show, i] { show(i); });
        show(2);
    } else if (name == "ai-agent") {
        // [demo:ai-agent]
        auto* agent = new Agent(QStringLiteral("Research Agent"), host);
        agent->setFixedWidth(480);
        agent->setModel(QStringLiteral("gpt-5"));
        agent->setInstructions(
            QStringLiteral("Search the web for sources, then summarize findings with citations."));
        agent->addTool(QStringLiteral("web_search"), QStringLiteral("Search the web for a query"),
                       QStringLiteral("{\n  \"query\": \"string\"\n}"));
        agent->addTool(QStringLiteral("fetch_url"), QString{},
                       QStringLiteral("{\n  \"url\": \"string\"\n}"));
        agent->setOutputSchema(
            QStringLiteral("type Output = {\n  summary: string;\n  sources: string[];\n};"));
        layout->addWidget(agent);
        // [/demo:ai-agent]
    } else if (name == "ai-schema-display") {
        auto* sd = new SchemaDisplay(host);
        sd->setFixedWidth(480);
        sd->setEndpoint(QStringLiteral("POST"), QStringLiteral("/v1/chat/completions"), QStringLiteral("Stream assistant UI message parts."));
        sd->addParameter({QStringLiteral("model"), QStringLiteral("string"), true, QStringLiteral("Model identifier")});
        sd->addProperty({QStringLiteral("parts"), QStringLiteral("UIMessagePart[]"), true, QStringLiteral("Structured parts")});
        sd->setExampleJson(QStringLiteral("{\"model\":\"gpt-5\",\"messages\":[]}"));
        layout->addWidget(sd);
    } else if (name == "ai-snippet") {
        auto* sn = new Snippet(QStringLiteral("python3 tools/sync_upstream.py --audit"), host);
        sn->setFixedWidth(440);
        layout->addWidget(sn);
    } else if (name == "ai-speech-input") {
        auto* si = new SpeechInput(host);
        layout->addWidget(si, 0, Qt::AlignCenter);
    } else if (name == "ai-transcription") {
        auto* tr = new Transcription(host);
        tr->setFixedWidth(440);
        tr->setSegments({
            {QStringLiteral("Welcome to chadcn."), 0.0, 4.0},
            {QStringLiteral("All AI Elements and AI SDK UI types are mapped natively."), 4.0, 10.0},
        });
        tr->setCurrentTime(5.0);
        layout->addWidget(tr);
    } else if (name == "ai-voice-selector") {
        auto* vs = new VoiceSelector(host);
        vs->setFixedWidth(420);
        vs->setVoices({
            {QStringLiteral("alloy"), QStringLiteral("Alloy"), QStringLiteral("Neutral"), QStringLiteral("US"), QStringLiteral("Balanced")},
            {QStringLiteral("sage"), QStringLiteral("Sage"), QStringLiteral("Warm"), QStringLiteral("UK"), QStringLiteral("Calm")},
        });
        layout->addWidget(vs);
    } else if (name == "ai-web-preview") {
        auto* wp = new WebPreview(host);
        wp->setFixedSize(480, 280);
        wp->setUrl(QUrl(QStringLiteral("https://ui.shadcn.com/docs/ai-elements")));
        wp->setHtml(QStringLiteral("<h3>AI Elements Preview</h3><p>Native QTextBrowser preview with viewport toggles and console.</p>"));
        wp->addConsoleLog(QStringLiteral("info"), QStringLiteral("Preview mounted"));
        layout->addWidget(wp);
    } else if (name == "themes") {
        // Custom-painted swatch strip reading live theme roles on every repaint.
        class SwatchStrip final : public QWidget {
        public:
            explicit SwatchStrip(QWidget* parent = nullptr) : QWidget(parent) {
                setMinimumSize(620, 62);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            }
        protected:
            void paintEvent(QPaintEvent*) override {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing);
                const auto* current = qobject_cast<const Style*>(QApplication::style());
                const auto theme = current ? current->theme() : Theme::neutral();
                struct Item { Role role; const char* label; };
                constexpr std::array<Item, 10> items{{
                    {Role::Primary, "Primary"},
                    {Role::Secondary, "Secondary"},
                    {Role::Muted, "Muted"},
                    {Role::Accent, "Accent"},
                    {Role::Destructive, "Destructive"},
                    {Role::Chart1, "Chart 1"},
                    {Role::Chart2, "Chart 2"},
                    {Role::Chart3, "Chart 3"},
                    {Role::Chart4, "Chart 4"},
                    {Role::Chart5, "Chart 5"},
                }};
                const auto borderRgba = theme.color(Role::Border);
                const auto border = QColor::fromRgbF(static_cast<float>(borderRgba.r),
                                                    static_cast<float>(borderRgba.g),
                                                    static_cast<float>(borderRgba.b),
                                                    static_cast<float>(borderRgba.a));
                const auto fgRgba = theme.color(Role::Foreground);
                const auto fg = QColor::fromRgbF(static_cast<float>(fgRgba.r),
                                                static_cast<float>(fgRgba.g),
                                                static_cast<float>(fgRgba.b),
                                                static_cast<float>(fgRgba.a));
                const int gap = 8;
                const int count = static_cast<int>(items.size());
                const double w = static_cast<double>(width() - gap * (count - 1)) / count;
                auto f = font();
                f.setPixelSize(11);
                p.setFont(f);
                for (int i = 0; i < count; ++i) {
                    const auto c = theme.color(items[static_cast<std::size_t>(i)].role);
                    const auto fill = QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                                                       static_cast<float>(c.b), static_cast<float>(c.a));
                    const double x = i * (w + gap);
                    p.setBrush(fill);
                    p.setPen(QPen(border, 1.0));
                    p.drawRoundedRect(QRectF(x, 2, w, 36), 6, 6);
                    p.setPen(fg);
                    p.drawText(QRectF(x, 42, w, 18), Qt::AlignCenter,
                               QString::fromLatin1(items[static_cast<std::size_t>(i)].label));
                }
            }
        };

        auto* quickRow = new QHBoxLayout;
        quickRow->setSpacing(6);
        constexpr std::array<ThemePreset, 8> quickPresets{{
            ThemePreset::Neutral, ThemePreset::Blue, ThemePreset::Green, ThemePreset::Rose,
            ThemePreset::Violet, ThemePreset::Orange, ThemePreset::Amber, ThemePreset::Teal
        }};
        for (const auto p : quickPresets) {
            auto label = QString::fromLatin1(Theme::presetName(p).data(),
                                             static_cast<qsizetype>(Theme::presetName(p).size()));
            label[0] = label[0].toUpper();
            auto* btn = new Button(label, host);
            btn->setButtonSize(ButtonSize::Sm);
            btn->setVariant(Variant::Outline);
            QObject::connect(btn, &Button::clicked, host, [p] {
                const auto* current = qobject_cast<const Style*>(QApplication::style());
                const auto mode = current ? current->theme().mode() : ColorMode::Light;
                const auto motion = current ? current->motion() : MotionPolicy::Full;
                install(*qApp, Theme::preset(p, mode), motion);
                for (auto* w : QApplication::topLevelWidgets()) {
                    if (auto* sel = w->findChild<Select*>(QStringLiteral("galleryThemeSelect"))) {
                        const QSignalBlocker block(sel);
                        sel->setCurrentIndex(static_cast<int>(p));
                    }
                    w->update();
                }
            });
            quickRow->addWidget(btn);
        }
        auto* modeBtn = new Button(QStringLiteral("Toggle Light / Dark"), host);
        modeBtn->setButtonSize(ButtonSize::Sm);
        modeBtn->setVariant(Variant::Default);
        QObject::connect(modeBtn, &Button::clicked, host, [] {
            const auto* current = qobject_cast<const Style*>(QApplication::style());
            const auto mode = (current && current->theme().mode() == ColorMode::Dark)
                                  ? ColorMode::Light
                                  : ColorMode::Dark;
            const auto motion = current ? current->motion() : MotionPolicy::Full;
            // Preserve primary color loosely by keeping the top-level selector in sync when present.
            ThemePreset activePreset = ThemePreset::Neutral;
            for (auto* w : QApplication::topLevelWidgets()) {
                if (auto* sel = w->findChild<Select*>(QStringLiteral("galleryThemeSelect"))) {
                    const int idx = sel->currentIndex();
                    if (idx >= 0 && idx < static_cast<int>(ThemePreset::Count))
                        activePreset = static_cast<ThemePreset>(idx);
                    break;
                }
            }
            install(*qApp, Theme::preset(activePreset, mode), motion);
            for (auto* w : QApplication::topLevelWidgets()) {
                if (auto* modeLabelBtn = w->findChild<Button*>(QStringLiteral("galleryModeToggle"))) {
                    modeLabelBtn->setText(mode == ColorMode::Dark ? QStringLiteral("Light mode")
                                                                  : QStringLiteral("Dark mode"));
                }
                w->update();
            }
        });
        quickRow->addStretch();
        quickRow->addWidget(modeBtn);
        layout->addLayout(quickRow);

        layout->addWidget(new SwatchStrip(host));

        auto* bento = new QHBoxLayout;
        bento->setSpacing(12);

        auto* leftCard = new Card(host);
        leftCard->setMinimumWidth(330);
        leftCard->setTitle(QStringLiteral("Buttons & Badges"));
        auto* btnRow = new QHBoxLayout;
        btnRow->setSpacing(6);
        auto* bDef = new Button(QStringLiteral("Primary"), leftCard);
        bDef->setButtonSize(ButtonSize::Sm);
        auto* bSec = new Button(QStringLiteral("Secondary"), leftCard);
        bSec->setButtonSize(ButtonSize::Sm);
        bSec->setVariant(Variant::Secondary);
        auto* bOut = new Button(QStringLiteral("Outline"), leftCard);
        bOut->setButtonSize(ButtonSize::Sm);
        bOut->setVariant(Variant::Outline);
        auto* bDes = new Button(QStringLiteral("Delete"), leftCard);
        bDes->setButtonSize(ButtonSize::Sm);
        bDes->setVariant(Variant::Destructive);
        btnRow->addWidget(bDef);
        btnRow->addWidget(bSec);
        btnRow->addWidget(bOut);
        btnRow->addWidget(bDes);
        leftCard->content().addLayout(btnRow);

        auto* badgeRow = new QHBoxLayout;
        badgeRow->setSpacing(6);
        badgeRow->addWidget(new Badge(QStringLiteral("Default"), leftCard));
        auto* bgSec = new Badge(QStringLiteral("Secondary"), leftCard);
        bgSec->setVariant(Variant::Secondary);
        auto* bgOut = new Badge(QStringLiteral("Outline"), leftCard);
        bgOut->setVariant(Variant::Outline);
        auto* bgDes = new Badge(QStringLiteral("Alert"), leftCard);
        bgDes->setVariant(Variant::Destructive);
        badgeRow->addWidget(bgSec);
        badgeRow->addWidget(bgOut);
        badgeRow->addWidget(bgDes);
        badgeRow->addStretch();
        leftCard->content().addLayout(badgeRow);

        auto* input = new Input(leftCard);
        input->setPlaceholderText(QStringLiteral("Search components..."));
        leftCard->content().addWidget(input);

        auto* ctrlRow = new QHBoxLayout;
        auto* sw = new Switch(leftCard);
        sw->setText(QStringLiteral("Dark mode"));
        sw->setChecked(true);
        auto* cb = new Checkbox(QStringLiteral("Tokens synced"), leftCard);
        cb->setChecked(true);
        ctrlRow->addWidget(sw);
        ctrlRow->addWidget(cb);
        ctrlRow->addStretch();
        leftCard->content().addLayout(ctrlRow);

        auto* prog = new Progress(leftCard);
        prog->setAccessibleName("Token sync");
        prog->setValue(68);
        leftCard->content().addWidget(prog);

        auto* bubble = new Bubble(QStringLiteral("Live tokens update every control."), leftCard);
        bubble->setMinimumHeight(44);
        leftCard->content().addWidget(bubble);
        bento->addWidget(leftCard, 1);

        auto* chartCard = new Card(host);
        chartCard->setMinimumWidth(300);
        chartCard->setTitle(QStringLiteral("Chart Series Palette"));
        auto* chart = new Chart(chartCard);
        chart->setFixedSize(280, 190);
        chart->setLabels({QStringLiteral("Jan"), QStringLiteral("Feb"), QStringLiteral("Mar"), QStringLiteral("Apr"), QStringLiteral("May")});
        (void)chart->setSeries({
            {QStringLiteral("Desktop"), {120, 210, 175, 260, 230}, Role::Chart1},
            {QStringLiteral("Mobile"), {90, 140, 180, 160, 210}, Role::Chart2},
            {QStringLiteral("API"), {60, 110, 130, 150, 190}, Role::Chart3},
        });
        chartCard->content().addWidget(chart);
        bento->addWidget(chartCard, 1);

        layout->addLayout(bento);
    }
    return canvas;
}

QPixmap capture(QWidget& canvas) {
    QWidget* overlay = nullptr;
    if (auto* dialog = canvas.findChild<Dialog*>(QString{}, Qt::FindDirectChildrenOnly)) {
        dialog->open();
        overlay = dialog;
    } else if (auto* popup = qobject_cast<Popover*>(canvas.property("capturePopup").value<QObject*>())) {
        auto* anchor = qobject_cast<QWidget*>(canvas.property("captureAnchor").value<QObject*>());
        if (anchor) {
            popup->showFor(*anchor, qobject_cast<Tooltip*>(popup) ? Side::Top : Side::Bottom);
            overlay = popup;
        }
    }
    QApplication::processEvents();
    const auto snapshot = [](QWidget& w) {
#if defined(SHADCN_GALLERY_GPU) && defined(Q_OS_MACOS)
        // Read the actual Metal result once for explicit gallery exports.
        // QWidget::grab would paint the controls a second time underneath it.
        if (gpu::controlStatistics(w).backend == gpu::Backend::Metal) {
            if (auto* surface = w.findChild<QRhiWidget*>("shadcn3cppControls", Qt::FindDirectChildrenOnly)) {
                auto image = surface->grabFramebuffer();
                image.reinterpretAsFormat(QImage::Format_RGBA8888_Premultiplied);
                return QPixmap::fromImage(std::move(image));
            }
        }
#endif
        return w.grab();
    };
    auto image = snapshot(canvas);
    if (overlay) {
        QPainter painter(&image);
        painter.drawPixmap(canvas.mapFromGlobal(overlay->mapToGlobal(QPoint{})), snapshot(*overlay));
        painter.end();
        overlay->hide();
    }
    return image;
}
} // namespace gallery
