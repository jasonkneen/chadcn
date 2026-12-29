// SPDX-License-Identifier: MIT
#if defined(TEST_BASE)
#include <shadcn/widgets.hpp>
#elif defined(TEST_CANVAS)
#include <shadcn/canvas.hpp>
#include <shadcn/widgets.hpp>
#elif defined(TEST_AI)
#include <shadcn/ai.hpp>
#elif defined(TEST_WERK)
#include <shadcn/werk_controls.hpp>
#elif defined(TEST_COLLECTIONS)
#include <shadcn/business.hpp>
#include <shadcn/widgets.hpp>
#else
#include <shadcn/shadcn.hpp>
#endif
#ifdef TEST_MEDIA
#include <shadcn/media.hpp>
#endif
#ifdef TEST_GPU
#include <shadcn/effects.hpp>
#include <shadcn/gpu.hpp>
#endif
#include <QApplication>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    shadcn::install(app);
#ifdef TEST_GPU
    const bool installed = shadcn::gpu::install();
    if (!installed && QGuiApplication::platformName() != "offscreen") return 2;
    shadcn::AnimatedBackdrop backdrop;
    if (!installed && shadcn::gpu::statistics(backdrop).backend != shadcn::gpu::Backend::Painter) return 3;
    backdrop.show();
#endif
    shadcn::Button button("Continue");
#if defined(TEST_CANVAS)
    shadcn::Canvas canvas;
#elif defined(TEST_AI)
    shadcn::PromptInput prompt;
#elif defined(TEST_WERK)
    shadcn::CopyButton copy;
#elif defined(TEST_COLLECTIONS)
    shadcn::CrmPipeline pipeline;
#elif defined(TEST_MEDIA)
    shadcn::VideoPlayer video;
#endif
    button.show();
#ifdef Q_OS_WASM
    return app.exec();
#else
    button.setCheckable(true);
    button.click();
    return button.isChecked() && !button.grab().isNull() ? 0 : 1;
#endif
}
