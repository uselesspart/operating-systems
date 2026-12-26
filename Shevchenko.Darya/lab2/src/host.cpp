#include "client_window.h"
#include "host_window.h"
#include "ipc_link.h"
#include "process_sync.h"

#include <QApplication>
#include <csignal>
#include <cstdio>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);

    ProcessSync sync;
    if (!sync.ok()) {
        std::fprintf(stderr, "sync init failed: %s\n", sync.initError().c_str());
        return 1;
    }

    const pid_t child = fork();
    if (child < 0) {
        std::perror("fork");
        return 1;
    }

    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);

        auto link = makeLink();
        if (!link->connect(sync, 'C', kSyncTimeoutMs)) {
            std::fprintf(stderr, "client: connect failed: %s\n", link->lastError().c_str());
            _exit(3);
        }

        QApplication app(argc, argv);
        ClientWindow w(*link, getppid());
        w.show();
        return app.exec();
    }

    auto link = makeLink();
    if (!link->connect(sync, 'H', kSyncTimeoutMs)) {
        std::fprintf(stderr, "host: connect failed: %s\n", link->lastError().c_str());
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
        return 1;
    }

    QApplication app(argc, argv);
    HostWindow w(*link, child);
    w.show();
    const int rc = app.exec();

    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
    return rc;
}
