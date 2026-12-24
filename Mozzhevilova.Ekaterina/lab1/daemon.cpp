#include <algorithm>
#include <cerrno>
#include <csignal>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

namespace fs = std::filesystem;

struct Config {
    int interval;
    fs::path source;
    fs::path destination;
};

static Config read_config(const fs::path& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        throw std::runtime_error("Cannot open config: " + path.string());
    }

    Config config;
    std::string interval_key, source_key, destination_key;

    in >> interval_key >> config.interval;
    in >> source_key >> config.source;
    in >> destination_key >> config.destination;

    if (in.fail()) {
        throw std::runtime_error("Cannot read config");
    }
    if (interval_key != "interval") {
        throw std::runtime_error("Expected interval");
    }
    if (source_key != "source") {
        throw std::runtime_error("Expected source");
    }
    if (destination_key != "destination") {
        throw std::runtime_error("Expected destination");
    }
    if (config.interval <= 0) {
        throw std::runtime_error("Interval must be positive");
    }
    if (config.source.empty() || config.destination.empty()) {
        throw std::runtime_error("Empty directory path");
    }

    std::string extra;
    in >> extra;
    if (!extra.empty()) {
        throw std::runtime_error("Unexpected data after destination");
    }

    fs::path config_dir = path.parent_path();
    config.source = config_dir / config.source;
    config.destination = config_dir / config.destination;
    if (!fs::is_directory(config.source)) {
        throw std::runtime_error("Source directory not found");
    }
    fs::create_directories(config.destination);
    return config;
}

static void snapshot(const Config& config) {
    std::vector<std::string> entries;
    for (const auto& entry : fs::directory_iterator(config.source)) {
        auto status = entry.symlink_status();
        std::string name = entry.path().filename().string();
        if (fs::is_symlink(status)) {
            entries.push_back("link " + name);
        } else if (fs::is_directory(status)) {
            entries.push_back("dir " + name);
        } else {
            entries.push_back("file " + name);
        }
    }
    std::sort(entries.begin(), entries.end());

    std::ofstream log(config.destination / "hist.log", std::ios::app);
    std::time_t now = std::time(nullptr);
    log << "=== " << std::put_time(std::localtime(&now), "%Y-%m-%dT%H:%M:%S%z") << " ===\n";
    for (const auto& entry : entries) {
        log << entry << '\n';
    }
    log << '\n';
    log.close();
    if (log.fail()) {
        throw std::runtime_error("Cannot write hist.log");
    }
}

static pid_t read_pid(const fs::path& path) {
    auto status = fs::symlink_status(path);
    if (!fs::exists(status)) {
        return 0;
    }
    if (!fs::is_regular_file(status) || fs::hard_link_count(path) != 1) {
        throw std::runtime_error("Unsafe PID file");
    }

    std::ifstream in(path);
    pid_t pid;
    in >> pid;
    if (in.fail() || pid <= 1) {
        throw std::runtime_error("Invalid PID");
    }
    std::string extra;
    in >> extra;
    if (!extra.empty()) {
        throw std::runtime_error("Unexpected data after PID");
    }
    return pid;
}

static void replace_previous(const fs::path& exe, const fs::path& pid_path) {
    pid_t pid = read_pid(pid_path);
    fs::path lock_path = exe.string() + ".lock";
    int fd = open(lock_path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW, 0600);
    if (fd < 0) {
        throw std::runtime_error("Cannot open lock file");
    }

    struct flock lock{};
    lock.l_type = F_WRLCK;
    if (fcntl(fd, F_GETLK, &lock) < 0) {
        throw std::runtime_error("Cannot check daemon lock");
    }

    if (lock.l_type != F_UNLCK) {
        if (pid != lock.l_pid) {
            throw std::runtime_error("PID does not match lock owner");
        }

        fs::path previous = fs::read_symlink("/proc/" + std::to_string(pid) + "/exe");
        // После пересборки Linux добавляет к пути старого бинарника « (deleted)».
        fs::path deleted = exe.string() + " (deleted)";
        if (previous != exe && previous != deleted) {
            throw std::runtime_error("Another program holds the lock");
        }

        int result = kill(pid, SIGTERM);
        if (result < 0 && errno != ESRCH) {
            throw std::runtime_error("Cannot stop previous daemon");
        }
    }

    // Держим дескриптор открытым до выхода. Ядро само снимет блокировку.
    for (int attempt = 0; attempt <= 50; ++attempt) {
        int result = lockf(fd, F_TLOCK, 0);
        if (result == 0) {
            return;
        }
        if (errno != EACCES && errno != EAGAIN) {
            throw std::runtime_error("Cannot acquire daemon lock");
        }
        if (attempt < 50) {
            usleep(100000);
        }
    }
    throw std::runtime_error("Timeout waiting for daemon lock");
}

class Daemon {
    Daemon() = default;

public:
    static Daemon& instance() {
        static Daemon daemon;
        return daemon;
    }

    Daemon(const Daemon&) = delete;
    Daemon& operator=(const Daemon&) = delete;

    void run(const fs::path& path) {
        fs::path config_path = fs::absolute(path);
        Config config = read_config(config_path);
        fs::path exe = fs::read_symlink("/proc/self/exe");
        fs::path pid_path = exe.string() + ".pid";

        int ready[2];
        if (pipe(ready) < 0) {
            throw std::runtime_error("pipe failed");
        }

        pid_t child = fork();
        if (child < 0) {
            throw std::runtime_error("fork failed");
        }

        if (child > 0) {
            close(ready[1]);
            char status;
            ssize_t bytes_read = read(ready[0], &status, 1);
            close(ready[0]);
            if (bytes_read != 1) {
                throw std::runtime_error("Daemon failed to start, check the system journal");
            }
            return;
        }

        close(ready[0]);
        if (ready[1] < 3) {
            int copy = fcntl(ready[1], F_DUPFD, 3);
            if (copy < 0) {
                throw std::runtime_error("Cannot duplicate pipe descriptor");
            }
            close(ready[1]);
            ready[1] = copy;
        }

        if (setsid() < 0) {
            throw std::runtime_error("setsid failed");
        }
        if (chdir("/") < 0) {
            throw std::runtime_error("chdir failed");
        }
        umask(0077);

        int null_fd = open("/dev/null", O_RDWR);
        if (null_fd < 0) {
            throw std::runtime_error("Cannot open /dev/null");
        }
        for (int fd = 0; fd < 3; ++fd) {
            if (dup2(null_fd, fd) < 0) {
                throw std::runtime_error("dup2 failed");
            }
        }
        if (null_fd > 2) {
            close(null_fd);
        }

        sigset_t signals;
        sigemptyset(&signals);
        sigaddset(&signals, SIGHUP);
        sigaddset(&signals, SIGTERM);
        if (sigprocmask(SIG_BLOCK, &signals, nullptr) < 0) {
            throw std::runtime_error("sigprocmask failed");
        }

        replace_previous(exe, pid_path);
        snapshot(config);

        std::ofstream pid_file(pid_path);
        pid_file << getpid() << '\n';
        pid_file.close();
        if (pid_file.fail()) {
            throw std::runtime_error("Cannot write PID file");
        }
        syslog(LOG_INFO, "Started with %s", config_path.c_str());

        ssize_t bytes_written = write(ready[1], "1", 1);
        close(ready[1]);
        if (bytes_written != 1) {
            throw std::runtime_error("Cannot confirm startup");
        }

        while (true) {
            timespec timeout{config.interval, 0};
            int signal = sigtimedwait(&signals, nullptr, &timeout);
            if (signal == SIGTERM) {
                break;
            }
            if (signal == -1) {
                if (errno == EINTR) {
                    continue;
                }
                if (errno != EAGAIN) {
                    throw std::runtime_error("sigtimedwait failed");
                }
            }

            try {
                if (signal == SIGHUP) {
                    Config new_config = read_config(config_path);
                    snapshot(new_config);
                    config = new_config;
                    syslog(LOG_INFO, "Configuration reloaded");
                } else {
                    snapshot(config);
                }
            } catch (const std::exception& e) {
                syslog(LOG_ERR, "%s", e.what());
            }
        }

        syslog(LOG_INFO, "SIGTERM received, exiting");
        fs::remove(pid_path);
    }
};

int main(int argc, char** argv) {
    closefrom(3);
    openlog("directory-history", LOG_PID | LOG_PERROR, LOG_DAEMON);
    try {
        if (argc != 2) {
            throw std::runtime_error("Usage: directory_history CONFIG");
        }
        Daemon::instance().run(argv[1]);
    } catch (const std::exception& e) {
        syslog(LOG_ERR, "%s", e.what());
        closelog();
        return 1;
    }
    closelog();
    return 0;
}
