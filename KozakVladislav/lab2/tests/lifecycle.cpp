#include "ipc.hpp"
#include "process.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <fcntl.h>
#include <mqueue.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class TestDirectory {
public:
    TestDirectory() {
        char pattern[] = "/tmp/lab2-test-XXXXXX";
        const char* directory = mkdtemp(pattern);
        if (!directory) systemError("mkdtemp");
        path = directory;
    }

    ~TestDirectory() {
        std::error_code error;
        fs::remove_all(path, error);
    }

    fs::path path;
};

std::string readText(const fs::path& path) {
    std::ifstream input(path);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

template <class Predicate>
void waitUntil(Clock::time_point deadline, Predicate ready, const char* error) {
    while (!ready()) {
        check(Clock::now() < deadline, error);
        std::this_thread::sleep_for(30ms);
    }
}

fs::path processPath(pid_t pid) {
    return fs::path("/proc") / std::to_string(pid);
}

pid_t clientPid(pid_t host) {
    pid_t client = 0;
    for (const auto& entry : fs::directory_iterator("/proc")) {
        const auto name = entry.path().filename().string();
        if (name.find_first_not_of("0123456789") != std::string::npos) continue;
        const auto stat = readText(entry.path() / "stat");
        const auto endOfName = stat.rfind(')');
        if (endOfName == std::string::npos) continue;
        std::istringstream fields(stat.substr(endOfName + 1));
        char state;
        pid_t parent;
        if (!(fields >> state >> parent) || parent != host) continue;
        check(client == 0, "Хост создал больше одного клиента");
        client = static_cast<pid_t>(std::stol(name));
    }
    return client;
}

std::set<std::string> descriptors(pid_t pid, std::string_view prefix = {}) {
    std::set<std::string> targets;
    for (const auto& entry : fs::directory_iterator(processPath(pid) / "fd")) {
        std::error_code error;
        const auto target = fs::read_symlink(entry.path(), error).string();
        if (error == std::errc::no_such_file_or_directory) continue;
        if (error) throw std::system_error(error, "read_symlink");
        if (target.compare(0, prefix.size(), prefix) == 0) targets.insert(target);
    }
    return targets;
}

fs::path fifoDirectory(const fs::path& root) {
    fs::path directory;
    for (const auto& entry : fs::directory_iterator(root)) {
        if (entry.path().filename().string().compare(0, 10, "lab2-fifo-") != 0) continue;
        check(directory.empty(), "Найдено несколько каталогов FIFO");
        directory = entry.path();
    }
    return directory;
}

void inspectTransport(pid_t host, pid_t client, std::string_view transport,
                      const fs::path& root) {
    if (transport == "fifo") {
        const auto directory = fifoDirectory(root);
        check(!directory.empty(), "Каталог FIFO не создан");
        const auto hostFiles = descriptors(host);
        const auto clientFiles = descriptors(client);
        for (const auto* name : {"up", "down"}) {
            const auto fifo = directory / name;
            check(fs::is_fifo(fs::status(fifo)), "Ожидался файл FIFO");
            check(hostFiles.count(fifo.string()) && clientFiles.count(fifo.string()),
                  "Не все концы FIFO открыты");
        }
    } else if (transport == "mq") {
        const std::string prefix = "/lab2-mq-" + std::to_string(host) + "-";
        const auto queues = descriptors(host, prefix);
        check(queues.size() == 2 && queues == descriptors(client, prefix),
              "Хост и клиент должны открыть одни и те же две очереди");
        for (const auto& queue : queues) {
            const auto name = queue.substr(0, queue.find(" (deleted)"));
            const auto handle = mq_open(name.c_str(), O_RDONLY);
            if (handle != static_cast<mqd_t>(-1)) {
                mq_close(handle);
                throw std::runtime_error("Имя очереди осталось после её открытия: " + name);
            }
            if (errno != ENOENT) systemError("mq_open");
        }
    } else {
        const auto hostSockets = descriptors(host, "socket:[");
        const auto clientSockets = descriptors(client, "socket:[");
        check(!hostSockets.empty() && !clientSockets.empty(), "Нет открытых сокетов");
        for (const auto& socket : hostSockets) {
            check(clientSockets.count(socket) == 0, "Неиспользуемый конец socketpair не закрыт");
        }
    }
}

void execHost(const char* executable, const fs::path& root, const fs::path& log) {
    if (setenv("QT_QPA_PLATFORM", "offscreen", 1) == -1 ||
        setenv("XDG_RUNTIME_DIR", root.c_str(), 1) == -1 ||
        setenv("TMPDIR", root.c_str(), 1) == -1) {
        systemError("setenv");
    }

    const int fd = open(log.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd == -1) systemError("open log");
    if (dup2(fd, STDOUT_FILENO) == -1 || dup2(fd, STDERR_FILENO) == -1) systemError("dup2");
    if (fd > STDERR_FILENO) close(fd);
    execl(executable, executable, static_cast<char*>(nullptr));
    systemError("execl");
}

void run(const char* executable, std::string_view transport, bool inactive) {
    TestDirectory directory;
    const auto log = directory.path / "host.log";
    const auto pid = fork();
    if (pid == -1) systemError("fork");
    if (pid == 0) {
        try {
            execHost(executable, directory.path, log);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            _exit(1);
        }
    }

    ChildProcess host(pid);
    try {
        waitUntil(Clock::now() + 8s, [&] {
            check(!host.reap(), "Qt-хост завершился при запуске");
            return readText(log).find("Клиент подключился") != std::string::npos;
        }, "Qt-хост не запустился");
        const auto joined = Clock::now();
        const auto client = clientPid(pid);
        check(client > 0, "Нет дочернего процесса");
        inspectTransport(pid, client, transport, directory.path);

        if (inactive) {
            std::this_thread::sleep_until(joined + 5200ms);
            check(clientPid(pid) == client, "Ожидание ввода ошибочно прервало связь");

            const auto termination = "Клиент завершён сигналом " + std::to_string(SIGKILL);
            waitUntil(joined + 65s, [&] {
                return readText(log).find(termination) != std::string::npos;
            }, "Неактивный клиент не убит");
            check(Clock::now() - joined >= 59s, "Не выдержан минутный тайм-аут");
            check(readText(log).find("больше минуты") != std::string::npos,
                  "Нет статуса о минутной неактивности");
            waitUntil(joined + 66s, [&] {
                return clientPid(pid) == 0 && fifoDirectory(directory.path).empty();
            }, "Хост не обработал завершение неактивного клиента");
        }

        host.signal(SIGTERM);
        std::optional<int> status;
        waitUntil(Clock::now() + 5s, [&] {
            status = host.reap();
            return status.has_value();
        }, "Qt-хост не завершился");
        check(WIFEXITED(*status) && WEXITSTATUS(*status) == 0, "Хост завершился с ошибкой");
        check(!fs::exists(processPath(client)), "Клиент остался после остановки хоста");
        check(fifoDirectory(directory.path).empty(), "Файлы FIFO остались после остановки хоста");
    } catch (const std::exception&) {
        std::cerr << readText(log);
        throw;
    }
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 3, "Ожидаются путь к хосту и имя транспорта");
        run(argv[1], argv[2], false);
        run(argv[1], argv[2], true);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
