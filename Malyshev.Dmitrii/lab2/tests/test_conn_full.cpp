#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <ctime>

#include "../src/conn.h"

static double now() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

int main() {
    const int id = static_cast<int>(getpid());
    if (!Conn::Prepare(id)) return 2;

    const pid_t child = fork();
    if (child < 0) return 2;
    if (child == 0) {
        Conn client(id, false);
        if (!client.ok()) _exit(3);
        sleep(20);
        _exit(0);
    }

    Conn host(id, true);
    if (!host.ok()) {
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
        return 3;
    }

    char msg[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    int sent = 0;
    const double t0 = now();
    while (host.Write(msg, sizeof(msg))) {
        if (++sent > 1000000) {
            std::printf("channel never became full\n");
            kill(child, SIGKILL);
            waitpid(child, nullptr, 0);
            return 1;
        }
    }
    const double spent = now() - t0;
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);

    std::printf("%s: %d message(s) accepted, the next Write failed after %.1f s\n", Conn::TypeName(), sent, spent);
    return (sent >= 1 && spent >= 4.0 && spent <= 8.0) ? 0 : 1;
}
