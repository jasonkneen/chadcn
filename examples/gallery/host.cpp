// SPDX-License-Identifier: MIT
#include "host.hpp"
#include "demos.hpp"
#include "werk_page.hpp"

#include <shadcn/ai.hpp>
#include <shadcn/werk_controls.hpp>
#include <shadcn/werk_icons.hpp>
#include <shadcn/werk_layout.hpp>
#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
#endif

namespace gallery {
namespace {
using namespace shadcn;

// Logical pixels, as in the original web gallery. Use the installed Geist family
// and weights rather than OS-specific label fonts or a stylesheet on the app.
QLabel* label(QWidget* parent, const QString& text, int pixels, QFont::Weight weight = QFont::Normal) {
    auto* result = new QLabel(parent);
    result->setTextFormat(Qt::PlainText);
    result->setText(text);
    auto font = result->font();
    font.setPixelSize(pixels);
    font.setWeight(weight);
    result->setFont(font);
    return result;
}

QString titleCase(QString text) {
    text.replace('-', ' ');
    if (!text.isEmpty()) text[0] = text[0].toUpper();
    if (text.startsWith("Ai ")) text.replace(0, 2, "AI");
    return text;
}

QString themeId(ThemePreset preset) {
    const auto name = Theme::presetName(preset);
    return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
}

ThemePreset selectedTheme = ThemePreset::Neutral;
MotionPolicy animation = MotionPolicy::Full;

ColorMode mode() {
    const auto* style = qobject_cast<const Style*>(QApplication::style());
    return style ? style->theme().mode() : ColorMode::Light;
}

int contentWidth(int width) {
#ifdef Q_OS_WASM
    return std::clamp(qRound(width * .9), 1, 1160);
#else
    return std::clamp(width - 40, 1, 1120);
#endif
}

// The page beneath the toolbar uses a single vertical scrollbar. In particular
// an inactive or tall demo must not force the other pages to its width/height.
class PageViewport final : public QScrollArea {
public:
    explicit PageViewport(QWidget* parent) : QScrollArea(parent) {
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWidgetResizable(false);
        setFocusPolicy(Qt::NoFocus);
        auto* surface = new QWidget;
        setWidget(surface);
        surface->setAutoFillBackground(false);
        viewport()->setAutoFillBackground(false);
    }
    void setBody(QWidget* body) {
        body_ = body;
        body_->setParent(widget());
        body_->installEventFilter(this);
        body_->show();
        arrange();
    }
    QSize minimumSizeHint() const override { return {1, 1}; }
    void top() { verticalScrollBar()->setValue(0); }
    void reveal(QWidget* target) {
        if (target) ensureWidgetVisible(target, 0, 12);
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        arrange();
    }
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (obj == body_ && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show)) arrange();
        return QScrollArea::eventFilter(obj, event);
    }
private:
    void arrange() {
        if (!body_ || resizing_) return;
        resizing_ = true;
        const int total = viewport()->width();
        // The composer pans and zooms its own stage and pins its HUD to the
        // viewport; it must not inherit the document pages' margins or scroll.
        if (body_->property("galleryFullBleed").toBool()) {
            widget()->resize(viewport()->size());
            body_->setGeometry(widget()->rect());
            resizing_ = false;
            return;
        }
        const int w = contentWidth(total);
        // Some child layouts reflow at a width breakpoint in resizeEvent.
        if (body_->width() != w) body_->resize(w, body_->height());
        const int wanted = body_->hasHeightForWidth() ? body_->heightForWidth(w) : body_->sizeHint().height();
        const int h = std::max({wanted, body_->minimumHeight(), body_->minimumSizeHint().height(), 1});
        body_->setGeometry((total - w) / 2, 0, w, h);
        widget()->resize(total, std::max(viewport()->height(), body_->height() + 36));
        resizing_ = false;
    }
    QWidget* body_ = nullptr;
    bool resizing_ = false;
};

// Keep the original component inventory accessible on both platforms. Create
// a preview on first use instead of constructing every animation at startup.
class ComponentBrowser final : public QWidget {
public:
    explicit ComponentBrowser(QWidget* parent) : QWidget(parent) {
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(16);
        column->setSizeConstraint(QLayout::SetNoConstraint);
        auto* row = new QHBoxLayout;
#ifdef Q_OS_WASM
        title_ = label(this, {}, 32, QFont::Bold);
        title_->setWordWrap(true);
        auto font = title_->font();
        font.setLetterSpacing(QFont::AbsoluteSpacing, -1.2);
        title_->setFont(font);
        column->addWidget(title_);
        row->addWidget(label(this, tr("Preview"), 14, QFont::DemiBold));
#else
        row->addWidget(label(this, tr("Components"), 20, QFont::DemiBold));
#endif
        row->addStretch();
        picker_ = new SearchSelect(this);
        picker_->setObjectName("componentPicker");
        picker_->setAccessibleName(tr("Choose component"));
        picker_->setSearchPlaceholder(tr("Find a component…"));
        picker_->setMaximumWidth(300);
        picker_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        QList<SettingsSelect::Option> choices;
        for (const auto& name : components())
            if (!name.startsWith("werk-")) choices.append({name, titleCase(name)});
        picker_->setOptions(choices);
        row->addWidget(picker_, 1);
        column->addLayout(row);
        holder_ = new QScrollArea(this);
        holder_->setFrameShape(QFrame::NoFrame);
        holder_->setWidgetResizable(true);
        holder_->setMinimumHeight(480);
        column->addWidget(holder_);
        connect(picker_, &SearchSelect::activated, this, [](const QString& name) { navigate("component-" + name); });
    }
    void open(const QString& name) {
        // The picker updates its value before activated() is emitted. Track
        // the displayed demo separately so a click actually changes the page.
        if (name == displayed_) return;
        displayed_ = name;
        picker_->setValue(name);
#ifdef Q_OS_WASM
        title_->setText(titleCase(name));
#endif
        auto* body = demo(name, holder_);
        holder_->setWidget(body);
        holder_->setFixedHeight(std::clamp(body->sizeHint().height(), 480, 780));
    }
private:
#ifdef Q_OS_WASM
    QLabel* title_;
#endif
    SearchSelect* picker_;
    QScrollArea* holder_;
    QString displayed_;
};

class GalleryWindow;
QPointer<GalleryWindow> active;

class GalleryWindow final : public QWidget {
public:
    GalleryWindow() {
        setObjectName("gallery");
        setWindowTitle("chadcn");
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        column->setSizeConstraint(QLayout::SetNoConstraint);
        auto* header = new QWidget(this);
        header->setFixedHeight(56);
        auto* row = new QHBoxLayout(header);
        row->setContentsMargins(20, 0, 20, 0);
        row->setSpacing(10);
#ifdef Q_OS_WASM
        headerRow_ = row;
        header->setFixedHeight(72);
        auto* marker = new QWidget(header);
        marker->setFixedSize(8, 8);
        marker->setStyleSheet("background-color: #f44d20");
        row->addWidget(marker);
        auto* brand = label(header, tr("LIVE DEMO"), 11, QFont::Bold);
        auto type = brand->font();
        type.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        brand->setFont(type);
#else
        auto* brand = label(header, "chadcn", 16, QFont::DemiBold);
#endif
        row->addWidget(brand);
#ifdef Q_OS_WASM
        build_ = new Badge(QStringLiteral("Qt %1 · C++23 · WebAssembly").arg(qVersion()), header);
#else
        build_ = new Badge(QStringLiteral("Qt %1 · C++23 · Desktop").arg(qVersion()), header);
#endif
        build_->setVariant(Variant::Secondary);
        auto buildFont = font();
        buildFont.setPixelSize(12);
        build_->setFont(buildFont);
        row->addWidget(build_);
        row->addStretch();
        caption_ = label(header, tr("Theme"), 12);
        caption_->setForegroundRole(QPalette::PlaceholderText);
        row->addWidget(caption_);
        theme_ = new SettingsSelect(header);
        theme_->setObjectName("galleryThemeSelect");
        theme_->setAccessibleName(tr("Color theme"));
        theme_->setButtonSize(ButtonSize::Sm);
        theme_->setIconSize({14, 14});
        theme_->setFixedHeight(32);
        theme_->setPopupAlign(PopupAlign::End);
        QList<SettingsSelect::Option> choices;
        for (int i = 0; i < static_cast<int>(ThemePreset::Count); ++i) {
            const auto name = themeId(static_cast<ThemePreset>(i));
            choices.append({name, titleCase(name)});
        }
        theme_->setOptions(choices);
        row->addWidget(theme_);
        mode_ = new Button({}, header);
        mode_->setObjectName("galleryModeToggle");
        mode_->setVariant(Variant::Outline);
        mode_->setButtonSize(ButtonSize::Sm);
        mode_->setIconSize({16, 16});
        row->addWidget(mode_);
        column->addWidget(header);
#ifndef Q_OS_WASM
        column->addWidget(new Separator(Qt::Horizontal, this));
#endif

        nav_ = new QWidget(this);
        nav_->setFixedHeight(74);
        tabs_ = new PanelSubTabs(nav_);
        tabs_->setObjectName("galleryTabs");
        tabs_->setAccessibleName(tr("Gallery pages"));
        compact_ = new SettingsSelect(nav_);
        compact_->setObjectName("galleryPagePicker");
        compact_->setAccessibleName(tr("Gallery pages"));
        const QList<SettingsSelect::Option> destinations{
            {"apps", tr("Apps")}, {"agent-composer", tr("Agent Composer")}, {"collections", tr("Collections")},
            {"werk", tr("Werk")}, {"blocks", tr("Blocks")},
            {"elements", tr("AI Elements")}, {"workflow", tr("Workflow")}, {"themes", tr("Themes & Core")},
            {"chat", tr("Transcript")}, {"components", tr("Components")},
        };
        for (const auto& dest : destinations) {
            tabs_->addTab(dest.value, dest.label);
            tabs_->button(dest.value)->setObjectName("tab-" + dest.value);
        }
        compact_->setOptions(destinations);
#ifdef Q_OS_WASM
        // Browser links provide native URL, keyboard and open-in-new-tab behavior.
        nav_->hide();
#else
        column->addWidget(nav_);
#endif
        pages_ = new QStackedWidget(this);
        pages_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        column->addWidget(pages_, 1);
        connect(tabs_, &PanelSubTabs::activated, this, &navigate);
        connect(compact_, &SettingsSelect::activated, this, &navigate);
        connect(theme_, &SettingsSelect::activated, this, [](const QString& name) {
            for (int i = 0; i < static_cast<int>(ThemePreset::Count); ++i) {
                const auto id = static_cast<ThemePreset>(i);
                if (themeId(id) == name) return chooseTheme(id);
            }
        });
        connect(mode_, &Button::clicked, this, [this] {
            changeMode(mode() == ColorMode::Dark ? ColorMode::Light : ColorMode::Dark);
        });
        connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* current) {
            if (!current || current->focusPolicy() == Qt::NoFocus || current->window() != this) return;
            auto* viewport = views_.value(route_);
            if (viewport && viewport->isAncestorOf(current) && current->hasFocus() && current->isVisible()) {
                // Don't scroll a whole page merely because a large view received focus.
                if (current->height() < viewport->viewport()->height()) viewport->reveal(current);
            }
        });
        updateMode();
    }
    ~GalleryWindow() override {
        disconnect(qApp, nullptr, this, nullptr);
        active.clear();
    }
#ifdef Q_OS_WASM
    // The canvas is one part of a page. Past its first or last control the focus goes on to the
    // page's own, where Qt would start again from the other end and never let go.
    bool focusNextPrevChild(bool next) override {
        QPointer<QWidget> from = focusWidget();
        if (!QWidget::focusNextPrevChild(next)) return false;
        auto* to = focusWidget();
        if (!from || from == to || QApplication::activePopupWidget()) return true;
        for (auto* widget = nextInFocusChain(); widget != this; widget = widget->nextInFocusChain()) {
            if (widget != from && widget != to) continue;
            if ((widget == from) != next) {
                to->clearFocus();
                emscripten::val::module_property("leaveGallery")(next);
            }
            break;
        }
        return true;
    }
#endif
    void changeMode(ColorMode value) {
        install(*qApp, Theme::preset(selectedTheme, value), animation);
        updateMode();
    }
    void open(QString slug) {
        const auto* currentTab = tabs_->button(slug);
        QString page;
        if (currentTab) page = slug;
        else if (isCollection(slug)) page = "collections";
        else if (slug.startsWith("werk-") && components().contains(slug)) page = "werk";
        else if (slug.startsWith("component-") && components().contains(slug.mid(10))) page = "components";
        else if (slug == "studio" || slug == "agent-chat") page = "apps";
        else page = slug = "apps";
        // Dismiss transient windows when using the browser's back/forward buttons.
        if (auto* popup = QApplication::activePopupWidget()) popup->close();
        route_ = page;
        tabs_->setCurrentValue(page);
        compact_->setValue(page);
        auto*& view = views_[page];
        if (!view) {
            view = new PageViewport(pages_);
            view->setObjectName("page-" + page);
            pages_->addWidget(view);
            view->setBody(makeBody(page, view->widget()));
        }
        pages_->setCurrentWidget(view);
        if (page == "collections") openCollection(collections_, slug);
        if (page == "werk") werk_->open(slug);
        if (page == "components") browser_->open(slug == "components" ? "button" : slug.mid(10));
        view->top();
        if (slug == "studio") QTimer::singleShot(0, view, [view] { view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum()); });
        setProperty("currentPage", slug);
        setWindowTitle(tabs_->button(page)->accessibleName() + QStringLiteral(" · chadcn"));
#ifdef Q_OS_WASM
        emscripten::val::module_property("routeChanged")(slug.toStdString(), page.toStdString());
#endif
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        const int w = event->size().width();
        const int bodyWidth = contentWidth(w);
#ifdef Q_OS_WASM
        const int gutter = (w - bodyWidth) / 2;
        headerRow_->setContentsMargins(gutter, 0, gutter, 0);
#else
        const bool compact = bodyWidth < tabs_->sizeHint().width();
        tabs_->setVisible(!compact);
        compact_->setVisible(compact);
        tabs_->setGeometry((w - bodyWidth) / 2, 20, tabs_->sizeHint().width(), 36);
        compact_->setGeometry((w - bodyWidth) / 2, 20, bodyWidth, 34);
#endif
        caption_->setVisible(w >= 480);
        build_->setVisible(w >= 710);
        theme_->setFixedWidth(w < 360 ? 104 : 120);
        updateMode();
    }
private:
    void updateMode() {
        theme_->setValue(themeId(selectedTheme));
        const auto dark = mode() == ColorMode::Dark;
        const auto text = dark ? tr("Light mode") : tr("Dark mode");
        const bool small = width() < 410;
        mode_->setAccessibleName(text);
        mode_->setToolTip(text);
        mode_->setButtonSize(small ? ButtonSize::IconSm : ButtonSize::Sm);
        mode_->setText(small ? QString{} : text);
        mode_->setIcon(small ? werkIcon(dark ? "sun" : "moon") : QIcon{});
#ifdef Q_OS_WASM
        emscripten::val::module_property("themeChanged")(themeId(selectedTheme).toStdString(), dark);
#endif
    }
    QWidget* makeBody(const QString& page, QWidget* parent) {
        if (page == "agent-composer") return agentComposerPage(parent);
        if (page == "collections") {
            collections_ = collectionsPage(parent);
            return collections_;
        }
        if (page == "werk") {
            werk_ = new WerkPage(parent);
            return werk_;
        }
        if (page == "components") {
            browser_ = new ComponentBrowser(parent);
            return browser_;
        }
        if (page == "blocks") return blocksPage(parent);
        if (page == "elements") return elementsPage(parent);
        if (page == "workflow") return section(parent, tr("Workflow editor"),
            tr("Switch the design without changing the graph. Drag between compatible sockets to connect nodes."),
            workflow(parent), "workflow");
        if (page == "themes") return themesPage(parent);
        if (page == "chat") return section(parent, tr("Transcript model"),
            tr("A scripted conversation using the C++ ChatTranscript model."), transcriptPage(parent), "transcript");
        auto* apps = new QWidget(parent);
        auto* stack = new QVBoxLayout(apps);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(40);
        stack->setSizeConstraint(QLayout::SetNoConstraint);
        stack->addWidget(section(apps, tr("Agent Chat"),
            tr("Chat with Claude Code, Codex or a local agent over the Agent Client Protocol."), agentPage(apps), "agent"));
        stack->addWidget(section(apps, tr("C++ Studio"),
            tr("Write C++23 or ask an agent to help. Compile and run it locally as WebAssembly."), studioPage(apps), "studio"));
        return apps;
    }
#ifdef Q_OS_WASM
    QHBoxLayout* headerRow_;
#endif
    QLabel* caption_;
    Badge* build_;
    SettingsSelect* theme_;
    Button* mode_;
    QWidget* nav_;
    PanelSubTabs* tabs_;
    SettingsSelect* compact_;
    QStackedWidget* pages_;
    QHash<QString, PageViewport*> views_;
    QString route_;
    QWidget* collections_ = nullptr;
    WerkPage* werk_ = nullptr;
    ComponentBrowser* browser_ = nullptr;
};
} // namespace

QWidget* shell(const QString& initial, ThemePreset preset, MotionPolicy motion) {
    selectedTheme = preset;
    animation = motion;
    active = new GalleryWindow;
    active->open(initial);
    return active;
}

void navigate(const QString& slug) { if (active) active->open(slug); }
ThemePreset currentTheme() { return selectedTheme; }
void chooseTheme(ThemePreset preset) {
    if (preset >= ThemePreset::Count || selectedTheme == preset) return;
    selectedTheme = preset;
    if (active) active->changeMode(mode());
}
void setReducedMotion(bool reduced) {
    animation = reduced ? MotionPolicy::Reduced : MotionPolicy::Full;
    if (active) active->changeMode(mode());
}

QWidget* section(QWidget* parent, const QString& title, const QString& description,
                 QWidget* body, const QString& sourceId) {
    auto* wrapper = new QWidget(parent);
    wrapper->setObjectName("section-" + sourceId);
    auto* column = new QVBoxLayout(wrapper);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(12);
    column->setSizeConstraint(QLayout::SetNoConstraint);
    auto* header = new QHBoxLayout;
    header->setSpacing(12);
    auto* copy = new QVBoxLayout;
    copy->setSpacing(2);
#ifdef Q_OS_WASM
    auto* heading = label(wrapper, title, 23, QFont::Bold);
    auto font = heading->font();
    font.setLetterSpacing(QFont::AbsoluteSpacing, -.7);
    heading->setFont(font);
#else
    auto* heading = label(wrapper, title, 18, QFont::DemiBold);
#endif
    heading->setWordWrap(true);
    copy->addWidget(heading);
    if (!description.isEmpty()) {
        auto* detail = label(wrapper, description, 14);
        detail->setForegroundRole(QPalette::PlaceholderText);
        detail->setWordWrap(true);
        copy->addWidget(detail);
    }
    header->addLayout(copy, 1);
    column->addLayout(header);
    column->addWidget(body);
    if (!sourceId.isEmpty()) {
        auto* tabs = new PanelSubTabs(wrapper);
        tabs->setAccessibleName(title + QObject::tr(" view"));
        tabs->setObjectName(sourceId + "-view");
        tabs->addTab("preview", QObject::tr("Preview"));
        tabs->addTab("source", "C++");
        tabs->button("source")->setObjectName(sourceId + "-source");
        tabs->button("preview")->setObjectName(sourceId + "-preview");
        header->addWidget(tabs, 0, Qt::AlignBottom);
        QObject::connect(tabs, &PanelSubTabs::activated, wrapper,
                         [wrapper, column, sourceId, body, code = static_cast<QWidget*>(nullptr)](const QString& choice) mutable {
            if (choice == "source" && !code) {
                code = sourceView(sourceId, wrapper);
                column->addWidget(code);
            }
            body->setVisible(choice == "preview");
            if (code) code->setVisible(choice == "source");
        });
    }
    return wrapper;
}

QWidget* sourceView(const QString& id, QWidget* parent) {
    // Use Qt resources so the displayed source always comes from the same build,
    // even when the native program has been moved or is running offline.
    QString file;
    if (id.startsWith("collection-")) file = id.mid(11);
    else if (id.startsWith("werk-")) file = QString(id).replace('-', '_');
    else if (id == "workflow") file = "workflow";
    else if (id.startsWith("block-")) file = "blocks";
    else if (id.startsWith("elements-")) file = "elements_page";
    else if (id == "agent" || id == "studio" || id == "transcript") file = id + "_page";
    else file = "demos";
    file += ".cpp";
    QFile source(":/examples/" + file);
    if (!source.open(QIODevice::ReadOnly)) return label(parent, QObject::tr("Source unavailable: %1").arg(file), 13);
    QString code = QString::fromUtf8(source.readAll());
    const auto start = code.indexOf("// [demo:" + id + "]");
    const auto end = code.indexOf("// [/demo:" + id + "]");
    int line = 1;
    if (start >= 0 && end > start) {
        const auto first = code.indexOf('\n', start) + 1;
        line += static_cast<int>(QStringView(code).left(first).count('\n'));
        code = code.mid(first, end - first);
    }
    auto* view = new CodeBlock(parent);
    view->setObjectName("source-" + id);
    view->setTitle(file);
    view->setAccessibleName(QObject::tr("C++ source: %1").arg(file));
    view->setLineNumbersVisible(true);
    view->setStartLine(line);
    view->setCopyButtonVisible(true);
    view->setMaxContentHeight(600);
    view->setCode(code, "cpp");
    view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return view;
}
} // namespace gallery
