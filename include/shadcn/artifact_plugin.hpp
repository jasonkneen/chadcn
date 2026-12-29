// SPDX-License-Identifier: MIT
#pragma once

#include <QVariantMap>
#include <QWidget>

// One trusted native factory per loadable module. Plugins must use the same Qt
// major version, C++ ABI and architecture as the host. Never pass a library path
// from markup. Widget names and descriptions are Qt plugin metadata.
#define SHADCN_ARTIFACT_PLUGIN_IID "org.shadcncpp.ArtifactWidget/1.0"
namespace shadcn {
class ArtifactPlugin {
public:
    virtual ~ArtifactPlugin() = default;
    // Input is untrusted display data, not executable code or launch options.
    // Return a newly allocated, parentless widget; the renderer takes ownership.
    virtual QWidget* create(const QVariantMap& props, const QString& text) = 0;
};
} // namespace shadcn
Q_DECLARE_INTERFACE(shadcn::ArtifactPlugin, SHADCN_ARTIFACT_PLUGIN_IID)
