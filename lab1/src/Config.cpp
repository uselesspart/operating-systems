#include "Config.h"
#include <fstream>
#include <sstream>
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;

static std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, (last - first + 1));
}

Config parseConfig(const std::string& configPath) {
    std::ifstream file(configPath);
    if (!file.is_open()) {
        throw std::runtime_error("Не удалось открыть конфигурационный файл: " + configPath);
    }

    Config config;
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        size_t eqPos = line.find('=');
        if (eqPos == std::string::npos) {
            throw std::runtime_error("Неверный формат строки (отсутствует '='): " + line);
        }

        std::string key = trim(line.substr(0, eqPos));
        std::string value = trim(line.substr(eqPos + 1));

        if (key == "interval") {
            config.interval_sec = std::stoull(value);
            if (config.interval_sec == 0) {
                throw std::runtime_error("Интервал должен быть больше 0");
            }
        } else if (key == "src_dir") {
            config.src_dir = value;
        } else if (key == "dst_dir") {
            config.dst_dir = value;
        }
    }

    if (config.src_dir.empty() || config.dst_dir.empty()) {
        throw std::runtime_error("Отсутствуют обязательные параметры src_dir или dst_dir");
    }

    // Преобразуем в абсолютные пути для надежности
    config.src_dir = fs::absolute(config.src_dir).string();
    config.dst_dir = fs::absolute(config.dst_dir).string();

    return config;
}
