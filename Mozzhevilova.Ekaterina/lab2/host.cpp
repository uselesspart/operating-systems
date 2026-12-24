#include "chat.h"
#include <cerrno>
#include <csignal>
#include <ctime>
#include <iostream>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

void stop_client(pid_t& child, int signal) {
    if (child <= 0) return;
    kill(child, signal);
    if (signal == SIGTERM) kill(child, SIGCONT);
    while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
    child = 0;
}

static int run(int argc, char** argv, Sync& sync) {
    Conn conn;
    const pid_t parent = getpid();
    pid_t child = fork();
    if (child < 0) throw std::runtime_error("fork failed");
    int result = 1;
    try {
        if (child > 0) {
            conn.open(true);
            if (sem_post(&sync.opened) < 0) throw std::runtime_error("sem_post failed");
        } else {
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0 || getppid() != parent)
                throw std::runtime_error("Хост недоступен");
            timespec deadline{};
            clock_gettime(CLOCK_REALTIME, &deadline);
            deadline.tv_sec += 5;
            while (sem_timedwait(&sync.opened, &deadline) < 0)
                if (errno != EINTR) throw std::runtime_error("Хост не открыл соединение за 5 секунд");
            conn.open(false);
        }
        result = chat(argc, argv, conn, sync, child);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    }
    stop_client(child, SIGTERM);
    return result;
}

int main(int argc, char** argv) {
    auto* sync = static_cast<Sync*>(mmap(nullptr, sizeof(Sync), PROT_READ | PROT_WRITE,
                                       MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    if (sync == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    sem_t* semaphores[] = {&sync->opened, &sync->ready[0], &sync->ready[1],
                           &sync->received[0], &sync->received[1]};
    for (auto* semaphore : semaphores) {
        if (sem_init(semaphore, 1, 0) < 0) {
            perror("sem_init");
            return 1;
        }
    }

    pid_t host = getpid();
    int result = 1;
    try {
        result = run(argc, argv, *sync);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    }
    if (getpid() == host)
        for (auto* semaphore : semaphores) sem_destroy(semaphore);
    munmap(sync, sizeof(Sync));
    return result;
}
