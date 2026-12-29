// SPDX-License-Identifier: MIT
#pragma once

// Tailwind classes as plain values. Internal: include this from src/ only.
//
// Covers what generated interfaces use most: spacing, flex, grid, size, text, colour, border
// and radius. A class that is not known is ignored.

#include <shadcn/core.hpp>

#include <QColor>
#include <QFont>
#include <QString>
#include <QVariantMap>

#include <array>
#include <optional>

class QWidget;

namespace shadcn::jsx {

/// A theme role or a fixed colour, with its opacity, and optionally another one in dark mode.
struct Colour {
    struct Value {
        std::optional<Role> role;
        QColor fixed;
        double alpha = 1;
    };
    std::optional<Value> light;
    std::optional<Value> dark;

    [[nodiscard]] bool isSet() const { return light || dark; }
    [[nodiscard]] QColor in(const QWidget& widget) const;
};

enum class Display { Inline, InlineBox, Block, Flex, Grid, Hidden };
enum class Align { Stretch, Start, Center, End, Between };
enum class Marker { None, Disc, Decimal };
enum class Case { None, Upper, Lower, Title };

/// Passed down from each element to what is inside it.
struct TextStyle {
    Colour colour{Colour::Value{Role::Foreground, {}, 1}, {}};
    int pixels = 16;
    int lineHeight = 0;  ///< 0 is one and a half times the size.
    int weight = QFont::Normal;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool mono = false;
    bool keepSpace = false;
    Case letters = Case::None;
    Marker marker = Marker::None;
    Qt::Alignment align = Qt::AlignLeft;
};

using Sides = std::array<int, 4>;  // left, top, right, bottom

struct BoxStyle {
    Display display = Display::Block;
    bool column = false;
    bool wrap = false;
    Align items = Align::Stretch;
    Align justify = Align::Start;
    std::optional<Align> self;
    int columns = 1;
    int span = 1;
    int gapX = 0, gapY = 0;
    int spaceX = 0, spaceY = 0;
    bool grow = false;
    bool truncate = false;
    bool divideX = false, divideY = false;

    Sides margin{};
    bool autoLeft = false, autoRight = false, autoTop = false;
    Sides padding{};
    Sides border{};
    Colour borderColour{Colour::Value{Role::Border, {}, 1}, {}};
    Colour fill;
    Colour hoverFill;
    double radius = 0;  ///< Negative means fully round.

    std::optional<int> width, height;
    std::optional<double> part;  ///< Width as a share of the parent.
    int minWidth = 0, minHeight = 0;
    std::optional<int> maxWidth, maxHeight;

    /// Whether it shows anything of its own besides its text.
    [[nodiscard]] bool drawsBox() const;
};

void applyClasses(const QString& classes, TextStyle& text, BoxStyle& box, double themeRadius);
/// The style attribute, given as an object.
void applyInline(const QVariantMap& style, TextStyle& text, BoxStyle& box);

} // namespace shadcn::jsx
