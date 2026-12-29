// SPDX-License-Identifier: MIT
#include "../shell.hpp"
#include <shadcn/ai.hpp>
#include <shadcn/data.hpp>
#include <shadcn/overlays.hpp>
#include <shadcn/navigation.hpp>
#include <QApplication>
#include <QListWidget>
#include <QPainter>
#include <QScrollBar>
#include <QVariantAnimation>
#ifdef Q_OS_MACOS
#import <AppKit/AppKit.h>
#endif

using namespace werkapp;
#define CHECK(condition) do { if (!(condition)) { qCritical() << "failed at" << __LINE__ << #condition; return false; } } while (false)

// Capture the window rather than the panel: grabbing a child omits the
// graphics effect on its ancestors and can conceal a hole in a live overlay.
static bool opaque(QWidget& window, QRect area) {
    QImage image(window.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    window.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
    CHECK(!area.isEmpty() && image.rect().contains(area));
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            if (image.pixelColor(x,y).alpha() != 255) {
                qCritical() << window.metaObject()->className() << "transparent at" << x << y;
                return false;
            }
    return true;
}

static bool checkModal(Dialog& dialog) {
    dialog.setTitle("Confirm changes");
    dialog.content().addWidget(new Input);
    dialog.open();
    CHECK(dialog.isVisible() && dialog.isModal());
    auto* fade = dialog.findChild<QVariantAnimation*>(Qt::FindDirectChildrenOnly);
    CHECK(fade && fade->duration() > 0);
    fade->pause();
    for (int step = 0; step <= 4; ++step) {
        fade->setCurrentTime(fade->duration() * step / 4);
        CHECK(opaque(dialog, dialog.panel().geometry().adjusted(15, 15, -15, -15)));
    }
    dialog.hide();
    return true;
}

static bool checkPopup(Popover& popup) {
    CHECK(popup.isVisible() && popup.windowOpacity() == 1.0);
    const auto* fade = popup.findChild<QVariantAnimation*>(Qt::FindDirectChildrenOnly);
    CHECK(!fade || fade->state() == QAbstractAnimation::Stopped);
    CHECK(opaque(popup, popup.rect().adjusted(8, 8, -8, -8)));
    popup.hide();
    return true;
}

static bool checkPickers(QWidget& owner) {
    ModelSelector selector(&owner);
    selector.setSearchEnabled(true);
    QList<ModelOption> choices;
    for (int i=0; i<26; ++i)
        choices.append({QString::number(i), QString("Test model %1").arg(i), {}, {}, {}, "128K"});
    selector.setModels(choices);
    selector.show();
    auto* picker = selector.findChild<Popover*>(Qt::FindDirectChildrenOnly);
    CHECK(picker);
    auto* command = picker->findChild<Command*>();
    CHECK(command);
    picker->content().setSpacing(0);
    picker->content().addWidget(new Separator(Qt::Horizontal));
    picker->content().addWidget(new QLabel("Context · 128K"));
    selector.modelButton().click();
    QApplication::processEvents();
    CHECK(command->isVisible() && command->list().verticalScrollBar()->maximum()>0);
    CHECK(command->geometry().left() >= 3 && command->geometry().top() >= 3);
    CHECK(checkPopup(*picker));
    for (auto* choice : QList<SettingsSelect*>{new SettingsSelect(&owner), new ChipSelect(&owner), new SearchSelect(&owner)}) {
        choice->setOptions({{"one", "One"}, {"two", "Two"}});
        choice->show();
        choice->showPopup();
        auto* popup = choice->findChild<Popover*>();
        CHECK(popup && checkPopup(*popup));
        delete choice;
    }
    DropdownMenu dropdown(&owner);
    ContextMenu context(&owner);
    for (DropdownMenu* menu : {&dropdown, static_cast<DropdownMenu*>(&context)}) {
        menu->addItem("Open");
        menu->addItem("Close");
        menu->popup(owner.mapToGlobal(QPoint(20, 20)));
        QApplication::processEvents();
        CHECK(menu->isVisible() && menu->windowOpacity() == 1.0);
        CHECK(opaque(*menu, menu->rect().adjusted(8, 8, -8, -8)));
        menu->hide();
    }
    Tooltip tip("Context limit", &owner);
    tip.showFor(owner);
    CHECK(checkPopup(tip));
    HoverCard hover(&owner);
    hover.content().addWidget(new QLabel("Model details"));
    hover.showFor(owner);
    CHECK(checkPopup(hover));
    for (auto* completion : QList<CompletionPicker*>{new MentionPicker(&owner), new SkillPicker(&owner)}) {
        completion->setEntries({{"id", "Example"}});
        completion->showFor(owner);
        CHECK(checkPopup(*completion));
        delete completion;
    }
    return true;
}

static bool checkSlide(Sheet& sheet, QWidget& owner) {
    sheet.open();
    CHECK(sheet.isVisible() && sheet.isModal());
    CHECK(sheet.windowType() != Qt::Sheet && sheet.windowFlags().testFlag(Qt::FramelessWindowHint));
    CHECK(sheet.size() == owner.size());
#ifdef Q_OS_MACOS
    if (QApplication::platformName() == "cocoa") {
        NSView* view = (__bridge NSView*)reinterpret_cast<void*>(sheet.winId());
        CHECK(view.window && !view.window.isSheet && !view.window.isOpaque);
    }
#endif
    auto* animation = sheet.findChild<QVariantAnimation*>(Qt::FindDirectChildrenOnly);
    CHECK(animation && animation->duration() > 0);
    animation->pause();
    const auto start = sheet.panel().pos();
    // Reuse a backing image so each frame must replace any old opaque pixels.
    QImage backing(sheet.size(),QImage::Format_ARGB32_Premultiplied);
    backing.fill(Qt::black);
    const auto alpha = [&] {
        QPainter painter(&backing);
        sheet.render(&painter,QPoint(),QRegion(),QWidget::DrawChildren);
        return backing.pixelColor(4,4).alpha();
    };
    CHECK(alpha() == 0);
    animation->setCurrentTime(animation->duration()/2);
    const auto middle = sheet.panel().pos();
    const int halfway = alpha();
    CHECK(middle != start && halfway > 0 && halfway < 26);
    CHECK(alpha() == halfway);
    const auto visible = sheet.panel().geometry().intersected(sheet.rect());
    CHECK(opaque(sheet, visible.adjusted(12, 12, -12, -12)));
    animation->setCurrentTime(animation->duration());
    CHECK(sheet.panel().pos() != middle && alpha() == 26);
    sheet.reject();
    animation->setCurrentTime(animation->duration());
    CHECK(!sheet.isVisible());
    return true;
}

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    app.setProperty("shadcnOpaqueOverlays", true);
    install(app, Theme::neutral(), MotionPolicy::Full);
    QWidget owner;
    owner.resize(840,560);
    owner.show();
    QApplication::processEvents();
    for (auto mode : {ColorMode::Light, ColorMode::Dark}) {
        auto theme = Theme::neutral(mode);
        SurfaceStyle surfaces;
        surfaces.borderWidth = 3;
        surfaces.frameWidth = 5;
        surfaces.outlined = true;
        theme.setSurfaces(surfaces);
        auto fill = theme.color(Role::Popover);
        fill.a = .4;
        (void)theme.set(Role::Popover, fill);
        install(app, theme, MotionPolicy::Full);
        Dialog dialog(&owner);
        AlertDialog alert(&owner);
        if (!checkModal(dialog) || !checkModal(alert) || !checkPickers(owner)) return 1;
    }
    qInfo() << "PASS: opaque dialogs, alerts, model and choice pickers, menus, hover, tooltip and completions";
    TaskDrawer side(&owner);
    MobileActionSheet bottom(&owner);
    bottom.addAction("sample","Example");
    if (!checkSlide(side,owner) || !checkSlide(bottom,owner)) return 1;
    qInfo() << "PASS: translucent task drawer and bottom sheet on" << app.platformName();
}
