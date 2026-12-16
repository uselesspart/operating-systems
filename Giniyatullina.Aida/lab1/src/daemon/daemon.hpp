#pragma once

#include <sys/types.h>

#include <string>
#include <vector>

#include "config/config.hpp"
#include "daemon/schedule.hpp"

namespace lab1 {

enum class RunResult : int {
    kSuccess = 0,
    kConfigError = 1,
    kPreviousInstanceRunning = 2,
    kDaemonizeError = 3,
    kPidFileError = 4,
};

class Daemon {
 public:
    static Daemon& instance();

    Daemon(const Daemon&) = delete;
    Daemon& operator=(const Daemon&) = delete;
    Daemon(Daemon&&) = delete;
    Daemon& operator=(Daemon&&) = delete;

    RunResult run(const std::string& configPath);

 private:
    Daemon() = default;

    bool resolveConfigPath(const std::string& path);
    bool loadRules();
    bool daemonize();
    bool writePidFile();
    void reportStartup(bool success);
    void installSignalSettings();
    void mainLoop();
    void reloadConfig();
    void runDueRules();
    void processRule(const Rule& rule) const;

    std::string configPath_;
    std::string pidFilePath_;
    std::string executablePath_;
    std::vector<Rule> rules_;
    Schedule schedule_;
    pid_t pid_ = 0;
    int startupStatusFd_ = -1;
};

}  // namespace lab1