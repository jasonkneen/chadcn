// SPDX-License-Identifier: MIT
#include <shadcn/core.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace shadcn {
namespace {
bool unit(double value) noexcept { return value >= 0 && value <= 1; }
double encode(double value) noexcept {
    value = std::clamp(value, 0.0, 1.0);
    return value <= 0.0031308 ? 12.92 * value
                           : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}
double bezier(double t, double first, double second) noexcept {
    const auto other = 1 - t;
    return 3 * other * other * t * first + 3 * other * t * t * second + t * t * t;
}
} // namespace

std::expected<Rgba, ValueError> to_srgb(Oklch color) noexcept {
    if (!std::isfinite(color.lightness) || !std::isfinite(color.chroma) ||
        !std::isfinite(color.hue) || !std::isfinite(color.alpha)) {
        return std::unexpected(ValueError::NonFinite);
    }
    // A bounded chroma also prevents overflow in the matrix arithmetic.
    if (!unit(color.lightness) || color.chroma < 0 || color.chroma > 1 || !unit(color.alpha)) {
        return std::unexpected(ValueError::OutOfRange);
    }
    const auto radians = std::remainder(color.hue, 360.0) * std::numbers::pi / 180;
    const auto a = color.chroma * std::cos(radians);
    const auto b = color.chroma * std::sin(radians);
    const auto l = color.lightness + 0.3963377774 * a + 0.2158037573 * b;
    const auto m = color.lightness - 0.1055613458 * a - 0.0638541728 * b;
    const auto s = color.lightness - 0.0894841775 * a - 1.2914855480 * b;
    const auto l3 = l * l * l;
    const auto m3 = m * m * m;
    const auto s3 = s * s * s;
    return Rgba{
        encode(4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3),
        encode(-1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3),
        encode(-0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3),
        color.alpha};
}

std::expected<double, ValueError>
progress_fraction(double value, double minimum, double maximum) noexcept {
    if (!std::isfinite(value) || !std::isfinite(minimum) || !std::isfinite(maximum))
        return std::unexpected(ValueError::NonFinite);
    if (maximum <= minimum) return std::unexpected(ValueError::EmptyRange);
    if (value < minimum || value > maximum) return std::unexpected(ValueError::OutOfRange);
    const auto width = maximum - minimum;
    if (std::isfinite(width)) return (value - minimum) / width;
    const auto scale = std::max(std::abs(minimum), std::abs(maximum));
    return (value / scale - minimum / scale) / (maximum / scale - minimum / scale);
}

CubicBezier::CubicBezier(double x1, double y1, double x2, double y2) noexcept
    : x1_(x1), y1_(y1), x2_(x2), y2_(y2) {}
std::expected<CubicBezier, ValueError>
CubicBezier::make(double x1, double y1, double x2, double y2) noexcept {
    if (!std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(x2) || !std::isfinite(y2))
        return std::unexpected(ValueError::NonFinite);
    if (!unit(x1) || !unit(x2)) return std::unexpected(ValueError::OutOfRange);
    return CubicBezier{x1, y1, x2, y2};
}
double CubicBezier::sample(double progress) const noexcept {
    if (!std::isfinite(progress)) return 0;
    if (progress <= 0) return 0;
    if (progress >= 1) return 1;
    // Invert x(t) before evaluating y(t). Sampling y(progress) is incorrect.
    // Newton-Raphson converges in a few steps for the well conditioned curves. The
    // bracketing bisection stays as a fallback where the derivative is too small to trust,
    // so a flat endpoint still terminates instead of dividing by a near zero slope.
    auto t = progress;
    for (int i = 0; i < 8; ++i) {
        const auto other = 1 - t;
        const auto x = 3 * other * other * t * x1_ + 3 * other * t * t * x2_ + t * t * t;
        const auto error = x - progress;
        if (std::abs(error) < 1e-7) return bezier(t, y1_, y2_);
        // dx/dt for the cubic with control points (0, x1, x2, 1).
        const auto slope = 3 * other * other * x1_ + 6 * other * t * (x2_ - x1_) +
                           3 * t * t * (1 - x2_);
        if (std::abs(slope) < 1e-6) break;
        t -= error / slope;
        if (t <= 0 || t >= 1) break;
    }
    double low = 0, high = 1;
    for (int i = 0; i < 32; ++i) {
        const auto middle = (low + high) / 2;
        if (bezier(middle, x1_, x2_) < progress) low = middle;
        else high = middle;
    }
    return bezier((low + high) / 2, y1_, y2_);
}
double transition_easing(double progress) noexcept {
    static const auto curve = CubicBezier::make(0.4, 0, 0.2, 1).value();
    return curve.sample(progress);
}
double pulse_opacity(double seconds) noexcept {
    if (!std::isfinite(seconds) || seconds < 0) return 1;
    static const auto curve = CubicBezier::make(0.4, 0, 0.6, 1).value();
    const auto phase = std::fmod(seconds, 2.0);
    return phase < 1 ? 1 - 0.5 * curve.sample(phase) : 0.5 + 0.5 * curve.sample(phase - 1);
}

Theme Theme::neutral(ColorMode mode) {
    // Source: shadcn-ui/ui @ 98a1fe6, apps/v4/registry/themes.ts, neutral.
    //
    // Four tokens are moved from the upstream values so the measured contrast of the pairs
    // that matter clears its requirement. Each is the smallest move that clears it, solved
    // against the library's own oklch conversion rather than by eye, and each keeps the hue
    // at zero so nothing shifts colour. MutedForeground on the muted fill was 4.34:1 against
    // 4.5 required. The light Ring was 2.59:1 and the light SidebarRing 2.48:1 against 3:1
    // required of a focus indicator. The light Input boundary was 1.26:1 and the dark one
    // 1.47:1 against the 3:1 that identifies a control boundary; the dark token is white, so
    // it is raised in opacity rather than in lightness. The decorative Border and
    // SidebarBorder tokens are hairlines that identify nothing and are left as they are.
    // docs/performance.md and docs/verification.md record the measurements.
    Theme theme;
    theme.mode_ = mode;
    constexpr std::array<Oklch, 31> light{{
        {1,0,0}, {.145,0,0}, {1,0,0}, {.145,0,0}, {1,0,0}, {.145,0,0},
        {.205,0,0}, {.985,0,0}, {.97,0,0}, {.205,0,0},
        {.97,0,0}, {.545,0,0}, {.97,0,0}, {.205,0,0}, {.577,.245,27.325},
        {.922,0,0}, {.667,0,0}, {.667,0,0},
        {.87,0,0}, {.556,0,0}, {.439,0,0}, {.371,0,0}, {.269,0,0},
        {.985,0,0}, {.145,0,0}, {.205,0,0}, {.985,0,0},
        {.97,0,0}, {.205,0,0}, {.922,0,0}, {.656,0,0}
    }};
    constexpr std::array<Oklch, 31> dark{{
        {.145,0,0}, {.985,0,0}, {.205,0,0}, {.985,0,0}, {.205,0,0}, {.985,0,0},
        {.922,0,0}, {.205,0,0}, {.269,0,0}, {.985,0,0},
        {.269,0,0}, {.708,0,0}, {.269,0,0}, {.985,0,0}, {.704,.191,22.216},
        {1,0,0,.1}, {1,0,0,.34}, {.556,0,0},
        {.87,0,0}, {.556,0,0}, {.439,0,0}, {.371,0,0}, {.269,0,0},
        {.205,0,0}, {.985,0,0}, {.488,.243,264.376}, {.985,0,0},
        {.269,0,0}, {.985,0,0}, {1,0,0,.1}, {.556,0,0}
    }};
    static_assert(light.size() == static_cast<std::size_t>(Role::Count));
    static_assert(dark.size() == static_cast<std::size_t>(Role::Count));
    const auto& source = mode == ColorMode::Light ? light : dark;
    for (std::size_t i = 0; i < source.size(); ++i) theme.colors_[i] = to_srgb(source[i]).value();
    return theme;
}
std::string_view Theme::presetName(ThemePreset preset) noexcept {
    switch (preset) {
    case ThemePreset::Neutral: return "neutral";
    case ThemePreset::Stone: return "stone";
    case ThemePreset::Zinc: return "zinc";
    case ThemePreset::Mauve: return "mauve";
    case ThemePreset::Olive: return "olive";
    case ThemePreset::Mist: return "mist";
    case ThemePreset::Taupe: return "taupe";
    case ThemePreset::Amber: return "amber";
    case ThemePreset::Blue: return "blue";
    case ThemePreset::Cyan: return "cyan";
    case ThemePreset::Emerald: return "emerald";
    case ThemePreset::Fuchsia: return "fuchsia";
    case ThemePreset::Green: return "green";
    case ThemePreset::Indigo: return "indigo";
    case ThemePreset::Lime: return "lime";
    case ThemePreset::Orange: return "orange";
    case ThemePreset::Pink: return "pink";
    case ThemePreset::Purple: return "purple";
    case ThemePreset::Red: return "red";
    case ThemePreset::Rose: return "rose";
    case ThemePreset::Sky: return "sky";
    case ThemePreset::Teal: return "teal";
    case ThemePreset::Violet: return "violet";
    case ThemePreset::Yellow: return "yellow";
    case ThemePreset::Count: return "neutral";
    }
    return "neutral";
}

Theme Theme::preset(ThemePreset which, ColorMode mode) {
    // Exact OKLCH overrides from shadcn-ui/ui @ 7d685c2, apps/v4/registry/themes.ts.
    Theme theme = neutral(mode);
    const auto apply = [&theme](Role role, Oklch oklch) {
        if (const auto srgb = to_srgb(oklch); srgb.has_value()) {
            theme.colors_[static_cast<std::size_t>(role)] = *srgb;
        }
    };
    switch (which) {
    case ThemePreset::Neutral:
    case ThemePreset::Count:
        break;
    case ThemePreset::Stone: {
        if (mode == ColorMode::Light) {
            apply(Role::Background, {1.0, 0.0, 0.0});
            apply(Role::Foreground, {0.147, 0.004, 49.25});
            apply(Role::Card, {1.0, 0.0, 0.0});
            apply(Role::CardForeground, {0.147, 0.004, 49.25});
            apply(Role::Popover, {1.0, 0.0, 0.0});
            apply(Role::PopoverForeground, {0.147, 0.004, 49.25});
            apply(Role::Primary, {0.216, 0.006, 56.043});
            apply(Role::PrimaryForeground, {0.985, 0.001, 106.423});
            apply(Role::Secondary, {0.97, 0.001, 106.424});
            apply(Role::SecondaryForeground, {0.216, 0.006, 56.043});
            apply(Role::Muted, {0.97, 0.001, 106.424});
            apply(Role::MutedForeground, {0.553, 0.013, 58.071});
            apply(Role::Accent, {0.97, 0.001, 106.424});
            apply(Role::AccentForeground, {0.216, 0.006, 56.043});
            apply(Role::Destructive, {0.577, 0.245, 27.325});
            apply(Role::Border, {0.923, 0.003, 48.717});
            apply(Role::Input, {0.923, 0.003, 48.717});
            apply(Role::Ring, {0.709, 0.01, 56.259});
            apply(Role::Chart1, {0.869, 0.005, 56.366});
            apply(Role::Chart2, {0.553, 0.013, 58.071});
            apply(Role::Chart3, {0.444, 0.011, 73.639});
            apply(Role::Chart4, {0.374, 0.01, 67.558});
            apply(Role::Chart5, {0.268, 0.007, 34.298});
            apply(Role::Sidebar, {0.985, 0.001, 106.423});
            apply(Role::SidebarForeground, {0.147, 0.004, 49.25});
            apply(Role::SidebarPrimary, {0.216, 0.006, 56.043});
            apply(Role::SidebarPrimaryForeground, {0.985, 0.001, 106.423});
            apply(Role::SidebarAccent, {0.97, 0.001, 106.424});
            apply(Role::SidebarAccentForeground, {0.216, 0.006, 56.043});
            apply(Role::SidebarBorder, {0.923, 0.003, 48.717});
            apply(Role::SidebarRing, {0.709, 0.01, 56.259});
        }
        else {
            apply(Role::Background, {0.147, 0.004, 49.25});
            apply(Role::Foreground, {0.985, 0.001, 106.423});
            apply(Role::Card, {0.216, 0.006, 56.043});
            apply(Role::CardForeground, {0.985, 0.001, 106.423});
            apply(Role::Popover, {0.216, 0.006, 56.043});
            apply(Role::PopoverForeground, {0.985, 0.001, 106.423});
            apply(Role::Primary, {0.923, 0.003, 48.717});
            apply(Role::PrimaryForeground, {0.216, 0.006, 56.043});
            apply(Role::Secondary, {0.268, 0.007, 34.298});
            apply(Role::SecondaryForeground, {0.985, 0.001, 106.423});
            apply(Role::Muted, {0.268, 0.007, 34.298});
            apply(Role::MutedForeground, {0.709, 0.01, 56.259});
            apply(Role::Accent, {0.268, 0.007, 34.298});
            apply(Role::AccentForeground, {0.985, 0.001, 106.423});
            apply(Role::Destructive, {0.704, 0.191, 22.216});
            apply(Role::Border, {1.0, 0.0, 0.0, 0.1});
            apply(Role::Input, {1.0, 0.0, 0.0, 0.15});
            apply(Role::Ring, {0.553, 0.013, 58.071});
            apply(Role::Chart1, {0.869, 0.005, 56.366});
            apply(Role::Chart2, {0.553, 0.013, 58.071});
            apply(Role::Chart3, {0.444, 0.011, 73.639});
            apply(Role::Chart4, {0.374, 0.01, 67.558});
            apply(Role::Chart5, {0.268, 0.007, 34.298});
            apply(Role::Sidebar, {0.216, 0.006, 56.043});
            apply(Role::SidebarForeground, {0.985, 0.001, 106.423});
            apply(Role::SidebarPrimary, {0.488, 0.243, 264.376});
            apply(Role::SidebarPrimaryForeground, {0.985, 0.001, 106.423});
            apply(Role::SidebarAccent, {0.268, 0.007, 34.298});
            apply(Role::SidebarAccentForeground, {0.985, 0.001, 106.423});
            apply(Role::SidebarBorder, {1.0, 0.0, 0.0, 0.1});
            apply(Role::SidebarRing, {0.553, 0.013, 58.071});
        }
        break;
    }
    case ThemePreset::Zinc: {
        if (mode == ColorMode::Light) {
            apply(Role::Background, {1.0, 0.0, 0.0});
            apply(Role::Foreground, {0.141, 0.005, 285.823});
            apply(Role::Card, {1.0, 0.0, 0.0});
            apply(Role::CardForeground, {0.141, 0.005, 285.823});
            apply(Role::Popover, {1.0, 0.0, 0.0});
            apply(Role::PopoverForeground, {0.141, 0.005, 285.823});
            apply(Role::Primary, {0.21, 0.006, 285.885});
            apply(Role::PrimaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Muted, {0.967, 0.001, 286.375});
            apply(Role::MutedForeground, {0.552, 0.016, 285.938});
            apply(Role::Accent, {0.967, 0.001, 286.375});
            apply(Role::AccentForeground, {0.21, 0.006, 285.885});
            apply(Role::Destructive, {0.577, 0.245, 27.325});
            apply(Role::Border, {0.92, 0.004, 286.32});
            apply(Role::Input, {0.92, 0.004, 286.32});
            apply(Role::Ring, {0.705, 0.015, 286.067});
            apply(Role::Chart1, {0.871, 0.006, 286.286});
            apply(Role::Chart2, {0.552, 0.016, 285.938});
            apply(Role::Chart3, {0.442, 0.017, 285.786});
            apply(Role::Chart4, {0.37, 0.013, 285.805});
            apply(Role::Chart5, {0.274, 0.006, 286.033});
            apply(Role::Sidebar, {0.985, 0.0, 0.0});
            apply(Role::SidebarForeground, {0.141, 0.005, 285.823});
            apply(Role::SidebarPrimary, {0.21, 0.006, 285.885});
            apply(Role::SidebarPrimaryForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarAccent, {0.967, 0.001, 286.375});
            apply(Role::SidebarAccentForeground, {0.21, 0.006, 285.885});
            apply(Role::SidebarBorder, {0.92, 0.004, 286.32});
            apply(Role::SidebarRing, {0.705, 0.015, 286.067});
        }
        else {
            apply(Role::Background, {0.141, 0.005, 285.823});
            apply(Role::Foreground, {0.985, 0.0, 0.0});
            apply(Role::Card, {0.21, 0.006, 285.885});
            apply(Role::CardForeground, {0.985, 0.0, 0.0});
            apply(Role::Popover, {0.21, 0.006, 285.885});
            apply(Role::PopoverForeground, {0.985, 0.0, 0.0});
            apply(Role::Primary, {0.92, 0.004, 286.32});
            apply(Role::PrimaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Muted, {0.274, 0.006, 286.033});
            apply(Role::MutedForeground, {0.705, 0.015, 286.067});
            apply(Role::Accent, {0.274, 0.006, 286.033});
            apply(Role::AccentForeground, {0.985, 0.0, 0.0});
            apply(Role::Destructive, {0.704, 0.191, 22.216});
            apply(Role::Border, {1.0, 0.0, 0.0, 0.1});
            apply(Role::Input, {1.0, 0.0, 0.0, 0.15});
            apply(Role::Ring, {0.552, 0.016, 285.938});
            apply(Role::Chart1, {0.871, 0.006, 286.286});
            apply(Role::Chart2, {0.552, 0.016, 285.938});
            apply(Role::Chart3, {0.442, 0.017, 285.786});
            apply(Role::Chart4, {0.37, 0.013, 285.805});
            apply(Role::Chart5, {0.274, 0.006, 286.033});
            apply(Role::Sidebar, {0.21, 0.006, 285.885});
            apply(Role::SidebarForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarPrimary, {0.488, 0.243, 264.376});
            apply(Role::SidebarPrimaryForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarAccent, {0.274, 0.006, 286.033});
            apply(Role::SidebarAccentForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarBorder, {1.0, 0.0, 0.0, 0.1});
            apply(Role::SidebarRing, {0.552, 0.016, 285.938});
        }
        break;
    }
    case ThemePreset::Mauve: {
        if (mode == ColorMode::Light) {
            apply(Role::Background, {1.0, 0.0, 0.0});
            apply(Role::Foreground, {0.145, 0.008, 326.0});
            apply(Role::Card, {1.0, 0.0, 0.0});
            apply(Role::CardForeground, {0.145, 0.008, 326.0});
            apply(Role::Popover, {1.0, 0.0, 0.0});
            apply(Role::PopoverForeground, {0.145, 0.008, 326.0});
            apply(Role::Primary, {0.212, 0.019, 322.12});
            apply(Role::PrimaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Secondary, {0.96, 0.003, 325.6});
            apply(Role::SecondaryForeground, {0.212, 0.019, 322.12});
            apply(Role::Muted, {0.96, 0.003, 325.6});
            apply(Role::MutedForeground, {0.542, 0.034, 322.5});
            apply(Role::Accent, {0.96, 0.003, 325.6});
            apply(Role::AccentForeground, {0.212, 0.019, 322.12});
            apply(Role::Destructive, {0.577, 0.245, 27.325});
            apply(Role::Border, {0.922, 0.005, 325.62});
            apply(Role::Input, {0.922, 0.005, 325.62});
            apply(Role::Ring, {0.711, 0.019, 323.02});
            apply(Role::Chart1, {0.865, 0.012, 325.68});
            apply(Role::Chart2, {0.542, 0.034, 322.5});
            apply(Role::Chart3, {0.435, 0.029, 321.78});
            apply(Role::Chart4, {0.364, 0.029, 323.89});
            apply(Role::Chart5, {0.263, 0.024, 320.12});
            apply(Role::Sidebar, {0.985, 0.0, 0.0});
            apply(Role::SidebarForeground, {0.145, 0.008, 326.0});
            apply(Role::SidebarPrimary, {0.212, 0.019, 322.12});
            apply(Role::SidebarPrimaryForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarAccent, {0.96, 0.003, 325.6});
            apply(Role::SidebarAccentForeground, {0.212, 0.019, 322.12});
            apply(Role::SidebarBorder, {0.922, 0.005, 325.62});
            apply(Role::SidebarRing, {0.711, 0.019, 323.02});
        }
        else {
            apply(Role::Background, {0.145, 0.008, 326.0});
            apply(Role::Foreground, {0.985, 0.0, 0.0});
            apply(Role::Card, {0.212, 0.019, 322.12});
            apply(Role::CardForeground, {0.985, 0.0, 0.0});
            apply(Role::Popover, {0.212, 0.019, 322.12});
            apply(Role::PopoverForeground, {0.985, 0.0, 0.0});
            apply(Role::Primary, {0.922, 0.005, 325.62});
            apply(Role::PrimaryForeground, {0.212, 0.019, 322.12});
            apply(Role::Secondary, {0.263, 0.024, 320.12});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Muted, {0.263, 0.024, 320.12});
            apply(Role::MutedForeground, {0.711, 0.019, 323.02});
            apply(Role::Accent, {0.263, 0.024, 320.12});
            apply(Role::AccentForeground, {0.985, 0.0, 0.0});
            apply(Role::Destructive, {0.704, 0.191, 22.216});
            apply(Role::Border, {1.0, 0.0, 0.0, 0.1});
            apply(Role::Input, {1.0, 0.0, 0.0, 0.15});
            apply(Role::Ring, {0.542, 0.034, 322.5});
            apply(Role::Chart1, {0.865, 0.012, 325.68});
            apply(Role::Chart2, {0.542, 0.034, 322.5});
            apply(Role::Chart3, {0.435, 0.029, 321.78});
            apply(Role::Chart4, {0.364, 0.029, 323.89});
            apply(Role::Chart5, {0.263, 0.024, 320.12});
            apply(Role::Sidebar, {0.212, 0.019, 322.12});
            apply(Role::SidebarForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarPrimary, {0.488, 0.243, 264.376});
            apply(Role::SidebarPrimaryForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarAccent, {0.263, 0.024, 320.12});
            apply(Role::SidebarAccentForeground, {0.985, 0.0, 0.0});
            apply(Role::SidebarBorder, {1.0, 0.0, 0.0, 0.1});
            apply(Role::SidebarRing, {0.542, 0.034, 322.5});
        }
        break;
    }
    case ThemePreset::Olive: {
        if (mode == ColorMode::Light) {
            apply(Role::Background, {1.0, 0.0, 0.0});
            apply(Role::Foreground, {0.153, 0.006, 107.1});
            apply(Role::Card, {1.0, 0.0, 0.0});
            apply(Role::CardForeground, {0.153, 0.006, 107.1});
            apply(Role::Popover, {1.0, 0.0, 0.0});
            apply(Role::PopoverForeground, {0.153, 0.006, 107.1});
            apply(Role::Primary, {0.228, 0.013, 107.4});
            apply(Role::PrimaryForeground, {0.988, 0.003, 106.5});
            apply(Role::Secondary, {0.966, 0.005, 106.5});
            apply(Role::SecondaryForeground, {0.228, 0.013, 107.4});
            apply(Role::Muted, {0.966, 0.005, 106.5});
            apply(Role::MutedForeground, {0.58, 0.031, 107.3});
            apply(Role::Accent, {0.966, 0.005, 106.5});
            apply(Role::AccentForeground, {0.228, 0.013, 107.4});
            apply(Role::Destructive, {0.577, 0.245, 27.325});
            apply(Role::Border, {0.93, 0.007, 106.5});
            apply(Role::Input, {0.93, 0.007, 106.5});
            apply(Role::Ring, {0.737, 0.021, 106.9});
            apply(Role::Chart1, {0.88, 0.011, 106.6});
            apply(Role::Chart2, {0.58, 0.031, 107.3});
            apply(Role::Chart3, {0.466, 0.025, 107.3});
            apply(Role::Chart4, {0.394, 0.023, 107.4});
            apply(Role::Chart5, {0.286, 0.016, 107.4});
            apply(Role::Sidebar, {0.988, 0.003, 106.5});
            apply(Role::SidebarForeground, {0.153, 0.006, 107.1});
            apply(Role::SidebarPrimary, {0.228, 0.013, 107.4});
            apply(Role::SidebarPrimaryForeground, {0.988, 0.003, 106.5});
            apply(Role::SidebarAccent, {0.966, 0.005, 106.5});
            apply(Role::SidebarAccentForeground, {0.228, 0.013, 107.4});
            apply(Role::SidebarBorder, {0.93, 0.007, 106.5});
            apply(Role::SidebarRing, {0.737, 0.021, 106.9});
        }
        else {
            apply(Role::Background, {0.153, 0.006, 107.1});
            apply(Role::Foreground, {0.988, 0.003, 106.5});
            apply(Role::Card, {0.228, 0.013, 107.4});
            apply(Role::CardForeground, {0.988, 0.003, 106.5});
            apply(Role::Popover, {0.228, 0.013, 107.4});
            apply(Role::PopoverForeground, {0.988, 0.003, 106.5});
            apply(Role::Primary, {0.93, 0.007, 106.5});
            apply(Role::PrimaryForeground, {0.228, 0.013, 107.4});
            apply(Role::Secondary, {0.286, 0.016, 107.4});
            apply(Role::SecondaryForeground, {0.988, 0.003, 106.5});
            apply(Role::Muted, {0.286, 0.016, 107.4});
            apply(Role::MutedForeground, {0.737, 0.021, 106.9});
            apply(Role::Accent, {0.286, 0.016, 107.4});
            apply(Role::AccentForeground, {0.988, 0.003, 106.5});
            apply(Role::Destructive, {0.704, 0.191, 22.216});
            apply(Role::Border, {1.0, 0.0, 0.0, 0.1});
            apply(Role::Input, {1.0, 0.0, 0.0, 0.15});
            apply(Role::Ring, {0.58, 0.031, 107.3});
            apply(Role::Chart1, {0.88, 0.011, 106.6});
            apply(Role::Chart2, {0.58, 0.031, 107.3});
            apply(Role::Chart3, {0.466, 0.025, 107.3});
            apply(Role::Chart4, {0.394, 0.023, 107.4});
            apply(Role::Chart5, {0.286, 0.016, 107.4});
            apply(Role::Sidebar, {0.228, 0.013, 107.4});
            apply(Role::SidebarForeground, {0.988, 0.003, 106.5});
            apply(Role::SidebarPrimary, {0.488, 0.243, 264.376});
            apply(Role::SidebarPrimaryForeground, {0.988, 0.003, 106.5});
            apply(Role::SidebarAccent, {0.286, 0.016, 107.4});
            apply(Role::SidebarAccentForeground, {0.988, 0.003, 106.5});
            apply(Role::SidebarBorder, {1.0, 0.0, 0.0, 0.1});
            apply(Role::SidebarRing, {0.58, 0.031, 107.3});
        }
        break;
    }
    case ThemePreset::Mist: {
        if (mode == ColorMode::Light) {
            apply(Role::Background, {1.0, 0.0, 0.0});
            apply(Role::Foreground, {0.148, 0.004, 228.8});
            apply(Role::Card, {1.0, 0.0, 0.0});
            apply(Role::CardForeground, {0.148, 0.004, 228.8});
            apply(Role::Popover, {1.0, 0.0, 0.0});
            apply(Role::PopoverForeground, {0.148, 0.004, 228.8});
            apply(Role::Primary, {0.218, 0.008, 223.9});
            apply(Role::PrimaryForeground, {0.987, 0.002, 197.1});
            apply(Role::Secondary, {0.963, 0.002, 197.1});
            apply(Role::SecondaryForeground, {0.218, 0.008, 223.9});
            apply(Role::Muted, {0.963, 0.002, 197.1});
            apply(Role::MutedForeground, {0.56, 0.021, 213.5});
            apply(Role::Accent, {0.963, 0.002, 197.1});
            apply(Role::AccentForeground, {0.218, 0.008, 223.9});
            apply(Role::Destructive, {0.577, 0.245, 27.325});
            apply(Role::Border, {0.925, 0.005, 214.3});
            apply(Role::Input, {0.925, 0.005, 214.3});
            apply(Role::Ring, {0.723, 0.014, 214.4});
            apply(Role::Chart1, {0.872, 0.007, 219.6});
            apply(Role::Chart2, {0.56, 0.021, 213.5});
            apply(Role::Chart3, {0.45, 0.017, 213.2});
            apply(Role::Chart4, {0.378, 0.015, 216.0});
            apply(Role::Chart5, {0.275, 0.011, 216.9});
            apply(Role::Sidebar, {0.987, 0.002, 197.1});
            apply(Role::SidebarForeground, {0.148, 0.004, 228.8});
            apply(Role::SidebarPrimary, {0.218, 0.008, 223.9});
            apply(Role::SidebarPrimaryForeground, {0.987, 0.002, 197.1});
            apply(Role::SidebarAccent, {0.963, 0.002, 197.1});
            apply(Role::SidebarAccentForeground, {0.218, 0.008, 223.9});
            apply(Role::SidebarBorder, {0.925, 0.005, 214.3});
            apply(Role::SidebarRing, {0.723, 0.014, 214.4});
        }
        else {
            apply(Role::Background, {0.148, 0.004, 228.8});
            apply(Role::Foreground, {0.987, 0.002, 197.1});
            apply(Role::Card, {0.218, 0.008, 223.9});
            apply(Role::CardForeground, {0.987, 0.002, 197.1});
            apply(Role::Popover, {0.218, 0.008, 223.9});
            apply(Role::PopoverForeground, {0.987, 0.002, 197.1});
            apply(Role::Primary, {0.925, 0.005, 214.3});
            apply(Role::PrimaryForeground, {0.218, 0.008, 223.9});
            apply(Role::Secondary, {0.275, 0.011, 216.9});
            apply(Role::SecondaryForeground, {0.987, 0.002, 197.1});
            apply(Role::Muted, {0.275, 0.011, 216.9});
            apply(Role::MutedForeground, {0.723, 0.014, 214.4});
            apply(Role::Accent, {0.275, 0.011, 216.9});
            apply(Role::AccentForeground, {0.987, 0.002, 197.1});
            apply(Role::Destructive, {0.704, 0.191, 22.216});
            apply(Role::Border, {1.0, 0.0, 0.0, 0.1});
            apply(Role::Input, {1.0, 0.0, 0.0, 0.15});
            apply(Role::Ring, {0.56, 0.021, 213.5});
            apply(Role::Chart1, {0.872, 0.007, 219.6});
            apply(Role::Chart2, {0.56, 0.021, 213.5});
            apply(Role::Chart3, {0.45, 0.017, 213.2});
            apply(Role::Chart4, {0.378, 0.015, 216.0});
            apply(Role::Chart5, {0.275, 0.011, 216.9});
            apply(Role::Sidebar, {0.218, 0.008, 223.9});
            apply(Role::SidebarForeground, {0.987, 0.002, 197.1});
            apply(Role::SidebarPrimary, {0.488, 0.243, 264.376});
            apply(Role::SidebarPrimaryForeground, {0.987, 0.002, 197.1});
            apply(Role::SidebarAccent, {0.275, 0.011, 216.9});
            apply(Role::SidebarAccentForeground, {0.987, 0.002, 197.1});
            apply(Role::SidebarBorder, {1.0, 0.0, 0.0, 0.1});
            apply(Role::SidebarRing, {0.56, 0.021, 213.5});
        }
        break;
    }
    case ThemePreset::Taupe: {
        if (mode == ColorMode::Light) {
            apply(Role::Background, {1.0, 0.0, 0.0});
            apply(Role::Foreground, {0.147, 0.004, 49.3});
            apply(Role::Card, {1.0, 0.0, 0.0});
            apply(Role::CardForeground, {0.147, 0.004, 49.3});
            apply(Role::Popover, {1.0, 0.0, 0.0});
            apply(Role::PopoverForeground, {0.147, 0.004, 49.3});
            apply(Role::Primary, {0.214, 0.009, 43.1});
            apply(Role::PrimaryForeground, {0.986, 0.002, 67.8});
            apply(Role::Secondary, {0.96, 0.002, 17.2});
            apply(Role::SecondaryForeground, {0.214, 0.009, 43.1});
            apply(Role::Muted, {0.96, 0.002, 17.2});
            apply(Role::MutedForeground, {0.547, 0.021, 43.1});
            apply(Role::Accent, {0.96, 0.002, 17.2});
            apply(Role::AccentForeground, {0.214, 0.009, 43.1});
            apply(Role::Destructive, {0.577, 0.245, 27.325});
            apply(Role::Border, {0.922, 0.005, 34.3});
            apply(Role::Input, {0.922, 0.005, 34.3});
            apply(Role::Ring, {0.714, 0.014, 41.2});
            apply(Role::Chart1, {0.868, 0.007, 39.5});
            apply(Role::Chart2, {0.547, 0.021, 43.1});
            apply(Role::Chart3, {0.438, 0.017, 39.3});
            apply(Role::Chart4, {0.367, 0.016, 35.7});
            apply(Role::Chart5, {0.268, 0.011, 36.5});
            apply(Role::Sidebar, {0.986, 0.002, 67.8});
            apply(Role::SidebarForeground, {0.147, 0.004, 49.3});
            apply(Role::SidebarPrimary, {0.214, 0.009, 43.1});
            apply(Role::SidebarPrimaryForeground, {0.986, 0.002, 67.8});
            apply(Role::SidebarAccent, {0.96, 0.002, 17.2});
            apply(Role::SidebarAccentForeground, {0.214, 0.009, 43.1});
            apply(Role::SidebarBorder, {0.922, 0.005, 34.3});
            apply(Role::SidebarRing, {0.714, 0.014, 41.2});
        }
        else {
            apply(Role::Background, {0.147, 0.004, 49.3});
            apply(Role::Foreground, {0.986, 0.002, 67.8});
            apply(Role::Card, {0.214, 0.009, 43.1});
            apply(Role::CardForeground, {0.986, 0.002, 67.8});
            apply(Role::Popover, {0.214, 0.009, 43.1});
            apply(Role::PopoverForeground, {0.986, 0.002, 67.8});
            apply(Role::Primary, {0.922, 0.005, 34.3});
            apply(Role::PrimaryForeground, {0.214, 0.009, 43.1});
            apply(Role::Secondary, {0.268, 0.011, 36.5});
            apply(Role::SecondaryForeground, {0.986, 0.002, 67.8});
            apply(Role::Muted, {0.268, 0.011, 36.5});
            apply(Role::MutedForeground, {0.714, 0.014, 41.2});
            apply(Role::Accent, {0.268, 0.011, 36.5});
            apply(Role::AccentForeground, {0.986, 0.002, 67.8});
            apply(Role::Destructive, {0.704, 0.191, 22.216});
            apply(Role::Border, {1.0, 0.0, 0.0, 0.1});
            apply(Role::Input, {1.0, 0.0, 0.0, 0.15});
            apply(Role::Ring, {0.547, 0.021, 43.1});
            apply(Role::Chart1, {0.868, 0.007, 39.5});
            apply(Role::Chart2, {0.547, 0.021, 43.1});
            apply(Role::Chart3, {0.438, 0.017, 39.3});
            apply(Role::Chart4, {0.367, 0.016, 35.7});
            apply(Role::Chart5, {0.268, 0.011, 36.5});
            apply(Role::Sidebar, {0.214, 0.009, 43.1});
            apply(Role::SidebarForeground, {0.986, 0.002, 67.8});
            apply(Role::SidebarPrimary, {0.488, 0.243, 264.376});
            apply(Role::SidebarPrimaryForeground, {0.986, 0.002, 67.8});
            apply(Role::SidebarAccent, {0.268, 0.011, 36.5});
            apply(Role::SidebarAccentForeground, {0.986, 0.002, 67.8});
            apply(Role::SidebarBorder, {1.0, 0.0, 0.0, 0.1});
            apply(Role::SidebarRing, {0.547, 0.021, 43.1});
        }
        break;
    }
    case ThemePreset::Amber: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.555, 0.163, 48.998});
            apply(Role::PrimaryForeground, {0.987, 0.022, 95.277});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.879, 0.169, 91.605});
            apply(Role::Chart2, {0.769, 0.188, 70.08});
            apply(Role::Chart3, {0.666, 0.179, 58.318});
            apply(Role::Chart4, {0.555, 0.163, 48.998});
            apply(Role::Chart5, {0.473, 0.137, 46.201});
            apply(Role::SidebarPrimary, {0.666, 0.179, 58.318});
            apply(Role::SidebarPrimaryForeground, {0.987, 0.022, 95.277});
        }
        else {
            apply(Role::Primary, {0.473, 0.137, 46.201});
            apply(Role::PrimaryForeground, {0.987, 0.022, 95.277});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.879, 0.169, 91.605});
            apply(Role::Chart2, {0.769, 0.188, 70.08});
            apply(Role::Chart3, {0.666, 0.179, 58.318});
            apply(Role::Chart4, {0.555, 0.163, 48.998});
            apply(Role::Chart5, {0.473, 0.137, 46.201});
            apply(Role::SidebarPrimary, {0.769, 0.188, 70.08});
            apply(Role::SidebarPrimaryForeground, {0.279, 0.077, 45.635});
        }
        break;
    }
    case ThemePreset::Blue: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.488, 0.243, 264.376});
            apply(Role::PrimaryForeground, {0.97, 0.014, 254.604});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.809, 0.105, 251.813});
            apply(Role::Chart2, {0.623, 0.214, 259.815});
            apply(Role::Chart3, {0.546, 0.245, 262.881});
            apply(Role::Chart4, {0.488, 0.243, 264.376});
            apply(Role::Chart5, {0.424, 0.199, 265.638});
            apply(Role::SidebarPrimary, {0.546, 0.245, 262.881});
            apply(Role::SidebarPrimaryForeground, {0.97, 0.014, 254.604});
        }
        else {
            apply(Role::Primary, {0.424, 0.199, 265.638});
            apply(Role::PrimaryForeground, {0.97, 0.014, 254.604});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.809, 0.105, 251.813});
            apply(Role::Chart2, {0.623, 0.214, 259.815});
            apply(Role::Chart3, {0.546, 0.245, 262.881});
            apply(Role::Chart4, {0.488, 0.243, 264.376});
            apply(Role::Chart5, {0.424, 0.199, 265.638});
            apply(Role::SidebarPrimary, {0.623, 0.214, 259.815});
            apply(Role::SidebarPrimaryForeground, {0.97, 0.014, 254.604});
        }
        break;
    }
    case ThemePreset::Cyan: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.52, 0.105, 223.128});
            apply(Role::PrimaryForeground, {0.984, 0.019, 200.873});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.865, 0.127, 207.078});
            apply(Role::Chart2, {0.715, 0.143, 215.221});
            apply(Role::Chart3, {0.609, 0.126, 221.723});
            apply(Role::Chart4, {0.52, 0.105, 223.128});
            apply(Role::Chart5, {0.45, 0.085, 224.283});
            apply(Role::SidebarPrimary, {0.609, 0.126, 221.723});
            apply(Role::SidebarPrimaryForeground, {0.984, 0.019, 200.873});
        }
        else {
            apply(Role::Primary, {0.45, 0.085, 224.283});
            apply(Role::PrimaryForeground, {0.984, 0.019, 200.873});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.865, 0.127, 207.078});
            apply(Role::Chart2, {0.715, 0.143, 215.221});
            apply(Role::Chart3, {0.609, 0.126, 221.723});
            apply(Role::Chart4, {0.52, 0.105, 223.128});
            apply(Role::Chart5, {0.45, 0.085, 224.283});
            apply(Role::SidebarPrimary, {0.715, 0.143, 215.221});
            apply(Role::SidebarPrimaryForeground, {0.302, 0.056, 229.695});
        }
        break;
    }
    case ThemePreset::Emerald: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.508, 0.118, 165.612});
            apply(Role::PrimaryForeground, {0.979, 0.021, 166.113});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.845, 0.143, 164.978});
            apply(Role::Chart2, {0.696, 0.17, 162.48});
            apply(Role::Chart3, {0.596, 0.145, 163.225});
            apply(Role::Chart4, {0.508, 0.118, 165.612});
            apply(Role::Chart5, {0.432, 0.095, 166.913});
            apply(Role::SidebarPrimary, {0.596, 0.145, 163.225});
            apply(Role::SidebarPrimaryForeground, {0.979, 0.021, 166.113});
        }
        else {
            apply(Role::Primary, {0.432, 0.095, 166.913});
            apply(Role::PrimaryForeground, {0.979, 0.021, 166.113});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.845, 0.143, 164.978});
            apply(Role::Chart2, {0.696, 0.17, 162.48});
            apply(Role::Chart3, {0.596, 0.145, 163.225});
            apply(Role::Chart4, {0.508, 0.118, 165.612});
            apply(Role::Chart5, {0.432, 0.095, 166.913});
            apply(Role::SidebarPrimary, {0.696, 0.17, 162.48});
            apply(Role::SidebarPrimaryForeground, {0.262, 0.051, 172.552});
        }
        break;
    }
    case ThemePreset::Fuchsia: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.518, 0.253, 323.949});
            apply(Role::PrimaryForeground, {0.977, 0.017, 320.058});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.833, 0.145, 321.434});
            apply(Role::Chart2, {0.667, 0.295, 322.15});
            apply(Role::Chart3, {0.591, 0.293, 322.896});
            apply(Role::Chart4, {0.518, 0.253, 323.949});
            apply(Role::Chart5, {0.452, 0.211, 324.591});
            apply(Role::SidebarPrimary, {0.591, 0.293, 322.896});
            apply(Role::SidebarPrimaryForeground, {0.977, 0.017, 320.058});
        }
        else {
            apply(Role::Primary, {0.452, 0.211, 324.591});
            apply(Role::PrimaryForeground, {0.977, 0.017, 320.058});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.833, 0.145, 321.434});
            apply(Role::Chart2, {0.667, 0.295, 322.15});
            apply(Role::Chart3, {0.591, 0.293, 322.896});
            apply(Role::Chart4, {0.518, 0.253, 323.949});
            apply(Role::Chart5, {0.452, 0.211, 324.591});
            apply(Role::SidebarPrimary, {0.667, 0.295, 322.15});
            apply(Role::SidebarPrimaryForeground, {0.977, 0.017, 320.058});
        }
        break;
    }
    case ThemePreset::Green: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.527, 0.154, 150.069});
            apply(Role::PrimaryForeground, {0.982, 0.018, 155.826});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.871, 0.15, 154.449});
            apply(Role::Chart2, {0.723, 0.219, 149.579});
            apply(Role::Chart3, {0.627, 0.194, 149.214});
            apply(Role::Chart4, {0.527, 0.154, 150.069});
            apply(Role::Chart5, {0.448, 0.119, 151.328});
            apply(Role::SidebarPrimary, {0.627, 0.194, 149.214});
            apply(Role::SidebarPrimaryForeground, {0.982, 0.018, 155.826});
        }
        else {
            apply(Role::Primary, {0.448, 0.119, 151.328});
            apply(Role::PrimaryForeground, {0.982, 0.018, 155.826});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.871, 0.15, 154.449});
            apply(Role::Chart2, {0.723, 0.219, 149.579});
            apply(Role::Chart3, {0.627, 0.194, 149.214});
            apply(Role::Chart4, {0.527, 0.154, 150.069});
            apply(Role::Chart5, {0.448, 0.119, 151.328});
            apply(Role::SidebarPrimary, {0.723, 0.219, 149.579});
            apply(Role::SidebarPrimaryForeground, {0.982, 0.018, 155.826});
        }
        break;
    }
    case ThemePreset::Indigo: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.457, 0.24, 277.023});
            apply(Role::PrimaryForeground, {0.962, 0.018, 272.314});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.785, 0.115, 274.713});
            apply(Role::Chart2, {0.585, 0.233, 277.117});
            apply(Role::Chart3, {0.511, 0.262, 276.966});
            apply(Role::Chart4, {0.457, 0.24, 277.023});
            apply(Role::Chart5, {0.398, 0.195, 277.366});
            apply(Role::SidebarPrimary, {0.511, 0.262, 276.966});
            apply(Role::SidebarPrimaryForeground, {0.962, 0.018, 272.314});
        }
        else {
            apply(Role::Primary, {0.398, 0.195, 277.366});
            apply(Role::PrimaryForeground, {0.962, 0.018, 272.314});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.785, 0.115, 274.713});
            apply(Role::Chart2, {0.585, 0.233, 277.117});
            apply(Role::Chart3, {0.511, 0.262, 276.966});
            apply(Role::Chart4, {0.457, 0.24, 277.023});
            apply(Role::Chart5, {0.398, 0.195, 277.366});
            apply(Role::SidebarPrimary, {0.585, 0.233, 277.117});
            apply(Role::SidebarPrimaryForeground, {0.962, 0.018, 272.314});
        }
        break;
    }
    case ThemePreset::Lime: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.841, 0.238, 128.85});
            apply(Role::PrimaryForeground, {0.405, 0.101, 131.063});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.897, 0.196, 126.665});
            apply(Role::Chart2, {0.768, 0.233, 130.85});
            apply(Role::Chart3, {0.648, 0.2, 131.684});
            apply(Role::Chart4, {0.532, 0.157, 131.589});
            apply(Role::Chart5, {0.453, 0.124, 130.933});
            apply(Role::SidebarPrimary, {0.648, 0.2, 131.684});
            apply(Role::SidebarPrimaryForeground, {0.986, 0.031, 120.757});
        }
        else {
            apply(Role::Primary, {0.768, 0.233, 130.85});
            apply(Role::PrimaryForeground, {0.405, 0.101, 131.063});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.897, 0.196, 126.665});
            apply(Role::Chart2, {0.768, 0.233, 130.85});
            apply(Role::Chart3, {0.648, 0.2, 131.684});
            apply(Role::Chart4, {0.532, 0.157, 131.589});
            apply(Role::Chart5, {0.453, 0.124, 130.933});
            apply(Role::SidebarPrimary, {0.768, 0.233, 130.85});
            apply(Role::SidebarPrimaryForeground, {0.274, 0.072, 132.109});
        }
        break;
    }
    case ThemePreset::Orange: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.553, 0.195, 38.402});
            apply(Role::PrimaryForeground, {0.98, 0.016, 73.684});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.837, 0.128, 66.29});
            apply(Role::Chart2, {0.705, 0.213, 47.604});
            apply(Role::Chart3, {0.646, 0.222, 41.116});
            apply(Role::Chart4, {0.553, 0.195, 38.402});
            apply(Role::Chart5, {0.47, 0.157, 37.304});
            apply(Role::SidebarPrimary, {0.646, 0.222, 41.116});
            apply(Role::SidebarPrimaryForeground, {0.98, 0.016, 73.684});
        }
        else {
            apply(Role::Primary, {0.47, 0.157, 37.304});
            apply(Role::PrimaryForeground, {0.98, 0.016, 73.684});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.837, 0.128, 66.29});
            apply(Role::Chart2, {0.705, 0.213, 47.604});
            apply(Role::Chart3, {0.646, 0.222, 41.116});
            apply(Role::Chart4, {0.553, 0.195, 38.402});
            apply(Role::Chart5, {0.47, 0.157, 37.304});
            apply(Role::SidebarPrimary, {0.705, 0.213, 47.604});
            apply(Role::SidebarPrimaryForeground, {0.98, 0.016, 73.684});
        }
        break;
    }
    case ThemePreset::Pink: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.525, 0.223, 3.958});
            apply(Role::PrimaryForeground, {0.971, 0.014, 343.198});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.823, 0.12, 346.018});
            apply(Role::Chart2, {0.656, 0.241, 354.308});
            apply(Role::Chart3, {0.592, 0.249, 0.584});
            apply(Role::Chart4, {0.525, 0.223, 3.958});
            apply(Role::Chart5, {0.459, 0.187, 3.815});
            apply(Role::SidebarPrimary, {0.592, 0.249, 0.584});
            apply(Role::SidebarPrimaryForeground, {0.971, 0.014, 343.198});
        }
        else {
            apply(Role::Primary, {0.459, 0.187, 3.815});
            apply(Role::PrimaryForeground, {0.971, 0.014, 343.198});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.823, 0.12, 346.018});
            apply(Role::Chart2, {0.656, 0.241, 354.308});
            apply(Role::Chart3, {0.592, 0.249, 0.584});
            apply(Role::Chart4, {0.525, 0.223, 3.958});
            apply(Role::Chart5, {0.459, 0.187, 3.815});
            apply(Role::SidebarPrimary, {0.656, 0.241, 354.308});
            apply(Role::SidebarPrimaryForeground, {0.971, 0.014, 343.198});
        }
        break;
    }
    case ThemePreset::Purple: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.496, 0.265, 301.924});
            apply(Role::PrimaryForeground, {0.977, 0.014, 308.299});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.827, 0.119, 306.383});
            apply(Role::Chart2, {0.627, 0.265, 303.9});
            apply(Role::Chart3, {0.558, 0.288, 302.321});
            apply(Role::Chart4, {0.496, 0.265, 301.924});
            apply(Role::Chart5, {0.438, 0.218, 303.724});
            apply(Role::SidebarPrimary, {0.558, 0.288, 302.321});
            apply(Role::SidebarPrimaryForeground, {0.977, 0.014, 308.299});
        }
        else {
            apply(Role::Primary, {0.438, 0.218, 303.724});
            apply(Role::PrimaryForeground, {0.977, 0.014, 308.299});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.827, 0.119, 306.383});
            apply(Role::Chart2, {0.627, 0.265, 303.9});
            apply(Role::Chart3, {0.558, 0.288, 302.321});
            apply(Role::Chart4, {0.496, 0.265, 301.924});
            apply(Role::Chart5, {0.438, 0.218, 303.724});
            apply(Role::SidebarPrimary, {0.627, 0.265, 303.9});
            apply(Role::SidebarPrimaryForeground, {0.977, 0.014, 308.299});
        }
        break;
    }
    case ThemePreset::Red: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.505, 0.213, 27.518});
            apply(Role::PrimaryForeground, {0.971, 0.013, 17.38});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.808, 0.114, 19.571});
            apply(Role::Chart2, {0.637, 0.237, 25.331});
            apply(Role::Chart3, {0.577, 0.245, 27.325});
            apply(Role::Chart4, {0.505, 0.213, 27.518});
            apply(Role::Chart5, {0.444, 0.177, 26.899});
            apply(Role::SidebarPrimary, {0.577, 0.245, 27.325});
            apply(Role::SidebarPrimaryForeground, {0.971, 0.013, 17.38});
        }
        else {
            apply(Role::Primary, {0.444, 0.177, 26.899});
            apply(Role::PrimaryForeground, {0.971, 0.013, 17.38});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.808, 0.114, 19.571});
            apply(Role::Chart2, {0.637, 0.237, 25.331});
            apply(Role::Chart3, {0.577, 0.245, 27.325});
            apply(Role::Chart4, {0.505, 0.213, 27.518});
            apply(Role::Chart5, {0.444, 0.177, 26.899});
            apply(Role::SidebarPrimary, {0.637, 0.237, 25.331});
            apply(Role::SidebarPrimaryForeground, {0.971, 0.013, 17.38});
        }
        break;
    }
    case ThemePreset::Rose: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.514, 0.222, 16.935});
            apply(Role::PrimaryForeground, {0.969, 0.015, 12.422});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.81, 0.117, 11.638});
            apply(Role::Chart2, {0.645, 0.246, 16.439});
            apply(Role::Chart3, {0.586, 0.253, 17.585});
            apply(Role::Chart4, {0.514, 0.222, 16.935});
            apply(Role::Chart5, {0.455, 0.188, 13.697});
            apply(Role::SidebarPrimary, {0.586, 0.253, 17.585});
            apply(Role::SidebarPrimaryForeground, {0.969, 0.015, 12.422});
        }
        else {
            apply(Role::Primary, {0.455, 0.188, 13.697});
            apply(Role::PrimaryForeground, {0.969, 0.015, 12.422});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.81, 0.117, 11.638});
            apply(Role::Chart2, {0.645, 0.246, 16.439});
            apply(Role::Chart3, {0.586, 0.253, 17.585});
            apply(Role::Chart4, {0.514, 0.222, 16.935});
            apply(Role::Chart5, {0.455, 0.188, 13.697});
            apply(Role::Sidebar, {0.21, 0.006, 285.885});
            apply(Role::SidebarPrimary, {0.645, 0.246, 16.439});
            apply(Role::SidebarPrimaryForeground, {0.969, 0.015, 12.422});
        }
        break;
    }
    case ThemePreset::Sky: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.5, 0.134, 242.749});
            apply(Role::PrimaryForeground, {0.977, 0.013, 236.62});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.828, 0.111, 230.318});
            apply(Role::Chart2, {0.685, 0.169, 237.323});
            apply(Role::Chart3, {0.588, 0.158, 241.966});
            apply(Role::Chart4, {0.5, 0.134, 242.749});
            apply(Role::Chart5, {0.443, 0.11, 240.79});
            apply(Role::SidebarPrimary, {0.588, 0.158, 241.966});
            apply(Role::SidebarPrimaryForeground, {0.977, 0.013, 236.62});
        }
        else {
            apply(Role::Primary, {0.443, 0.11, 240.79});
            apply(Role::PrimaryForeground, {0.977, 0.013, 236.62});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.828, 0.111, 230.318});
            apply(Role::Chart2, {0.685, 0.169, 237.323});
            apply(Role::Chart3, {0.588, 0.158, 241.966});
            apply(Role::Chart4, {0.5, 0.134, 242.749});
            apply(Role::Chart5, {0.443, 0.11, 240.79});
            apply(Role::SidebarPrimary, {0.685, 0.169, 237.323});
            apply(Role::SidebarPrimaryForeground, {0.293, 0.066, 243.157});
        }
        break;
    }
    case ThemePreset::Teal: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.511, 0.096, 186.391});
            apply(Role::PrimaryForeground, {0.984, 0.014, 180.72});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.855, 0.138, 181.071});
            apply(Role::Chart2, {0.704, 0.14, 182.503});
            apply(Role::Chart3, {0.6, 0.118, 184.704});
            apply(Role::Chart4, {0.511, 0.096, 186.391});
            apply(Role::Chart5, {0.437, 0.078, 188.216});
            apply(Role::SidebarPrimary, {0.6, 0.118, 184.704});
            apply(Role::SidebarPrimaryForeground, {0.984, 0.014, 180.72});
        }
        else {
            apply(Role::Primary, {0.437, 0.078, 188.216});
            apply(Role::PrimaryForeground, {0.984, 0.014, 180.72});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.855, 0.138, 181.071});
            apply(Role::Chart2, {0.704, 0.14, 182.503});
            apply(Role::Chart3, {0.6, 0.118, 184.704});
            apply(Role::Chart4, {0.511, 0.096, 186.391});
            apply(Role::Chart5, {0.437, 0.078, 188.216});
            apply(Role::SidebarPrimary, {0.704, 0.14, 182.503});
            apply(Role::SidebarPrimaryForeground, {0.277, 0.046, 192.524});
        }
        break;
    }
    case ThemePreset::Violet: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.491, 0.27, 292.581});
            apply(Role::PrimaryForeground, {0.969, 0.016, 293.756});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.811, 0.111, 293.571});
            apply(Role::Chart2, {0.606, 0.25, 292.717});
            apply(Role::Chart3, {0.541, 0.281, 293.009});
            apply(Role::Chart4, {0.491, 0.27, 292.581});
            apply(Role::Chart5, {0.432, 0.232, 292.759});
            apply(Role::SidebarPrimary, {0.541, 0.281, 293.009});
            apply(Role::SidebarPrimaryForeground, {0.969, 0.016, 293.756});
        }
        else {
            apply(Role::Primary, {0.432, 0.232, 292.759});
            apply(Role::PrimaryForeground, {0.969, 0.016, 293.756});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.811, 0.111, 293.571});
            apply(Role::Chart2, {0.606, 0.25, 292.717});
            apply(Role::Chart3, {0.541, 0.281, 293.009});
            apply(Role::Chart4, {0.491, 0.27, 292.581});
            apply(Role::Chart5, {0.432, 0.232, 292.759});
            apply(Role::SidebarPrimary, {0.606, 0.25, 292.717});
            apply(Role::SidebarPrimaryForeground, {0.969, 0.016, 293.756});
        }
        break;
    }
    case ThemePreset::Yellow: {
        if (mode == ColorMode::Light) {
            apply(Role::Primary, {0.852, 0.199, 91.936});
            apply(Role::PrimaryForeground, {0.421, 0.095, 57.708});
            apply(Role::Secondary, {0.967, 0.001, 286.375});
            apply(Role::SecondaryForeground, {0.21, 0.006, 285.885});
            apply(Role::Chart1, {0.905, 0.182, 98.111});
            apply(Role::Chart2, {0.795, 0.184, 86.047});
            apply(Role::Chart3, {0.681, 0.162, 75.834});
            apply(Role::Chart4, {0.554, 0.135, 66.442});
            apply(Role::Chart5, {0.476, 0.114, 61.907});
            apply(Role::SidebarPrimary, {0.681, 0.162, 75.834});
            apply(Role::SidebarPrimaryForeground, {0.987, 0.026, 102.212});
        }
        else {
            apply(Role::Primary, {0.795, 0.184, 86.047});
            apply(Role::PrimaryForeground, {0.421, 0.095, 57.708});
            apply(Role::Secondary, {0.274, 0.006, 286.033});
            apply(Role::SecondaryForeground, {0.985, 0.0, 0.0});
            apply(Role::Chart1, {0.905, 0.182, 98.111});
            apply(Role::Chart2, {0.795, 0.184, 86.047});
            apply(Role::Chart3, {0.681, 0.162, 75.834});
            apply(Role::Chart4, {0.554, 0.135, 66.442});
            apply(Role::Chart5, {0.476, 0.114, 61.907});
            apply(Role::SidebarPrimary, {0.795, 0.184, 86.047});
            apply(Role::SidebarPrimaryForeground, {0.987, 0.026, 102.212});
        }
        break;
    }
    }
    return theme;
}

Rgba Theme::color(Role role) const noexcept {
    const auto index = static_cast<std::size_t>(role);
    return colors_[index < colors_.size() ? index : 0];
}
std::expected<void, ValueError> Theme::set(Role role, Rgba color) noexcept {
    if (!std::isfinite(color.r) || !std::isfinite(color.g) ||
        !std::isfinite(color.b) || !std::isfinite(color.a))
        return std::unexpected(ValueError::NonFinite);
    const auto index = static_cast<std::size_t>(role);
    if (index >= colors_.size() || !unit(color.r) || !unit(color.g) || !unit(color.b) || !unit(color.a))
        return std::unexpected(ValueError::OutOfRange);
    colors_[index] = color;
    return {};
}
std::expected<void, ValueError> Theme::setRadius(double pixels) noexcept {
    if (!std::isfinite(pixels)) return std::unexpected(ValueError::NonFinite);
    if (pixels < 0) return std::unexpected(ValueError::OutOfRange);
    radius_ = pixels;
    return {};
}
} // namespace shadcn
