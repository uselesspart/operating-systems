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
            size_t pos = 0;
            try {
                config.interval_sec = std::stoull(value, &pos);
            }
            catch (const std::exception&) {
                throw std::runtime_error("Некорректное значение interval: " + value);
            }
            if (pos != value.size() || config.interval_sec == 0) {
                throw std::runtime_error("Некорректное значение interval: " + value);
            }
        }
        else if (key == "src_dir") {
            config.src_dir = value;
        }
        else if (key == "dst_dir") {
            config.dst_dir = value;
        }
    }

    if (config.src_dir.empty() || config.dst_dir.empty()) {
        throw std::runtime_error("Отсутствуют обязательные параметры src_dir или dst_dir");
    }

    fs::path configDir = fs::path(configPath).parent_path();
    if (configDir.empty()) configDir = fs::current_path();

    
    auto resolve = [&](std::string& p) {
        fs::path path(p);
        if (path.is_relative()) {
            path = configDir / path;
        }
        p = fs::absolute(path).lexically_normal().string();
    };
    resolve(config.src_dir);
    resolve(config.dst_dir);

    return config;
}
