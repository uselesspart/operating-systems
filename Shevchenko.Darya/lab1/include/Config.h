#pragma once
#include <string>
#include <cstdint>

struct Config {
    uint64_t interval_sec = 60;
    std::string src_dir;
    std::string dst_dir;
};

// Парсит конфигурационный файл. Бросает std::runtime_error при ошибке.
// Относительные пути в src_dir/dst_dir разрешаются относительно директории конфига.
Config parseConfig(const std::string& configPath);
