#include "daemon/daemon.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "common/common.hpp"
#include "common/logger.hpp"
#include "daemon/pid_file.hpp"
#include "mover/mover.hpp"

namespace lab1 {
namespace {

constexpr const char* kLogIdentity = "lab1daemon";
constexpr const char* kDefaultPidFile = "/tmp/lab1d.pid";
constexpr const char* kPidFileEnvironment = "LAB1_PID_FILE";
constexpr long kDescriptorLimit = 4096;
constexpr int kIdleHours = 1;

std::string readSymbolicLink(const std::string& path) {
    std::vector<char> buffer(4096);
    const ssize_t length = readlink(path.c_str(), buffer.data(), buffer.size() - 1);
    if (length <= 0) {
        return std::string();
    }
    return std::string(buffer.data(), static_cast<std::size_t>(length));
}

void closeInheritedDescriptors(int keepDescriptor) {
    const long reportedLimit = sysconf(_SC_OPEN_MAX);
    const long limit = (reportedLimit < 0) ? kDescriptorLimit
                                           : std::min(reportedLimit, kDescriptorLimit);
    for (long descriptor = STDERR_FILENO + 1; descriptor < limit; ++descriptor) {
        if (descriptor != keepDescriptor) {
            close(static_cast<int>(descriptor));
        }
    }
}

std::string pidFilePath() {
    const char* fromEnvironment = std::getenv(kPidFileEnvironment);
    if (fromEnvironment != nullptr && fromEnvironment[0] != '\0') {
        return fromEnvironment;
    }
    return kDefaultPidFile;
}

bool terminationPending() {
    sigset_t pending;
    if (sigpending(&pending) == -1) {
        return false;
    }
    return sigismember(&pending, SIGTERM) == 1 || sigismember(&pending, SIGINT) == 1;
}

struct timespec toTimeout(std::chrono::nanoseconds duration) {
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(duration);
    struct timespec timeout {};
    timeout.tv_sec = static_cast<time_t>(seconds.count());
    timeout.tv_nsec = static_cast<long>(
        (duration - std::chrono::duration_cast<std::chrono::nanoseconds>(seconds)).count());
    return timeout;
}

}  // namespace

Daemon& Daemon::instance() {
    static Daemon theDaemon;
    return theDaemon;
}

RunResult Daemon::run(const std::string& configPath) {
    pidFilePath_ = pidFilePath();
    if (!pidFilePath_.empty() && pidFilePath_.front() != '/') {
        std::vector<char> workingDirectory(4096);
        if (getcwd(workingDirectory.data(), workingDirectory.size()) != nullptr) {
            pidFilePath_ = joinPath(workingDirectory.data(), pidFilePath_);
        }
    }
    log::open(kLogIdentity);

    sigset_t handled;
    sigemptyset(&handled);
    sigaddset(&handled, SIGTERM);
    sigaddset(&handled, SIGINT);
    sigaddset(&handled, SIGHUP);
    if (sigprocmask(SIG_BLOCK, &handled, nullptr) == -1) {
        log::error("lab1: cannot block the handled signals: %s", std::strerror(errno));
        log::close();
        return RunResult::kDaemonizeError;
    }

    executablePath_ = readSymbolicLink("/proc/self/exe");
    if (!resolveConfigPath(configPath)) {
        log::close();
        return RunResult::kConfigError;
    }
    if (!loadRules()) {
        log::close();
        return RunResult::kConfigError;
    }

    if (!pidfile::stopPrevious(pidFilePath_, executablePath_)) {
        log::error("lab1: the previous instance is still running, refusing to start");
        log::close();
        return RunResult::kPreviousInstanceRunning;
    }

    if (!daemonize()) {
        log::close();
        return RunResult::kDaemonizeError;
    }

    log::close();
    log::open(kLogIdentity);
    pid_ = getpid();

    if (!writePidFile()) {
        reportStartup(false);
        log::close();
        return RunResult::kPidFileError;
    }
    reportStartup(true);

    log::info("lab1: started with pid %d, config %s, pid file %s", static_cast<int>(pid_),
              configPath_.c_str(), pidFilePath_.c_str());
    for (const Rule& rule : rules_) {
        log::info("lab1: rule '%s' -> '%s' every %d s", rule.source.c_str(),
                  rule.destination.c_str(), rule.intervalSeconds);
    }
    if (rules_.empty()) {
        log::info("lab1: the configuration contains no rules, waiting for SIGHUP");
    }

    installSignalSettings();
    schedule_.reset(rules_, Schedule::TimePoint::clock::now());

    mainLoop();

    log::info("lab1: shutting down, removing pid file");
    pidfile::removeOwned(pidFilePath_, pid_);
    log::close();
    return RunResult::kSuccess;
}

bool Daemon::resolveConfigPath(const std::string& path) {
    if (!resolvePath(path, configPath_)) {
        log::error("lab1: cannot resolve the configuration file '%s': %s", path.c_str(),
                   std::strerror(errno));
        return false;
    }
    return true;
}

bool Daemon::loadRules() {
    std::vector<Rule> rules;
    std::string error;
    if (!loadConfig(configPath_, rules, error)) {
        log::error("lab1: %s", error.c_str());
        return false;
    }
    rules_.swap(rules);
    return true;
}

bool Daemon::daemonize() {
    int statusPipe[2];
    if (pipe(statusPipe) == -1) {
        log::error("lab1: cannot create the startup pipe: %s", std::strerror(errno));
        return false;
    }

    const pid_t child = fork();
    if (child == -1) {
        log::error("lab1: fork failed: %s", std::strerror(errno));
        close(statusPipe[0]);
        close(statusPipe[1]);
        return false;
    }

    if (child > 0) {
        close(statusPipe[1]);
        int status = 0;
        while (waitpid(child, &status, 0) == -1 && errno == EINTR) {
        }
        char verdict = 1;
        ssize_t received = 0;
        while ((received = read(statusPipe[0], &verdict, 1)) == -1 && errno == EINTR) {
        }
        close(statusPipe[0]);
        _exit(received == 1 && verdict == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }

    close(statusPipe[0]);
    startupStatusFd_ = statusPipe[1];

    if (setsid() == -1) {
        log::error("lab1: setsid failed: %s", std::strerror(errno));
        reportStartup(false);
        return false;
    }

    const pid_t grandchild = fork();
    if (grandchild == -1) {
        log::error("lab1: second fork failed: %s", std::strerror(errno));
        reportStartup(false);
        return false;
    }
    if (grandchild > 0) {
        _exit(EXIT_SUCCESS);
    }

    pid_ = getpid();
    if (chdir("/") == -1) {
        log::error("lab1: chdir(\"/\") failed: %s", std::strerror(errno));
        reportStartup(false);
        return false;
    }
    umask(0);

    const int nullDescriptor = open("/dev/null", O_RDWR);
    if (nullDescriptor == -1) {
        log::error("lab1: cannot open /dev/null: %s", std::strerror(errno));
        reportStartup(false);
        return false;
    }
    if (dup2(nullDescriptor, STDIN_FILENO) == -1 ||
        dup2(nullDescriptor, STDOUT_FILENO) == -1 ||
        dup2(nullDescriptor, STDERR_FILENO) == -1) {
        log::error("lab1: cannot redirect the standard streams: %s",
                   std::strerror(errno));
        reportStartup(false);
        return false;
    }
    if (nullDescriptor > STDERR_FILENO) {
        close(nullDescriptor);
    }

    closeInheritedDescriptors(startupStatusFd_);
    return true;
}

bool Daemon::writePidFile() {
    return pidfile::write(pidFilePath_, pid_);
}

void Daemon::reportStartup(bool success) {
    if (startupStatusFd_ < 0) {
        return;
    }
    const char verdict = success ? 0 : 1;
    ssize_t written = 0;
    while ((written = write(startupStatusFd_, &verdict, 1)) == -1 && errno == EINTR) {
    }
    close(startupStatusFd_);
    startupStatusFd_ = -1;
}

void Daemon::installSignalSettings() {
    struct sigaction ignore {};
    sigemptyset(&ignore.sa_mask);
    ignore.sa_handler = SIG_IGN;
    ignore.sa_flags = 0;
    if (sigaction(SIGPIPE, &ignore, nullptr) == -1) {
        log::error("lab1: cannot ignore SIGPIPE: %s", std::strerror(errno));
    }
}

void Daemon::mainLoop() {
    sigset_t handled;
    sigemptyset(&handled);
    sigaddset(&handled, SIGTERM);
    sigaddset(&handled, SIGINT);
    sigaddset(&handled, SIGHUP);

    const auto maximumWait =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::hours(kIdleHours));

    while (true) {
        const auto now = Schedule::TimePoint::clock::now();
        auto wait = maximumWait;
        const auto deadline = schedule_.nextDeadline();
        if (deadline != Schedule::TimePoint::max()) {
            wait = std::min(std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now),
                            maximumWait);
        }
        if (wait < std::chrono::nanoseconds::zero()) {
            wait = std::chrono::nanoseconds::zero();
        }

        const struct timespec timeout = toTimeout(wait);
        const int received = sigtimedwait(&handled, nullptr, &timeout);

        if (received == SIGTERM || received == SIGINT || terminationPending()) {
            log::info("lab1: received a termination signal, exiting");
            return;
        }
        if (received == SIGHUP) {
            reloadConfig();
            continue;
        }
        if (received == -1 && errno != EAGAIN && errno != EINTR) {
            log::error("lab1: sigtimedwait failed: %s", std::strerror(errno));
            return;
        }

        runDueRules();
    }
}

void Daemon::reloadConfig() {
    log::info("lab1: SIGHUP received, reloading %s", configPath_.c_str());

    std::vector<Rule> rules;
    std::string error;
    if (!loadConfig(configPath_, rules, error)) {
        log::error("lab1: reload failed, the previous configuration stays active: %s",
                   error.c_str());
        return;
    }

    rules_.swap(rules);
    schedule_.reset(rules_, Schedule::TimePoint::clock::now());
    log::info("lab1: configuration reloaded, %zu rule(s) active", rules_.size());
}

void Daemon::runDueRules() {
    const auto now = Schedule::TimePoint::clock::now();
    for (std::size_t index = 0; index < rules_.size(); ++index) {
        if (!schedule_.isDue(index, now)) {
            continue;
        }
        processRule(rules_[index]);
        schedule_.advance(index, now);
    }
}

void Daemon::processRule(const Rule& rule) const {
    log::info("lab1: moving contents of '%s' to '%s'", rule.source.c_str(),
              rule.destination.c_str());

    const MoveReport report = moveContents(rule.source, rule.destination);
    for (const std::string& message : report.errors) {
        log::error("lab1: %s", message.c_str());
    }
    log::info("lab1: moved %zu entr(y/ies), skipped %zu", report.moved, report.skipped);
}

}  // namespace lab1