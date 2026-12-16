#include "reminder_daemon.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <syslog.h>
#include <fcntl.h>
#include <unistd.h>
#include <limits.h>
#include <sys/wait.h>

namespace fs = std::filesystem;

namespace {
volatile sig_atomic_t g_reload = 0;
volatile sig_atomic_t g_stop = 0;

extern "C" void handle_signal(int sig) {
    if (sig == SIGHUP) g_reload = 1;
    if (sig == SIGTERM || sig == SIGINT) g_stop = 1;
}

std::string absolute_path(const std::string& path) {
    std::error_code ec;
    fs::path result = fs::absolute(path, ec);
    if (ec) throw std::runtime_error("cannot resolve config path: " + ec.message());
    return result.lexically_normal().string();
}

bool parse_date_time(const std::string& date, const std::string& time,
                     std::tm& value) {
    if (date.size() != 10 || time.size() != 5 || date[4] != '-' ||
        date[7] != '-' || time[2] != ':') return false;
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
    try {
        year = std::stoi(date.substr(0, 4));
        month = std::stoi(date.substr(5, 2));
        day = std::stoi(date.substr(8, 2));
        hour = std::stoi(time.substr(0, 2));
        minute = std::stoi(time.substr(3, 2));
    } catch (...) { return false; }
    value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = hour;
    value.tm_min = minute;
    value.tm_sec = 0;
    value.tm_isdst = -1;
    const std::time_t stamp = std::mktime(&value);
    if (stamp == static_cast<std::time_t>(-1)) return false;
    std::tm check{};
    localtime_r(&stamp, &check);
    return check.tm_year == year - 1900 && check.tm_mon == month - 1 &&
           check.tm_mday == day && check.tm_hour == hour && check.tm_min == minute;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r");
    return s.substr(first, last - first + 1);
}
} // namespace

ReminderDaemon& ReminderDaemon::instance() {
    static ReminderDaemon daemon;
    return daemon;
}

bool ReminderDaemon::valid_event(const ReminderEvent& event) {
    if (event.repeat != '-' && event.repeat != 'h' &&
        event.repeat != 'd' && event.repeat != 'w') return false;
    if (event.message.empty()) return false;
    std::tm parsed{};
    return parse_date_time(event.date, event.time, parsed);
}

void ReminderDaemon::log(int priority, const std::string& message) const {
    ::syslog(priority, "%s", message.c_str());
}

void ReminderDaemon::load_config() {
    std::ifstream input(config_path_);
    if (!input) throw std::runtime_error("cannot open config: " + config_path_);

    std::vector<ReminderEvent> fresh;
    std::string line;
    std::size_t line_no = 0;
    while (std::getline(input, line)) {
        ++line_no;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        std::istringstream row(line);
        ReminderEvent event;
        std::string flag;
        if (!(row >> event.date >> event.time)) {
            throw std::runtime_error("invalid config line " + std::to_string(line_no));
        }
        std::string rest;
        std::getline(row, rest);
        rest = trim(rest);

        // The optional recurrence flag is the first token after date/time.
        if (!rest.empty() && rest[0] == '-') {
            const auto split = rest.find_first_of(" \t");
            flag = rest.substr(0, split);
            rest = split == std::string::npos ? "" : trim(rest.substr(split + 1));
            if (flag == "-h") event.repeat = 'h';
            else if (flag == "-d") event.repeat = 'd';
            else if (flag == "-w") event.repeat = 'w';
            else throw std::runtime_error("unknown repeat flag on line " + std::to_string(line_no));
        }
        event.message = rest;
        if (!valid_event(event)) {
            throw std::runtime_error("invalid reminder on line " + std::to_string(line_no));
        }
        fresh.push_back(std::move(event));
    }
    events_.swap(fresh);
    log(LOG_INFO, "Configuration loaded: " + std::to_string(events_.size()) + " reminder(s)");
}

// Persist consumed one-shot events and the next occurrence of repeating ones.
// This makes a subsequent SIGHUP/restart observe the updated schedule.
void ReminderDaemon::save_config() {
    // add_event.sh takes an exclusive flock on this same inode before appending.
    const int fd = ::open(config_path_.c_str(), O_RDWR | O_CREAT, 0644);
    if (fd < 0) throw std::runtime_error("cannot open config for update: " + config_path_);
    if (::flock(fd, LOCK_EX) < 0) {
        ::close(fd);
        throw std::runtime_error("cannot lock config");
    }
    if (::ftruncate(fd, 0) < 0 || ::lseek(fd, 0, SEEK_SET) < 0) {
        ::flock(fd, LOCK_UN); ::close(fd);
        throw std::runtime_error("cannot truncate config");
    }
    bool ok = true;
    for (const auto& event : events_) {
        std::string line = event.date + " " + event.time + " ";
        if (event.repeat != '-') line += "-" + std::string(1, event.repeat) + " ";
        line += event.message + "\n";
        const char* data = line.data();
        std::size_t left = line.size();
        while (left) {
            const ssize_t n = ::write(fd, data, left);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { ok = false; break; }
            data += n; left -= static_cast<std::size_t>(n);
        }
        if (!ok) break;
    }
    ::flock(fd, LOCK_UN);
    ::close(fd);
    if (!ok) throw std::runtime_error("failed to persist config");
}

void ReminderDaemon::daemonize() {
    const pid_t child = ::fork();
    if (child < 0) throw std::runtime_error("fork failed: " + std::string(std::strerror(errno)));
    if (child > 0) std::exit(EXIT_SUCCESS);

    if (::setsid() < 0) _exit(EXIT_FAILURE);
    const pid_t second = ::fork();
    if (second < 0) _exit(EXIT_FAILURE);
    if (second > 0) _exit(EXIT_SUCCESS);

    ::umask(027);
    if (::chdir("/") < 0) _exit(EXIT_FAILURE);

    const int null_fd = ::open("/dev/null", O_RDWR);
    if (null_fd >= 0) {
        ::dup2(null_fd, STDIN_FILENO);
        ::dup2(null_fd, STDOUT_FILENO);
        ::dup2(null_fd, STDERR_FILENO);
        if (null_fd > STDERR_FILENO) ::close(null_fd);
    }
}

void ReminderDaemon::install_pid_file() {
    pid_path_ = "/tmp/reminderd-" + std::to_string(::getuid()) + ".pid";
    const std::string lock_path = pid_path_ + ".lock";

    // Read and stop a previous instance before taking the persistent lock.
    std::ifstream old(pid_path_);
    pid_t old_pid = 0;
    if (old >> old_pid && old_pid > 1 && old_pid != ::getpid()) {
        const std::string process_dir = "/proc/" + std::to_string(old_pid);
        if (fs::exists(process_dir)) {
            if (::kill(old_pid, SIGTERM) < 0 && errno != ESRCH) {
                throw std::runtime_error("cannot stop previous daemon");
            }
        }
    }

    // Lock a separate, persistent inode. The PID file itself may be unlinked
    // by the previous daemon during shutdown, so it must not carry the lock.
    pid_lock_fd_ = ::open(lock_path.c_str(), O_RDWR | O_CREAT, 0640);
    if (pid_lock_fd_ < 0) throw std::runtime_error("cannot open pid lock file");

    bool locked = false;
    for (int attempt = 0; attempt < 60; ++attempt) {
        if (::flock(pid_lock_fd_, LOCK_EX | LOCK_NB) == 0) {
            locked = true;
            break;
        }
        if (errno != EWOULDBLOCK && errno != EAGAIN && errno != EINTR) {
            throw std::runtime_error("cannot lock pid file");
        }
        ::usleep(100000);
    }
    if (!locked) throw std::runtime_error("previous daemon did not release its lock");

    const int pid_fd = ::open(pid_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0640);
    if (pid_fd < 0) throw std::runtime_error("cannot create pid file");
    const std::string pid = std::to_string(::getpid()) + "\n";
    const ssize_t written = ::write(pid_fd, pid.data(), pid.size());
    ::close(pid_fd);
    if (written != static_cast<ssize_t>(pid.size())) {
        throw std::runtime_error("cannot write pid file");
    }
}
void ReminderDaemon::remove_pid_file() noexcept {
    if (!pid_path_.empty()) {
        std::error_code ec;
        fs::remove(pid_path_, ec);
    }
}

bool ReminderDaemon::is_due(const ReminderEvent& event) {
    std::tm target{};
    if (!parse_date_time(event.date, event.time, target)) return false;
    const std::time_t target_time = std::mktime(&target);
    const std::time_t now = std::time(nullptr);
    return target_time <= now;
}

void ReminderDaemon::launch_terminal(const std::string& message) {
    // The terminal is started as the logged-in user; no shell interpolation of message.
    const pid_t child = ::fork();
    if (child == 0) {
        if (::setsid() < 0) _exit(127);
        const pid_t grandchild = ::fork();
        if (grandchild < 0) _exit(127);
        if (grandchild > 0) _exit(0);
        const char* terminal = std::getenv("TERMINAL");
        if (!terminal || !*terminal) terminal = "x-terminal-emulator";
        ::execlp(terminal, terminal, "-e", "sh", "-c",
                 "printf '\\nREMINDER\\n%s\\n\\nPress Enter to close... ' \"$1\"; read answer",
                 "reminder-window", message.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    if (child > 0) {
        // Avoid zombies from short-lived terminal launchers.
        int status = 0;
        while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    }
}

void ReminderDaemon::advance_event(ReminderEvent& event) {
    if (event.repeat == '-') {
        event.message.clear(); // one-shot reminder is removed after delivery
        return;
    }
    std::tm value{};
    if (!parse_date_time(event.date, event.time, value)) {
        event.message.clear();
        return;
    }
    if (event.repeat == 'h') value.tm_hour += 1;
    if (event.repeat == 'd') value.tm_mday += 1;
    if (event.repeat == 'w') value.tm_mday += 7;
    const std::time_t next = std::mktime(&value);
    std::tm normalized{};
    localtime_r(&next, &normalized);
    char date_buf[11]{}, time_buf[6]{};
    std::strftime(date_buf, sizeof(date_buf), "%Y-%m-%d", &normalized);
    std::strftime(time_buf, sizeof(time_buf), "%H:%M", &normalized);
    event.date = date_buf;
    event.time = time_buf;
}

void ReminderDaemon::process_due_events() {
    bool changed = false;
    for (auto& event : events_) {
        if (event.message.empty() || !is_due(event)) continue;
        launch_terminal(event.message);
        log(LOG_INFO, "Reminder delivered: " + event.message);
        advance_event(event);
        changed = true;
    }
    events_.erase(std::remove_if(events_.begin(), events_.end(),
        [](const ReminderEvent& e) { return e.message.empty(); }), events_.end());
    if (changed) save_config();
}

void ReminderDaemon::run(const std::string& config_path) {
    config_path_ = absolute_path(config_path); // save before chdir("/")
    ::openlog("reminderd", LOG_PID | LOG_NDELAY, LOG_DAEMON);

    daemonize();
    try {
        install_pid_file();
        struct sigaction action{};
        action.sa_handler = handle_signal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = 0;
        sigaction(SIGHUP, &action, nullptr);
        sigaction(SIGTERM, &action, nullptr);
        sigaction(SIGINT, &action, nullptr);

        load_config();
        log(LOG_INFO, "Reminder daemon started");
        while (!g_stop) {
            if (g_reload) {
                g_reload = 0;
                try {
                    load_config();
                    log(LOG_INFO, "Configuration reloaded after SIGHUP");
                } catch (const std::exception& ex) {
                    log(LOG_ERR, std::string("Configuration reload failed: ") + ex.what());
                }
            }
            process_due_events();
            // The assignment's variant 19 specifies a 10-second polling interval.
            for (int i = 0; i < 10 && !g_stop && !g_reload; ++i) ::sleep(1);
        }
        log(LOG_INFO, "Reminder daemon stopped after SIGTERM");
    } catch (const std::exception& ex) {
        log(LOG_ERR, ex.what());
        ::closelog();
        throw;
    }
    remove_pid_file();
    ::closelog();
}
