// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "typography.hpp"
#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QPainter>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QStyleHints>
#include <QTimer>
#include <QVariantAnimation>
#include <QUuid>
#include <algorithm>
#ifdef Q_OS_WASM
#include <emscripten/emscripten.h>
#endif

namespace werkapp {
namespace {
constexpr int mobileWidth = 720;
const QString chatTab = QStringLiteral("thread");

const Theme& shellTheme() {
    return qobject_cast<Style*>(QApplication::style())->theme();
}

class Surface final : public QWidget {
public:
    void syncFrame() {
        const auto& style = shellTheme().surfaces();
        const int edge = qCeil(style.frameWidth);
        layout()->setContentsMargins(edge, edge, edge + qCeil(style.lg.x), edge + qCeil(style.lg.y));
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const auto& theme = shellTheme();
        const auto& style = theme.surfaces();
        const auto radius = style.largeRadius >= 0 ? style.largeRadius : theme.radius();
        const auto& shadow = style.lg;
        const auto face = QRectF(rect()).adjusted(0,0,-shadow.x,-shadow.y);
        painter.setRenderHint(QPainter::Antialiasing, radius > 0);
        painter.setPen(Qt::NoPen);
        if (shadow.specified && (shadow.x || shadow.y)) {
            const auto c = shadow.color;
            painter.setBrush(QColor::fromRgbF(float(c.r),float(c.g),float(c.b),float(c.a)));
            painter.drawRoundedRect(face.translated(shadow.x, shadow.y), radius, radius);
        }
        const auto inset = style.frameWidth * .5;
        if (inset > 0) painter.setPen(QPen(ink(Role::Border), style.frameWidth, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        painter.setBrush(ink(Role::Card));
        // The pen is centred on its path. Keep the outside radius concentric
        // with the shadow silhouette, even with a thick frame.
        const auto pathRadius = std::max(0., radius - inset);
        painter.drawRoundedRect(face.adjusted(inset, inset, -inset, -inset), pathRadius, pathRadius);
    }
};

// Clip a revealing pane instead of squeezing its labels and controls through
// every intermediate width. Only the outer splitter participates in the slide.
class PaneClip final : public QWidget {
public:
    explicit PaneClip(QWidget* content) : content_(content) {
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        content_->setParent(this);
    }
    void setSlide(Qt::Orientation axis, int span, bool leading) {
        axis_ = axis;
        span_ = span;
        leading_ = leading;
        fit();
    }
protected:
    void resizeEvent(QResizeEvent*) override { fit(); }
private:
    void fit() {
        const int w = axis_ == Qt::Horizontal ? std::max(width(),span_) : width();
        const int h = axis_ == Qt::Vertical ? std::max(height(),span_) : height();
        content_->setGeometry(leading_ ? width()-w : 0,0,w,h);
    }
    QWidget* content_;
    Qt::Orientation axis_ = Qt::Horizontal;
    int span_ = 0;
    bool leading_ = false;
};

class Splitter final : public QSplitter {
public:
    Splitter() : QSplitter(Qt::Horizontal) {
        setChildrenCollapsible(false);
        setHandleWidth(1);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    }
    QSplitterHandle* createHandle() override {
        class Line final : public QSplitterHandle {
        public:
            using QSplitterHandle::QSplitterHandle;
            void paintEvent(QPaintEvent*) override {
                QPainter p(this);
                const int line = qRound(shellTheme().surfaces().dividerWidth);
                if (line <= 0 && !underMouse()) return;
                const int widthPx = std::max(1, line);
                const auto color = ink(underMouse() ? Role::Ring : Role::Border);
                if (orientation() == Qt::Horizontal) p.fillRect((width()-widthPx)/2, 0, widthPx, height(), color);
                else p.fillRect(0, (height()-widthPx)/2, width(), widthPx, color);
            }
        };
        return new Line(orientation(),this);
    }
};

QStackedWidget* stack() {
    // Hidden pages with large intrinsic hints must not set the window minimum.
    auto* result = new QStackedWidget;
    result->setFrameShape(QFrame::NoFrame);
    result->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    return result;
}
}

Shell::Shell(const QString& initial, Appearance appearance, bool reduced)
    : appearance_(std::move(appearance)) {
#if defined(Q_OS_MACOS) && defined(WERK_GPU)
    // Browser and terminal embed WKWebView in a native child. Keep the Metal
    // compositor in the window backing store so it cannot cover those views.
    if (QApplication::platformName() == "cocoa")
        QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
#endif
#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    // Request full-size content before Cocoa creates the window. The native
    // titlebar remains draggable and keeps the standard traffic-light controls.
    if (QApplication::platformName()=="cocoa") {
        setWindowFlags(windowFlags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
        setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea,false);
    }
#endif
    qApp->setProperty("shadcnQuietFocus",true);
    // Animate the scrim or slide position, never the contents of a Werk overlay.
    qApp->setProperty("shadcnOpaqueOverlays",true);
    appearance_ = userThemes.resolve(appearance_.theme, appearance_.mode);
    connect(&userThemes, &UserThemes::changed, this, [this] {
        const auto next = userThemes.resolve(appearance_.theme, appearance_.mode);
        if (next.theme == appearance_.theme && next.css == appearance_.css) return;
        appearance_ = next;
        appearance_.save();
        applyAppearance(reducedMotion());
    });
    applyAppearance(reduced);
    connect(QGuiApplication::styleHints(),&QStyleHints::colorSchemeChanged,this,&Shell::syncSystemMode);
    setObjectName("werk");
    resize(1380,860);
    setMinimumSize(300,300);
    root_ = stack();
    column(this,0)->addWidget(root_);
    desktop_ = new QWidget;
    root_->addWidget(desktop_);
    auto* layout = column(desktop_,0);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    bar_ = new WindowBar;
    // The surface owns the adjoining edges. Painting them again on the
    // window bar and rail doubles the stroke and leaves corner stubs.
    bar_->setProperty("shadcnSharedEdge", true);
    bar_->setFixedHeight(40);
    bar_->setDraggable(true);
    bar_->layout()->setSpacing(2);
    const bool mac = QApplication::platformName() == "cocoa";
    bar_->layout()->setContentsMargins(mac ? 84 : 8, 4, 8, 4);
    bar_->setSidebarOpen(true);
    bar_->setPanelOpen(false);
    auto panelPolicy = bar_->panelButton().sizePolicy();
    panelPolicy.setRetainSizeWhenHidden(true);
    bar_->panelButton().setSizePolicy(panelPolicy);
    layout->addWidget(bar_);
    pathGap_ = new QWidget;
    path_ = new TabPath;
    path_->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    title_ = text({},13,false,QFont::Medium);
    title_->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    bar_->content().addWidget(pathGap_);
    bar_->content().addWidget(path_);
    bar_->content().addWidget(title_);
    addTab_ = action("New tab", "plus", [this] { openBrowserMenu(); });
    bar_->content().addWidget(addTab_);
    bar_->content().addStretch(1);
    paletteButton_ = action("Search threads, bots, commands…", "search", [this] { showCommands(); });
    bar_->actions().addWidget(paletteButton_);
    connect(bar_,&WindowBar::sidebarToggled,this,[this](bool open) {
        sideOpen_ = open;
        layoutFrame(true);
    });
    connect(bar_,&WindowBar::panelToggled,this,[this](bool open) {
        panelOpen_ = open;
        if (open) loadPanel(panelId_);
        layoutFrame(true);
    });
    connect(&bar_->history(),&NavigationHistory::navigationRequested,this,[this](const QString& key) {
        activateWorkspace(key.section('|',0,0));
        route(key.section('|',1),false);
    });
    connect(path_,&TabPath::ancestorActivated,this,[this] { go("overview"); });
    connect(path_,&TabPath::conversationRequested,this,[this] { go(conversationId_); });
    connect(path_,&TabPath::actionRequested,this,&Shell::handleThreadAction);
    connect(path_,&TabPath::resolveRequested,this,[this] { go("changes"); });
    connect(path_,&TabPath::renameRequested,this,[this](const QString& id, const QString& name) {
        for (auto& t : threads_) if (t.id == id) t.title = name;
        scheduleSave();
        resetOverview();
        updateNavigation();
    });

    phoneBar_ = new QWidget;
    auto* top = row(phoneBar_,2,4);
    if (mac) top->setContentsMargins(76,4,4,4);
    phoneBack_ = action("Back", "chevron-left", [this] {
        if (bar_->history().canGoBack()) back(); else go("inbox");
    });
    phoneTitle_ = text({},16,false,QFont::DemiBold);
    phoneTitle_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    phonePanel_ = action("Panel tools", "panel-right", [this] { sheet(); });
    phoneMenu_ = action("More actions", "ellipsis", [this] { showMobileMenu(); });
    top->addWidget(phoneBack_);
    top->addWidget(phoneTitle_,1);
    top->addWidget(action("Search", "search", [this] { showCommands(); }));
    phonePanel_->setSizePolicy(panelPolicy);
    top->addWidget(phonePanel_);
    top->addWidget(phoneMenu_);
    for (auto* b : phoneBar_->findChildren<PanelAction*>(Qt::FindDirectChildrenOnly)) b->setFixedSize(40,40);
    layout->addWidget(phoneBar_);

    frame_ = new QWidget;
    auto* frameLayout = row(frame_,0);
    frameLayout->setSizeConstraint(QLayout::SetNoConstraint);
    rail_ = new AppRail;
    rail_->setProperty("shadcnSharedEdge", true);
    frameLayout->addWidget(rail_);
    auto* surface = new Surface;
    surface->setObjectName("werkSurface");
    surface->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    split_ = new Splitter;
    column(surface,0,1)->addWidget(split_);
    surface->syncFrame();
    connect(this, &Shell::appearanceChanged, surface, &Surface::syncFrame);
    frameLayout->addWidget(surface,1);
    layout->addWidget(frame_,1);
    sidebar_ = new QWidget;
    sidebar_->setObjectName("werkSidebar");
    sidebar_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    column(sidebar_,0)->setSizeConstraint(QLayout::SetNoConstraint);
    split_->addWidget(new PaneClip(sidebar_));
    inner_ = new Splitter;
    const auto syncDividers = [this] {
        const int width = qRound(shellTheme().surfaces().dividerWidth);
        split_->setHandleWidth(width);
        inner_->setHandleWidth(width);
    };
    syncDividers();
    connect(this, &Shell::appearanceChanged, this, syncDividers);
    split_->addWidget(inner_);
    split_->setStretchFactor(1,1);
    pages_ = stack();
    inner_->addWidget(pages_);
    inner_->setStretchFactor(0,1);
    buildPanel();
    inner_->addWidget(new PaneClip(panel_));
    connect(split_,&QSplitter::splitterMoved,this,[this] {
        sidebarWidth_ = sidebar_->width();
        updatePath();
    });
    connect(inner_,&QSplitter::splitterMoved,this,[this] {
        if (inner_->orientation() == Qt::Horizontal) panelWidth_ = panel_->width();
        else panelHeight_ = panel_->height();
    });
    panes_ = new PaneManager;
    panes_->setPaneFramesVisible(false);
    panes_->setStackBelow(720, 320);
    panes_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    pages_->addWidget(panes_);
    conversations_ = stack();
    panes_->addTab({chatTab, "Chat", "Conversation", icon("messages"),false,false,true},conversations_);
    configurePane(panes_->activePane());
    connect(panes_,&PaneManager::paneAdded,this,&Shell::configurePane);
    connect(panes_,&PaneManager::paneClosed,this,[this] { updateStrips(); });
    connect(panes_,&PaneManager::tabCloseRequested,this,&Shell::closeTab);
    connect(panes_,&PaneManager::newTabRequested,this,[this](const QString& pane, const QString& id) {
        if (id == "new") {
            // A new split needs a distinct document. Do not strand an empty pane.
            for (const QString& candidate : {"new-artifact", "terminal", "document", "explorer", "browser"}) {
                if (panes_->page(candidate)) continue;
                panes_->setActivePane(pane);
                go(candidate);
                return;
            }
            panes_->closePane(pane);
            notify("Open a tab’s menu to move it to a split");
        } else go(id);
    });
    connect(panes_,&PaneManager::currentChanged,this,[this](const QString& id) {
        if (!navigating_ && !id.isEmpty() && pages_->currentWidget() == panes_)
            go(id == chatTab ? conversationId_ : id);
    });
    mobileNav_ = new MobileNavigation;
    mobileNav_->setItems({{"inbox","Inbox",icon("messages")}, {"workspaces","Workspaces",icon("folder")},
                          {"bots","Bots",icon("bot")}, {"more","More",icon("ellipsis")}});
    connect(mobileNav_,&MobileNavigation::activated,this,&Shell::go);
    layout->addWidget(mobileNav_);
    buildShortcuts();
    toasts_ = new Sonner(this);
    toasts_->setMaxVisible(2);
    toasts_->attachTo(*this,ToastPosition::BottomRight);
    connect(&models,&ModelStore::storageError,this,[this](const QString& error) {
        notify("Model settings",error);
    });
    models.load();
    loadState();
    installTypography(*this);
#ifdef Q_OS_WASM
    connect(&agents,&Agents::profilesChanged,this,[this] {
        if (!agents.gitReady() || agents.workspace().isEmpty()) return;
        if (hasWorkspace() && workspaceFolder()==agents.workspace()) return;
        for (const auto& w : workspaces_) if (w.folder==agents.workspace()) {
            activateWorkspace(w.id); buildRail(); updateNavigation(); return;
        }
        const auto id="space-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
        workspaces_.append({id,QFileInfo(agents.workspace()).fileName(),agents.workspace()});
        if (!hasWorkspace()) {
            for (auto& t : threads_) if (t.workspace.isEmpty()) t.workspace=id;
            if (localDocuments_.contains({})) localDocuments_[id]=localDocuments_.take({});
        }
        const auto previous=location_;
        activateWorkspace(id);
        buildRail();
        if (previous.isEmpty() || lookup(previous).area==Area::Start) updateNavigation();
        else go(previous);
    });
    agents.refresh();
#endif
    ensureDefaultWorkspace();
    if (!stateError_.isEmpty()) notify("Workspace storage",stateError_);
    buildRail();
    setRailNames(preferences.value("railNames",false).toBool());
    if (!reduced && preferences.value("reducedMotion").toBool()) setReducedMotion(true);
    refreshFiles();
    const auto start=startupPage(initial);
    const auto first=lookup(start);
    if (first.area==Area::Other || first.area==Area::Panel) route("new-thread",true);
    go(start);
}

void Shell::paintEvent(QPaintEvent*) {
    // Paint the chrome once, including the gutters and the areas exposed by
    // the workspace's rounded corners. The shared title bar and rail are clear.
    QPainter painter(this);
    painter.fillRect(rect(), ink(Role::Sidebar));
    auto tint = ink(Role::Muted);
    tint.setAlphaF(tint.alphaF() * .42f);
    painter.fillRect(rect(), tint);
}
void Shell::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    const bool changed = phone_ != (width() < mobileWidth);
    phone_ = width() < mobileWidth;
    if (changed) updateNavigation(); else layoutFrame();
}

bool Shell::panelAvailable() const {
    const auto area = lookup(location_).area;
    return area == Area::Thread || area == Area::Tab || area == Area::Bots || location_ == "project";
}

void Shell::setPaneExtent(QSplitter* split, QWidget* pane, int target, bool animate) {
    auto* clip = static_cast<PaneClip*>(pane->parentWidget());
    const bool horizontal = split->orientation() == Qt::Horizontal;
    const bool leading = split->indexOf(clip) == 0;
    auto* motion = clip->findChild<QVariantAnimation*>("paneMotion",Qt::FindDirectChildrenOnly);
    const bool smooth = animate && isVisible() && !reducedMotion();
    if (motion) {
        if (smooth && motion->endValue().toInt() == target) return;
        motion->stop();
        delete motion;
    }
    const int from = clip->isHidden() ? 0 : horizontal ? clip->width() : clip->height();
    const auto place = [this,split,clip,leading,horizontal](int extent, bool finished) {
        const int limit = finished ? (horizontal ? 250 : 100) : 0;
        clip->setMinimumSize(horizontal ? limit : 0,horizontal ? 0 : limit);
        clip->setMaximumSize(horizontal ? 640 : QWIDGETSIZE_MAX,horizontal ? QWIDGETSIZE_MAX : 640);
        clip->setVisible(extent > 0);
        if (extent > 0) {
            const int room = (horizontal ? split->width() : split->height()) - split->handleWidth();
            const int other = std::max(1,room-extent);
            split->setSizes(leading ? QList<int>{extent,other} : QList<int>{other,extent});
        }
        if (finished) clip->setSlide(split->orientation(),0,leading);
        if (leading) updatePath();
    };
    if (!smooth || from == target) {
        place(target,true);
        return;
    }
    const int span = horizontal ? pane->width() : pane->height();
    clip->setSlide(split->orientation(),std::max(target,from ? span : 0),leading);
    motion = new QVariantAnimation(clip);
    motion->setObjectName("paneMotion");
    motion->setDuration(210);
    motion->setEasingCurve(QEasingCurve::OutCubic);
    motion->setStartValue(from);
    motion->setEndValue(target);
    connect(motion,&QVariantAnimation::valueChanged,clip,[place](const QVariant& value) { place(value.toInt(),false); });
    connect(motion,&QVariantAnimation::finished,clip,[motion,place,target] {
        motion->setObjectName({});
        place(target,true);
    });
    motion->start(QAbstractAnimation::DeleteWhenStopped);
}

void Shell::layoutFrame(bool animate) {
    const bool side = !phone_ && sideOpen_;
    const bool panel = panelAvailable() && panelOpen_;
    const int left = std::clamp(sidebarWidth_,250,std::max(250,width()-rail_->width()-335));
    const int contentWidth = width() - (side ? left : 0) - (phone_ ? 0 : rail_->width()+10);
    const bool below = dockBottom_ || phone_ || contentWidth < 640;
    const int extent = below ? height() - 65 : contentWidth;
    const int trailing = below ? std::min(panelHeight_, std::max(115,extent/2))
                               : std::min(panelWidth_, std::max(250,extent-320));
    const bool mobile = lookup(location_).area == Area::Mobile || (phone_ && location_=="bots");
    frame_->layout()->setContentsMargins(0,0,phone_ ? 0 : 8,phone_ ? 0 : 8);
    bar_->setVisible(!phone_);
    phoneBar_->setVisible(phone_);
    mobileNav_->setVisible(mobile);
    rail_->setVisible(!phone_);
    bar_->panelButton().setVisible(panelAvailable());
    bar_->setPanelDock(below ? WindowBar::PanelDock::Bottom : WindowBar::PanelDock::End);
    phonePanel_->setVisible(panelAvailable());
    const auto orientation = below ? Qt::Vertical : Qt::Horizontal;
    const bool redock = inner_->orientation() != orientation;
    if (redock) inner_->setOrientation(orientation);
    setPaneExtent(split_,sidebar_,side ? left : 0,animate);
    setPaneExtent(inner_,panel_,panel ? trailing : 0,animate && !redock);
    updatePath();
}

void Shell::updatePath() {
    const auto dest = lookup(location_);
    const bool inThread = dest.area == Area::Thread || dest.area == Area::Tab;
    const auto t = thread(conversationId_);
    const int padding = bar_->layout()->contentsMargins().left() + 3*34 + 4;
    const int target = sidebar_->parentWidget()->isHidden() ? padding : rail_->width()+sidebar_->parentWidget()->width();
    pathGap_->setFixedWidth(std::max(0,std::min(target-padding,width()-padding-560)));
    path_->setVisible(inThread);
    title_->setVisible(!inThread);
    title_->setText(groupName(dest.area).isEmpty() ? dest.title : groupName(dest.area) + "   /   " + dest.title);
    title_->setMaximumWidth(std::max(100,width()-padding-pathGap_->width()-200));
    if (inThread) {
        const QString ancestor = workspaceName();
        const QString pathKey = width() < 860 ? QString{} : ancestor;
        if (path_->property("ancestor").toString() != pathKey) {
            path_->setAncestors(pathKey.isEmpty() ? QStringList{} : QStringList{pathKey});
            path_->setProperty("ancestor",pathKey);
        }
        const auto label = t.id.isEmpty() ? lookup(conversationId_).title : t.title;
        if (path_->threadId() != t.id || path_->title() != label || path_->property("archived").toBool()!=t.archived) {
            path_->setThread(t.id,label,t.archived);
            path_->setProperty("archived",t.archived);
        }
    }
    phoneBack_->setVisible(dest.area != Area::Mobile && location_ != "bots");
    const auto margins = phoneBar_->layout()->contentsMargins();
    int titleWidth = width() - margins.left() - margins.right();
    for (auto* button : phoneBar_->findChildren<PanelAction*>(Qt::FindDirectChildrenOnly))
        if (!button->isHidden() || button->sizePolicy().retainSizeWhenHidden())
            titleWidth -= button->width() + phoneBar_->layout()->spacing();
    phoneTitle_->setText(phoneTitle_->fontMetrics().elidedText(dest.title,Qt::ElideRight,std::max(10,titleWidth)));
    addTab_->setVisible(inThread);
    setWindowTitle(dest.title + " — Werk");
}

void Shell::updateNavigation() {
    const auto dest = lookup(location_);
    auto railId = workspaceId_;
    switch (dest.area) {
    case Area::Settings: railId = "settings"; break;
    case Area::Bots: railId = "bots"; break;
    case Area::Tasks: railId = "tasks"; break;
    case Area::Memory: railId = "memory"; break;
    case Area::Scratchpad: railId = "scratchpad"; break;
    default:
        if (location_ == "recent" || dest.area == Area::Mobile) railId = "recent";
        if (location_ == "new-workspace") railId = location_;
    }
    rail_->setCurrentValue(railId);
    const auto section = dest.area == Area::Mobile ? location_ : railId == "bots" ? "bots" :
        railId == "recent" || dest.area == Area::Thread || dest.area == Area::Tab ? "inbox" :
        dest.area == Area::Workspace ? "workspaces" : "more";
    mobileNav_->setCurrentValue(section);
    rebuildSidebar();
    updateStrips();
    // A route may change which panes are available. Give the incoming page its
    // final viewport immediately; only explicit pane toggles should animate.
    layoutFrame(false);
}

void Shell::go(const QString& id) { route(id,true); }
void Shell::back() {
    if (bar_->history().canGoBack()) bar_->history().back();
    else go(location_ == underlying_ ? home() : underlying_);
}
void Shell::route(const QString& id, bool record) {
    if (navigating_) return;
    const auto dest = lookup(id=="chat" ? startupPage(id) : id);
    if (!destinationEnabled(dest)) {
        notify(dest.title+" is disabled","Enable it in Settings → Feature flags.");
        return route("flags",record);
    }
    if (dest.area == Area::Panel) return showPanel(id.mid(6));
    if (dest.area == Area::Other) return showDialog(id);
    QScopedValueRollback guard(navigating_,true);
    if (dest.id != id && id!="chat") notify("Screen unavailable",id);
    if (location_!=dest.id && (location_=="bot" || location_=="bot-new" || location_=="bots" || location_=="usage"))
        forgetPage(lookup(location_).area==Area::Workspace ? workspaceId_+":"+location_ : location_);
    if (location_!=dest.id && (location_=="recent" || location_=="overview" || location_=="new-workspace"))
        forgetPage(workspaceId_+":"+location_);
    location_ = dest.id;
    const bool threadPage = dest.area == Area::Thread;
    const bool tabPage = dest.area == Area::Tab;
    if (threadPage) {
        const auto active=thread(location_);
        if (!active.id.isEmpty()) activateWorkspace(active.workspace);
        conversationId_=location_;
        threadId_=active.id;
        if (!threadId_.isEmpty()) {
            lastThread_=threadId_;
            for (auto& t : threads_) if (t.id==threadId_) t.unread=false;
        }
    }
    if (record) bar_->history().visit(workspaceId_ + '|' + location_);
    if (threadPage || tabPage || location_ == "overview" || location_ == "welcome" || location_ == "onboarding") underlying_ = location_;
    if (tabPage || threadPage) {
        const auto key = conversationId_ == "new-thread" ? "new-thread:" + workspaceId_ : conversationId_;
        if (!cache_.contains(key)) {
            auto* content = conversationPage(*this,conversationId_);
            content->setObjectName("screen-" + key);
            conversations_->addWidget(content);
            cache_.insert(key,content);
        }
        conversations_->setCurrentWidget(cache_.value(key));
        if (tabPage) openTab(dest); else panes_->setCurrentId(chatTab);
        pages_->setCurrentWidget(panes_);
    } else {
        auto* holder = dest.area == Area::Start ? root_ : pages_;
        const auto key = dest.area == Area::Workspace ? workspaceId_ + ":" + location_ : location_;
        if (!cache_.contains(key)) {
            auto* content = createPage(dest);
            content->setObjectName("screen-" + location_);
            holder->addWidget(content);
            cache_.insert(key,content);
        }
        holder->setCurrentWidget(cache_.value(key));
    }
    if (dest.area != Area::Start) root_->setCurrentWidget(desktop_);
    if (onboarded_) scheduleSave();
    if (panelOpen_ && panelAvailable()) loadPanel(panelId_);
    updateNavigation();
#ifdef Q_OS_WASM
    const auto hash = location_.toUtf8();
    EM_ASM({
        const id = UTF8ToString($0);
        window.history.replaceState(null, "", "#" + encodeURIComponent(id));
        document.title = 'Werk · ' + id;
    },hash.constData());
#endif
}

QWidget* Shell::createPage(const Destination& d) {
#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
    if (d.id.startsWith("diff:")) return diffPage(d.id.mid(5));
#endif
    if (d.id == "usage") return usagePage(*this);
    if (d.id == "context") return conversationPage(*this,d.id);
    if (d.id == "board") return productivityPage(*this,d.id);
    if (d.id == "browser") return browserPage(*this);
    switch (d.area) {
    case Area::Settings: return settingsPage(*this,d.id);
    case Area::Start: return startPage(*this,d.id);
    case Area::Tasks: case Area::Memory: case Area::Scratchpad: return productivityPage(*this,d.id);
    case Area::Bots: case Area::Workspace: return projectsPage(*this,d.id);
    case Area::Mobile: return mobilePage(d.id);
    case Area::Tab: return studioPage(*this,d.id);
    default: Q_UNREACHABLE();
    }
}

void Shell::configurePane(const QString& pane) {
    auto* strip = panes_->strip(pane);
    if (!strip) return;
    QList<NewTabMenu::Choice> choices;
    for (const QString& id : {"new-artifact","terminal","browser","explorer","document","changes","context"}) {
        const auto d = lookup(id);
        choices.append({id,d.title,{},icon(d.glyph)});
    }
    strip->newTabMenu().setChoices(choices);
    updateStrips();
}
void Shell::openBrowserMenu() {
    auto* strip = panes_->strip(panes_->activePane());
    if (strip) strip->newTabMenu().popup(addTab_->mapToGlobal(QPoint(0,addTab_->height())));
}
void Shell::updateStrips() {
    const auto ids = panes_->paneIds();
    for (const auto& pane : ids) {
        auto* strip = panes_->strip(pane);
        strip->setVisible(ids.size() > 1 || strip->count() > 1 || !strip->tabIds().contains(chatTab));
    }
}
void Shell::openTab(const Destination& d) {
    if (d.id.startsWith("file:")) {
        auto& key=preferences["recentFiles/"+workspaceId_];
        auto paths=key.toStringList();
        paths.removeAll(d.id.mid(5)); paths.prepend(d.id.mid(5)); key=paths.mid(0,15);
        scheduleSave();
    }
    if (!panes_->page(d.id)) {
        auto* page = createPage(d);
        page->setObjectName("screen-" + d.id);
        panes_->addTab({d.id,d.title,d.id,icon(d.glyph)},page);
    }
    panes_->setCurrentId(d.id);
    // Re-read even when the tab already existed: status can stay M while
    // the contents change underneath the same Changes entry.
    if (d.id.startsWith("diff:")) emit diffRequested(d.id.mid(5));
}
void Shell::closeTab(const QString& id) {
    if (id == chatTab) return;
    if (panes_->closeTab(id)) {
        updateStrips();
        if (id == location_) go(conversationId_);
    }
}

void Shell::notify(const QString& message,const QString& detail) { toasts_->showToast(message,detail); }
bool Shell::dark() const { return qobject_cast<Style*>(QApplication::style())->theme().mode() == ColorMode::Dark; }
bool Shell::reducedMotion() const { return qobject_cast<Style*>(QApplication::style())->motion() == MotionPolicy::Reduced; }
bool Shell::railNames() const { return rail_->labelsVisible(); }
void Shell::applyAppearance(bool reduced) {
    install(*qApp,themeFor(appearance_),reduced ? MotionPolicy::Reduced : MotionPolicy::Full,14);
    applyTypography(*this);
#ifdef Q_OS_WASM
    const auto background = ink(Role::Sidebar).name().toUtf8();
    EM_ASM({
        document.body.style.backgroundColor = UTF8ToString($0);
        document.documentElement.style.colorScheme = $1 ? "dark" : "light";
    },background.constData(),dark());
#endif
    update();
    emit appearanceChanged();
}
void Shell::setTheme(const QString& id) {
    if (appearance_.theme == id || (!validTheme(id) && !userThemes.find(id))) return;
    appearance_ = userThemes.resolve(id, appearance_.mode);
    appearance_.save();
    applyAppearance(reducedMotion());
}
void Shell::setMode(const QString& mode) {
    if (!validMode(mode)) return;
    if (!appearance_.fixedMode().isEmpty()) appearance_ = {"n8n", mode};
    else if (appearance_.mode == mode) return;
    else appearance_.mode = mode;
    appearance_.save();
    applyAppearance(reducedMotion());
}
void Shell::syncSystemMode() {
    if (appearance_.mode == "system" && appearance_.fixedMode().isEmpty() && dark() != appearance_.dark())
        applyAppearance(reducedMotion());
}
void Shell::setReducedMotion(bool enabled) { if (enabled != reducedMotion()) applyAppearance(enabled); }
void Shell::setRailNames(bool enabled) { rail_->setLabelsVisible(enabled); }

Thread Shell::thread(const QString& id) const {
    for (const auto& t : threads_) if (t.id == id) return t;
    return {};
}
QString Shell::workspaceName() const {
    for (const auto& workspace : workspaces_) if (workspace.id == workspaceId_) return workspace.name;
    return {};
}
void Shell::selectWorkspace(const QString& id) {
    for (const auto& workspace : workspaces_) if (workspace.id==id) {
        activateWorkspace(id);
        for (const auto& t : threads_) if (t.workspace==id && !t.archived) return go(t.id);
        return go("overview");
    }
}
void Shell::forgetPage(const QString& key) {
    auto* page=cache_.take(key);
    if (!page) return;
    if (auto* stack=qobject_cast<QStackedWidget*>(page->parentWidget())) stack->removeWidget(page);
    page->hide();
    page->deleteLater();
}
void Shell::addFileComment(const QString& path, int line, const QString& excerpt, const QString& comment) {
    if (!documents.contains(path) || line<1 || comment.trimmed().isEmpty()) return;
    const auto key="fileComments/"+workspaceId_+"/"+conversationId_;
    auto entries=preferences.value(key).toList();
    entries.append(QVariantMap{{"file",path},{"line",line},{"excerpt",excerpt.left(4096)},
                               {"comment",comment.trimmed()}});
    preferences[key]=entries;
    scheduleSave();
    go(conversationId_);
    emit fileCommentsChanged();
    if (auto* input=conversations_->currentWidget()->findChild<PromptInput*>()) input->editor().setFocus();
}
void Shell::resetWorkspaceViews() {
    // Widget caches (including open editor tabs) must not follow a folder switch.
    changeTargets_.clear();
    QScopedValueRollback guard(navigating_,true);
    for (const auto& pane : panes_->paneIds()) if (auto* strip=panes_->strip(pane)) {
        for (const auto& key : strip->tabIds()) if (key!=chatTab) panes_->closeTab(key);
    }
    for (auto* view : std::as_const(panelPages_)) { panels_->removeWidget(view); view->deleteLater(); }
    panelPages_.clear();
    for (const auto& key : cache_.keys()) {
        const auto area=lookup(key).area;
        if (area==Area::Settings || area==Area::Start) continue;
        if (key.startsWith("thread-") && thread(key).workspace!=workspaceId_) continue;
        forgetPage(key);
    }
    sidebarSection_.clear();
    conversationId_="new-thread";
    threadId_.clear();
    underlying_="new-thread";
}
void Shell::activateWorkspace(const QString& id) {
    if (workspaceId_==id) return;
    if (!id.isEmpty() && std::none_of(workspaces_.cbegin(),workspaces_.cend(),[&](const auto& w){return w.id==id;})) return;
    workspaceId_=id;
    lastThread_.clear();
    resetWorkspaceViews();
    refreshFiles();
    emit workspaceChanged();
    scheduleSave();
}
void Shell::setArchived(const QString& id, bool archived) {
    for (auto& t : threads_) if (t.id == id) t.archived = archived;
    scheduleSave();
    resetOverview();
    emit threadsChanged();
    if (location_ == id && archived) go(hasWorkspace() ? "overview" : "recent"); else updateNavigation();
}
void Shell::resetOverview() {
    sidebarSection_.clear();
    for (const auto& key : cache_.keys()) {
        if (key.endsWith(":overview") || key.endsWith(":recent") || key == "inbox" || key == "workspaces") {
            if (cache_[key] == pages_->currentWidget()) continue;
            forgetPage(key);
        }
    }
}
void Shell::handleThreadAction(const QString& id,const QString& command) {
    if (command == "copy") { QApplication::clipboard()->setText(id); notify("Thread ID copied"); }
    else if (command == "new") go("new-thread");
    else if (command == "fork") {
        if (thread(id).id.isEmpty()) return;
        const auto problem = importThread(QString::fromUtf8(exportThread(id)));
        if (!problem.isEmpty()) notify("Could not fork this thread",problem);
    }
    else if (command == "archive" || command == "restore") setArchived(id,command == "archive");
    else if (command == "delete") {
        auto* confirm = new AlertDialog(this);
        confirm->setAttribute(Qt::WA_DeleteOnClose);
        confirm->setTitle("Delete thread?");
        confirm->setDescription(thread(id).title);
        confirm->actionButton().setText("Delete");
        connect(confirm,&QDialog::accepted,this,[this,id] {
            threads_.removeIf([&](const Thread& t) { return t.id == id; });
            forgetPage(id);
            if (lastThread_==id) lastThread_.clear();
            scheduleSave();
            resetOverview();
            if (threadId_ == id) { threadId_.clear(); conversationId_="new-thread"; }
            go("overview");
        });
        confirm->open();
    }
}
} // namespace werkapp
