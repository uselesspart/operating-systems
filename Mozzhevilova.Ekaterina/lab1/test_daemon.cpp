#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
const char* pid_file = "directory_history.pid";

static void check(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

static void write_config(const std::string& destination, int interval) {
    std::ofstream out("settings.conf");
    out << "interval " << interval << '\n';
    out << "source source\n";
    out << "destination " << destination << '\n';
    out.close();
    check(!out.fail(), "Не удалось записать конфиг");
}

static pid_t start(const char* command) {
    int result = std::system(command);
    check(result == 0, "Демон не запустился");

    std::ifstream in(pid_file);
    pid_t pid = 0;
    in >> pid;
    check(!in.fail() && pid > 1, "Неверный PID");
    return pid;
}

static void expect_failure() {
    int result = std::system("./directory_history settings.conf 2>/dev/null");
    check(result != -1 && WIFEXITED(result) && WEXITSTATUS(result) == 1, "Ожидалась ошибка запуска");
}

static void send_signal(pid_t pid, int signal) {
    int result = kill(pid, signal);
    check(result == 0, "Не удалось отправить сигнал");
}

static void wait_for_line(const std::string& path, const std::string& expected) {
    for (int i = 0; i < 100; ++i) {
        std::ifstream log(path);
        std::string line;
        while (std::getline(log, line)) {
            if (line == expected) {
                return;
            }
        }
        usleep(50000);
    }
    throw std::runtime_error(path + ": нет строки " + expected);
}

static void wait_for_exit(pid_t pid) {
    std::string exe = "/proc/" + std::to_string(pid) + "/exe";
    for (int i = 0; i < 100; ++i) {
        if (!fs::exists(exe)) {
            return;
        }
        usleep(50000);
    }
    throw std::runtime_error("Демон не завершился");
}

int main() {
    pid_t pid = 0;
    try {
        fs::create_directories("source/subdir");
        std::ofstream("source/first.txt") << "hello";
        fs::create_symlink("subdir", "source/link");

        write_config("logs", -1);
        expect_failure();
        check(!fs::exists(pid_file), "После ошибки появился PID-файл");

        fs::create_directories("bad/hist.log");
        write_config("bad", 1);
        expect_failure();
        check(!fs::exists(pid_file), "Не удалось записать журнал, но PID уже сохранён");

        write_config("logs", 1);
        std::ofstream(pid_file) << "0 1\n";
        expect_failure();
        std::ofstream(pid_file) << getpid() << '\n';
        pid = start("./directory_history settings.conf");
        check(getsid(pid) == pid, "Демон не создал сеанс");
        std::string cwd = "/proc/" + std::to_string(pid) + "/cwd";
        check(fs::read_symlink(cwd) == "/", "Демон не перешёл в /");

        fs::remove("source/first.txt");
        std::ofstream("source/second.txt") << "world";
        wait_for_line("logs/hist.log", "file second.txt");
        wait_for_line("logs/hist.log", "file first.txt");
        wait_for_line("logs/hist.log", "dir subdir");
        wait_for_line("logs/hist.log", "link link");
        std::cout << "Запуск и история OK\n";

        write_config("wrong", -1);
        send_signal(pid, SIGHUP);
        std::ofstream("source/third.txt") << "test";
        wait_for_line("logs/hist.log", "file third.txt");
        check(!fs::exists("wrong"), "Принят неверный конфиг");

        write_config("bad", 30);
        send_signal(pid, SIGHUP);
        std::ofstream("source/fourth.txt") << "test";
        wait_for_line("logs/hist.log", "file fourth.txt");

        write_config("new_logs", 30);
        send_signal(pid, SIGHUP);
        wait_for_line("new_logs/hist.log", "file third.txt");
        std::cout << "Перечитывание конфига OK\n";

        std::ofstream(pid_file) << getpid() << '\n';
        expect_failure();
        std::ofstream(pid_file) << pid << '\n';

        fs::copy_file("settings.conf", "other.conf");
        pid_t previous = pid;
        pid = start("./directory_history other.conf");
        check(pid != previous, "PID не изменился");
        wait_for_exit(previous);

        fs::copy_file("directory_history", "new_binary");
        fs::rename("new_binary", "directory_history");
        previous = pid;
        pid = start("./directory_history other.conf");
        check(pid != previous, "После пересборки остался прежний PID");
        wait_for_exit(previous);
        std::cout << "Повторный запуск и пересборка OK\n";

        send_signal(pid, SIGTERM);
        wait_for_exit(pid);
        pid = 0;
        check(!fs::exists(pid_file), "После SIGTERM остался PID-файл");
        std::cout << "Завершение OK\n";
    } catch (const std::exception& e) {
        if (pid > 1) {
            kill(pid, SIGTERM);
        }
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
