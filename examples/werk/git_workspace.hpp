// SPDX-License-Identifier: MIT
#pragma once

#include <QString>

#ifndef Q_OS_WASM
#include <QObject>
#include <QVariantMap>

namespace werkapp::gitworkspace {
// Only prepareDefault may create a directory. An explicit ACP working
// directory is never managed by Werk, even if it has the same name.
QString cleanFolder(const QString& path);
QString defaultFolder();
QString prepareDefault();

// Return an error, or an empty string for a verified, canonical worktree root.
// Outside prepareDefault, initialize requires consent for this specific folder.
QString check(const QString& folder, bool initialize = false);
QString branch(const QString& verifiedFolder);
// Read a raw blob only, without text conversion, filters or trailing-newline removal.
QString readBlob(const QString& verifiedFolder, const QString& object, int limit, QByteArray& bytes);

// Last verified roots, for state serialization only. Never authorize a file
// operation or agent from this list; folders can disappear between visits.
inline constexpr char verifiedRoots[] = "_werkVerifiedGitRoots";
void recordRoot(QObject& owner, const QString& id, const QString& folder);
} // namespace werkapp::gitworkspace
#endif
