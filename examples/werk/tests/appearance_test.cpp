// SPDX-License-Identifier: MIT
#include "../shell.hpp"
#include <shadcn/ai.hpp>
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include <QSettings>
#include <QScrollArea>
#include <QPainter>
#include <QTemporaryDir>
#include <QVariantAnimation>

using namespace werkapp;
#define CHECK(condition) do { if (!(condition)) { qCritical() << "failed at" << __LINE__ << #condition; return 1; } } while(false)

int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QTemporaryDir sandbox;
    CHECK(sandbox.isValid());
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
    qputenv("WERK_MODEL_SETTINGS",sandbox.filePath("models.json").toUtf8());
    qputenv("N8N_WERK_HOME",sandbox.path().toUtf8());
    Shell shell("settings",Appearance::load(),true);
    shell.show();
    auto settle=[] { for(int i=0; i<8; ++i) QApplication::processEvents(); };
    settle();
    CHECK(shell.dark());
    auto* mode=shell.findChild<SettingsSelect*>("themeMode");
    CHECK(mode && mode->value()=="dark");
    const auto hasType=[](QWidget* owner,const QString& text,int pixels,QFont::Weight weight) {
        for (auto* label : owner->findChildren<QLabel*>(Qt::FindDirectChildrenOnly))
            if (label->text()==text) return label->font().pixelSize()==pixels && label->font().weight()==weight;
        return false;
    };
    auto* header=shell.findChild<PageHeader*>();
    auto* section=shell.findChild<SettingsSection*>();
    auto* setting=qobject_cast<SettingsRow*>(mode->parentWidget());
    CHECK(header && hasType(header,"Editor",14,QFont::Medium));
    CHECK(hasType(header,header->accessibleDescription(),13,QFont::Normal));
    CHECK(section && hasType(section,"Appearance",13,QFont::DemiBold));
    CHECK(hasType(section,section->accessibleDescription(),13,QFont::Normal));
    CHECK(setting && hasType(setting,setting->accessibleDescription(),13,QFont::Normal));
    mode->setValue("light");
    CHECK(!shell.dark());
    for (const QString& id : {"graphite","midnight","oled"}) {
        auto* tile=shell.findChild<QAbstractButton*>("theme-"+id);
        CHECK(tile && tile->isVisible());
        tile->click(); settle();
        CHECK(tile->isChecked() && shell.dark() && !mode->isEnabled());
        CHECK(ink(Role::Background).lightness()<30 && ink(Role::Foreground).lightness()>220);
        CHECK(Appearance::load().theme==id && Appearance::load().mode=="light");
    }
    shell.setReducedMotion(false);
    CHECK(ink(Role::Sidebar)==QColor(Qt::black));
    auto* tile=shell.findChild<QAbstractButton*>("theme-n8n");
    auto* other=shell.findChild<QAbstractButton*>("theme-midnight");
    CHECK(tile && other);
    for (int width : {390,1380}) {
        shell.resize(width,844); settle();
        CHECK(tile->width()>=84 && tile->isVisible() && other->isVisible());
        CHECK((tile->y()==other->y())==(width==1380));
    }
    tile->click(); settle();
    CHECK(!shell.dark() && mode->isEnabled() && mode->value()=="light");
    auto* row=shell.findChild<QAbstractButton*>("nav-settings");
    CHECK(row && row->isVisible());
    for (auto* button : {tile,row}) {
        button->clearFocus(); settle();
        const auto idle=button->grab().toImage();
        button->setFocus(Qt::MouseFocusReason); settle();
        CHECK(button->hasFocus() && button->grab().toImage()==idle);
        button->clearFocus(); button->setFocus(Qt::TabFocusReason); settle();
        CHECK(button->grab().toImage()!=idle);
    }
    // Grab the parent: QFocusFrame paints over its target as a sibling. Compare
    // the perimeter only, leaving room for the text cursor inside the field.
    QWidget host(&shell);
    host.setGeometry(325,100,320,245);
    auto* fields=column(&host);
    auto* input=new Input;
    auto* editor=new Textarea;
    auto* panel=werkapp::scroll(new QWidget);
    fields->addWidget(input); fields->addWidget(editor); fields->addWidget(panel,1);
    host.show(); host.raise(); settle();
    const auto edges=[&host](QWidget* target) {
        const auto r=target->geometry();
        QRegion edge(r);
        edge-=r.adjusted(4,4,-4,-4);
        auto image=host.grab().toImage();
        image.setDevicePixelRatio(1);
        QImage result(image.size(),QImage::Format_ARGB32);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        painter.scale(host.devicePixelRatioF(),host.devicePixelRatioF());
        painter.setClipRegion(edge);
        painter.drawImage(host.rect(),image);
        painter.end();
        return result;
    };
    for (QWidget* target : QList<QWidget*>{input,editor,panel}) {
        row->setFocus(); settle();
        const auto idle=edges(target);
        for (auto reason : {Qt::MouseFocusReason,Qt::TabFocusReason}) {
            target->setFocus(reason); settle();
            CHECK(target->hasFocus() && edges(target)==idle);
            target->clearFocus(); settle();
        }
    }
    qInfo() << "PASS: stable focus borders for inputs, textareas and panels; keyboard highlight retained";

    // Test the painted glyph, not just theme tokens. Ignore the rounded edge
    // so an outline around a blank button cannot satisfy the contrast check.
    host.hide();
    shell.setReducedMotion(true);
    shell.go("new-thread");
    auto* inspector=shell.findChild<QWidget*>("werkInspector");
    CHECK(inspector);
    for (const auto& d : destinations()) {
        if (d.area!=Area::Panel) continue;
        shell.showPanel(d.id.mid(6)); settle();
        PanelAction* selected=nullptr;
        for (auto* tool : inspector->findChildren<PanelAction*>())
            if (tool->isChecked() && tool->accessibleName()==d.title) selected=tool;
        CHECK(selected && selected->isVisible());
        for (const QString& theme : {"light","dark","graphite","midnight","oled"}) {
            if (validMode(theme)) shell.setMode(theme); else shell.setTheme(theme);
            settle();
            const auto image=selected->grab().toImage();
            const int inset=qRound(4*image.devicePixelRatio());
            const int fill=image.pixelColor(image.width()/2,inset).lightness();
            int strokes=0;
            for (int y=inset;y<image.height()-inset;++y)
                for (int x=inset;x<image.width()-inset;++x)
                    if (qAbs(image.pixelColor(x,y).lightness()-fill)>90) ++strokes;
            CHECK(strokes>=8);
        }
    }
    qInfo() << "PASS: selected inspector icons remain visible across all Werk themes";

    shell.go("settings");
    shell.setTheme("n8n");
    shell.setMode("light");
    settle();
    auto& store = shell.userThemes;
    CHECK(store.items().isEmpty());
    // Check the actual grid after reflow, including the last row below the fold.
    auto* last=shell.findChild<QAbstractButton*>("theme-brutal-volt");
    CHECK(last && last->parentWidget()==tile->parentWidget());
    for (int width : {390,720,1380}) {
        shell.resize(width,750); settle();
        CHECK(last->parentWidget()->rect().contains(last->geometry()));
        auto* scroller=last->parentWidget();
        while (scroller && !qobject_cast<QScrollArea*>(scroller)) scroller=scroller->parentWidget();
        CHECK(scroller);
        auto* area=qobject_cast<QScrollArea*>(scroller);
        area->ensureWidgetVisible(last,0,0); settle();
        CHECK(area->viewport()->rect().contains(last->mapTo(area->viewport(),last->rect().center())));
        area->ensureWidgetVisible(tile,0,0); settle();
    }
    CHECK(contrastRatio({0,0,0},{1,1,1})==21.);
    const QString yellow=":root { --color-ink:#fffbea; --color-selected:#ffe600; --color-on-primary:#16120d; }";
    auto selected=shadcn::Theme::neutral(shadcn::ColorMode::Dark);
    UserThemes::apply(selected,yellow);
    CHECK(selected.color(Role::SidebarAccentForeground)==selected.color(Role::PrimaryForeground));
    UserThemes::apply(selected,yellow+" :root { --color-on-selected:#000; }");
    CHECK(selected.color(Role::SidebarAccentForeground)==shadcn::Rgba{});
    int presets=0;
    for (const auto& choice : themes) {
        const QString id=choice.id;
        if (!id.startsWith("brutal-")) continue;
        auto* preset=shell.findChild<QAbstractButton*>("theme-"+id);
        CHECK(preset && preset->isVisible());
        preset->click(); settle();
        CHECK(preset->isChecked() && shell.appearance().theme==id && mode->isEnabled());
        const auto source=UserThemes::templateFor(shell.appearance());
        CHECK(!source.isEmpty() && source==shell.appearance().sourceCss());
        CHECK(UserThemes::validate(source).isEmpty() && UserThemes::unsupported(source).isEmpty());
        CHECK(UserThemes::scheme(source).isEmpty() && !store.save(id,source).isEmpty());
        for (const QString& scheme : {"light","dark"}) {
            shell.setMode(scheme); settle();
            const auto saved=Appearance::load();
            CHECK(saved.theme==id && saved.mode==scheme && saved.fixedMode().isEmpty());
            const auto palette=themeFor(saved);
            const auto& surface=palette.surfaces();
            CHECK(surface.outlined && surface.normal.x>0 && surface.focusWidth>0 && surface.inset.x>0);
            CHECK(shell.dark()==(scheme=="dark") && (ink(Role::Background).lightness()<128)==shell.dark());
            const auto contrast=[&](Role foreground,Role background) {
                return contrastRatio(palette.color(foreground),palette.color(background));
            };
            CHECK(contrast(Role::Foreground,Role::Background)>=4.5);
            CHECK(contrast(Role::MutedForeground,Role::Background)>=4.5);
            CHECK(contrast(Role::PrimaryForeground,Role::Primary)>=4.5);
            CHECK(contrast(Role::SidebarAccentForeground,Role::SidebarAccent)>=4.5);
        }
        ++presets;
    }
    CHECK(presets==8 && store.items().isEmpty());
    shell.setTheme("n8n"); shell.setMode("light"); settle();
    qInfo() << "PASS: eight Brutal presets, scrollable picker, editable CSS, saved modes and contrast";
    CHECK(store.installStarters().isEmpty());
    CHECK(store.find("example") && store.find("catppuccin"));
    CHECK(shell.findChild<QAbstractButton*>("theme-catppuccin"));
    CHECK(!store.save("../escape", ":root{--color-surface:#222}").isEmpty());
    CHECK(!store.save("n8n", ":root{--color-surface:#222}").isEmpty());
    CHECK(!store.save("example", ":root{--color-surface:#222}").isEmpty());
    auto* add = shell.findChild<QAbstractButton*>("createTheme");
    auto* edit = shell.findChild<QAbstractButton*>("editTheme");
    CHECK(add && edit && shell.findChild<QAbstractButton*>("openThemesFolder"));
    add->click(); settle();
    auto* form = shell.findChild<QDialog*>("themeEditor");
    CHECK(form && form->isVisible());
    auto* name = form->findChild<Input*>("themeName");
    auto* css = form->findChild<Textarea*>("themeCss");
    auto* save = form->findChild<QAbstractButton*>("saveTheme");
    CHECK(name && css && save && !save->isEnabled());
    const auto initialSize = shell.size();
    shell.resize(320, 810); settle();
    CHECK(save->width() >= save->sizeHint().width());
    CHECK(css->width() > 200 && css->height() >= css->minimumHeight());
    shell.resize(initialSize); settle();
    auto* request = form->findChild<Input*>("themePrompt");
    auto* ask = form->findChild<Button*>("requestThemeChange");
    CHECK(request && ask);
    request->setText("Make the text warmer");
    CHECK(!ask->isEnabled() && !css->isReadOnly());
    name->setText("night-sky");
    const QString dark = ":root { color-scheme: dark; --color-surface: #090c12; --color-primary: #bb88ff; }";
    css->setPlainText(dark);
    save->click(); settle();
    CHECK(shell.appearance().theme=="night-sky" && shell.dark() && !mode->isEnabled());
    CHECK(ink(Role::Background).name()=="#090c12" && ink(Role::Primary).name()=="#bb88ff");
    CHECK(Appearance::load().theme=="night-sky" && Appearance::load().mode=="light");
    CHECK(UserThemes::read("night-sky")==dark);
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    shell.setReducedMotion(false);
    edit->click(); settle();
    form = shell.findChild<QDialog*>("themeEditor");
    CHECK(form && form->isVisible());
    css = form->findChild<Textarea*>("themeCss");
    CHECK(css && css->toPlainText()==dark);
    auto* fade = form->findChild<QVariantAnimation*>(Qt::FindDirectChildrenOnly);
    CHECK(fade && fade->duration()>0);
    if (fade->state()==QAbstractAnimation::Running) fade->pause();
    auto* strip = form->findChild<QFrame*>("themePreview");
    CHECK(strip && strip->isVisible());
    // Render the whole translucent overlay, not the preview in isolation.
    const auto opaquePreview = [&] {
        QImage image(form->size(),QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        form->render(&image,QPoint(),QRegion(),QWidget::DrawChildren);
        const QRect bounds(strip->mapTo(form,QPoint()),strip->size());
        for (int y=bounds.top(); y<=bounds.bottom(); ++y)
            for (int x=bounds.left(); x<=bounds.right(); ++x)
                if (image.pixelColor(x,y).alpha()!=255) return false;
        return image.pixelColor(2,2).alpha()<255;
    };
    // The preview must cover Settings even before the backdrop starts to dim.
    for (int step=0; step<=4; ++step) {
        fade->setCurrentTime(fade->duration()*step/4);
        settle();
        CHECK(opaquePreview());
    }
    qInfo() << "PASS: theme preview stays opaque throughout the opening transition";
    const auto swatches = css->extraSelections();
    CHECK(swatches.size()==2 && swatches.first().cursor.selectedText()=="#090c12");
    CHECK(swatches.last().format.background().color().name()=="#bb88ff");
    CHECK(!css->document()->isUndoAvailable());
    const QString sampleCss = "/* #abc */ :root { --paint: #abc; --shade: rgb(1 2 3 / 50%); }"
        ":root[data-color-mode='dark'] { --paint: #def; --accent: var(--paint); }";
    const auto colors = UserThemes::colorPreviews(sampleCss,false);
    CHECK(colors.size()==4 && colors.first().color.name()=="#aabbcc");
    CHECK(colors[1].color.alpha()==128 && colors.last().color.name()=="#ddeeff");
    CHECK(sampleCss.mid(colors.last().start,colors.last().length)=="var(--paint)");
    const QString dual = ":root {--color-primary: rgb(100 90 80 / 50%); }"
        ":root[data-color-mode='light'] {--color-surface:#f9faff;}"
        ":root[data-color-mode='dark'] {--color-surface:#121220;}";
    css->setPlainText(dual);
    QEventLoop previewUpdate;
    QTimer::singleShot(160,&previewUpdate,&QEventLoop::quit);
    previewUpdate.exec();
    CHECK(opaquePreview());
    shell.setReducedMotion(true);
    form->findChild<QAbstractButton*>("saveTheme")->click(); settle();
    CHECK(store.items().size()==3 && mode->isEnabled() && !shell.dark());
    CHECK(ink(Role::Background).name()=="#f9faff");
    shell.setMode("dark");
    CHECK(shell.appearance().theme=="night-sky" && ink(Role::Background).name()=="#121220");
    const auto fileName = QDir(store.directory()).filePath("night-sky/theme.css");
    QFile onDisk(fileName);
    CHECK(onDisk.open(QIODevice::WriteOnly|QIODevice::Truncate));
    CHECK(onDisk.write(":root{color-scheme:light;--color-surface:#ffeeaa;}")>0);
    onDisk.close();
    QEventLoop wait;
    QObject::connect(&store,&UserThemes::changed,&wait,&QEventLoop::quit);
    QTimer::singleShot(2500,&wait,&QEventLoop::quit);
    wait.exec();
    CHECK(!shell.dark() && !mode->isEnabled() && mode->value()=="light");
    CHECK(ink(Role::Background).name()=="#ffeeaa");
    CHECK(!store.save("night-sky",dark,&dual).isEmpty());
    CHECK(QFile::remove(fileName)); store.refresh();
    CHECK(shell.appearance().theme=="n8n" && shell.dark() && mode->isEnabled());
    qInfo() << "PASS: custom theme creation, editing, live reload, saved mode and safe fallback";

    // Reproduce high-contrast Werk themes without touching the user's theme folder.
    const QString brutal = R"css(
        :root {
          --color-ink: #000; --color-hairline: #000; --color-input-border: #000;
          --color-surface: #fff4d1; --color-surface-card: #fff; --color-primary: #ffe600;
          --color-on-primary: #000; --color-focus-ring: #0033ff; --color-shadow: #000;
          --border-width: 3px; --border-width-thick: 5px; --divider-width: 0px;
          --radius: 0px; --radius-sm: 0px; --radius-lg: 0px;
          --shadow-hard-xs: 3px 3px 0 var(--color-shadow);
          --shadow-hard-sm: 5px 5px 0 var(--color-shadow);
          --shadow-hard: 8px 8px 0 var(--color-shadow);
          --shadow-hard-lg: 12px 12px 0 var(--color-shadow);
          --shadow-hard-xl: 16px 16px 0 var(--color-shadow);
          --shadow-hard-inset: inset 4px 4px 0 var(--color-shadow);
          --shadow-hard-pressed: 0 0 0 var(--color-shadow);
          --shadow-hard-focus: 0 0 0 4px var(--color-focus-ring), 8px 8px 0 var(--color-shadow);
        }
        :root[data-color-mode='dark'] { --color-shadow: #ff2d95; }
    )css";
    CHECK(UserThemes::unsupported(brutal).isEmpty());
    auto recessed = Theme::neutral();
    const auto overrideCss = brutal + " :root { --shadow-hard-input: var(--shadow-hard-inset); }";
    CHECK(UserThemes::unsupported(overrideCss).isEmpty() && UserThemes::validate(overrideCss).isEmpty());
    UserThemes::apply(recessed, overrideCss);
    CHECK(!recessed.surfaces().input.specified && recessed.surfaces().inset.x==4);
    UserThemes::apply(recessed, brutal + " :root { --shadow-hard-input: none; }");
    CHECK(recessed.surfaces().input.specified && recessed.surfaces().input.y==0);
    CHECK(!UserThemes::unsupported(":root { --made-up: 42px; }").isEmpty());
    CHECK(!UserThemes::validate(":root { --border-width: -1px; }").isEmpty());
    CHECK(!UserThemes::validate(":root { --shadow-hard: 2px 2px 4px red; }").isEmpty());
    CHECK(store.save("brutal-test",brutal).isEmpty());
    shell.setTheme("brutal-test");
    for (const QString& scheme : {"light", "dark"}) {
        shell.setMode(scheme); settle();
        const auto palette = themeFor(shell.appearance());
        const auto& style = palette.surfaces();
        CHECK(palette.radius()==0 && palette.smallRadius()==0 && palette.largeRadius()==0);
        CHECK(style.borderWidth==3 && style.frameWidth==5 && style.dividerWidth==0);
        CHECK(style.xs.x==3 && style.sm.y==5 && style.normal.x==8 && style.lg.y==12 && style.xl.x==16);
        CHECK(style.focusWidth==4 && style.focus.x==8 && style.inset.x==4 && style.pressed.x==0);
        const QColor shadow(scheme=="dark" ? "#ff2d95" : "#000000");
        const auto pixel = [](const QImage& image, int x, int y) {
            return image.pixelColor(QPoint(x,y) * image.devicePixelRatio()).name();
        };
        Button sample("New thread");
        sample.setButtonSize(ButtonSize::Sm);
        sample.resize(160, 36);
        const auto idle = sample.grab().toImage();
        CHECK(pixel(idle,0,0)=="#000000" && pixel(idle,2,12)=="#000000");
        CHECK(pixel(idle,3,12)=="#ffe600" && pixel(idle,159,18)==shadow.name());
        Input filter;
        filter.resize(180, 36);
        const auto field = filter.grab().toImage();
        CHECK(pixel(field,0,0)=="#000000" && pixel(field,2,15)=="#000000");
        CHECK(pixel(field,4,15)=="#fff4d1" && pixel(field,28,4)=="#fff4d1");
        CHECK(pixel(field,179,15)==shadow.name() && pixel(field,28,35)==shadow.name());
        Separator rule(Qt::Horizontal);
        CHECK(rule.sizeHint().height()==0);
        auto* surface = shell.findChild<QWidget*>("werkSurface");
        CHECK(surface && surface->layout()->contentsMargins()==QMargins(5,5,17,17));
        const auto frame = surface->grab().toImage();
        CHECK(pixel(frame,0,0)=="#000000" && pixel(frame,4,32)=="#000000");
        CHECK(pixel(frame,surface->width()-1,42)==shadow.name());
        const auto window = shell.grab().toImage();
        const auto chrome = pixel(window,shell.width()-3,shell.height()-3);
        CHECK(pixel(window,shell.width()/2,2)==chrome);
        CHECK(pixel(window,2,shell.height()/2)==chrome);
        CHECK(pixel(window,shell.width()-3,shell.height()/2)==chrome);
    }
    // The composer uses the larger panel shadow. Check the live
    // square-to-rounded edit against the parent, including transparent corners.
    QWidget backdrop;
    backdrop.resize(440, 160);
    backdrop.setAutoFillBackground(true);
    auto panelPalette = backdrop.palette();
    panelPalette.setColor(QPalette::Window, QColor("#24867b"));
    backdrop.setPalette(panelPalette);
    PromptInput composer(&backdrop);
    composer.setGeometry(10, 10, 420, 140);
    composer.setText("Keep my draft");
    backdrop.show(); settle();
    auto rounded = brutal;
    rounded.replace("--radius: 0px; --radius-sm: 0px; --radius-lg: 0px;",
                    "--radius: 12px; --radius-sm: 6px; --radius-lg: 12px;");
    CHECK(store.save("brutal-test",rounded,&brutal).isEmpty());
    for (const QString& scheme : {"light", "dark"}) {
        shell.setMode(scheme); settle();
        const auto image = backdrop.grab().toImage();
        const auto pixel = [&](int x, int y) {
            return image.pixelColor((composer.pos()+QPoint(x,y))*image.devicePixelRatio()).name();
        };
        const QString shadow = scheme=="dark" ? "#ff2d95" : "#000000";
        CHECK(pixel(0,0)=="#24867b" && pixel(419,139)=="#24867b");
        CHECK(pixel(1,1)=="#24867b" && pixel(1,22)=="#000000");
        CHECK(pixel(5,42)=="#fff4d1" && pixel(90,5)=="#fff4d1");
        CHECK(pixel(415,60)==shadow && pixel(210,136)==shadow);
        CHECK(composer.layout()->contentsMargins()==QMargins(10,8,18,16));
        CHECK(composer.sendButton().geometry().right()<412 && composer.sendButton().geometry().bottom()<132);
    }
    // A focus shadow larger than the resting one must keep its rounded
    // corner. Grab the parent so a second focus overlay is visible as well.
    backdrop.resize(440, 214);
    Button focused("Browse", &backdrop);
    focused.setButtonSize(ButtonSize::Sm);
    focused.setGeometry(10, 162, 126, 36);
    focused.show();
    shell.go("new-workspace"); settle();
    auto* field=shell.findChild<Input*>("workspaceFolder");
    CHECK(field && field->isVisible());
    backdrop.activateWindow(); settle();
    for (const QString& scheme : {"light", "dark"}) {
        shell.setMode(scheme); settle();
        focused.clearFocus(); focused.setFocus(Qt::TabFocusReason); settle();
        CHECK(focused.hasFocus() && focused.property("shadcnKeyboardFocus").toBool());
        const auto image=backdrop.grab().toImage();
        const auto pixel=[&](int x, int y) {
            return image.pixelColor((focused.pos()+QPoint(x,y))*image.devicePixelRatio()).name();
        };
        const QString shadow=scheme=="dark" ? "#ff2d95" : "#000000";
        CHECK(pixel(125,35)=="#24867b" && pixel(124,16)==shadow && pixel(60,34)==shadow);
        CHECK(pixel(116,14)=="#0033ff" && pixel(20,6)=="#ffe600");
        const auto window=shell.grab().toImage();
        const auto fieldPixel=[&](int x, int y) {
            return window.pixelColor(field->mapTo(&shell,QPoint(x,y))*window.devicePixelRatio()).name();
        };
        CHECK(fieldPixel(28,4)=="#fff4d1" && fieldPixel(4,16)=="#fff4d1");
        CHECK(fieldPixel(28,field->height()-1)==shadow && fieldPixel(field->width()-1,16)==shadow);
        CHECK(fieldPixel(0,0)==fieldPixel(-1,0));
    }
    qInfo() << "PASS: keyboard shadow and raised fields survive live theme changes";
    shell.setTheme("n8n"); settle();
    CHECK(composer.layout()->contentsMargins()==QMargins(10,8,10,8));
    CHECK(composer.text()=="Keep my draft");
    qInfo() << "PASS: live rounded composer, outer shadow, toolbar clearance and draft retention";
    CHECK(shell.findChild<QWidget*>("werkSurface")->layout()->contentsMargins()==QMargins(1,1,1,1));
    qInfo() << "PASS: custom strokes, square corners, separators and hard shadows in both modes";
}
