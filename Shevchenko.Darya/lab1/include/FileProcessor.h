#pragma once
#include "Config.h"

class FileProcessor {
public:
    // Выполняет один цикл обработки файлов согласно конфигурации
    static void process(const Config& config);
};
