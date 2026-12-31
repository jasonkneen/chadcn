// SPDX-License-Identifier: MIT
#include <shadcn/ai.hpp>
#include <shadcn/canvas.hpp>
#include <shadcn/controls.hpp>
#include <shadcn/effects.hpp>
#include <shadcn/gpu.hpp>
#include <shadcn/overlays.hpp>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QRhiWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTest>
#include <QVBoxLayout>

using namespace shadcn;
namespace {
QRhiWidget* surface(QWidget& root) {
    return root.findChild<QRhiWidget*>("shadcn3cppControls",Qt::FindDirectChildrenOnly);
}
QImage frame(QWidget& root, const QString& name = {}) {
    auto image = gpu::grabControls(root);
    const auto dir = qEnvironmentVariable("SHADCN_GPU_CAPTURES");
    if (!name.isEmpty() && !dir.isEmpty()) {
        QDir().mkpath(dir);
        if (!image.save(QDir(dir).filePath(name+".png"))) qWarning("Failed to save control capture");
    }
    return image;
}
QColor pixel(const QImage& image, int x, int y) {
    return image.pixelColor(qRound(x*image.devicePixelRatio()),qRound(y*image.devicePixelRatio()));
}
void direct(const QWidget& widget) {
    const auto stats = gpu::controlStatistics(widget);
    QVERIFY2(stats.error.isEmpty(),qPrintable(stats.error));
    QCOMPARE(stats.backend,gpu::Backend::Metal);
    QVERIFY(stats.frames>0);
    QVERIFY(stats.draws>0);
    QCOMPARE(stats.rasterTiles,0);
    QCOMPARE(stats.fallbacks,0);
}
class Proof final : public QWidget {
public:
    using QWidget::QWidget;
    int recorded = 0, raster = 0;
    QColor color = Qt::red;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (p.paintEngine()->type()==QPaintEngine::User) ++recorded;
        else ++raster;
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),color);
        p.setBrush(Qt::blue);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRectF(4,4,32,24));
        QPainterPath icon;
        icon.moveTo(48,4);
        icon.lineTo(80,4);
        icon.lineTo(64,28);
        icon.closeSubpath();
        p.fillPath(icon,Qt::green);
        p.setPen(Qt::white);
        p.drawText(QPointF(4,47),QStringLiteral("Metal"));
    }
};
} // namespace

class ControlTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        if (QGuiApplication::platformName()!="cocoa") QSKIP("Metal requires the Cocoa platform");
        shadcn::install(*qApp,Theme::neutral(),MotionPolicy::Reduced);
    }
    void init() { QVERIFY(gpu::install({.syncToDisplay=false})); }
    void cleanup() { gpu::uninstall(); }

    void genuinePaintAndCache() {
        QWidget root;
        root.resize(240,150);
        Proof probe(&root);
        probe.setGeometry(20,20,120,72);
        QVERIFY(!gpu::attachControls(probe));
        QVERIFY(gpu::attachControls(root));
        QVERIFY(!gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        QTRY_VERIFY(probe.recorded>0);
        QCOMPARE(probe.raster,0);
        auto before = frame(root,"control-proof");
        direct(root);
        const auto stats = gpu::controlStatistics(probe);
        QCOMPARE(stats.uploads,0);
        QCOMPARE(stats.computed,0);
        QCOMPARE(stats.glyphs,5);
        QCOMPARE(stats.textRuns,1);
        QCOMPARE(stats.paths,1);
        QVERIFY(stats.shapes>=2);
        QCOMPARE(stats.draws,1);
        QCOMPARE(pixel(before,39,33),QColor(Qt::blue));
        QCOMPARE(pixel(before,84,33),QColor(Qt::green));
        QCOMPARE(pixel(before,116,46),QColor(Qt::red));
        probe.color = Qt::yellow;
        probe.update(QRect(88,20,20,20));
        QTRY_VERIFY(gpu::controlStatistics(root).frames>stats.frames);
        const auto after = frame(root);
        QCOMPARE(pixel(after,116,46),QColor(Qt::yellow));
        QCOMPARE(pixel(after,39,33),QColor(Qt::blue));
        QCOMPARE(gpu::controlStatistics(root).uploads,0);
        QCOMPARE(probe.raster,0);
        // Explicit offscreen requests still work and do not change the list.
        auto separate = probe.grab().toImage();
        QCOMPARE(pixel(separate,96,26),QColor(Qt::yellow));
        QVERIFY(probe.raster>0);
        QCOMPARE(frame(root),after);
        QTest::qWait(150);
        const auto settled = gpu::controlStatistics(root).frames;
        QTest::qWait(180);
        QCOMPARE(gpu::controlStatistics(root).frames,settled);
    }

    void editingAndTheme() {
        QWidget root;
        auto* layout = new QVBoxLayout(&root);
        auto* input = new Input(&root);
        input->setPlaceholderText("Enter name");
        auto* box = new Checkbox("Remember this choice",&root);
        auto* toggle = new Switch(&root);
        auto* slider = new Slider(0,100,&root);
        auto* save = new Button("Save settings",&root);
        layout->addWidget(input);
        layout->addWidget(box);
        layout->addWidget(toggle);
        layout->addWidget(slider);
        layout->addWidget(save);
        root.resize(340,280);
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        QTRY_VERIFY(gpu::controlStatistics(root).glyphs>0);
        auto before = frame(root);
        QVERIFY(root.childAt(input->mapTo(&root,input->rect().center()))==input);
        QTest::mouseClick(input,Qt::LeftButton);
        QTest::keyClicks(input,"Ada Lovelace");
        QCOMPARE(input->text(),QStringLiteral("Ada Lovelace"));
        input->setCursorPosition(3);
        QTest::qWait(50);
        auto typed = frame(root,"control-editing");
        direct(*input);
        QVERIFY(typed!=before);
        input->setSelection(0,3);
        QTest::qWait(50);
        auto selected = frame(root,"control-selection");
        QVERIFY(selected!=typed);
        direct(root);
        QTest::mouseClick(toggle,Qt::LeftButton);
        QTest::keyClick(box,Qt::Key_Space);
        QTest::keyClick(slider,Qt::Key_End);
        QVERIFY(box->isChecked());
        QVERIFY(toggle->isChecked());
        QCOMPARE(slider->values().front(),100.);
        QSignalSpy clicked(save,&QPushButton::clicked);
        QTest::mouseClick(save,Qt::LeftButton);
        QCOMPARE(clicked.size(),1);
        root.resize(470,300);
        shadcn::install(root,Theme::neutral(ColorMode::Dark),MotionPolicy::Reduced);
        QTest::qWait(80);
        const auto dark = frame(root,"control-dark");
        direct(root);
        QCOMPARE(dark.size(),root.size()*root.devicePixelRatioF());
        QVERIFY(pixel(dark,2,2).lightness() < pixel(before,2,2).lightness());
        QVERIFY(gpu::controlStatistics(root).glyphs>10);
    }

    void movementClippingAndZOrder() {
        QWidget root;
        root.resize(320,260);
        auto* area = new QScrollArea(&root);
        area->setGeometry(12,12,230,160);
        area->setFrameShape(QFrame::NoFrame);
        auto* body = new QWidget;
        body->resize(200,500);
        area->setWidget(body);
        auto* probe = new Proof(body);
        probe->setGeometry(20,215,120,72);
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        area->verticalScrollBar()->setValue(200);
        QTRY_VERIFY(probe->recorded>0);
        QTest::qWait(50);
        const auto point = probe->mapTo(&root,QPoint(95,26));
        auto scrolled = frame(root);
        QCOMPARE(pixel(scrolled,point.x(),point.y()),QColor(Qt::red));
        auto* other = new Proof(&root);
        other->color = Qt::cyan;
        other->setGeometry(QRect(probe->mapTo(&root,QPoint()),probe->size()));
        other->show();
        other->raise();
        QTRY_VERIFY(other->recorded>0);
        QCOMPARE(pixel(frame(root),point.x(),point.y()),QColor(Qt::cyan));
        other->lower();
        QTest::qWait(40);
        QCOMPARE(pixel(frame(root),point.x(),point.y()),QColor(Qt::red));
        delete other;
        area->verticalScrollBar()->setValue(255);
        QTest::qWait(40);
        QVERIFY(pixel(frame(root),point.x(),3)!=QColor(Qt::red));
        area->verticalScrollBar()->setValue(0);
        QTest::qWait(40);
        QVERIFY(pixel(frame(root),point.x(),point.y())!=QColor(Qt::red));
        direct(root);
    }

    void resizeBeforeNextPaintUsesNewMaskCoordinates() {
        QWidget root;
        root.resize(260, 180);
        Proof child(&root);
        child.setGeometry(24, 16, 100, 70);
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        QTRY_VERIFY(gpu::controlStatistics(root).frames > 0);
        QCOMPARE(pixel(frame(root), 110, 76), QColor(Qt::red));
        // The very next grab must not replay the old, narrower control.
        // Like a splitter, the visible strip starts away from x=0.
        child.resize(190, 100);
        child.setMask(QRegion(151, 10, 1, 85));
        const auto image = frame(root);
        direct(root);
        QCOMPARE(pixel(image, 175, 92), QColor(Qt::red));
        QCOMPARE(pixel(image, 174, 92), pixel(image, 3, 3));
        QCOMPARE(pixel(image, 176, 92), pixel(image, 3, 3));
        QCOMPARE(pixel(image, 175, 20), pixel(image, 3, 3));
        QCOMPARE(child.raster, 0);
    }

    void masksAndOpacity() {
        QWidget root;
        root.resize(230,180);
        QWidget group(&root);
        group.setGeometry(20,20,180,130);
        auto* fade = new QGraphicsOpacityEffect(&group);
        fade->setOpacity(.5);
        group.setGraphicsEffect(fade);
        Proof child(&group);
        child.setGeometry(2,2,160,110);
        group.setMask(QRegion(0,0,130,65) + QRect(0,75,130,40));
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        QTRY_VERIFY(gpu::controlStatistics(root).frames>0);
        auto first = frame(root,"control-opacity");
        direct(root);
        QVERIFY(child.recorded>0);
        QCOMPARE(child.raster,0);
        QCOMPARE(pixel(first,161,66),pixel(first,3,3));
        QCOMPARE(pixel(first,113,88),pixel(first,3,3));
        const auto blue = pixel(first,40,36);
        QVERIFY(blue.blue()>245 && qAbs(blue.red()-blue.green())<3);
        const auto faded = pixel(first,110,65);
        QVERIFY(faded.red()>240 && faded.green()>110 && faded.green()<145);
        child.color = Qt::cyan;
        child.update();
        fade->setOpacity(.75);
        QTest::qWait(40);
        const auto second = frame(root);
        QVERIFY(pixel(second,110,65).red()<80);
        QCOMPARE(child.raster,0);
    }

    void nativeDialogOwnership() {
        QWidget root;
        root.resize(480,360);
        // The parent traversal must skip a native picker even before open().
        QFileDialog existing(&root);
        existing.setAcceptMode(QFileDialog::AcceptSave);
        QVERIFY(gpu::attachControls(root));
        QVERIFY(!surface(existing));
        QVERIFY(!gpu::attachControls(existing));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        // The application event filter also handles pickers created later.
        QFileDialog native(&root);
        native.setFileMode(QFileDialog::Directory);
        native.ensurePolished();
        QVERIFY(!surface(native));
        // An explicitly widget-based picker remains eligible for Metal.
        QFileDialog widgets(&root);
        widgets.setOption(QFileDialog::DontUseNativeDialog);
        widgets.ensurePolished();
        QVERIFY(surface(widgets));
    }

    void secondaryWindows() {
        QWidget root;
        root.resize(480,360);
        Button toggle("Open",&root);
        toggle.setGeometry(30,30,100,40);
        Dialog dialog(&root);
        dialog.setTitle("Profile");
        dialog.content().addWidget(new Input(&dialog));
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        dialog.open();
        QTRY_VERIFY(gpu::controlStatistics(dialog).frames>0);
        QTRY_VERIFY(gpu::controlStatistics(dialog).glyphs>0);
        frame(dialog,"control-dialog");
        direct(dialog);
        dialog.reject();
        QTRY_VERIFY(!dialog.isVisible());
        // Create this popup after Metal has been attached.
        Popover popup(&root);
        popup.content().addWidget(new Button("Inspect",&popup));
        popup.showFor(toggle);
        QTRY_VERIFY(gpu::controlStatistics(popup).frames>0);
        QTRY_VERIFY(gpu::controlStatistics(popup).glyphs>0);
        direct(popup);
        QCOMPARE(popup.findChildren<QRhiWidget*>("shadcn3cppControls").size(),1);
        popup.hide();
        direct(root);
    }

    void detachAndDockWindow() {
        QWidget root;
        root.resize(360,240);
        QWidget panel(&root);
        panel.setGeometry(20,20,200,150);
        Proof child(&panel);
        child.setGeometry(5,5,150,120);
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        for (int round=0; round<2; ++round) {
            panel.setParent(&root,Qt::Window);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            QTRY_VERIFY(surface(panel) && surface(panel)->isVisible());
            QTRY_VERIFY(gpu::controlStatistics(panel).glyphs>0);
            const int recorded = child.recorded;
            child.color = Qt::yellow;
            child.update();
            QTRY_VERIFY(child.recorded > recorded);
            QCOMPARE(pixel(frame(panel),108,42),QColor(Qt::yellow));
            direct(panel);
            panel.hide();
            panel.setParent(&root,Qt::Widget);
            panel.setGeometry(20,20,200,150);
            panel.show();
            child.color = Qt::cyan;
            child.update();
            QTRY_VERIFY(!surface(panel) || !surface(panel)->isVisible());
            QTRY_COMPARE(pixel(frame(root),128,62),QColor(Qt::cyan));
            direct(root);
            QCOMPARE(gpu::controlStatistics(root).surfaces,0);
        }
        QCOMPARE(child.raster,0);
        gpu::setControlsEnabled(root,false);
        QVERIFY(!root.testAttribute(Qt::WA_NoSystemBackground));
        child.update();
        QTRY_VERIFY(child.raster>0);
        gpu::setControlsEnabled(root,true);
        QTRY_VERIFY(gpu::controlStatistics(root).glyphs>0);
        direct(root);
    }

    void nativeLayers() {
        QWidget root;
        root.resize(400,220);
        QWidget scene(&root);
        scene.setGeometry(20,20,360,180);
        cpp3::ui::Color color{0,1,0,1};
        QVERIFY(gpu::attach(scene,[&](cpp3::ui::Frame& list) {
            list.rectangle({0,0,360,180},0,color);
            list.glass({10,10,100,120},8,{1,1,1,.12f},{},2,8);
        }));
        Button button("Above the glass",&scene);
        button.setGeometry(120,60,180,40);
        QVERIFY(gpu::attachControls(root));
        root.show();
        QVERIFY(QTest::qWaitForWindowExposed(&root));
        QTRY_COMPARE(gpu::controlStatistics(root).surfaces,1);
        direct(root);
        QVERIFY(gpu::controlStatistics(root).glyphs>0);
        auto image = frame(root,"control-layers");
        QCOMPARE(pixel(image,320,40),QColor(Qt::green));
        QVERIFY(pixel(image,160,96)!=QColor(Qt::green));
        QSignalSpy clicked(&button,&QPushButton::clicked);
        QTest::mouseClick(&button,Qt::LeftButton);
        QCOMPARE(clicked.size(),1);
        const auto old = gpu::controlStatistics(root).frames;
        color = {1,0,0,1};
        gpu::requestFrame(scene);
        QTRY_VERIFY(gpu::controlStatistics(root).frames>old);
        QTRY_COMPARE(pixel(frame(root),320,40),QColor(Qt::red));
        QCOMPARE(gpu::controlStatistics(root).computed,0);
        QCOMPARE(gpu::controlStatistics(root).uploads,0);
    }

    // Every present of the window waits for a drawable on the UI thread, and a
    // dirty texture used to repaint every control on top of it.
    void animationsShareOneFrame() {
        struct Paints final : QObject {
            int count = 0;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type()==QEvent::Paint) ++count;
                return false;
            }
        } paints;
        QWidget root;
        shadcn::install(root,Theme::neutral(),MotionPolicy::Full);
        root.resize(700,480);
        AnimatedBackdrop wallpaper(&root);
        wallpaper.setGeometry(root.rect());
        QLabel row("Conversation row",&root);
        row.setGeometry(10,10,200,20);
        ShimmerLabel working("Thinking",&root);
        working.setGeometry(10,40,200,20);
        Canvas graph(&root);
        graph.setGeometry(10,80,680,390);
        CanvasGraph data;
        data.nodes = {{"in","Input",{},{},{},{23,40}},{"out","Output",{},{},{},{400,164}}};
        data.edges = {{"path","in","out",{},CanvasEdgeStyle::Animated}};
        QVERIFY(graph.setGraph(data));
        QVERIFY(gpu::attachControls(root));
        root.show();
        QTRY_VERIFY(gpu::statistics(wallpaper).frames>3 && gpu::statistics(graph).frames>3);
        QTest::qWait(200);
        row.installEventFilter(&paints);
        for (const QString edge : {"","path"}) {
            graph.setSelectedEdge(edge);
            QTest::qWait(200);
            paints.count = 0;
            const auto frames = gpu::controlStatistics(root).frames;
            const auto backdrop = gpu::statistics(wallpaper).frames, scene = gpu::statistics(graph).frames;
            QTRY_VERIFY(gpu::statistics(wallpaper).frames>=backdrop+8);
            QTRY_VERIFY(gpu::statistics(graph).frames>=scene+8);
            const auto composed = gpu::controlStatistics(root).frames-frames;
            QVERIFY(composed<=std::max(gpu::statistics(wallpaper).frames-backdrop,gpu::statistics(graph).frames-scene)+2);
            QCOMPARE(paints.count,0);
        }
        direct(root);
        // The composited shimmer still changes on screen.
        wallpaper.setPaused(true);
        QTest::qWait(100);
        const auto text = [&] {
            const auto image = frame(root);
            const int scale = qRound(image.devicePixelRatio());
            return image.copy(10*scale,40*scale,200*scale,20*scale);
        };
        const auto before = text();
        QTRY_VERIFY(text()!=before);
    }
};

QTEST_MAIN(ControlTest)
#include "gpu_controls_test.moc"
