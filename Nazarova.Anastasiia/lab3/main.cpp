#include "locked_stack.hpp"
#include "lockfree_stack.hpp"
#include "runner.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <limits>
#include <unistd.h>

struct Config {
    std::size_t items = 0;
    std::size_t runs = 0;
    std::size_t threads = 0;
    std::size_t writers = 0;
    std::size_t readers = 0;
};

std::size_t positiveNumber(const std::string& text) {
    std::size_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size() || value == 0) {
        throw std::runtime_error("Ожидалось положительное целое число: " + text);
    }
    return value;
}

Config parseArguments(int argc, char** argv) {
    const long processors = sysconf(_SC_NPROCESSORS_ONLN);
    if (processors < 2) throw std::runtime_error("Для общего теста нужны хотя бы два доступных логических процессора");
    Config config;
    config.threads = static_cast<std::size_t>(processors);
    for (int i = 1; i < argc; i += 2) {
        if (i + 1 == argc) throw std::runtime_error("Не задано значение параметра");
        const std::string name = argv[i];
        const std::size_t value = positiveNumber(argv[i + 1]);
        if (name == "--items") config.items = value;
        else if (name == "--runs") config.runs = value;
        else if (name == "--threads") config.threads = value;
        else if (name == "--writers") config.writers = value;
        else if (name == "--readers") config.readers = value;
        else throw std::runtime_error("Неизвестный параметр: " + name);
    }
    if (config.items == 0 || config.items > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::runtime_error("Параметр --items должен быть в диапазоне от 1 до INT_MAX");
    }
    if (config.runs < 2) throw std::runtime_error("Для усреднения нужно не меньше двух запусков (--runs)");
    if (config.threads < 2 || config.threads > static_cast<std::size_t>(processors)) {
        throw std::runtime_error("Параметр --threads должен быть от 2 до числа доступных логических процессоров");
    }
    if (config.writers == 0) config.writers = config.threads;
    if (config.readers == 0) config.readers = config.threads;
    if (config.writers > config.threads || config.readers > config.threads) {
        throw std::runtime_error("Число писателей и читателей не должно превышать --threads");
    }
    return config;
}

void compare(const Config& config, std::size_t writers, std::size_t readers) {
    std::vector<double> locked(writers + readers, 0);
    std::vector<double> lockfree(writers + readers, 0);
    for (std::size_t run = 0; run < config.runs; ++run) {
        std::vector<double> first;
        std::vector<double> second;
        if (run % 2 == 0) {
            first = runScenario<LockedStack>(config.items, writers, readers);
            second = runScenario<LockFreeStack>(config.items, writers, readers);
        } else {
            second = runScenario<LockFreeStack>(config.items, writers, readers);
            first = runScenario<LockedStack>(config.items, writers, readers);
        }
        for (std::size_t i = 0; i < locked.size(); ++i) {
            locked[i] += first[i] / static_cast<double>(config.runs);
            lockfree[i] += second[i] / static_cast<double>(config.runs);
        }
    }
    const char* scenario = writers == 0 ? "чтение" : readers == 0 ? "запись" : "общий";
    for (std::size_t i = 0; i < locked.size(); ++i) {
        const std::string thread = i < writers ? "W" + std::to_string(i + 1) : "R" + std::to_string(i - writers + 1);
        std::cout << scenario << '\t' << writers << '\t' << readers << '\t' << thread << '\t'
                  << std::fixed << std::setprecision(3) << locked[i] << '\t' << lockfree[i] << "\tOK\n";
    }
}

int main(int argc, char** argv) {
    try {
        const auto config = parseArguments(argc, argv);
        std::cout << "Элементов: " << config.items << ", повторов: " << config.runs << '\n';
        std::cout << "Сценарий\tПисатели\tЧитатели\tПоток\tmutex, мкс\tCAS, мкс\tПроверка\n";
        for (std::size_t writers = 1; writers <= config.writers; ++writers) compare(config, writers, 0);
        for (std::size_t readers = 1; readers <= config.readers; ++readers) compare(config, 0, readers);
        for (std::size_t writers = 1; writers <= config.writers; ++writers) {
            for (std::size_t readers = 1; readers <= config.readers && writers + readers <= config.threads; ++readers) {
                compare(config, writers, readers);
            }
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Ошибка: " << error.what() << '\n';
        std::cerr << "Запуск: ./lab3 --items N --runs K [--threads T] [--writers W] [--readers R]\n";
        return 1;
    }
}
