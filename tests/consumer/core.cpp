// SPDX-License-Identifier: MIT
#include <shadcn/core.hpp>
#include <shadcn/ai_core.hpp>
#include <shadcn/artifact.hpp>

int main() {
    const auto theme = shadcn::Theme::neutral();
    return theme.mode() == shadcn::ColorMode::Light &&
           shadcn::ai::format_tokens(1200) == "1.2k" &&
           shadcn::artifact::text("<") == "<p>&lt;</p>" ? 0 : 1;
}
