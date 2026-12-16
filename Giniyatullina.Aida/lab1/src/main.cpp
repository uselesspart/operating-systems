#include <cstdio>
#include <exception>
#include <string>

#include "daemon/daemon.hpp"

namespace {

void printUsage(const char* program) {
    std::fprintf(stderr,
                 "Usage: %s [configuration-file]\n"
                 "The configuration file defaults to lab1.conf in the current "
                 "directory.\n",
                 program);
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc > 2) {
        printUsage(argv[0]);
        return 1;
    }

    std::string configPath = "lab1.conf";
    if (argc == 2) {
        configPath = argv[1];
        if (configPath == "-h" || configPath == "--help") {
            printUsage(argv[0]);
            return 0;
        }
    }

    try {
        const lab1::RunResult result = lab1::Daemon::instance().run(configPath);
        if (result != lab1::RunResult::kSuccess) {
            std::fprintf(stderr,
                         "%s: failed to start, see the system journal (ident "
                         "lab1daemon)\n",
                         argv[0]);
        }
        return static_cast<int>(result);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s: unexpected error: %s\n", argv[0], error.what());
        return 1;
    }
}