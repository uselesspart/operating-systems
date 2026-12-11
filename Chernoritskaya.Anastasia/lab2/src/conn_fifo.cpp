#include "conn.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <semaphore.h>
#include <signal.h>
#include <cstdio>
#include <ctime>
#include <poll.h>
#include <cerrno>
#include <chrono>

static const char* FIFO_C2S = "/tmp/my_c2s";
static const char* FIFO_S2C = "/tmp/my_s2c";
static const char* SEM_NAME = "/my_fifo_sem";

class ConnFifo : public Conn {
public:
    ConnFifo(const std::string &id, bool create)
        : Conn(id, create), fd_rd(-1), fd_wr(-1){
        if (create) {
            sem = sem_open(SEM_NAME, O_CREAT, 0644, 1);
        } else {
            sem = sem_open(SEM_NAME, 0);
        }

        if (sem == SEM_FAILED){
            perror("sem_open");
            m_failed.store(true);
            return;
        }

        if (create){
            unlink(FIFO_C2S);
            unlink(FIFO_S2C);

            if (mkfifo(FIFO_C2S, 0666) == -1 || mkfifo(FIFO_S2C, 0666) == -1) {
                perror("mkfifo");
                m_failed.store(true);
            }
        }
    }

    ~ConnFifo() override {
        if (fd_rd != -1) close(fd_rd);
        if (fd_wr != -1) close(fd_wr);
        if (sem != SEM_FAILED) sem_close(sem);
        if (m_create) { 
            unlink(FIFO_C2S); 
            unlink(FIFO_S2C); 
            sem_unlink(SEM_NAME); 
        }
    }

    bool Handshake() override {
        if (HasFailed()) return false;
        if (!m_create) {
            pid_t host = std::stoi(m_id);
            if (kill(host, SIGUSR1) == -1) {
                perror("kill");
                return false;
            }
        }

        const char *readPath = m_create ? FIFO_C2S : FIFO_S2C;
        const char *writePath = m_create ? FIFO_S2C : FIFO_C2S;
        fd_rd = open(readPath, O_RDONLY | O_NONBLOCK);

        if (fd_rd == -1) {
            perror("FIFO open read");
            m_failed.store(true);
            return false;
        }

        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

        while (std::chrono::steady_clock::now() < deadline) {
            fd_wr = open(writePath, O_WRONLY | O_NONBLOCK);
            if (fd_wr != -1) break;
            
            if (errno != ENXIO && errno != EINTR) {
                perror("FIFO open write");
                m_failed.store(true);
                return false;
            }

            usleep(100000);
        }

        if (fd_wr == -1) {
            fprintf(stderr, "FIFO handshake timeout\n");
            m_failed.store(true);
            return false;
        }

        return true;
    }

    bool Write(const void *buf, size_t count) override {
        if (HasFailed()) return false;
        struct timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;

        if (sem_timedwait(sem, &ts) == -1) {
            perror("FIFO sem_timedwait write");
            m_failed.store(true);
            return false;
        }

        ssize_t n = write(fd_wr, buf, count);

        // Освобождаем глобальный семафор после записи
        if (sem_post(sem) == -1) {
            perror("FIFO sem_post write");
            m_failed.store(true);
            return false;
        }

        if (n != static_cast<ssize_t>(count)) {
            fprintf(stderr, "FIFO write failed\n");
            m_failed.store(true);
            return false;
        }

        return true;
    }

    bool Read(void *buf, size_t count) override {
        if (HasFailed()) return false;
        struct pollfd pfd{fd_rd, POLLIN, 0};
        int result = poll(&pfd, 1, 100);

        if (result == 0) return false;

        if (result == -1) {
            if (errno == EINTR) return false;
            perror("FIFO poll");
            m_failed.store(true);
            return false;
        }

        if (pfd.revents & (POLLERR | POLLNVAL)) {
            m_failed.store(true);
            return false;
        }

        if ((pfd.revents & POLLHUP) && !(pfd.revents & POLLIN)) {
            m_failed.store(true);
            return false;
        }

        if (!(pfd.revents & POLLIN)) return false;
        struct timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;

        if (sem_timedwait(sem, &ts) == -1) {
            perror("FIFO sem_timedwait read");
            m_failed.store(true);
            return false;
        }

        ssize_t n = read(fd_rd, buf, count);
        int readError = errno;

        if (sem_post(sem) == -1) {
            perror("FIFO sem_post read");
            m_failed.store(true);
            return false;
        }

        if (n == -1 && readError == EAGAIN) return false;

        if (n != static_cast<ssize_t>(count)) {
            fprintf(stderr, "FIFO read failed\n");
            m_failed.store(true);
            return false;
        }
        return true;
    }

private:
    int fd_rd, fd_wr;
    sem_t* sem;
};

Conn* createConn(const std::string& id, bool create) { return new ConnFifo(id, create); }