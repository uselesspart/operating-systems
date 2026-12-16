#include "daemon/pid_file.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "common/logger.hpp"

namespace lab1::pidfile {
namespace {

constexpr int kStopAttempts = 50;
constexpr std::chrono::milliseconds kStopRetryDelay(100);

bool readSmallFile(const std::string& path, std::string& content) {
    struct stat info {};
    if (lstat(path.c_str(), &info) == -1 || !S_ISREG(info.st_mode)) {
        return false;
    }

    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }
    content.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return !file.bad();
}

std::string readLink(const std::string& path) {
    std::vector<char> buffer(4096);
    const ssize_t length = readlink(path.c_str(), buffer.data(), buffer.size() - 1);
    if (length <= 0) {
        return std::string();
    }
    return std::string(buffer.data(), static_cast<std::size_t>(length));
}

// A rebuilt executable is reported as "... (deleted)" in /proc/<pid>/exe.
std::string normalizeExecutable(const std::string& path) {
    const std::string suffix = " (deleted)";
    if (path.size() >= suffix.size() &&
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
        return path.substr(0, path.size() - suffix.size());
    }
    return path;
}

// A zombie has already released the pid file but may stay in /proc for a while.
bool processAlive(pid_t pid) {
    std::ifstream file("/proc/" + std::to_string(static_cast<long>(pid)) + "/stat");
    if (!file.is_open()) {
        return false;
    }

    std::string status;
    std::getline(file, status);
    const std::size_t nameEnd = status.rfind(')');
    if (nameEnd == std::string::npos || nameEnd + 2 >= status.size()) {
        return false;
    }
    return status[nameEnd + 2] != 'Z';
}

}  // namespace

bool stopPrevious(const std::string& path, const std::string& executablePath) {
    std::string content;
    if (!readSmallFile(path, content)) {
        return true;
    }

    char* end = nullptr;
    const long storedPid = std::strtol(content.c_str(), &end, 10);
    if (end == content.c_str() || storedPid <= 1) {
        log::error("lab1: pid file %s is corrupted, ignoring it", path.c_str());
        return true;
    }

    const pid_t previous = static_cast<pid_t>(storedPid);
    if (!processAlive(previous)) {
        log::info("lab1: pid file is stale, process %ld is gone", storedPid);
        return true;
    }

    if (executablePath.empty()) {
        log::error("lab1: cannot identify this executable, refusing to stop pid %ld",
                   storedPid);
        return false;
    }

    const std::string previousExecutable =
        normalizeExecutable(readLink("/proc/" + std::to_string(storedPid) + "/exe"));
    if (previousExecutable != normalizeExecutable(executablePath)) {
        log::error("lab1: pid %ld belongs to another program, not signalling it", storedPid);
        return true;
    }

    log::info("lab1: another instance runs with pid %ld, sending SIGTERM", storedPid);
    if (kill(previous, SIGTERM) == -1 && errno != ESRCH) {
        log::error("lab1: cannot send SIGTERM to pid %ld: %s", storedPid,
                   std::strerror(errno));
        return false;
    }

    for (int attempt = 0; attempt < kStopAttempts; ++attempt) {
        if (!processAlive(previous)) {
            log::info("lab1: previous instance with pid %ld has stopped", storedPid);
            return true;
        }
        std::this_thread::sleep_for(kStopRetryDelay);
    }

    log::error("lab1: previous instance with pid %ld did not stop", storedPid);
    return false;
}

bool write(const std::string& path, pid_t pid) {
    const int descriptor =
        open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (descriptor == -1) {
        log::error("lab1: cannot create pid file %s: %s", path.c_str(),
                   std::strerror(errno));
        return false;
    }

    const std::string content = std::to_string(static_cast<long>(pid)) + '\n';
    std::size_t offset = 0;
    while (offset < content.size()) {
        const ssize_t written = ::write(descriptor, content.data() + offset,
                                        content.size() - offset);
        if (written == -1) {
            if (errno == EINTR) {
                continue;
            }
            log::error("lab1: cannot write pid file %s: %s", path.c_str(),
                       std::strerror(errno));
            close(descriptor);
            return false;
        }
        offset += static_cast<std::size_t>(written);
    }

    if (close(descriptor) == -1) {
        log::error("lab1: cannot close pid file %s: %s", path.c_str(),
                   std::strerror(errno));
        return false;
    }
    return true;
}

void removeOwned(const std::string& path, pid_t pid) {
    std::string content;
    if (!readSmallFile(path, content)) {
        return;
    }

    const long storedPid = std::strtol(content.c_str(), nullptr, 10);
    if (storedPid != static_cast<long>(pid)) {
        return;
    }
    if (unlink(path.c_str()) == -1 && errno != ENOENT) {
        log::error("lab1: cannot remove pid file %s: %s", path.c_str(),
                   std::strerror(errno));
    }
}

}  // namespace lab1::pidfile