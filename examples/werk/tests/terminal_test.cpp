// SPDX-License-Identifier: MIT
// Cocoa-only. Link to werk_ui. The interactive child is this fixture, not a shell.
#include "../shell.hpp"
#ifdef WERK_GPU
#include <shadcn/gpu.hpp>
#endif
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <cerrno>
#include <csignal>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace werkapp;
#define CHECK(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << #expr; return 1; } } while (false)

static int fixture(const char* name) {
    winsize size{};
    if (name[0] != '-' || !isatty(0) || !isatty(1) || !isatty(2) || tcgetpgrp(0) != getpid() ||
        ioctl(0, TIOCGWINSZ, &size) || !size.ws_col || !size.ws_row || qgetenv("TERM") != "xterm-256color" ||
        !qEnvironmentVariableIsEmpty("WERK_STATE_FILE") || QDir::current().dirName() != "pty-fixture") return 2;
    QFile pid(".fixture-pid");
    if (!pid.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 3;
    pid.write(QByteArray::number(getpid()));
    pid.close();
    constexpr char output[] = "discard\033[2J\033[H\033[32mWORKSPACE-PTY\033[0m\r\n";
    write(1, output, sizeof(output) - 1);
    for (;;) pause();
}

static bool until(auto condition) {
    QEventLoop loop;
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &loop, [&] { if (condition()) loop.quit(); });
    tick.start(20);
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    loop.exec();
    return condition();
}

int main(int argc, char** argv) {
    if (argc == 2 && qstrcmp(argv[1], "-i") == 0) return fixture(argv[0]);
    QTemporaryDir sandbox;
    CHECK(sandbox.isValid());
    const auto root = QDir(sandbox.path()).canonicalPath();
    const auto folder = root + "/pty-fixture";
    CHECK(!root.isEmpty() && QDir().mkpath(folder));
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
    qputenv("WERK_STATE_FILE", sandbox.filePath("state.json").toUtf8());
    qputenv("WERK_MODEL_SETTINGS", sandbox.filePath("models.json").toUtf8());
    qputenv("WERK_ACP_CONFIG", sandbox.filePath("profiles.json").toUtf8());
    qputenv("WERK_ACP_CWD", root.toUtf8());
    qunsetenv("WERK_ACP_PROFILES");
    QApplication app(argc, argv);
    CHECK(app.platformName() == "cocoa");
    const auto executable = QFile::encodeName(app.applicationFilePath());
    CHECK(executable.startsWith('/') && access(executable.constData(), X_OK) == 0);
    CHECK(qputenv("SHELL", executable));
#ifdef WERK_GPU
    CHECK(gpu::install());
#endif
    Shell shell({}, {}, true);
#ifdef WERK_GPU
    CHECK(gpu::attachControls(shell));
#endif
    shell.finishOnboarding();
    CHECK(shell.saveWorkspace("Fixture", folder, true, true));
    shell.setMode("dark");
    shell.go("terminal");
    shell.show();
    auto* panes = shell.findChild<PaneManager*>();
    CHECK(panes && panes->page("terminal"));
    auto* tab = panes->page("terminal");
    auto* find = tab->findChild<QAbstractButton*>("findInTerminal");
    auto* input = tab->findChild<Input*>("terminalFind");
    auto* matches = tab->findChild<QLabel*>("terminalMatches");
    auto* state = tab->findChild<QLabel*>("terminalStatus");
    CHECK(find && input && matches && state);
    auto* surface = tab->findChild<QWidget*>("terminalSurface");
    CHECK(surface && surface->autoFillBackground());
    CHECK(shell.dark() && surface->palette().color(QPalette::Window).lightness() < 128);
    QFile pidFile(folder + "/.fixture-pid");
    CHECK(until([&] { return state->text() == "pty-fixture" && pidFile.size() > 0; }));
    CHECK(surface->palette().color(QPalette::Window) == ink(Role::Background));
    CHECK(pidFile.open(QIODevice::ReadOnly));
    const int child = pidFile.readAll().toInt();
    CHECK(child > 1);
    find->click();
    input->setText("WORKSPACE-PTY");
    CHECK(until([&] { return matches->text() == "1 of 1"; }));
#ifdef WERK_GPU
    const auto stats = gpu::controlStatistics(shell);
    CHECK(stats.backend == gpu::Backend::Metal && stats.draws && !stats.fallbacks && !stats.rasterTiles);
    auto* compositor = shell.findChild<QWidget*>("shadcn3cppControls", Qt::FindDirectChildrenOnly);
    auto* terminal = tab->findChild<QWidget*>("terminalSurface");
    CHECK(compositor && !compositor->internalWinId());
    CHECK(terminal && terminal->isVisible() && terminal->internalWinId());
#endif
    CHECK(panes->closeTab("terminal"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(until([&] { return ::kill(child, 0) == -1 && errno == ESRCH; }));
    qInfo() << "PASS: Cocoa terminal, controlling PTY, workspace, xterm search and cleanup";
}
