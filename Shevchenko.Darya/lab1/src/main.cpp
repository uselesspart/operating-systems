#include "Daemon.h"
#include <iostream>
#include <filesystem>

namespace fs = std::filesystem;

int main(int argc, char* argv[]) {
    std::string configPath = "./daemon.conf";
    if (argc > 1) {
        configPath = argv[1];
    }

    try {
        // Получаем абсолютный путь до запуска демона, чтобы он заполнил его
        // в m_configPath и мог перезагружать конфиг по SIGHUP.
        std::string absPath = fs::absolute(configPath).lexically_normal().string();
        Daemon::instance().run(absPath);
    }
    catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
