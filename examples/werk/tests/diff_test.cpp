// SPDX-License-Identifier: MIT
#include "../shell.hpp"
#include <shadcn/werk_changes.hpp>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>

using namespace werkapp;
#define CHECK(test) do { if (!(test)) { qCritical() << "failed at" << __LINE__ << #test; return 1; } } while (false)

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir sandbox;
    CHECK(sandbox.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
    for (const auto key : {"WERK_MODEL_SETTINGS", "WERK_STATE_FILE", "WERK_ACP_CONFIG", "WERK_MCP_CONFIG"})
        qputenv(key, sandbox.filePath(QString::fromLatin1(key) + ".json").toUtf8());
    qputenv("N8N_WERK_HOME", sandbox.path().toUtf8());
    qunsetenv("WERK_ACP_CWD");
    qunsetenv("WERK_ACP_PROFILES");
    const auto folder = sandbox.filePath("project");
    CHECK(QDir().mkpath(folder + "/nested"));
    auto git = [&](QStringList args) {
        QProcess p;
        p.setWorkingDirectory(folder);
        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto& key : env.keys()) if (key.startsWith("GIT_")) env.remove(key);
        env.insert("GIT_CONFIG_NOSYSTEM", "1");
        env.insert("GIT_CONFIG_GLOBAL", QProcess::nullDevice());
        p.setProcessEnvironment(env);
        p.start("git", QStringList{"-c", "user.name=Werk Test", "-c", "user.email=test@example.invalid",
                                   "-c", "core.hooksPath=" + QProcess::nullDevice()} + args);
        return p.waitForFinished(5000) && p.exitStatus()==QProcess::NormalExit && p.exitCode()==0;
    };
    auto write = [&](const QString& name, const QByteArray& bytes) {
        QFile file(QDir(folder).filePath(name));
        return file.open(QIODevice::WriteOnly|QIODevice::Truncate) && file.write(bytes)==bytes.size();
    };
    CHECK(git({"init", "--quiet", "--template="}));
    CHECK(write("main file.txt", "first\nold\nlast\n"));
    CHECK(write("removed.txt", "deleted\n"));
    CHECK(write("before.txt", "unchanged\n"));
    CHECK(git({"add", "."}));
    CHECK(git({"commit", "-qm", "base"}));
    CHECK(write("main file.txt", "first\nnew\nlast\n"));
    CHECK(QFile::remove(folder + "/removed.txt"));
    CHECK(git({"mv", "before.txt", "after.txt"}));
    CHECK(write("after.txt", "unchanged\nextra\n"));
    CHECK(write("added.txt", "staged\n"));
    CHECK(git({"add", "added.txt"}));
    CHECK(write("nested/new.txt", "hello\n"));
    Shell shell({}, {}, true);
    shell.show();
    shell.finishOnboarding();
    CHECK(shell.saveWorkspace("Project", folder, true));
    auto clickChange = [&](const QString& path) -> DiffViewer* {
        shell.go("changes");
        QElapsedTimer limit;
        limit.start();
        while (!limit.hasExpired(4000)) {
            QApplication::processEvents(QEventLoop::AllEvents, 10);
            for (auto* entry : shell.findChildren<QAbstractButton*>("change-" + path)) {
                if (!entry->isVisible()) continue;
                entry->click();
                QApplication::processEvents();
                if (shell.current() != "diff:" + path) return nullptr;
                auto* tab = shell.findChild<QWidget*>("screen-diff:" + path);
                if (!tab || !tab->isVisible()) return nullptr;
                return tab->findChild<DiffViewer*>();
            }
        }
        return nullptr;
    };
    auto* diff = clickChange("main file.txt");
    CHECK(diff && diff->isVisible() && diff->additions()==1 && diff->deletions()==1);
    CHECK(diff->lines().at(1).kind==DiffViewer::Kind::Removed && diff->lines().at(1).text=="old");
    CHECK(diff->lines().at(2).kind==DiffViewer::Kind::Added && diff->lines().at(2).text=="new");
    auto* tab = shell.findChild<QWidget*>("screen-diff:main file.txt");
    auto* mode = tab->findChild<DiffLayout*>();
    CHECK(mode);
    mode->setMode(DiffLayout::Mode::SideBySide);
    CHECK(diff->mode()==DiffLayout::Mode::SideBySide);
    auto* edit = tab->findChild<QAbstractButton*>("openDiffEditor");
    CHECK(edit && edit->isEnabled());
    edit->click();
    CHECK(shell.current()=="file:main file.txt");
    CHECK(write("main file.txt", "first\nnew\nanother\nlast\n"));
    CHECK(clickChange("main file.txt")==diff && diff->additions()==2);
    diff = clickChange("nested/new.txt");
    CHECK(diff && diff->additions()==1 && diff->deletions()==0);
    diff = clickChange("removed.txt");
    CHECK(diff && diff->deletions()==1 && diff->additions()==0);
    diff = clickChange("added.txt");
    CHECK(diff && diff->additions()==1 && diff->deletions()==0);
    diff = clickChange("after.txt");
    CHECK(diff && diff->additions()==1 && diff->deletions()==0);
    qInfo() << "PASS: Changes opens real Git diffs; unified/split, editor, refresh, untracked, deleted, staged and renamed files";
}
