// SPDX-License-Identifier: MIT
#include <shadcn/effects.hpp>
#include <QButtonGroup>
#include "../gpu/glass_controls.hpp"
#ifdef SHADCN_GALLERY_GPU
#include <shadcn/gpu.hpp>
#endif

namespace gallery {
using namespace shadcn;
namespace {
QWidget* motion(QWidget* parent) {
    auto* content = new QWidget(parent);
    content->setMaximumWidth(720);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);
    auto* scene = new AnimatedBackdrop(content);
    scene->setMinimumHeight(240);
    scene->setAutoFillBackground(true);
    layout->addWidget(scene);
    auto* settings = new preview::GlassControls(content, [scene](AnimatedBackdrop::GlassSettings values) {
        scene->setGlassSettings(values);
    });
    settings->hide();
    layout->addWidget(settings);
#ifdef SHADCN_GALLERY_GPU
    // A browser can lose its device even while playback is paused.
    auto* backend = new QTimer(settings);
    backend->setInterval(500);
    QObject::connect(backend, &QTimer::timeout, settings, [settings, scene] {
        const auto info = gpu::statistics(*scene);
        settings->setHardware(info.backend != gpu::Backend::Painter);
        if (!info.error.isEmpty()) settings->setHardware(false);
    });
#else
    settings->setHardware(false);
#endif
    auto* column = new QVBoxLayout(scene);
    column->setContentsMargins(10, 20, 10, 14);
    column->setSpacing(0);
    column->addStretch();
    auto* lead = new QLabel(QObject::tr("A space for"), scene);
    lead->setTextFormat(Qt::PlainText);
    lead->setAlignment(Qt::AlignCenter);
    column->addWidget(lead);
    auto* words = new MorphingText(scene);
    auto font = words->font();
    font.setPixelSize(42);
    font.setWeight(QFont::Bold);
    font.setLetterSpacing(QFont::PercentageSpacing, 97);
    words->setFont(font);
    words->setWords({QObject::tr("Writers."), QObject::tr("Designers."), QObject::tr("Builders.")});
    column->addWidget(words);
    column->addStretch();

    auto* controls = new QHBoxLayout;
    controls->setSpacing(5);
    controls->addStretch();
    const auto button = [scene, controls](const QString& label) {
        auto* control = new Button(label, scene);
        control->setButtonSize(ButtonSize::Sm);
        control->setVariant(Variant::Outline);
        controls->addWidget(control);
        return control;
    };
    auto* modes = new QButtonGroup(scene);
    const auto mode = [&](const QString& label, AnimatedBackdrop::Pattern pattern) {
        auto* choice = button(label);
        choice->setCheckable(true);
        modes->addButton(choice);
        QObject::connect(choice, &Button::toggled, scene, [=](bool on) {
            choice->setVariant(on ? Variant::Default : Variant::Outline);
            if (!on) return;
            scene->setPattern(pattern);
            const bool glass = pattern == AnimatedBackdrop::Pattern::Glass;
            settings->setVisible(glass);
#ifdef SHADCN_GALLERY_GPU
            if (glass) {
                settings->setHardware(gpu::statistics(*scene).backend != gpu::Backend::Painter);
                backend->start();
            } else backend->stop();
#endif
        });
        choice->setChecked(scene->pattern() == pattern);
    };
    mode(QObject::tr("Ripple"), AnimatedBackdrop::Pattern::Ripple);
    mode(QObject::tr("Beams"), AnimatedBackdrop::Pattern::Beams);
    mode(QObject::tr("Glass"), AnimatedBackdrop::Pattern::Glass);
    controls->addSpacing(5);
    auto* pause = button(QObject::tr("Pause"));
    QObject::connect(pause, &Button::clicked, scene, [=] {
        scene->setPaused(!scene->isPaused());
        words->setPaused(scene->isPaused());
        pause->setText(scene->isPaused() ? QObject::tr("Play") : QObject::tr("Pause"));
    });
    auto* next = button(QObject::tr("Next"));
    next->setAccessibleName(QObject::tr("Next word"));
    QObject::connect(next, &Button::clicked, words, &MorphingText::next);
    controls->addStretch();
    column->addLayout(controls);
    return content;
}

QWidget* commands(QWidget* parent) {
    using Action = CommandMenu::Action;
    auto* menu = new CommandMenu(parent);
    menu->setMaximumWidth(520);
    menu->setMinimumHeight(270);
    const Action archive{{"Archive", {}, "Projects"}, {
        {{"Winter launch", {}, "2025"}}, {{"Field notes", {}, "2024"}}
    }};
    const Action projects{{"Switch project", {}, "Workspace", {"open", "browse"}}, {
        {{"Studio", {}, "Projects", {}, "Current"}}, {{"North star", {}, "Projects"}}, archive
    }};
    const Action view{{"Change view", {}, "Workspace", {"layout"}}, {
        {{"Board", {}, "Layouts", {}, {}, "Ctrl+1"}}, {{"Timeline", {}, "Layouts", {}, {}, "Ctrl+2"}},
        {{"Calendar", {}, "Layouts", {}, {}, "Ctrl+3"}}
    }};
    menu->setActions({projects, view,
                      {{"My tasks", {}, "Jump to", {"assigned"}, {}, "Ctrl+1"}},
                      {{"Favorites", {}, "Jump to", {"starred"}, {}, "Ctrl+2"}}});
    auto* status = new QLabel(QObject::tr("↑ ↓  Move      Enter  Select      Esc  Back"), menu);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setAlignment(Qt::AlignCenter);
    status->setMargin(5);
    status->setForegroundRole(QPalette::PlaceholderText);
    auto font = status->font();
    font.setPixelSize(12);
    status->setFont(font);
    menu->layout()->addWidget(status);
    QObject::connect(menu, &CommandMenu::actionTriggered, status, [status](const QVariant& value) {
        status->setText(QObject::tr("Selected: %1").arg(value.toString()));
    });
    return menu;
}
} // namespace

QWidget* effects(const QString& slug, QWidget* parent) {
    if (slug == "motion-effects") return motion(parent);
    if (slug == "command-menu") return commands(parent);
    return nullptr;
}
} // namespace gallery
