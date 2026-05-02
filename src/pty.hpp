#pragma once
#include <string>
#include <vector>
#include <functional>
#include <thread>
#include <atomic>
#include <mutex>

// ─────────────────────────────────────────────────────────────
//  PTY — forks a shell, gives us a master fd to read/write
// ─────────────────────────────────────────────────────────────
class PTY {
public:
    PTY() = default;
    ~PTY();

    // Spawn shell (defaults to $SHELL or /bin/bash)
    bool spawn(int cols, int rows, const std::string& shell = "");

    // Write data to the slave (keyboard input)
    void write(const char* data, size_t len);
    void write(const std::string& s) { write(s.data(), s.size()); }

    // Resize the PTY
    void resize(int cols, int rows);

    // Non-blocking read — returns bytes read (0 if none)
    int  read(char* buf, size_t maxLen);

    bool alive() const;
    int  masterFd() const { return masterFd_; }

private:
    int         masterFd_ = -1;
    pid_t       childPid_ = -1;
    std::vector<std::string> tempPaths_;  // files to delete on destruction
    std::vector<std::string> tempDirs_;   // dirs to rmdir on destruction

    std::string writeTempFile(const std::string& content, const char* tmpl);
};
