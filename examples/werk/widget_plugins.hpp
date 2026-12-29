// SPDX-License-Identifier: MIT
#pragma once

namespace shadcn { class InlineArtifact; }
namespace werkapp {
// Discover installed widgets on each render. Generated markup cannot specify
// a plugin path or cause a compilation outside the isolated WASI guest.
void enableInstalledWidgets(shadcn::InlineArtifact& card);
} // namespace werkapp
