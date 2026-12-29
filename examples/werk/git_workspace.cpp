// SPDX-License-Identifier: MIT
#include "git_workspace.hpp"

#ifndef Q_OS_WASM
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#if QT_FEATURE_process == 1
#include <QProcess>
#include <QProcessEnvironment>
#endif

namespace werkapp::gitworkspace {
namespace {
QString run(const QString& folder, const QStringList& args, QString* output = nullptr,
            QByteArray* raw = nullptr) {
#if QT_FEATURE_process == 1
    auto program = QStandardPaths::findExecutable("git");
    if (program.isEmpty()) program = QStandardPaths::findExecutable("git", {"/usr/bin"});
    if (program.isEmpty()) return "Install Git to use a workspace.";

    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto& key : env.keys()) if (key.startsWith("GIT_", Qt::CaseInsensitive)) env.remove(key);
    env.insert("GIT_CONFIG_NOSYSTEM", "1");
    env.insert("GIT_CONFIG_GLOBAL", QProcess::nullDevice());
    env.insert("GIT_TERMINAL_PROMPT", "0");
    env.insert("GIT_NO_LAZY_FETCH", "1");
    env.insert("GIT_ALLOW_PROTOCOL", "");
    env.insert("GIT_CEILING_DIRECTORIES", QFileInfo(folder).absolutePath());
    QProcess git;
    git.setProcessEnvironment(env);
    git.setWorkingDirectory(folder);
    git.setStandardInputFile(QProcess::nullDevice());
    git.setStandardErrorFile(QProcess::nullDevice());
    const QStringList options{"--no-pager", "--no-optional-locks", "-c", "core.hooksPath=" + QProcess::nullDevice(),
                              "-c", "core.fsmonitor=false"};
    git.start(program, options + args);
    if (!git.waitForFinished(2000)) {
        if (git.state() == QProcess::NotRunning) return "Could not start Git.";
        git.kill();
        git.waitForFinished(500);
        return "Git did not respond. Check the folder and try again.";
    }
    if (git.exitStatus() != QProcess::NormalExit || git.exitCode() != 0)
        return args.first() == "init" ? "Git could not initialize this folder. Check its permissions."
                                      : "Invalid or inaccessible Git metadata. Repair the checkout or select another folder.";
    if (raw) *raw = git.readAllStandardOutput();
    if (output) {
        *output = QString::fromUtf8(git.readAllStandardOutput());
        if (output->endsWith('\n')) output->chop(1);
    }
    return {};
#else
    Q_UNUSED(folder);
    Q_UNUSED(args);
    Q_UNUSED(output);
    Q_UNUSED(raw);
    return "Git workspaces require process support.";
#endif
}
}

QString readBlob(const QString& folder, const QString& object, int limit, QByteArray& bytes) {
    // Pin the object before checking its size: HEAD or the index can change
    // between calls. No shell expansion, external diff or checkout filters.
    QString oid, size;
    if (!run(folder, {"rev-parse", "--verify", "--end-of-options", object}, &oid).isEmpty() ||
        !run(folder, {"cat-file", "-s", oid}, &size).isEmpty())
        return "Git could not load this revision. Refresh Changes and try again.";
    bool ok = false;
    const auto length = size.toLongLong(&ok);
    if (!ok || length < 0 || length > limit) return "The Git version exceeds the text diff size limit.";
    if (!run(folder, {"cat-file", "blob", oid}, nullptr, &bytes).isEmpty() || bytes.size() != length)
        return "Git could not read this file as text.";
    return {};
}

void recordRoot(QObject& owner, const QString& id, const QString& folder) {
    if (id.isEmpty()) return;
    auto roots = owner.property(verifiedRoots).toMap();
    if (folder.isEmpty()) roots.remove(id);
    else roots.insert(id, folder);
    owner.setProperty(verifiedRoots, roots);
}

QString cleanFolder(const QString& path) {
    const auto folder = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_MACOS
    // macOS temporary directories often use system aliases. Resolve only
    // these known prefixes, never a link in the workspace or its parents.
    for (const QString& alias : {"/tmp", "/var"}) {
        if (folder.startsWith(alias + '/') && QFileInfo(alias).canonicalFilePath() == "/private" + alias)
            return "/private" + folder;
    }
#endif
    return folder;
}

QString defaultFolder() {
    const auto cwd = qEnvironmentVariable("WERK_ACP_CWD");
    if (!cwd.isEmpty()) return cleanFolder(QFileInfo(cwd).absoluteFilePath());
    auto file = qEnvironmentVariable("WERK_STATE_FILE");
    if (file.isEmpty()) file = qEnvironmentVariable("WERK_MODEL_SETTINGS");
    if (!file.isEmpty()) return cleanFolder(QFileInfo(file).absoluteDir().filePath("agent-workspace"));
#ifdef WERK_DEFAULT_WORKSPACE
    return cleanFolder(QStringLiteral(WERK_DEFAULT_WORKSPACE));
#else
    return {};
#endif
}

QString prepareDefault() {
    const auto folder = defaultFolder();
    if (!qEnvironmentVariableIsEmpty("WERK_ACP_CWD")) return check(folder);
    QFileInfo dir(folder);
    if (!dir.isAbsolute() || dir.fileName() != "agent-workspace" || folder.split('/').contains(".git", Qt::CaseInsensitive))
        return "No dedicated Werk workspace is configured.";
    // Check the nearest existing ancestor before mkpath, including broken links.
    while (!dir.exists() && !dir.isSymLink() && !dir.isJunction() && !dir.isRoot()) {
        if (dir.absolutePath() == dir.absoluteFilePath()) return "The workspace parent folder is unavailable.";
        dir.setFile(dir.absolutePath());
    }
    if (!dir.isDir() || dir.isSymLink() || dir.isJunction() || dir.canonicalFilePath() != dir.absoluteFilePath())
        return "The default workspace path is unavailable or follows a link. Choose a Git folder instead.";
    if (!QDir().mkpath(folder)) return "Could not create the default workspace folder.";
    return check(folder, true);
}

QString check(const QString& folder, bool initialize) {
    const QFileInfo dir(folder);
    if (folder.isEmpty() || folder.contains(QChar::Null) || !dir.isAbsolute() || !dir.isDir() || !dir.isReadable())
        return "Choose an existing, readable workspace folder.";
    if (dir.isSymLink() || dir.isJunction() || dir.canonicalFilePath() != folder)
        return "Select the actual workspace folder, not a link.";
    const QDir root(folder);
    const QFileInfo metadata(root.filePath(".git"));
    if (metadata.isSymLink() || metadata.isJunction() || (metadata.exists() && !metadata.isFile() && !metadata.isDir()))
        return "Invalid .git entry. Repair the checkout or select another folder.";
    if (!metadata.exists()) {
        if (!initialize) return "Choose a Git worktree root or select Initialize Git to use this folder.";
        if (dir.isRoot() || folder.split('/').contains(".git", Qt::CaseInsensitive) ||
            (root.exists("HEAD") && root.exists("objects") && root.exists("refs")))
            return "Choose a working folder, not a filesystem root or Git metadata directory.";
        // No templates, staging, commits or reinitialization of existing metadata.
        const auto error = run(folder, {"init", "--quiet", "--template=", "."});
        if (!error.isEmpty()) return error;
    }
    // Do not force --work-tree: Git must recognize this exact root itself,
    // including linked checkouts where .git is a file rather than a directory.
    QString result;
    const auto error = run(folder, {"rev-parse", "--is-inside-work-tree", "--show-toplevel"}, &result);
    if (!error.isEmpty()) return error;
    if (QDir::fromNativeSeparators(result) != "true\n" + folder) return "Choose the root of a Git worktree.";
    return {};
}

QString branch(const QString& verifiedFolder) {
    // symbolic-ref also works for an unborn branch. A detached HEAD has only an ID.
    QString ref;
    const QString prefix = "refs/heads/";
    if (run(verifiedFolder, {"symbolic-ref", "--quiet", "HEAD"}, &ref).isEmpty() && ref.startsWith(prefix))
        return ref.mid(prefix.size());
    if (run(verifiedFolder, {"rev-parse", "--verify", "--short=8", "HEAD"}, &ref).isEmpty()) return ref;
    return {};
}
} // namespace werkapp::gitworkspace
#endif
