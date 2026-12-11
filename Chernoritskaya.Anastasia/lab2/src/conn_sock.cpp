#include "conn.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <semaphore.h>
#include <signal.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h> 
#include <poll.h>
#include <cerrno>

static const char* SOCK_PATH = "/tmp/my_sock";
static const char* SEM_NAME  = "/my_sock_sem";

class ConnSock : public Conn {
public:
    ConnSock(const std::string &id, bool create)
        : Conn(id, create), fd(-1), listen_fd(-1), peer_pid(-1) {
        if (create) {
            sem = sem_open(SEM_NAME, O_CREAT, 0644, 1);
        } else {
            sem = sem_open(SEM_NAME, 0);
        }

        if (sem == SEM_FAILED) {
            perror("sem_open");
            m_failed.store(true);
            return;
        }

        if (create) {
            unlink(SOCK_PATH);
            listen_fd = socket( AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0);
            
            if (listen_fd == -1) {
                perror("socket");
                m_failed.store(true);
                return;
            }

            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            strncpy(addr.sun_path, SOCK_PATH, sizeof(addr.sun_path) - 1);

            if (bind(listen_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == -1) {
                perror("bind");
                m_failed.store(true);
                return;
            }

            if (listen(listen_fd, 1) == -1) {
                perror("listen");
                m_failed.store(true);
            }
        }
    }

    ~ConnSock() override {
        if (fd != -1) close(fd);
        if (listen_fd != -1) close(listen_fd);
        if (sem != SEM_FAILED)sem_close(sem);

        if (m_create) {
            unlink(SOCK_PATH);
            sem_unlink(SEM_NAME);
        }
    }

    bool Handshake() override {
        if (HasFailed()) return false;
        if (m_create) {
            struct pollfd pfd{listen_fd, POLLIN, 0};
            int result = poll(&pfd, 1, 5000);

            if (result <= 0 || !(pfd.revents & POLLIN)) {
                fprintf(stderr, "Socket handshake timeout\n");
                m_failed.store(true);
                return false;
            }

            fd = accept(listen_fd, nullptr, nullptr);
            if (fd == -1) {
                perror("accept");
                m_failed.store(true);
                return false;
            }

            struct ucred cred{};
            socklen_t len = sizeof(cred);

            if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0) peer_pid = cred.pid;

            close(listen_fd);
            listen_fd = -1;
            unlink(SOCK_PATH);
            return true;
        }

        pid_t host = std::stoi(m_id);
        if (kill(host, SIGUSR1) == -1){
            perror("kill");
            return false;
        }

        fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0);

        if (fd == -1) {
            perror("socket");
            m_failed.store(true);
            return false;
        }

        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, SOCK_PATH, sizeof(addr.sun_path) - 1);
        int result = connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));

        if (result == 0) return true;
        if (errno != EINPROGRESS) {
            perror("connect");
            m_failed.store(true);
            return false;
        }

        struct pollfd pfd{fd, POLLOUT, 0};
        if (poll(&pfd, 1, 5000) <= 0) {
            fprintf(stderr, "Socket connect timeout\n");
            m_failed.store(true);
            return false;
        }

        int socketError = 0;
        socklen_t len = sizeof(socketError);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &socketError, &len) == -1 || socketError != 0) {
            fprintf(stderr, "Socket connect failed\n");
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
            perror("Socket sem_timedwait write");
            m_failed.store(true);
            return false;
        }

        ssize_t n = send(fd, buf, count, MSG_NOSIGNAL | MSG_DONTWAIT);
        int writeError = errno;

        if (sem_post(sem) == -1) {
            perror("Socket sem_post write");
            m_failed.store(true);
            return false;
        }

        if (n != static_cast<ssize_t>(count)) {
            if (n == -1) {
                errno = writeError;
                perror("Socket send");
            } else fprintf(stderr, "Incomplete socket write\n");
            
            m_failed.store(true);
            return false;
        }

        return true;
    }

    bool Read(void *buf, size_t count) override {
        if (HasFailed()) return false;
        struct pollfd pfd{fd, POLLIN, 0};
        int result = poll(&pfd, 1, 100);

        if (result == 0) return false;

        if (result == -1) {
            if (errno == EINTR) return false;
            perror("Socket poll");
            m_failed.store(true);
            return false;
        }

        if (pfd.revents & (POLLERR | POLLNVAL)) {
            fprintf(stderr, "Socket descriptor error\n");
            m_failed.store(true);
            return false;
        }
        if ((pfd.revents & POLLHUP) && !(pfd.revents & POLLIN)) {
            fprintf(stderr, "Socket connection closed\n");
            m_failed.store(true);
            return false;
        }

        if (!(pfd.revents & POLLIN)) return false;

        struct timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;

        if (sem_timedwait(sem, &ts) == -1) {
            perror("Socket sem_timedwait read");
            m_failed.store(true);
            return false;
        }

        ssize_t n = recv(fd, buf, count, MSG_DONTWAIT | MSG_TRUNC);
        int readError = errno;

        if (sem_post(sem) == -1) {
            perror("Socket sem_post read");
            m_failed.store(true);
            return false;
        }

        if (n == -1 && readError == EAGAIN) return false;
        if (n == 0) {
            fprintf(stderr, "Socket connection closed\n");
            m_failed.store(true);
            return false;
        }

        if (n != static_cast<ssize_t>(count)) {
            if (n == -1) {
                errno = readError;
                perror("Socket recv");
            } else fprintf(stderr, "Incorrect socket message size\n");

            m_failed.store(true);
            return false;
        }

        return true;
    }

    int GetPeerPid() const override { return peer_pid; }

private:
    int fd, listen_fd, peer_pid;
    sem_t* sem;
};

Conn* createConn(const std::string& id, bool create) { return new ConnSock(id, create); }