// SPDX-License-Identifier: MIT
// Werk defaults to dark. The n8n pair follows styles/themes/n8n-{light,dark}.css.
#include "appearance.hpp"
#include "user_themes.hpp"
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QStyleHints>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WASM
#include <emscripten/bind.h>
#else
#include <QSettings>
#endif

namespace werkapp {
double contrastRatio(shadcn::Rgba a, shadcn::Rgba b) {
    const auto luminance = [](shadcn::Rgba c) {
        const auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
        return .2126 * linear(c.r) + .7152 * linear(c.g) + .0722 * linear(c.b);
    };
    const double first = luminance(a), second = luminance(b);
    return (std::max(first, second) + .05) / (std::min(first, second) + .05);
}

bool validTheme(const QString& id) {
    return std::any_of(themes.begin(),themes.end(),[&](const auto& theme) { return id == theme.id; });
}
bool validMode(const QString& mode) { return mode == "system" || mode == "light" || mode == "dark"; }

Appearance Appearance::load() {
#ifdef Q_OS_WASM
    const auto value = QString::fromStdString(emscripten::val::module_property("loadWerkAppearance")().as<std::string>());
#else
    const QSettings settings(QSettings::IniFormat,QSettings::UserScope,"shadcn-cpp","Werk");
    const auto value = settings.value("appearance").toString();
#endif
    Appearance result;
    const auto id = value.section(':',0,0);
    const auto mode = value.section(':',1,1);
    if (validTheme(id)) result.theme = id;
    else if (const auto css = UserThemes::read(id); !css.isNull()) {
        result.theme = id;
        result.css = css;
        result.scheme = UserThemes::scheme(css);
    }
    if (validMode(mode)) result.mode = mode;
    return result;
}
void Appearance::save() const {
    const auto value = theme + ':' + mode;
#ifdef Q_OS_WASM
    emscripten::val::module_property("saveWerkAppearance")(value.toStdString());
#else
    QSettings settings(QSettings::IniFormat,QSettings::UserScope,"shadcn-cpp","Werk");
    settings.setValue("appearance",value);
#endif
}
QString Appearance::sourceCss() const {
    if (!css.isEmpty()) return css;
    if (!theme.startsWith("brutal-") || !validTheme(theme)) return {};
    QFile file(":/werk/themes/" + theme + ".css");
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
}
QString Appearance::fixedMode() const {
    if (theme == "graphite" || theme == "midnight" || theme == "oled") return QStringLiteral("dark");
    return scheme;
}
bool Appearance::dark() const {
    const auto fixed = fixedMode();
    if (!fixed.isEmpty()) return fixed == "dark";
    if (mode != "system") return mode == "dark";
#ifdef Q_OS_WASM
    return emscripten::val::module_property("systemDark")().as<bool>();
#else
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#endif
}

namespace {
struct Colors {
    shadcn::Rgba floor, surface, popup, soft, hover, selected, border, input, ink, muted, ring, accent;
};
constexpr shadcn::Rgba rgb(unsigned int hex) {
    return {((hex >> 16) & 255)/255., ((hex >> 8) & 255)/255., (hex & 255)/255.};
}
Colors colors(const Appearance& a) {
    if (a.theme == "graphite") return {
        rgb(0x101011),rgb(0x19191b),rgb(0x242426),rgb(0x232325),rgb(0x2b2b2e),rgb(0x333337),
        rgb(0x343437),rgb(0x45454a),rgb(0xf1f1f2),rgb(0xaaaab1),rgb(0xc5c5c9),rgb(0xff91ac)};
    if (a.theme == "midnight") return {
        rgb(0x080b13),rgb(0x0f1421),rgb(0x1b2334),rgb(0x181e2c),rgb(0x20293c),rgb(0x28344c),
        rgb(0x273045),rgb(0x374562),rgb(0xecf1ff),rgb(0xa2b0c9),rgb(0xacc9ff),rgb(0x89b4ff)};
    if (a.theme == "oled") return {
        rgb(0x000000),rgb(0x070708),rgb(0x171719),rgb(0x121214),rgb(0x1b1b1e),rgb(0x252528),
        rgb(0x252528),rgb(0x39393d),rgb(0xf5f5f5),rgb(0xaaaaaf),rgb(0xcdcdd1),rgb(0xff91ac)};
    const auto neutral = [](double l, double c = 0.) { return shadcn::to_srgb({l,c,90}).value(); };
    const auto accent = shadcn::to_srgb({.7807,.136,5.02}).value();
    if (a.dark()) return {neutral(.27),neutral(.31),neutral(.31),neutral(.355),neutral(.389),neutral(.43),
                          neutral(.424),neutral(.46),neutral(1),neutral(.79),neutral(.76),accent};
    return {neutral(.955,.002),neutral(.995,.001),neutral(.995,.001),neutral(.945,.002),neutral(.963,.002),neutral(.94),
            neutral(.925),neutral(.84),neutral(.2046),neutral(.49),neutral(.6),accent};
}
shadcn::Theme makePalette(const Appearance& appearance) {
    using namespace shadcn;
    auto theme = Theme::neutral(appearance.dark() ? ColorMode::Dark : ColorMode::Light);
    const auto c = colors(appearance);
    auto roles = [&](Rgba value, std::initializer_list<Role> names) {
        for (const auto role : names) (void)theme.set(role,value);
    };
    roles(c.surface,{Role::Background,Role::Card,Role::PrimaryForeground});
    roles(c.popup,{Role::Popover});
    roles(c.ink,{Role::Foreground,Role::CardForeground,Role::PopoverForeground,Role::Primary,
                 Role::SecondaryForeground,Role::AccentForeground,Role::SidebarForeground,Role::SidebarAccentForeground});
    roles(c.soft,{Role::Secondary,Role::Muted});
    roles(c.floor,{Role::Sidebar});
    roles(c.muted,{Role::MutedForeground});
    roles(c.selected,{Role::SidebarAccent});
    roles(c.hover,{Role::Accent});
    roles(c.border,{Role::Border,Role::SidebarBorder});
    roles(c.input,{Role::Input});
    roles(c.ring,{Role::Ring,Role::SidebarRing});
    roles(c.accent,{Role::SidebarPrimary,Role::Chart1});
    (void)theme.setRadius(10);
    if (const auto source = appearance.sourceCss(); !source.isEmpty()) UserThemes::apply(theme, source);
    return theme;
}
} // namespace

shadcn::Theme themeFor(const Appearance& appearance) {
    // The grid repaints on hover. Parse the immutable resources once per
    // scheme and keep user CSS live for edits and previews.
    if (!appearance.css.isEmpty() || !appearance.theme.startsWith("brutal-") || !validTheme(appearance.theme))
        return makePalette(appearance);
    const bool dark = appearance.dark();
    static thread_local QHash<QString, shadcn::Theme> lightPalettes, darkPalettes;
    auto& cache = dark ? darkPalettes : lightPalettes;
    auto found = cache.constFind(appearance.theme);
    if (found != cache.cend()) return found.value();
    return cache.insert(appearance.theme, makePalette(appearance)).value();
}
} // namespace werkapp
