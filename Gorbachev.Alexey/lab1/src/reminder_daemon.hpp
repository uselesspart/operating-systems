#pragma once

#include <string>
#include <vector>
#include <sys/types.h>

struct ReminderEvent {
    std::string date;       // YYYY-MM-DD
    std::string time;       // HH:MM
    char repeat = '-';      // '-', h, d, w
    std::string message;
};

class ReminderDaemon final {
public:
    static ReminderDaemon& instance();
    void run(const std::string& config_path);

    ReminderDaemon(const ReminderDaemon&) = delete;
    ReminderDaemon& operator=(const ReminderDaemon&) = delete;

private:
    ReminderDaemon() = default;
    std::string config_path_;
    std::string pid_path_;
    std::vector<ReminderEvent> events_;
    int pid_lock_fd_ = -1;

    void daemonize();
    void load_config();
    void save_config();
    void install_pid_file();
    void remove_pid_file() noexcept;
    void log(int priority, const std::string& message) const;
    void process_due_events();
    void advance_event(ReminderEvent& event);
    static bool valid_event(const ReminderEvent& event);
    static bool is_due(const ReminderEvent& event);
    static void launch_terminal(const std::string& message);
};
