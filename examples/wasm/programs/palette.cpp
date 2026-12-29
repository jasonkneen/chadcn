// Draws a theme with the same C++ that colours the native widgets.
#include <array>
#include <print>
#include <shadcn/core.hpp>

using namespace shadcn;

std::string hex(Rgba colour) {
    const auto byte = [](double channel) { return static_cast<int>(channel * 255.0 + 0.5); };
    return std::format("#{:02x}{:02x}{:02x}", byte(colour.r), byte(colour.g), byte(colour.b));
}

int main() {
    constexpr std::array bars{0.42, 0.68, 0.55, 0.91, 0.74};
    constexpr std::array roles{Role::Chart1, Role::Chart2, Role::Chart3, Role::Chart4, Role::Chart5};

    const Theme theme = Theme::preset(ThemePreset::Violet, ColorMode::Dark);
    const auto paint = [&](Role role) { return hex(theme.color(role)); };

    std::println(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 420 260" font-family="system-ui">)");
    std::println(R"(<rect width="420" height="260" fill="{}"/>)", paint(Role::Background));
    std::println(R"(<rect x="24" y="24" width="372" height="212" rx="{}" fill="{}" stroke="{}"/>)",
                 theme.radius(), paint(Role::Card), paint(Role::Border));
    std::println(R"(<text x="44" y="58" font-size="16" font-weight="600" fill="{}">Violet, dark</text>)",
                 paint(Role::CardForeground));
    std::println(R"(<text x="44" y="78" font-size="12" fill="{}">Colours from shadcn::Theme</text>)",
                 paint(Role::MutedForeground));
    for (std::size_t i = 0; i < bars.size(); ++i) {
        const double height = bars[i] * 120.0;
        std::println(R"(<rect x="{}" y="{:.1f}" width="48" height="{:.1f}" rx="6" fill="{}"/>)", 44 + i * 68,
                     216.0 - height, height, paint(roles[i]));
    }
    std::println("</svg>");
}
