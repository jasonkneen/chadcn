// SPDX-License-Identifier: MIT
#pragma once
#include <QLocale>
#include <QString>
#include <array>
#include <cmath>

namespace shadcn::detail {
/// For a chart's axis, where there is only room for about five characters.
inline QString shortNumber(double value) {
    constexpr std::array units{"", "K", "M", "B", "T"};
    std::size_t unit = 0;
    for (; std::abs(value) >= 999.5 && unit + 1 < units.size(); ++unit) value /= 1000;
    return QString::number(value, 'g', 3) + units[unit];
}
/// For one value read on its own: in full, grouped from a thousand up.
inline QString fullNumber(double value) {
    if (std::abs(value) < 1000) return QString::number(value);
    return QLocale().toString(value, 'f', std::trunc(value) == value ? 0 : 2);
}
}  // namespace shadcn::detail
