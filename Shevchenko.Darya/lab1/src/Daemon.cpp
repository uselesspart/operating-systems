#include "Daemon.h"
#include "FileProcessor.h"
#include <iostream>
#include <fstream>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <syslog.h>
#include <cstring>
#include <cerrno>
#include <thread>
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;

Daemon& Daemon::instance() {
    static Daemon instance;
    return instance;
}

void Daemon::signalHandler(int signum) {
    if (signum == SIGTERM) {
        instance().m_terminateFlag = 1;
    }
    else if (signum == SIGHUP) {
        instance().m_reloadFlag = 1;
    }
}

// Проверка и завершение старого экземпляра ДО daemonize().
// После успешного завершения старого процесса удаляем его PID-файл,
// чтобы createPidFile() мог создать новый с O_EXCL.
void Daemon::checkAndKillOldInstance(const std::string& configDir) {
    m_pidFilePath = configDir + "/sorter.pid";

    std::ifstream pidFile(m_pidFilePath);
    if (!pidFile.is_open()) return;

    pid_t oldPid = 0;
    if (!(pidFile >> oldPid)) {
        pidFile.close();
        unlink(m_pidFilePath.c_str());
        return;
    }
    pidFile.close();

    // Проверяем, что процесс с таким PID — действительно наш демон
    std::string commPath = "/proc/" + std::to_string(oldPid) + "/comm";
    std::ifstream commFile(commPath);



    std::string comm;
    if (!(commFile >> comm) || comm != "file_sorter") {
        // PID-файл устарел (процесс мёртв или PID переиспользован)
        unlink(m_pidFilePath.c_str());
        return;
    }

    syslog(LOG_INFO, "Найден работающий экземпляр (PID: %d). Отправка SIGTERM.", oldPid);
    kill(oldPid, SIGTERM);

    // Ждём завершения до 5 секунд
    for (int i = 0; i < 50; ++i) {
        if (kill(oldPid, 0) == -1 && errno == ESRCH) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (kill(oldPid, 0) == 0) {
        syslog(LOG_WARNING, "Процесс не завершился, отправляем SIGKILL.");
        kill(oldPid, SIGKILL);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    unlink(m_pidFilePath.c_str());
}

// Создание PID-файла с корректным PID (после daemonize()).
void Daemon::createPidFile(const std::string& configDir) {
    m_pidFilePath = configDir + "/sorter.pid";

    int fd = open(m_pidFilePath.c_str(),
                  O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd == -1) {
        syslog(LOG_ERR, "Не удалось создать PID-файл: %s", strerror(errno));
        throw std::runtime_error("Не удалось создать PID-файл: " + std::string(strerror(errno)));
    }

    std::string pidStr = std::to_string(getpid()) + "\n";
    ssize_t written = write(fd, pidStr.c_str(), pidStr.size());
    (void)written;
    close(fd);
}

void Daemon::daemonize() {
    pid_t pid = fork();
    if (pid < 0) throw std::runtime_error("fork() failed");
    if (pid > 0) _exit(0); // Родитель завершается

    if (setsid() < 0) throw std::runtime_error("setsid() failed");

    // Второй fork для предотвращения захвата терминала
    pid = fork();
    if (pid < 0) throw std::runtime_error("fork() failed");
    if (pid > 0) _exit(0);

    umask(0);
    if (chdir("/") < 0) throw std::runtime_error("chdir() failed");

    // Перенаправление стандартных дескрипторов через dup2
    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > STDERR_FILENO) close(fd);
    }
}

void Daemon::reloadConfig() {
    try {
        m_config = parseConfig(m_configPath);
        syslog(LOG_INFO, "Конфигурация успешно перезагружена.");
    }
    catch (const std::exception& e) {
        syslog(LOG_ERR, "Ошибка перезагрузки конфигурации: %s. Используются старые настройки.", e.what());
    }
}

void Daemon::cleanup() {
    unlink(m_pidFilePath.c_str());
    closelog();
}

void Daemon::run(const std::string& configPath) {
    openlog("file_sorter", LOG_PID | LOG_NDELAY, LOG_DAEMON);
    syslog(LOG_INFO, "Демон запускается...");

    m_configPath = configPath;

    try {
        m_config = parseConfig(configPath);
    }
    catch (const std::exception& e) {
        syslog(LOG_ERR, "Ошибка парсинга конфигурации: %s", e.what());
        closelog();
        throw; // пробрасываем в main()
    }

    std::string configDir = fs::path(configPath).parent_path().string();
    if (configDir.empty()) configDir = ".";

    // 1. Проверить и завершить старый экземпляр (до fork)
    checkAndKillOldInstance(configDir);

    // 2. Демонизироваться
    daemonize();

    // 3. Создать PID-файл с корректным PID демона
    createPidFile(configDir);

    // Регистрация обработчиков сигналов
    struct sigaction sa {};
    sa.sa_handler = signalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // Без SA_RESTART, чтобы sleep прерывался
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);

    syslog(LOG_INFO, "Демон успешно запущен (PID: %d). Интервал: %lu сек.",
           getpid(), (unsigned long)m_config.interval_sec);

    while (!m_terminateFlag) {
        if (m_reloadFlag) {
            m_reloadFlag = 0;
            reloadConfig();
        }

        FileProcessor::process(m_config);

        // Сон с возможностью прерывания сигналом
        unsigned int remaining = (unsigned int)m_config.interval_sec;
        while (remaining > 0 && !m_terminateFlag && !m_reloadFlag) {
            remaining = sleep(remaining);
        }
    }

    syslog(LOG_INFO, "Получен сигнал завершения. Демон останавливается.");
    cleanup();
}
