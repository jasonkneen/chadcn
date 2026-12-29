// SPDX-License-Identifier: MIT
#pragma once

#include <QCoreApplication>
#include <QFile>
#include <QSocketNotifier>
#include <QTimer>
#include <cerrno>
#include <fcntl.h>
#include <functional>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <util.h>

namespace werkapp {

// A single login session. No command, shell arguments or environment come from
// the workspace, the renderer, the conversation or saved preferences.
class LoginPty final : public QObject {
public:
    LoginPty() {
        connect(&reader_, &QSocketNotifier::activated, this, [this] { readOutput(); });
        connect(&writer_, &QSocketNotifier::activated, this, [this] { flushInput(); });
        connect(&watch_, &QTimer::timeout, this, [this] {
            if (child_ <= 0 || !reaped(child_)) return;
            child_ = -1;
            watch_.stop();
            // A background job can keep the slave open after the shell exits.
            // Drain bytes already in the PTY, but don't wait for another EOF.
            if (reader_.isEnabled()) readOutput();
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { stop(true); });
    }
    ~LoginPty() override { stop(); }

    std::function<void(const QByteArray&)> output;
    std::function<void()> exited;

    bool start(const QString& folder, int columns, int rows) {
        stop();
        const int directory = ::open(QFile::encodeName(folder).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (directory < 0) return false;

        auto shell = qgetenv("SHELL");
        if (!shell.startsWith('/') || ::access(shell.constData(), X_OK) != 0) shell = "/bin/zsh";
        auto login = '-' + shell.mid(shell.lastIndexOf('/') + 1);
        char interactive[] = "-i";
        char* argv[] = {login.data(), interactive, nullptr};
        const char* executable = shell.constData();

        // Don't leak app credentials, provider settings or bridge configuration
        // to child processes. The login shell sources its normal initialization.
        QList<QByteArray> env{"TERM=xterm-256color", "COLORTERM=truecolor", "TERM_PROGRAM=Werk", "SHELL=" + shell};
        for (const char* key : {"USER", "LOGNAME", "HOME", "TMPDIR", "PATH", "LANG", "LC_CTYPE", "LC_ALL", "SSH_AUTH_SOCK"}) {
            const auto value = qgetenv(key);
            if (!value.isEmpty()) env.append(QByteArray(key) + '=' + value);
        }
        if (qEnvironmentVariableIsEmpty("LANG")) env.append("LANG=en_US.UTF-8");
        if (qEnvironmentVariableIsEmpty("PATH")) env.append("PATH=/usr/bin:/bin:/usr/sbin:/sbin");
        QList<char*> pointers;
        for (auto& value : env) pointers.append(value.data());
        pointers.append(nullptr);
        char** envp = pointers.data();
        const int fdLimit = ::getdtablesize();
        struct sigaction defaults{};
        defaults.sa_handler = SIG_DFL;
        sigemptyset(&defaults.sa_mask);
        winsize size{static_cast<unsigned short>(rows), static_cast<unsigned short>(columns), 0, 0};
        int master = -1;
        const pid_t pid = ::forkpty(&master, nullptr, nullptr, &size);
        if (pid == 0) {
            // Qt and WebKit are multithreaded. Only async-signal-safe operations
            // between forkpty's login_tty (new session/controlling tty) and exec.
            if (::fchdir(directory) != 0) ::_exit(126);
            for (int fd = 3; fd < fdLimit; ++fd) ::close(fd);
            for (int signal : {SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGPIPE, SIGCHLD, SIGTSTP, SIGTTIN, SIGTTOU, SIGWINCH})
                ::sigaction(signal, &defaults, nullptr);
            ::sigprocmask(SIG_SETMASK, &defaults.sa_mask, nullptr);
            ::execve(executable, argv, envp);
            constexpr char failure[] = "Could not start the login shell.\r\n";
            ::write(STDERR_FILENO, failure, sizeof(failure) - 1);
            ::_exit(127);
        }
        ::close(directory);
        if (pid < 0) return false;
        child_ = pid;
        master_ = master;
        const int flags = ::fcntl(master, F_GETFL);
        if (flags < 0 || ::fcntl(master, F_SETFL, flags | O_NONBLOCK) < 0 || ::fcntl(master, F_SETFD, FD_CLOEXEC) < 0) {
            stop();
            return false;
        }
        termios mode{};
        if (::tcgetattr(master, &mode) == 0) {
            mode.c_iflag |= IUTF8;
            ::tcsetattr(master, TCSANOW, &mode);
        }
        reader_.setSocket(master);
        writer_.setSocket(master);
        writer_.setEnabled(false);
        reader_.setEnabled(true);
        watch_.start(150);
        return true;
    }

    void resize(int columns, int rows) {
        winsize size{static_cast<unsigned short>(rows), static_cast<unsigned short>(columns), 0, 0};
        if (master_ >= 0) ::ioctl(master_, TIOCSWINSZ, &size);
    }

    bool input(const QByteArray& bytes) {
        if (child_ <= 0 || bytes.isEmpty()) return true;
        if (pending_.size() + bytes.size() > 4 * 1024 * 1024) return false;
        pending_.append(bytes);
        flushInput();
        return true;
    }

    // One output chunk in flight. A busy program cannot build up an unbounded
    // queue of WebKit IPCs; the kernel applies backpressure until xterm parses it.
    void consumed() {
        if (master_ < 0) return;
        reader_.setEnabled(true);
        if (child_ <= 0) readOutput();
    }

    void stop(bool quitting = false) {
        watch_.stop();
        reader_.setEnabled(false);
        writer_.setEnabled(false);
        pending_.clear();
        if (master_ < 0) return;
        const pid_t foreground = ::tcgetpgrp(master_);
        const pid_t pid = child_;
        ::close(master_);
        master_ = -1;
        child_ = -1;
        if (pid <= 0) return;
        // Shell job control usually puts the foreground job in a separate group.
        // Never signal the host process group, even during a failed launch.
        if (foreground > 1 && foreground != pid && ::getsid(foreground) == pid) ::kill(-foreground, SIGHUP);
        ::kill(-pid, SIGHUP);
        ::kill(pid, SIGHUP);
        auto finish = [pid, foreground] {
            if (foreground > 1 && foreground != pid && ::getsid(foreground) == pid) ::kill(-foreground, SIGKILL);
            if (reaped(pid)) return;
            ::kill(-pid, SIGKILL);
            ::kill(pid, SIGKILL);
            while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
        };
        if (quitting || QCoreApplication::closingDown()) return finish();
        // Give the shell a short grace period without blocking the GUI. This
        // reaper belongs to the application, not the already closed tab.
        auto* grace = new QTimer(qApp);
        grace->setSingleShot(true);
        connect(grace, &QTimer::timeout, grace, [grace, finish] { finish(); grace->deleteLater(); });
        connect(qApp, &QCoreApplication::aboutToQuit, grace, [grace, finish] {
            if (grace->isActive()) { grace->stop(); finish(); }
        });
        grace->start(250);
    }

private:
    static bool reaped(pid_t pid) {
        const auto result = ::waitpid(pid, nullptr, WNOHANG);
        return result == pid || (result < 0 && errno == ECHILD);
    }

    void readOutput() {
        if (master_ < 0) return;
        char bytes[32768];
        ssize_t count;
        do { count = ::read(master_, bytes, sizeof(bytes)); } while (count < 0 && errno == EINTR);
        if (count > 0) {
            reader_.setEnabled(false);
            output(QByteArray(bytes, count));
        } else if (child_ <= 0 || count == 0 || errno != EAGAIN) {
            stop();
            exited();
        }
    }

    void flushInput() {
        while (!pending_.isEmpty()) {
            const auto count = ::write(master_, pending_.constData(), pending_.size());
            if (count > 0) pending_.remove(0, count);
            else if (count < 0 && errno == EINTR) continue;
            else if (count < 0 && errno == EAGAIN) break;
            else { stop(); exited(); return; }
        }
        writer_.setEnabled(!pending_.isEmpty());
    }

    int master_ = -1;
    pid_t child_ = -1;
    QSocketNotifier reader_{QSocketNotifier::Read}, writer_{QSocketNotifier::Write};
    QTimer watch_;
    QByteArray pending_;
};
} // namespace werkapp
