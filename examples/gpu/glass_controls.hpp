// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/controls.hpp>
#include <shadcn/effects.hpp>
#include <QGridLayout>
#include <QSignalBlocker>
#include <array>
#include <functional>

namespace preview {

// Shared by the native effects preview and the desktop/wasm gallery.
class GlassControls final : public QWidget {
    using Settings = shadcn::AnimatedBackdrop::GlassSettings;
    using Field = double Settings::*;
    struct Track {
        Field field;
        shadcn::Slider* slider;
        shadcn::Label* number;
        double scale;
        int decimals;
    };
public:
    explicit GlassControls(QWidget* parent, std::function<void(Settings)> changed)
        : QWidget(parent), changed_(std::move(changed)) {
        using namespace shadcn;
        setObjectName("glassControls");
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(12);
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        column->addLayout(row);
        auto* title = new Label(tr("Glass settings"), this);
        auto font = title->font();
        font.setWeight(QFont::DemiBold);
        font.setPixelSize(15);
        title->setFont(font);
        row->addWidget(title);
        row->addStretch();
        auto* label = new Label(tr("Grid"), this);
        grid_ = new Switch(this);
        grid_->setSwitchSize(SwitchSize::Sm);
        grid_->setAccessibleName(tr("Reference grid"));
        grid_->setObjectName("glassGrid");
        label->setBuddy(grid_);
        row->addWidget(label);
        row->addWidget(grid_);
        row->addSpacing(8);
        connect(grid_, &Switch::toggled, this, [this](bool enabled) {
            settings_.grid = enabled;
            changed_(settings_);
        });
        const auto preset = [&](QString name, QString id, Settings values) {
            auto* button = new Button(name, this);
            button->setButtonSize(ButtonSize::Sm);
            button->setObjectName(id);
            button->setVariant(Variant::Outline);
            row->addWidget(button);
            connect(button, &Button::clicked, this, [this, values, reset = id == "glassReset"] {
                const bool grid = settings_.grid;
                settings_ = values;
                if (!reset) settings_.grid = grid;
                sync();
                changed_(settings_);
            });
        };
        preset(tr("Clear"), "glassClear", {.blur = 0, .refraction = 18, .tint = .08});
        preset(tr("Frosted"), "glassFrosted", {.blur = 9, .refraction = 4, .tint = .54});
        preset(tr("Reset"), "glassReset", {});

        auto* fields = new QGridLayout;
        fields->setHorizontalSpacing(24);
        fields->setVerticalSpacing(10);
        column->addLayout(fields);
        auto field = [&](int i, QString name, QString id, Field member, double max, double step, double scale = 1) {
            auto* group = new QWidget(this);
            auto* stack = new QVBoxLayout(group);
            stack->setContentsMargins(0, 0, 0, 0);
            stack->setSpacing(2);
            auto* line = new QHBoxLayout;
            auto* text = new Label(name, group);
            auto* value = new Label({}, group);
            value->setObjectName(id + "Value");
            auto* slider = new Slider(0, max, group);
            slider->setAccessibleName(name);
            slider->setObjectName(id);
            slider->setSingleStep(step);
            slider->setPageStep(max / 10);
            text->setBuddy(slider);
            line->addWidget(text);
            line->addStretch();
            line->addWidget(value);
            stack->addLayout(line);
            stack->addWidget(slider);
            fields->addWidget(group, i / 3, i % 3);
            fields->setColumnStretch(i % 3, 1);
            tracks_[std::size_t(i)] = {member, slider, value, scale, step < 1 ? 1 : 0};
            connect(slider, &Slider::valuesChanged, this, [this, i](const QVector<double>& values) {
                const auto& track = tracks_[std::size_t(i)];
                settings_.*(track.field) = values.first() / track.scale;
                updateNumber(track);
                changed_(settings_);
            });
        };
        field(0, tr("Blur"), "glassBlur", &Settings::blur, 12, .1);
        field(1, tr("Refraction"), "glassRefraction", &Settings::refraction, 40, .5);
        field(2, tr("Tint"), "glassTint", &Settings::tint, 100, 1, 100);
        field(3, tr("Corner radius"), "glassRadius", &Settings::radius, 64, 1);
        field(4, tr("Edge highlight"), "glassRim", &Settings::rim, 100, 1, 100);
        field(5, tr("Shadow"), "glassShadow", &Settings::shadow, 100, 1, 100);
        sync();
    }

    void setHardware(bool active) {
        if (active == hardware_) return;
        hardware_ = active;
        for (int i : {0, 1}) {
            auto* field = tracks_[std::size_t(i)].slider->parentWidget();
            field->setEnabled(active);
            field->setToolTip(active ? QString() : tr("Requires Metal or WebGPU"));
            updateNumber(tracks_[std::size_t(i)]);
        }
    }
private:
    void updateNumber(const Track& track) {
        const bool gpu = track.field == &Settings::blur || track.field == &Settings::refraction;
        const auto text = QString::number(settings_.*(track.field) * track.scale, 'f', track.decimals)
                        + (track.scale == 1 ? tr(" px") : tr("%"));
        track.number->setText(gpu && !hardware_ ? tr("GPU only") : text);
    }
    void sync() {
        const QSignalBlocker block(grid_);
        grid_->setChecked(settings_.grid);
        for (const auto& track : tracks_) {
            const QSignalBlocker sliderBlock(track.slider);
            track.slider->setValues({settings_.*(track.field) * track.scale});
            updateNumber(track);
        }
    }
    bool hardware_ = true;
    shadcn::Switch* grid_ = nullptr;
    std::array<Track, 6> tracks_{};
    Settings settings_;
    std::function<void(Settings)> changed_;
};
} // namespace preview
