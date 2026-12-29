// SPDX-License-Identifier: MIT
#pragma once
#include <shadcn/core.hpp>
#include <QString>
#include <array>

namespace werkapp {
// As in Werk, a single-scheme theme overrides, but does not overwrite, the
// preferred mode. Returning to n8n restores the user's previous choice.
struct Appearance {
    QString theme = "n8n";
    QString mode = "dark";
    QString css = {};
    QString scheme = {};
    static Appearance load();
    void save() const;
    QString fixedMode() const;
    QString sourceCss() const;
    bool fixedDark() const { return fixedMode() == "dark"; }
    bool dark() const;
};
struct ThemeChoice {
    const char* id;
    const char* name;
};
inline constexpr std::array<ThemeChoice,12> themes{{
    {"n8n","n8n"}, {"graphite","Graphite"}, {"midnight","Midnight"}, {"oled","OLED Black"},
    {"brutal-linen","Brutal Linen"},
    {"brutal-sage","Brutal Sage"},
    {"brutal-fog","Brutal Fog"},
    {"brutal-clay","Brutal Clay"},
    {"brutal-iris","Brutal Iris"},
    {"brutal-tide","Brutal Tide"},
    {"brutal-cobalt","Brutal Cobalt"},
    {"brutal-volt","Brutal Volt"}
}};
bool validTheme(const QString& id);
bool validMode(const QString& mode);
shadcn::Theme themeFor(const Appearance& appearance);
double contrastRatio(shadcn::Rgba a, shadcn::Rgba b);
} // namespace werkapp
