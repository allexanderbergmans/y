#include "pty.hpp"
#include <iostream>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <util.h>
#include <pwd.h>
#include <signal.h>
#include <errno.h>
#include <cstdio>
#include <string>

// ─────────────────────────────────────────────────────────────
//  Kiro shell built-ins — inlined directly into the rc file.
//
//  ktitle "text"    set window title via OSC 0;text BEL
//  _kiro_precmd     auto-title hook: "user@host: ~/cwd"
// ─────────────────────────────────────────────────────────────
static const char* KIRO_SHELL_INIT = R"SHELL(
# ── Kiro built-ins ───────────────────────────────────────────
ktitle() {
    printf '\033]0;%s\007' "${*:-}"
}
_kiro_precmd() {
    local _d
    _d="$(pwd 2>/dev/null)"
    _d="${_d/#$HOME/~}"
    printf '\033]0;%s@%s: %s\007' "${USER}" "${HOST%%.*}" "$_d"
}
if [ -n "$ZSH_VERSION" ]; then
    precmd_functions=(_kiro_precmd "${precmd_functions[@]}")
elif [ -n "$BASH_VERSION" ]; then
    PROMPT_COMMAND="_kiro_precmd${PROMPT_COMMAND:+; $PROMPT_COMMAND}"
fi
# ─────────────────────────────────────────────────────────────
)SHELL";

PTY::~PTY() {
    if (masterFd_ >= 0) ::close(masterFd_);
    if (childPid_ > 0)  kill(childPid_, SIGHUP);
    // Clean up temp dirs/files created during spawn
    for (auto& p : tempPaths_) ::remove(p.c_str());
    for (auto& p : tempDirs_)  ::rmdir(p.c_str());
}

// ─────────────────────────────────────────────────────────────
//  Write a string to a new temp file. Returns the path or "".
// ─────────────────────────────────────────────────────────────
std::string PTY::writeTempFile(const std::string& content, const char* tmpl) {
    std::string path = tmpl;
    path.resize(strlen(tmpl) + 1, '\0');
    // copy template into a mutable buffer
    char buf[256];
    strncpy(buf, tmpl, sizeof(buf)-1);
    int fd = mkstemp(buf);
    if (fd < 0) return "";
    ::write(fd, content.c_str(), content.size());
    ::close(fd);
    tempPaths_.push_back(buf);
    return buf;
}

bool PTY::spawn(int cols, int rows, const std::string& shellArg) {
    std::string shell = shellArg;
    if (shell.empty()) {
        const char* s = getenv("SHELL");
        if (!s) {
            struct passwd* pw = getpwuid(getuid());
            s = pw ? pw->pw_shell : "/bin/bash";
        }
        shell = s;
    }

    // Basename of shell (zsh, bash, sh, fish…)
    std::string shellBase = shell;
    auto slash = shell.rfind('/');
    if (slash != std::string::npos) shellBase = shell.substr(slash + 1);

    const char* home = getenv("HOME");

    // ── Build per-shell rc content ────────────────────────────
    // Strategy: write a single self-contained rc file that:
    //   1. Sources the user's real rc (so their config still loads)
    //   2. Appends the Kiro built-ins
    // No separate init file — everything is in one file, written
    // before fork, so there's no race between write and source.

    std::string rcContent;
    std::string rcPath;
    std::string zdotDir;

    if (shellBase == "zsh") {
        // Source user's real ~/.zshrc first, then add Kiro stuff
        if (home) {
            rcContent += "[ -f '";
            rcContent += home;
            rcContent += "/.zshrc' ] && source '";
            rcContent += home;
            rcContent += "/.zshrc'\n";
        }
        rcContent += KIRO_SHELL_INIT;

        // Write to a .zshrc inside a temp ZDOTDIR
        char zdotBuf[] = "/tmp/kiro_zdot_XXXXXX";
        if (!mkdtemp(zdotBuf)) {
            std::cerr << "[pty] mkdtemp failed\n";
        } else {
            zdotDir = zdotBuf;
            tempDirs_.push_back(zdotDir);
            rcPath = zdotDir + "/.zshrc";
            FILE* f = fopen(rcPath.c_str(), "w");
            if (f) { fputs(rcContent.c_str(), f); fclose(f); }
            tempPaths_.push_back(rcPath);
        }

    } else if (shellBase == "bash") {
        if (home) {
            rcContent += "[ -f '";
            rcContent += home;
            rcContent += "/.bashrc' ] && source '";
            rcContent += home;
            rcContent += "/.bashrc'\n";
        }
        rcContent += KIRO_SHELL_INIT;

        char rcBuf[] = "/tmp/kiro_bashrc_XXXXXX";
        int fd = mkstemp(rcBuf);
        if (fd >= 0) {
            ::write(fd, rcContent.c_str(), rcContent.size());
            ::close(fd);
            rcPath = rcBuf;
            tempPaths_.push_back(rcPath);
        }
    } else {
        // sh / fish / others — write a plain init file, use ENV
        rcContent += KIRO_SHELL_INIT;
        char rcBuf[] = "/tmp/kiro_init_XXXXXX";
        int fd = mkstemp(rcBuf);
        if (fd >= 0) {
            ::write(fd, rcContent.c_str(), rcContent.size());
            ::close(fd);
            rcPath = rcBuf;
            tempPaths_.push_back(rcPath);
        }
    }

    // ── Create PTY pair ───────────────────────────────────────
    int master, slave;
    struct winsize ws{};
    ws.ws_col = (unsigned short)cols;
    ws.ws_row = (unsigned short)rows;

    if (openpty(&master, &slave, nullptr, nullptr, &ws) < 0) {
        std::cerr << "[pty] openpty failed: " << strerror(errno) << "\n";
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "[pty] fork failed\n";
        ::close(master); ::close(slave);
        return false;
    }

    if (pid == 0) {
        // ── Child ─────────────────────────────────────────────
        ::close(master);
        setsid();
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        if (slave > STDERR_FILENO) ::close(slave);

        setenv("TERM",      "xterm-256color", 1);
        setenv("COLORTERM", "truecolor",      1);
        setenv("KIRO_TERM", "1",              1);

        if (!rcPath.empty()) {
            if (shellBase == "zsh" && !zdotDir.empty()) {
                setenv("ZDOTDIR", zdotDir.c_str(), 1);
                execl(shell.c_str(), shell.c_str(), nullptr);
            } else if (shellBase == "bash") {
                execl(shell.c_str(), shell.c_str(), "--rcfile", rcPath.c_str(), nullptr);
            } else {
                setenv("ENV", rcPath.c_str(), 1);
                execl(shell.c_str(), shell.c_str(), nullptr);
            }
        } else {
            execl(shell.c_str(), shell.c_str(), nullptr);
        }

        std::cerr << "[pty] exec failed: " << shell << ": " << strerror(errno) << "\n";
        _exit(1);
    }

    // ── Parent ────────────────────────────────────────────────
    ::close(slave);
    masterFd_ = master;
    childPid_ = pid;

    int flags = fcntl(masterFd_, F_GETFL, 0);
    fcntl(masterFd_, F_SETFL, flags | O_NONBLOCK);

    std::cout << "[pty] Spawned " << shell << " (pid=" << pid << ")"
              << (rcPath.empty() ? "" : " rc=" + rcPath) << "\n";
    return true;
}

void PTY::write(const char* data, size_t len) {
    if (masterFd_ < 0) return;
    size_t written = 0;
    while (written < len) {
        ssize_t n = ::write(masterFd_, data + written, len - written);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            break;
        }
        written += n;
    }
}

void PTY::resize(int cols, int rows) {
    if (masterFd_ < 0) return;
    struct winsize ws{};
    ws.ws_col = (unsigned short)cols;
    ws.ws_row = (unsigned short)rows;
    ioctl(masterFd_, TIOCSWINSZ, &ws);
}

int PTY::read(char* buf, size_t maxLen) {
    if (masterFd_ < 0) return 0;
    ssize_t n = ::read(masterFd_, buf, maxLen);
    if (n < 0) {
        if (errno == EAGAIN || errno == EINTR) return 0;
        return -1;
    }
    return (int)n;
}

bool PTY::alive() const {
    if (childPid_ <= 0) return false;
    int status;
    pid_t r = waitpid(childPid_, &status, WNOHANG);
    return r == 0;
}
