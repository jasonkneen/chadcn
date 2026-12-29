// Plots the easing curves the widgets animate with.
#include <array>
#include <print>
#include <shadcn/core.hpp>

int main() {
    struct Curve {
        const char* name;
        double x1, y1, x2, y2;
        const char* colour;
    };
    constexpr std::array curves{
        Curve{"standard", 0.4, 0.0, 0.2, 1.0, "#7c3aed"},
        Curve{"ease out", 0.22, 1.0, 0.36, 1.0, "#0891b2"},
        Curve{"ease in", 0.5, 0.0, 0.75, 0.0, "#ea580c"},
    };

    std::println(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 420 280" font-family="system-ui">)");
    std::println(R"(<rect width="420" height="280" fill="white"/><path d="M40 20V240H400" fill="none" stroke="#d4d4d4"/>)");
    int row = 0;
    for (const Curve& curve : curves) {
        const auto bezier = shadcn::CubicBezier::make(curve.x1, curve.y1, curve.x2, curve.y2);
        if (!bezier) continue;
        std::print(R"(<polyline fill="none" stroke-width="2.5" stroke="{}" points=")", curve.colour);
        for (int step = 0; step <= 60; ++step) {
            const double time = step / 60.0;
            std::print("{:.1f},{:.1f} ", 40 + time * 360, 240 - bezier->sample(time) * 210);
        }
        std::println(R"("/>)");
        std::println(R"(<text x="310" y="{}" font-size="13" fill="{}">{}</text>)", 190 + row++ * 18, curve.colour, curve.name);
    }
    std::println("</svg>");
}
