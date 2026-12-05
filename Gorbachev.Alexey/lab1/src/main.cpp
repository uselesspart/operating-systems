#include "reminder_daemon.hpp"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--help") {
            std::cout << "Usage: reminderd [CONFIG]\n"
                         "Starts the reminder daemon. Default config: ./reminder.conf\n";
            return 0;
        }
        if (argc > 2) {
            std::cerr << "Usage: reminderd [CONFIG]\n";
            return 2;
        }
        const std::string config = argc == 2 ? argv[1] : "reminder.conf";
        ReminderDaemon::instance().run(config);
    } catch (const std::exception& ex) {
        std::cerr << "reminderd: " << ex.what() << '\n';
        return 1;
    }
    return 0;
}
