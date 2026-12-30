// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/data.hpp>
#include <QShortcut>
#include <QTimeLine>
#include <QTimer>
#include <QVariantAnimation>

namespace shadcn {

/// Paints behind ordinary child widgets. Pausing leaves the current frame visible.
class AnimatedBackdrop : public QWidget {
    Q_OBJECT
public:
    /// Glass uses a two-pass refractive lens on the GPU and a tinted
    /// translucent panel with the same animation on raster surfaces.
    enum class Pattern { Ripple, Beams, Glass, Aurora, LiquidGlass, Contour, Halftone };
    Q_ENUM(Pattern)

    /// Lengths are logical pixels. Tint, rim and shadow are opacities in [0, 1].
    /// Blur and refraction require a GPU. The other settings also apply in Qt.
    struct GlassSettings {
        double blur = 3.3;        ///< Gaussian radius, 0–12. Zero samples once.
        double refraction = 11;   ///< Displacement at the edge, 0–40.
        double tint = .60;
        double radius = 24;       ///< Corner radius, 0–64.
        double rim = 150. / 255.;
        double shadow = .09;
        bool grid = false;        ///< Draw a reference grid behind the lens.
        bool operator==(const GlassSettings&) const = default;
    };
    /// Single-pass Metal/WebGPU wallpaper. Unset colors follow the theme.
    /// Rate is a multiple of a 36 s loop. Zero freezes at the current phase.
    struct WallpaperSettings {
        QColor background, first, second, third;
        double intensity = 1;    ///< Color mix, 0–1.
        double rate = 1;         ///< Playback rate, 0–3.
        double scale = 1;        ///< Size of the features, 0.35–2.5.
        double quietCenter = 0;  ///< Suppress contrast under central content, 0–1.
        double grain = 3;        ///< Dither strength in 8-bit levels, 0–12.
        double radius = 0;       ///< Outer corner radius, 0–64 logical pixels.
        bool operator==(const WallpaperSettings&) const = default;
    };
    explicit AnimatedBackdrop(QWidget* parent = nullptr);
    [[nodiscard]] WallpaperSettings wallpaperSettings() const { return wallpaper_; }
    void setWallpaperSettings(WallpaperSettings settings);
    [[nodiscard]] GlassSettings glassSettings() const { return glass_; }
    /// Clamp finite values and keep the previous value for non-finite fields.
    /// Changes apply to the current frame, even when playback is paused.
    void setGlassSettings(GlassSettings settings);
    [[nodiscard]] Pattern pattern() const { return pattern_; }
    void setPattern(Pattern pattern);
    /// Normalized position in the loop. Seeking a paused backdrop never starts playback.
    [[nodiscard]] double progress() const { return cycle_.currentValue(); }
    void setProgress(double fraction);
    void setPaused(bool paused);
    [[nodiscard]] bool isPaused() const { return paused_; }
    [[nodiscard]] bool isAnimating() const { return cycle_.state() == QTimeLine::Running; }
    QSize sizeHint() const override;
protected:
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
private:
    void syncMotion();
    bool isWallpaper() const { return pattern_ >= Pattern::Aurora; }
    QTimeLine cycle_{9000};
    WallpaperSettings wallpaper_;
    GlassSettings glass_;
    Pattern pattern_ = Pattern::Ripple;
    bool paused_ = false;
};

/// A single line of plain text, sized for the widest word. Manual changes also
/// work when automatic playback is paused or the theme requests reduced motion.
class MorphingText : public QWidget {
    Q_OBJECT
public:
    explicit MorphingText(QWidget* parent = nullptr);
    void setWords(const QStringList& words);
    [[nodiscard]] const QStringList& words() const { return words_; }
    [[nodiscard]] QString text() const { return words_.value(index_); }
    [[nodiscard]] int currentIndex() const { return index_; }
    void setCurrentIndex(int index);
    void next();
    /// Milliseconds to hold each word. Zero disables automatic changes.
    void setInterval(int milliseconds);
    [[nodiscard]] int interval() const { return hold_.interval(); }
    void setPaused(bool paused);
    [[nodiscard]] bool isPaused() const { return paused_; }
    [[nodiscard]] bool isAnimating() const { return hold_.isActive() || fade_.state() == QAbstractAnimation::Running; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
signals:
    void textChanged(const QString& text);
protected:
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
private:
    void syncMotion();
    QStringList words_;
    int index_ = -1;
    int previous_ = -1;
    bool paused_ = false;
    QTimer hold_;
    QVariantAnimation fade_;
};

/// Command with a stack of searchable pages. Non-empty children open a page;
/// leaf actions return the entry value (or its label) through actionTriggered.
class CommandMenu : public Command {
    Q_OBJECT
public:
    struct Action {
        CommandEntry entry; // shortcut: portable QKeySequence text, scoped to this page
        QList<Action> children = {};
    };
    explicit CommandMenu(QWidget* parent = nullptr);
    void setActions(const QList<Action>& actions);
    [[nodiscard]] bool canGoBack() const { return pages_.size() > 1; }
    void goBack();
signals:
    void actionTriggered(const QVariant& value);
protected:
    bool eventFilter(QObject*, QEvent*) override;
private:
    struct Page {
        QList<Action> actions;
        QString title;
        QString query = {};
        int row = -1;
    };
    void showPage();
    void openPage(int index);
    QList<Page> pages_;
    QList<QShortcut*> shortcuts_;
    Button* back_;
};

} // namespace shadcn
