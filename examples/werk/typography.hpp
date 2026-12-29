// SPDX-License-Identifier: MIT
#pragma once
#include "ui.hpp"

namespace werkapp {
class Shell;
void installTypography(Shell& app);
void applyTypography(Shell& app);
void addTypographySettings(Shell& app, SettingsCard& card);
} // namespace werkapp
