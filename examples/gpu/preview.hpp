// SPDX-License-Identifier: MIT
#pragma once
#include "glass_controls.hpp"
#include <shadcn/gpu.hpp>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <array>

namespace preview {
class Effects final : public QWidget {
    using Pattern = shadcn::AnimatedBackdrop::Pattern;
public:
    Effects() {
        using namespace shadcn;
        setWindowTitle(tr("3cpp Effects"));
        resize(812, 656);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 20, 24, 22);
        layout->setSpacing(18);
        auto* toolbar = new QHBoxLayout;
        layout->addLayout(toolbar);
        auto* heading = new Label(tr("3cpp Effects"), this);
        typography(*heading, 19, QFont::DemiBold);
        toolbar->addWidget(heading);
        toolbar->addStretch();

        auto* mode = new Button(tr("Light mode"), this);
        mode->setVariant(Variant::Ghost);
        mode->setObjectName("theme");
        connect(mode, &Button::clicked, this, [this, mode] {
            dark_ = !dark_;
            shadcn::install(*this, Theme::neutral(dark_ ? ColorMode::Dark : ColorMode::Light));
            mode->setText(dark_ ? tr("Light mode") : tr("Dark mode"));
        });
        toolbar->addWidget(mode);
        auto* label = new Label(tr("Metal"), this);
        auto* hardware = new Switch(this);
        hardware->setObjectName("hardware");
        hardware->setAccessibleName(tr("Use Metal renderer"));
        label->setBuddy(hardware);
        toolbar->addSpacing(12);
        toolbar->addWidget(label);
        toolbar->addWidget(hardware);

        // Each widget keeps the renderer it had at construction. The hidden
        // scene stops its clock. Both pages share the same visual settings.
        pages_ = new QStackedWidget(this);
        layout->addWidget(pages_, 1);
        gpu::uninstall();
        addScene(0);
        const bool supported = gpu::install();
        addScene(1);
        hardware->setEnabled(supported);
        if (supported) (void)gpu::attachControls(*this);
        connect(hardware, &Switch::toggled, this, [this](bool checked) {
            shadcn::gpu::setControlsEnabled(*this, checked);
            pages_->setCurrentIndex(checked ? 1 : 0);
            refresh();
        });
        hardware->setChecked(supported);

        auto* controls = new QHBoxLayout;
        controls->setSpacing(6);
        layout->addLayout(controls);
        settings_ = new GlassControls(this, [this](AnimatedBackdrop::GlassSettings values) {
            for (auto& item : scenes_) item.panel->setGlassSettings(values);
        });
        layout->addWidget(settings_);
        auto* group = new QButtonGroup(this);
        const auto choice = [&](Pattern pattern, QString title, QString description) {
            auto* button = new Button(title, this);
            button->setObjectName(title.toLower());
            button->setCheckable(true);
            button->setVariant(Variant::Outline);
            group->addButton(button);
            controls->addWidget(button);
            connect(button, &Button::toggled, this, [=, this](bool selected) {
                button->setVariant(selected ? Variant::Default : Variant::Outline);
                if (!selected) return;
                settings_->setVisible(pattern == Pattern::Glass);
                for (auto& item : scenes_) {
                    item.title->setText(title);
                    item.caption->setText(description);
                    item.panel->setPattern(pattern);
                }
            });
            button->setChecked(pattern == Pattern::Glass);
        };
        choice(Pattern::Ripple, tr("Ripple"), tr("Travelling dot field"));
        choice(Pattern::Beams, tr("Beams"), tr("Layered gradients"));
        choice(Pattern::Glass, tr("Glass"), tr("Blur and refraction"));
        controls->addStretch();
        status_ = new Label({}, this);
        status_->setObjectName("rendererStatus");
        typography(*status_, 13, QFont::Medium);
        controls->addWidget(status_);
        controls->addSpacing(10);
        auto* play = new Button(tr("Pause"), this);
        play->setObjectName("playback");
        play->setVariant(Variant::Outline);
        play->setCheckable(true);
        connect(play, &Button::toggled, this, [this, play](bool paused) {
            for (auto& item : scenes_) item.panel->setPaused(paused);
            play->setText(paused ? tr("Play") : tr("Pause"));
            refresh();
        });
        controls->addWidget(play);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &Effects::refresh);
        timer->start(500);
        refresh();
    }
private:
    struct Scene {
        shadcn::AnimatedBackdrop* panel;
        shadcn::Label* title;
        shadcn::Label* caption;
    };
    static void typography(QLabel& label, int pixels, QFont::Weight weight) {
        auto font = label.font();
        font.setPixelSize(pixels);
        font.setWeight(weight);
        label.setFont(font);
    }
    void addScene(std::size_t i) {
        auto* panel = new shadcn::AnimatedBackdrop(pages_);
        panel->setAutoFillBackground(true);
        auto* column = new QVBoxLayout(panel);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(3);
        auto* title = new shadcn::Label({}, panel);
        auto* caption = new shadcn::Label({}, panel);
        typography(*title, 42, QFont::Bold);
        typography(*caption, 15, QFont::Medium);
        column->addStretch(41);
        column->addWidget(title, 0, Qt::AlignCenter);
        column->addWidget(caption, 0, Qt::AlignCenter);
        column->addStretch(59);
        scenes_[i] = {panel, title, caption};
        pages_->addWidget(panel);
    }
    void refresh() {
        if (!status_) return;
        auto& item = scenes_.at(std::size_t(pages_->currentIndex()));
        const auto sample = shadcn::gpu::statistics(*item.panel);
        settings_->setHardware(sample.backend == shadcn::gpu::Backend::Metal);
        QString text = sample.backend == shadcn::gpu::Backend::Metal ? tr("Metal") : tr("QPainter");
        const auto controls = shadcn::gpu::controlStatistics(*this);
        if (controls.backend == shadcn::gpu::Backend::Metal)
            text += tr("  ·  %1 widgets").arg(controls.widgets);
        if (sample.gpuMilliseconds > 0 && sample.error.isEmpty())
            text += tr("  ·  %1 ms GPU").arg(sample.gpuMilliseconds, 0, 'f', 2);
        if (item.panel->isPaused()) text += tr("  ·  Paused");
        if (status_->text() != text) status_->setText(text);
        status_->setToolTip(!sample.error.isEmpty() ? sample.error : !controls.error.isEmpty() ? controls.error
            : tr("GPU time measures the effect pass. The widget count covers the rest of the window."));
    }
    bool dark_ = true;
    QStackedWidget* pages_ = nullptr;
    GlassControls* settings_ = nullptr;
    shadcn::Label* status_ = nullptr;
    std::array<Scene,2> scenes_{};
};
} // namespace preview
