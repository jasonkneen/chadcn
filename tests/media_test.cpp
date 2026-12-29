// SPDX-License-Identifier: MIT
#include <shadcn/media.hpp>
#ifdef SHADCN_TEST_MEDIA_METAL
#include <shadcn/gpu.hpp>
#endif
#include <QApplication>
#include <QFileInfo>
#include <QRhiWidget>
#include <QTest>
#include <QMediaMetaData>
#include <QVideoFrame>
#include <QVideoSink>

using namespace shadcn;

class MediaTest final : public QObject {
    Q_OBJECT
private slots:
    void controls() {
        shadcn::install(*qApp, Theme::neutral(), MotionPolicy::Reduced);
        VideoPlayer view;
        QVERIFY(view.findChild<Button*>("videoOpen"));
        QVERIFY(view.findChild<Button*>("videoSettings"));
        QVERIFY(view.findChild<QRhiWidget*>("videoRenderer"));
        QVERIFY(view.findChild<Button*>("videoFullscreen"));
        QVERIFY(!view.isFullScreen());
    }
    void decodeAndPresent() {
        const auto fixture = qEnvironmentVariable("SHADCN_TEST_VIDEO");
        if (!QFileInfo::exists(fixture)) QSKIP("Configure with ffmpeg to generate the media fixture");
        const bool display = QGuiApplication::platformName() != "offscreen";
#ifdef SHADCN_TEST_MEDIA_METAL
        const bool metal = display && gpu::install();
#endif
        VideoPlayer view;
        view.resize(640,360);
        view.audioOutput().setMuted(true);
#ifdef SHADCN_TEST_MEDIA_METAL
        if (metal) QVERIFY(gpu::attachControls(view));
#endif
        if (display) {
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
        }
        view.setSource(QUrl::fromLocalFile(fixture));
        auto& player = view.player();
        QTRY_VERIFY_WITH_TIMEOUT(player.duration() > 0 || player.error()!=QMediaPlayer::NoError,10000);
        QVERIFY2(player.error()==QMediaPlayer::NoError,qPrintable(player.errorString()));
        QVERIFY(player.hasVideo());
        QVERIFY(player.videoSink());
        if (!player.subtitleTracks().isEmpty()) player.setActiveSubtitleTrack(0);
        auto* play = view.findChild<Button*>("videoPlay");
        QVERIFY(play);
        play->click();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying() && player.position() > 350,10000);
        QTRY_VERIFY(player.videoSink()->videoFrame().isValid());
        if (!player.subtitleTracks().isEmpty()) QTRY_VERIFY(!player.videoSink()->subtitleText().isEmpty());
        play->click();
        QTRY_COMPARE(player.playbackState(),QMediaPlayer::PausedState);
        player.setPosition(3500);
        QTRY_VERIFY(player.position() >= 3300);
        if (!display) QSKIP("Frame decoded. Use SHADCN_MEDIA_PLATFORM=cocoa to verify presentation");
#ifdef SHADCN_TEST_MEDIA_METAL
        if (metal) {
            QTRY_VERIFY(gpu::controlStatistics(view).surfaces >= 1);
            auto* layer = view.findChild<QRhiWidget*>("shadcn3cppControls");
            QVERIFY(layer);
            const auto image = layer->grabFramebuffer();
            QVERIFY(!image.isNull());
            const auto stats = gpu::controlStatistics(view);
            QCOMPARE(stats.backend,gpu::Backend::Metal);
            QVERIFY(stats.glyphs > 0);
            QCOMPARE(stats.fallbacks,0);
            QCOMPARE(stats.rasterTiles,0);
            // The color bars should come from the video, above the controls.
            const int y = image.height()/3;
            const QColor a = image.pixelColor(image.width()/12,y);
            const QColor b = image.pixelColor(image.width()/2,y);
            QVERIFY(a != b);
            const auto out = qEnvironmentVariable("SHADCN_TEST_CAPTURE");
            if (!out.isEmpty()) QVERIFY(image.save(out));
            gpu::uninstall();
        }
#endif
    }
};
QTEST_MAIN(MediaTest)
#include "media_test.moc"
