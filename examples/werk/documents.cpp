// SPDX-License-Identifier: MIT
#include "shell.hpp"
#include "git_workspace.hpp"
#include <QDir>
#include <QDirListing>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <algorithm>

namespace werkapp {
namespace {
constexpr int maxDocumentBytes = 2 * 1024 * 1024;
constexpr int maxEntries = 20000;

bool allowedName(const QString& name) {
    static const QSet<QString> excluded{"node_modules","vendor","target","build","dist","__pycache__",
        "id_rsa","id_ed25519","credentials.json","secrets.json"};
    static const QSet<QString> binary{"exe","o","a","wasm","dll","so","dylib","class","jar","zip","gz","tgz",
        "png","gif","jpg","jpeg","webp","ico","mp4","mp3","mov","db","sqlite","pdf","ttf","woff","woff2",
        "pem","key","p12","pfx","der"};
    return !name.isEmpty() && !name.startsWith('.') && !name.contains(QChar::Null) && !name.contains('\\')
        && !name.contains(':') && !excluded.contains(name.toLower()) && !binary.contains(QFileInfo(name).suffix().toLower());
}

bool allowedPath(const QString& path) {
    if (path.isEmpty() || QDir::isAbsolutePath(path)) return false;
    const auto parts=path.split('/');
    return std::all_of(parts.cbegin(),parts.cend(),allowedName);
}
#ifndef Q_OS_WASM
// Recheck the whole path on open and save. The index may be stale and a
// previously indexed directory may have been replaced by a link.
QString localFile(const QString& folder,const QString& path) {
    const QFileInfo root(folder);
    if (folder.isEmpty() || !root.isDir() || root.canonicalFilePath()!=folder || !allowedPath(path)) return {};
    auto full=folder;
    const auto parts=path.split('/');
    for (int i=0;i<parts.size();++i) {
        full=QDir(full).filePath(parts.at(i));
        const QFileInfo info(full);
        if (info.isSymLink() || (info.exists() && info.canonicalFilePath()!=full)) return {};
        if (i+1<parts.size() ? !info.isDir() : info.exists() && !info.isFile()) return {};
    }
    return full;
}

QString readTextFile(const QString& folder, const QString& path, QString& text) {
    const auto full = localFile(folder, path);
    if (full.isEmpty()) return "The file is no longer in this folder.";
    QFile file(full);
    if (!file.open(QIODevice::ReadOnly)) return file.errorString();
    const auto bytes = file.read(maxDocumentBytes + 1);
    if (file.error() != QFileDevice::NoError) return file.errorString();
    if (bytes.size() > maxDocumentBytes) return "This file exceeds the 2 MiB text editor limit.";
    text = QString::fromUtf8(bytes);
    if (bytes.contains('\0') || text.toUtf8() != bytes) return "Only UTF-8 text files are supported.";
    return {};
}
#endif
}

QString Shell::workspaceFolder() const {
    for (const auto& w : workspaces_) if (w.id==workspaceId_) return w.folder;
    return {};
}
bool Shell::workspaceReady() const {
#ifdef Q_OS_WASM
    const auto root=agents.workspace();
    return agents.gitReady() && !root.isEmpty() && (workspaceFolder().isEmpty() || workspaceFolder()==root);
#else
    return gitworkspace::check(workspaceFolder()).isEmpty();
#endif
}
QString Shell::workspaceBranch() const {
#ifndef Q_OS_WASM
    if (workspaceReady()) return gitworkspace::branch(workspaceFolder());
#endif
    return {};
}
void Shell::refreshFiles() {
    documents.clear();
#ifdef Q_OS_WASM
    documents=localDocuments_.value(workspaceId_);
#else
    const auto folder=workspaceFolder();
    const auto problem=gitworkspace::check(folder);
    gitworkspace::recordRoot(*this,workspaceId_,problem.isEmpty() ? folder : QString{});
    if (!problem.isEmpty()) {
        if (hasWorkspace()) notify("Check Workspace settings",problem);
    } else {
        // Stream entries: entryInfoList would read and sort even a million-entry
        // directory in full before we could apply the index limit.
        QElapsedTimer elapsed;
        elapsed.start();
        QStringList dirs{QString{}};
        int seen=0;
        while (!dirs.isEmpty() && seen<maxEntries && !elapsed.hasExpired(250)) {
            const auto relative=dirs.takeLast();
            const auto dir=relative.isEmpty() ? folder : QDir(folder).filePath(relative);
            if (QFileInfo(dir).canonicalFilePath()!=dir) continue;
            for (const auto& next : QDirListing(dir)) {
                if (++seen>maxEntries || elapsed.hasExpired(250)) break;
                const auto entry=next.fileInfo();
                const auto name=entry.fileName();
                if (!allowedName(name) || entry.isSymLink() || entry.isJunction() || !entry.isReadable()) continue;
                const auto path=relative.isEmpty() ? name : relative+'/'+name;
                if (entry.isDir()) dirs.append(path);
                else if (entry.isFile() && entry.size()<=maxDocumentBytes) documents.insert(path,{});
            }
        }
        if (seen>=maxEntries || elapsed.hasExpired(250))
            notify("Some files are not indexed", "Open a smaller folder to see the entire tree.");
    }
#endif
    emit filesChanged();
}
QString Shell::readDocument(const QString& path,QString* error) {
    if (error) error->clear();
    auto fail=[error](const QString& problem) { if (error) *error=problem; return QString{}; };
    if (!documents.contains(path) || !allowedPath(path)) return fail("This path is not in the workspace index.");
#ifdef Q_OS_WASM
    return documents.value(path);
#else
    if (!workspaceReady()) return fail("Check the Git folder in Workspace settings.");
    QString text;
    const auto problem = readTextFile(workspaceFolder(), path, text);
    return problem.isEmpty() ? text : fail(problem);
#endif
}

#if !defined(Q_OS_WASM) && QT_FEATURE_process == 1
void Shell::openChange(const QString& path, const QString& source, const QByteArray& status) {
    if (!hasWorkspace() || status.size() != 2 || path.isEmpty()) return;
    changeTargets_.insert(path, {source, status});
    go("diff:" + path);
}

QString Shell::readChange(const QString& path, QString& before, QString& after) {
    const auto change = changeTargets_.value(path);
    const auto& status = change.status;
    const auto original = change.source.isEmpty() ? path : change.source;
    if (status.size() != 2 || !allowedPath(path) || !allowedPath(original))
        return "This path is not available for a text comparison.";
    if (!workspaceReady()) return "Check the Git folder in Workspace settings.";
    const auto folder = workspaceFolder();
    before.clear();
    after.clear();
    const auto blob = [&](const QString& revision, QString& text) -> QString {
        QByteArray bytes;
        const auto error = gitworkspace::readBlob(folder, revision, maxDocumentBytes, bytes);
        if (!error.isEmpty()) return error;
        text = QString::fromUtf8(bytes);
        if (bytes.contains('\0') || text.toUtf8() != bytes) return "Only UTF-8 text files are supported.";
        return {};
    };
    // One row covers both columns of porcelain status. Use HEAD as the
    // baseline and include unstaged edits in the working copy when present.
    if (status != "??" && status[0] != 'A' && status != "UA" && status != "DU" && status != "DD") {
        const auto error = blob("HEAD:" + original, before);
        if (!error.isEmpty()) return error;
    }
    if (status[1] == 'D' || status == "D " || status == "DD" || status == "AU") return {};
    if (status[1] == ' ') return blob(":0:" + path, after);
    return readTextFile(folder, path, after);
}
#endif

QString Shell::saveDocument(const QString& path,const QString& value,const QString& expected) {
    if (!hasWorkspace() || !allowedPath(path)) return "Choose a workspace and enter a valid relative file name.";
    const auto bytes=value.toUtf8();
    if (value.contains(QChar::Null) || bytes.size()>maxDocumentBytes) return "Enter up to 2 MiB of UTF-8 text.";
    const auto conflict=QStringLiteral("This file changed outside the editor. Reload or save a copy before continuing.");
#ifdef Q_OS_WASM
    if (documents.value(path)!=expected) return conflict;
    documents[path]=value;
    localDocuments_[workspaceId_]=documents;
    scheduleSave();
#else
    if (!workspaceReady()) return "Check the Git folder in Workspace settings.";
    const auto full=localFile(workspaceFolder(),path);
    if (full.isEmpty()) return "Choose a text file inside an existing workspace directory.";
    if (!documents.contains(path)) {
        if (!expected.isEmpty()) return conflict;
        QFile file(full);
        if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly)) return file.errorString();
        if (file.write(bytes)!=bytes.size() || !file.flush()) return file.errorString();
    } else {
        QSaveFile file(full);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size()) return file.errorString();
        QString error;
        const auto current=readDocument(path,&error);
        if (!error.isEmpty() || current!=expected) return conflict;
        if (!file.commit()) return file.errorString();
    }
    documents.insert(path,{});
#endif
    emit filesChanged();
    return {};
}
} // namespace werkapp
