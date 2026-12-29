// SPDX-License-Identifier: MIT
// Design source: tailwindcss v4.1.0 (theme.css, utilities). Copyright (c) Tailwind Labs, Inc.
// See LICENSES/tailwindcss-MIT.txt.
#include "jsx_style.hpp"

#include "focus_ring.hpp"
#include "jsx.hpp"

#include <QStringView>

#include <algorithm>
#include <cmath>
#include <utility>

namespace shadcn::jsx {

namespace {

struct Family {
    const char* name;
    std::array<QRgb, 11> shades;  // 50, 100 to 900, 950
};
constexpr Family palette[] = {
    {"red", {0xfffef2f2, 0xffffe2e2, 0xffffc9c9, 0xffffa2a2, 0xffff6467, 0xfffb2c36, 0xffe7000b, 0xffc10007, 0xff9f0712, 0xff82181a, 0xff460809}},
    {"orange", {0xfffff7ed, 0xffffedd4, 0xffffd6a7, 0xffffb86a, 0xffff8904, 0xffff6900, 0xfff54900, 0xffca3500, 0xff9f2d00, 0xff7e2a0c, 0xff441306}},
    {"amber", {0xfffffbeb, 0xfffef3c6, 0xfffee685, 0xffffd230, 0xffffb900, 0xfffe9a00, 0xffe17100, 0xffbb4d00, 0xff973c00, 0xff7b3306, 0xff461901}},
    {"yellow", {0xfffefce8, 0xfffef9c2, 0xfffff085, 0xffffdf20, 0xfffdc700, 0xfff0b100, 0xffd08700, 0xffa65f00, 0xff894b00, 0xff733e0a, 0xff432004}},
    {"lime", {0xfff7fee7, 0xffecfcca, 0xffd8f999, 0xffbbf451, 0xff9ae600, 0xff7ccf00, 0xff5ea500, 0xff497d00, 0xff3c6300, 0xff35530e, 0xff192e03}},
    {"green", {0xfff0fdf4, 0xffdcfce7, 0xffb9f8cf, 0xff7bf1a8, 0xff05df72, 0xff00c950, 0xff00a63e, 0xff008236, 0xff016630, 0xff0d542b, 0xff032e15}},
    {"emerald", {0xffecfdf5, 0xffd0fae5, 0xffa4f4cf, 0xff5ee9b5, 0xff00d492, 0xff00bc7d, 0xff009966, 0xff007a55, 0xff006045, 0xff004f3b, 0xff002c22}},
    {"teal", {0xfff0fdfa, 0xffcbfbf1, 0xff96f7e4, 0xff46ecd5, 0xff00d5be, 0xff00bba7, 0xff009689, 0xff00786f, 0xff005f5a, 0xff0b4f4a, 0xff022f2e}},
    {"cyan", {0xffecfeff, 0xffcefafe, 0xffa2f4fd, 0xff53eafd, 0xff00d3f2, 0xff00b8db, 0xff0092b8, 0xff007595, 0xff005f78, 0xff104e64, 0xff053345}},
    {"sky", {0xfff0f9ff, 0xffdff2fe, 0xffb8e6fe, 0xff74d4ff, 0xff00bcff, 0xff00a6f4, 0xff0084d1, 0xff0069a8, 0xff00598a, 0xff024a70, 0xff052f4a}},
    {"blue", {0xffeff6ff, 0xffdbeafe, 0xffbedbff, 0xff8ec5ff, 0xff51a2ff, 0xff2b7fff, 0xff155dfc, 0xff1447e6, 0xff193cb8, 0xff1c398e, 0xff162456}},
    {"indigo", {0xffeef2ff, 0xffe0e7ff, 0xffc6d2ff, 0xffa3b3ff, 0xff7c86ff, 0xff615fff, 0xff4f39f6, 0xff432dd7, 0xff372aac, 0xff312c85, 0xff1e1a4d}},
    {"violet", {0xfff5f3ff, 0xffede9fe, 0xffddd6ff, 0xffc4b4ff, 0xffa684ff, 0xff8e51ff, 0xff7f22fe, 0xff7008e7, 0xff5d0ec0, 0xff4d179a, 0xff2f0d68}},
    {"purple", {0xfffaf5ff, 0xfff3e8ff, 0xffe9d4ff, 0xffdab2ff, 0xffc27aff, 0xffad46ff, 0xff9810fa, 0xff8200db, 0xff6e11b0, 0xff59168b, 0xff3c0366}},
    {"fuchsia", {0xfffdf4ff, 0xfffae8ff, 0xfff6cfff, 0xfff4a8ff, 0xffed6aff, 0xffe12afb, 0xffc800de, 0xffa800b7, 0xff8a0194, 0xff721378, 0xff4b004f}},
    {"pink", {0xfffdf2f8, 0xfffce7f3, 0xfffccee8, 0xfffda5d5, 0xfffb64b6, 0xfff6339a, 0xffe60076, 0xffc6005c, 0xffa3004c, 0xff861043, 0xff510424}},
    {"rose", {0xfffff1f2, 0xffffe4e6, 0xffffccd3, 0xffffa1ad, 0xffff637e, 0xffff2056, 0xffec003f, 0xffc70036, 0xffa50036, 0xff8b0836, 0xff4d0218}},
    {"slate", {0xfff8fafc, 0xfff1f5f9, 0xffe2e8f0, 0xffcad5e2, 0xff90a1b9, 0xff62748e, 0xff45556c, 0xff314158, 0xff1d293d, 0xff0f172b, 0xff020618}},
    {"gray", {0xfff9fafb, 0xfff3f4f6, 0xffe5e7eb, 0xffd1d5dc, 0xff99a1af, 0xff6a7282, 0xff4a5565, 0xff364153, 0xff1e2939, 0xff101828, 0xff030712}},
    {"zinc", {0xfffafafa, 0xfff4f4f5, 0xffe4e4e7, 0xffd4d4d8, 0xff9f9fa9, 0xff71717b, 0xff52525c, 0xff3f3f46, 0xff27272a, 0xff18181b, 0xff09090b}},
    {"neutral", {0xfffafafa, 0xfff5f5f5, 0xffe5e5e5, 0xffd4d4d4, 0xffa1a1a1, 0xff737373, 0xff525252, 0xff404040, 0xff262626, 0xff171717, 0xff0a0a0a}},
    {"stone", {0xfffafaf9, 0xfff5f5f4, 0xffe7e5e4, 0xffd6d3d1, 0xffa6a09b, 0xff79716b, 0xff57534d, 0xff44403b, 0xff292524, 0xff1c1917, 0xff0c0a09}},
};

constexpr std::pair<const char*, Role> roles[] = {
    {"background", Role::Background}, {"foreground", Role::Foreground},
    {"card", Role::Card}, {"card-foreground", Role::CardForeground},
    {"popover", Role::Popover}, {"popover-foreground", Role::PopoverForeground},
    {"primary", Role::Primary}, {"primary-foreground", Role::PrimaryForeground},
    {"secondary", Role::Secondary}, {"secondary-foreground", Role::SecondaryForeground},
    {"muted", Role::Muted}, {"muted-foreground", Role::MutedForeground},
    {"accent", Role::Accent}, {"accent-foreground", Role::AccentForeground},
    {"destructive", Role::Destructive}, {"border", Role::Border}, {"input", Role::Input}, {"ring", Role::Ring},
    {"chart-1", Role::Chart1}, {"chart-2", Role::Chart2}, {"chart-3", Role::Chart3}, {"chart-4", Role::Chart4}, {"chart-5", Role::Chart5},
};

QStringView arbitrary(QStringView value) {
    return value.size() > 2 && value.startsWith(QLatin1Char('[')) && value.endsWith(QLatin1Char(']')) ? value.sliced(1, value.size() - 2) : QStringView();
}

std::optional<int> pixels(QStringView value) {
    double unit = 1;
    if (value.endsWith(QLatin1String("rem"))) { unit = 16; value.chop(3); }
    else if (value.endsWith(QLatin1String("px"))) value.chop(2);
    bool good = false;
    const auto number = value.toDouble(&good);
    if (!good || !std::isfinite(number)) return {};
    return static_cast<int>(std::lround(std::clamp(number * unit, -10000.0, 10000.0)));
}

/// 4 is 16 pixels, px is one and [18px] is itself.
std::optional<int> spacing(QStringView value) {
    if (value == QLatin1String("px")) return 1;
    if (const auto custom = arbitrary(value); !custom.isEmpty()) return pixels(custom);
    bool good = false;
    const auto number = value.toDouble(&good);
    if (!good || !std::isfinite(number)) return {};
    return static_cast<int>(std::lround(std::clamp(number * 4, -10000.0, 10000.0)));
}

std::optional<double> share(QStringView value) {
    if (value == QLatin1String("full")) return 1.0;
    if (const auto custom = arbitrary(value); custom.endsWith(QLatin1Char('%'))) {
        bool good = false;
        const auto percent = custom.chopped(1).toDouble(&good);
        if (good) return std::clamp(percent / 100.0, 0.0, 1.0);
    }
    const auto slash = value.indexOf(QLatin1Char('/'));
    if (slash <= 0) return {};
    const auto top = value.first(slash).toDouble(), bottom = value.sliced(slash + 1).toDouble();
    if (bottom <= 0) return {};
    return std::clamp(top / bottom, 0.0, 1.0);
}

std::optional<Colour::Value> colourNamed(QStringView value) {
    Colour::Value out;
    if (const auto slash = value.lastIndexOf(QLatin1Char('/')); slash > 0) {
        auto amount = value.sliced(slash + 1);
        const auto custom = arbitrary(amount);
        bool good = false;
        const auto number = (custom.isEmpty() ? amount : custom).toDouble(&good);
        if (!good) return {};
        out.alpha = std::clamp(custom.isEmpty() ? number / 100.0 : number, 0.0, 1.0);
        value = value.first(slash);
    }
    if (const auto custom = arbitrary(value); custom.startsWith(QLatin1Char('#'))) {
        out.fixed = QColor::fromString(custom);
        if (out.fixed.isValid()) return out;
        return {};
    }
    if (value == QLatin1String("white")) out.fixed = Qt::white;
    else if (value == QLatin1String("black")) out.fixed = Qt::black;
    else if (value == QLatin1String("transparent")) out.fixed = Qt::transparent;
    if (out.fixed.isValid()) return out;
    for (const auto& [name, role] : roles)
        if (value == QLatin1String(name)) {
            out.role = role;
            return out;
        }
    const auto dash = value.lastIndexOf(QLatin1Char('-'));
    if (dash <= 0) return {};
    const auto shade = value.sliced(dash + 1).toInt();
    const auto index = shade == 50 ? 0 : shade == 950 ? 10 : shade % 100 == 0 ? shade / 100 : -1;
    if (index < 0 || index > 10 || (index == 0 && shade != 50) || (index == 10 && shade != 950)) return {};
    for (const auto& family : palette)
        if (value.first(dash) == QLatin1String(family.name)) {
            out.fixed = QColor(family.shades[static_cast<std::size_t>(index)]);
            return out;
        }
    return {};
}

/// `value` is what follows p, m, border… and a dash or a side letter: "x-4", "-4", "t-2".
template <typename Set>
bool eachSide(QStringView value, const Set& set) {
    const auto dash = value.indexOf(QLatin1Char('-'));
    if (dash < 0) return false;
    const auto which = value.first(dash);
    const auto amount = value.sliced(dash + 1);
    if (which.isEmpty()) return set({0, 1, 2, 3}, amount);
    if (which == QLatin1String("x")) return set({0, 2}, amount);
    if (which == QLatin1String("y")) return set({1, 3}, amount);
    if (which == QLatin1String("l") || which == QLatin1String("s")) return set({0}, amount);
    if (which == QLatin1String("t")) return set({1}, amount);
    if (which == QLatin1String("r") || which == QLatin1String("e")) return set({2}, amount);
    if (which == QLatin1String("b")) return set({3}, amount);
    return false;
}

template <typename T, std::size_t N>
std::optional<T> lookup(const std::pair<const char*, T> (&table)[N], QStringView name) {
    for (const auto& [key, value] : table)
        if (name == QLatin1String(key)) return value;
    return {};
}

struct Size { int pixels; int line; };
constexpr std::pair<const char*, Size> textSizes[] = {
    {"xs", {12, 16}}, {"sm", {14, 20}}, {"base", {16, 24}}, {"lg", {18, 28}}, {"xl", {20, 28}}, {"2xl", {24, 32}},
    {"3xl", {30, 36}}, {"4xl", {36, 40}}, {"5xl", {48, 48}}, {"6xl", {60, 60}}};
constexpr std::pair<const char*, int> weights[] = {
    {"thin", 100}, {"extralight", 200}, {"light", 300}, {"normal", 400}, {"medium", 500},
    {"semibold", 600}, {"bold", 700}, {"extrabold", 800}, {"black", 900}};
constexpr std::pair<const char*, int> widths[] = {
    {"3xs", 256}, {"2xs", 288}, {"xs", 320}, {"sm", 384}, {"md", 448}, {"lg", 512}, {"xl", 576}, {"2xl", 672},
    {"3xl", 768}, {"4xl", 896}, {"5xl", 1024}, {"6xl", 1152}, {"7xl", 1280}};
constexpr std::pair<const char*, Align> alignments[] = {
    {"start", Align::Start}, {"center", Align::Center}, {"end", Align::End}, {"between", Align::Between},
    {"around", Align::Between}, {"evenly", Align::Between}, {"stretch", Align::Stretch}, {"baseline", Align::Center}};

/// One class without its prefixes. `dark` and `hover` say which prefixes it had.
void applyOne(QStringView name, bool dark, bool hover, TextStyle& text, BoxStyle& box, double themeRadius) {
    const auto after = [&](const char* prefix) -> std::optional<QStringView> {
        const QLatin1StringView start(prefix);
        if (!name.startsWith(start)) return {};
        return name.sliced(start.size());
    };
    const auto paint = [&](Colour& target, QStringView value) {
        const auto found = colourNamed(value);
        if (!found) return false;
        (dark ? target.dark : target.light) = *found;
        return true;
    };
    if (const auto value = after("bg-")) { paint(hover ? box.hoverFill : box.fill, *value); return; }
    if (const auto value = after("text-")) {
        if (hover) return;
        if (paint(text.colour, *value) || dark) return;
        if (const auto size = lookup(textSizes, *value)) { text.pixels = size->pixels; text.lineHeight = size->line; }
        else if (*value == QLatin1String("left") || *value == QLatin1String("start")) text.align = Qt::AlignLeft;
        else if (*value == QLatin1String("center")) text.align = Qt::AlignHCenter;
        else if (*value == QLatin1String("right") || *value == QLatin1String("end")) text.align = Qt::AlignRight;
        else if (const auto custom = pixels(arbitrary(*value)); custom && *custom > 0) { text.pixels = *custom; text.lineHeight = 0; }
        return;
    }
    if (const auto value = after("border")) {
        if (hover) return;
        if (value->isEmpty()) { box.border = {1, 1, 1, 1}; return; }
        if (paint(box.borderColour, value->sliced(1)) || dark) return;
        const auto rest = value->sliced(1);
        if (const auto width = pixels(arbitrary(rest))) { box.border.fill(std::max(0, *width)); return; }
        bool number = false;
        if (const auto width = rest.toInt(&number); number) { box.border.fill(std::clamp(width, 0, 100)); return; }
        const auto sided = rest.contains(QLatin1Char('-')) ? rest.toString() : rest.toString() + QStringLiteral("-1");
        eachSide(sided, [&](std::initializer_list<std::size_t> sides, QStringView amount) {
            bool good = false;
            const auto width = amount.toInt(&good);
            if (good) for (const auto side : sides) box.border[side] = std::clamp(width, 0, 100);
            else paint(box.borderColour, amount);
            return good;
        });
        return;
    }
    if (dark || hover) return;  // only colours change with these

    if (name == QLatin1String("flex")) { box.display = Display::Flex; box.column = false; return; }
    if (name == QLatin1String("inline-flex")) { box.display = Display::InlineBox; return; }
    if (name == QLatin1String("grid")) { box.display = Display::Grid; return; }
    if (name == QLatin1String("block")) { box.display = Display::Block; return; }
    if (name == QLatin1String("inline-block")) { box.display = Display::InlineBox; return; }
    if (name == QLatin1String("inline")) { box.display = Display::Inline; return; }
    if (name == QLatin1String("hidden") || name == QLatin1String("sr-only")) { box.display = Display::Hidden; return; }
    if (name == QLatin1String("flex-col")) { box.column = true; return; }
    if (name == QLatin1String("flex-row")) { box.column = false; return; }
    if (name == QLatin1String("flex-wrap")) { box.wrap = true; return; }
    if (name == QLatin1String("flex-1") || name == QLatin1String("grow") || name == QLatin1String("flex-grow") || name == QLatin1String("flex-auto")) { box.grow = true; return; }
    if (name == QLatin1String("divide-y")) { box.divideY = true; return; }
    if (name == QLatin1String("divide-x")) { box.divideX = true; return; }
    if (name == QLatin1String("truncate")) { box.truncate = true; return; }
    if (name == QLatin1String("italic")) { text.italic = true; return; }
    if (name == QLatin1String("not-italic")) { text.italic = false; return; }
    if (name == QLatin1String("underline")) { text.underline = true; return; }
    if (name == QLatin1String("no-underline")) { text.underline = false; return; }
    if (name == QLatin1String("line-through")) { text.strike = true; return; }
    if (name == QLatin1String("uppercase")) { text.letters = Case::Upper; return; }
    if (name == QLatin1String("lowercase")) { text.letters = Case::Lower; return; }
    if (name == QLatin1String("capitalize")) { text.letters = Case::Title; return; }
    if (name == QLatin1String("normal-case")) { text.letters = Case::None; return; }
    if (name == QLatin1String("list-disc")) { text.marker = Marker::Disc; return; }
    if (name == QLatin1String("list-decimal")) { text.marker = Marker::Decimal; return; }
    if (name == QLatin1String("list-none")) { text.marker = Marker::None; return; }
    if (name.startsWith(QLatin1String("whitespace-pre"))) { text.keepSpace = true; return; }

    if (const auto value = after("font-")) {
        if (*value == QLatin1String("mono")) text.mono = true;
        else if (*value == QLatin1String("sans")) text.mono = false;
        else if (const auto weight = lookup(weights, *value)) text.weight = *weight;
        return;
    }
    if (const auto value = after("leading-")) {
        constexpr std::pair<const char*, double> named[] = {{"none", 1.0}, {"tight", 1.25}, {"snug", 1.375}, {"normal", 1.5}, {"relaxed", 1.625}, {"loose", 2.0}};
        if (const auto factor = lookup(named, *value)) text.lineHeight = static_cast<int>(std::lround(*factor * text.pixels));
        else if (const auto size = spacing(*value); size && *size > 0) text.lineHeight = *size;
        return;
    }
    if (const auto value = after("rounded")) {
        // Follows the theme's radius, as the stock theme file does.
        const std::pair<const char*, double> named[] = {
            {"", 4.0}, {"-none", 0.0}, {"-xs", 2.0}, {"-sm", themeRadius * .6}, {"-md", themeRadius * .8}, {"-lg", themeRadius}, {"-xl", themeRadius * 1.4},
            {"-2xl", themeRadius * 1.8}, {"-3xl", themeRadius * 2.2}, {"-full", -1.0}};
        if (const auto size = lookup(named, *value)) box.radius = *size;
        else if (value->size() > 1)
            if (const auto custom = pixels(arbitrary(value->sliced(1)))) box.radius = std::max(0, *custom);
        return;
    }
    if (const auto value = after("items-")) { if (const auto found = lookup(alignments, *value)) box.items = *found; return; }
    if (const auto value = after("justify-")) { if (const auto found = lookup(alignments, *value)) box.justify = *found; return; }
    if (const auto value = after("self-")) { if (const auto found = lookup(alignments, *value)) box.self = *found; return; }
    if (const auto value = after("grid-cols-")) { box.columns = std::clamp(value->toInt(), 1, 24); return; }
    if (const auto value = after("col-span-")) { box.span = *value == QLatin1String("full") ? 24 : std::clamp(value->toInt(), 1, 24); return; }
    const auto length = [&](const char* prefix) -> std::optional<int> {
        const auto value = after(prefix);
        if (!value) return {};
        const auto found = spacing(*value);
        return found ? std::optional(std::max(0, *found)) : std::nullopt;
    };
    if (const auto value = length("gap-x-")) { box.gapX = *value; return; }
    if (const auto value = length("gap-y-")) { box.gapY = *value; return; }
    if (const auto value = length("gap-")) { box.gapX = box.gapY = *value; return; }
    if (const auto value = length("space-x-")) { box.spaceX = *value; return; }
    if (const auto value = length("space-y-")) { box.spaceY = *value; return; }

    const auto breadth = [&](QStringView value) {
        if (const auto part = share(value)) { box.part = part; box.width.reset(); }
        else if (const auto size = spacing(value)) { box.width = std::max(0, *size); box.part.reset(); }
        else if (const auto named = lookup(widths, value)) { box.width = *named; box.part.reset(); }
    };
    if (const auto value = after("size-")) { breadth(*value); if (const auto size = spacing(*value)) box.height = std::max(0, *size); return; }
    if (const auto value = after("w-")) { breadth(*value); return; }
    if (const auto value = after("h-")) { if (const auto size = spacing(*value)) box.height = std::max(0, *size); return; }
    if (const auto value = length("min-w-")) { box.minWidth = *value; return; }
    if (const auto value = length("min-h-")) { box.minHeight = *value; return; }
    if (const auto value = length("max-h-")) { box.maxHeight = *value; return; }
    if (const auto value = after("max-w-")) {
        if (const auto named = lookup(widths, *value)) box.maxWidth = *named;
        else if (const auto size = spacing(*value)) box.maxWidth = std::max(0, *size);
        return;
    }
    if (name.startsWith(QLatin1Char('p')) || name.startsWith(QLatin1Char('m')) || name.startsWith(QLatin1String("-m"))) {
        const bool negative = name.startsWith(QLatin1Char('-'));
        const bool padding = name.startsWith(QLatin1Char('p'));
        eachSide(name.sliced(negative ? 2 : 1), [&](std::initializer_list<std::size_t> sides, QStringView amount) {
            if (!padding && amount == QLatin1String("auto")) {
                for (const auto side : sides) (side == 0 ? box.autoLeft : side == 1 ? box.autoTop : box.autoRight) = side != 3;
                return true;
            }
            const auto size = spacing(amount);
            if (!size || negative) return false;  // a layout cannot overlap its items
            for (const auto side : sides) (padding ? box.padding : box.margin)[side] = std::max(0, *size);
            return true;
        });
    }
}

} // namespace

QColor Colour::in(const QWidget& widget) const {
    const auto& theme = detail::ringTheme(widget);
    const auto& chosen = theme.mode() == ColorMode::Dark && dark ? dark : light;
    if (!chosen) return Qt::transparent;
    return detail::ringAlpha(chosen->role ? detail::ringColor(theme, *chosen->role) : chosen->fixed, chosen->alpha);
}

bool BoxStyle::drawsBox() const {
    const auto any = [](const Sides& sides) { return std::any_of(sides.cbegin(), sides.cend(), [](int n) { return n != 0; }); };
    return display == Display::InlineBox || fill.isSet() || hoverFill.isSet() || any(border) || any(padding) || any(margin) || width || height || part || maxWidth || truncate;
}

void applyClasses(const QString& classes, TextStyle& text, BoxStyle& box, double themeRadius) {
    for (auto name : QStringView(classes).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        name = name.trimmed();
        bool dark = false, hover = false, known = true;
        for (qsizetype colon = 0; known && (colon = name.indexOf(QLatin1Char(':'))) > 0 && !name.first(colon).contains(QLatin1Char('['));) {
            const auto prefix = name.first(colon);
            if (prefix == QLatin1String("dark")) dark = true;
            else if (prefix == QLatin1String("hover")) hover = true;
            // The smaller breakpoints are ones that a desktop window is wider than.
            else known = prefix == QLatin1String("sm") || prefix == QLatin1String("md") || prefix == QLatin1String("lg");
            name = name.sliced(colon + 1);
        }
        if (known && !name.isEmpty()) applyOne(name, dark, hover, text, box, themeRadius);
    }
}

void applyInline(const QVariantMap& style, TextStyle& text, BoxStyle& box) {
    const auto paint = [](const QVariant& value) -> std::optional<Colour::Value> {
        const auto colour = QColor::fromString(toText(value).trimmed());
        return colour.isValid() ? std::optional(Colour::Value{{}, colour, 1}) : std::nullopt;
    };
    for (auto it = style.cbegin(); it != style.cend(); ++it) {
        const auto value = toText(it.value()).trimmed();
        if (it.key() == QLatin1String("color")) { if (const auto colour = paint(it.value())) text.colour = {colour, {}}; }
        else if (it.key() == QLatin1String("backgroundColor") || it.key() == QLatin1String("background")) { if (const auto colour = paint(it.value())) box.fill = {colour, {}}; }
        else if (it.key() == QLatin1String("width")) {
            if (value.endsWith(QLatin1Char('%'))) { box.part = std::clamp(value.chopped(1).toDouble() / 100.0, 0.0, 1.0); box.width.reset(); }
            else if (const auto size = pixels(value)) { box.width = std::max(0, *size); box.part.reset(); }
        } else if (it.key() == QLatin1String("height")) { if (const auto size = pixels(value)) box.height = std::max(0, *size); }
        else if (it.key() == QLatin1String("padding")) { if (const auto size = pixels(value)) box.padding.fill(std::max(0, *size)); }
        else if (it.key() == QLatin1String("borderRadius")) { if (const auto size = pixels(value)) box.radius = std::max(0, *size); }
        else if (it.key() == QLatin1String("fontSize")) { if (const auto size = pixels(value); size && *size > 0) { text.pixels = *size; text.lineHeight = 0; } }
    }
}

} // namespace shadcn::jsx
