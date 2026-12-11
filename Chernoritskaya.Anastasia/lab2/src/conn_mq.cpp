#include "conn.h"
#include <mqueue.h>
#include <semaphore.h>
#include <fcntl.h>
#include <signal.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <errno.h>
#include <unistd.h>
#include <chrono>

static const char* MQ_C2S = "/my_mq_c2s";
static const char* MQ_S2C = "/my_mq_s2c";
static const char* SEM_C2S = "/my_mq_sem_c2s";
static const char* SEM_S2C = "/my_mq_sem_s2c";

class ConnMQ : public Conn {
public:
    ConnMQ(const std::string& id, bool create) : Conn(id, create), mq_rd(-1), mq_wr(-1) {
        if (create) {
            sem_rd = sem_open(SEM_C2S, O_CREAT, 0644, 1);
            sem_wr = sem_open(SEM_S2C, O_CREAT, 0644, 1);
            
            struct mq_attr attr{};
            attr.mq_maxmsg  = 10;
            attr.mq_msgsize = sizeof(WireMessage);
            
            mq_unlink(MQ_C2S); mq_unlink(MQ_S2C);
            mq_rd = mq_open(MQ_C2S, O_CREAT | O_RDONLY | O_NONBLOCK, 0644, &attr);
            mq_wr = mq_open(MQ_S2C, O_CREAT | O_WRONLY | O_NONBLOCK, 0644, &attr);
        } else {
            sem_rd = sem_open(SEM_S2C, 0);
            sem_wr = sem_open(SEM_C2S, 0);
            mq_rd = mq_open(MQ_S2C, O_RDONLY | O_NONBLOCK);
            mq_wr = mq_open(MQ_C2S, O_WRONLY | O_NONBLOCK);
        }

        if (sem_rd == SEM_FAILED || sem_wr == SEM_FAILED || mq_rd == (mqd_t)-1 || mq_wr == (mqd_t)-1){
            fprintf(stderr, "Failed to open MQ resources\n");
            m_failed.store(true);
        }
    }

    ~ConnMQ() override {
        if (mq_rd != (mqd_t)-1) mq_close(mq_rd);
        if (mq_wr != (mqd_t)-1) mq_close(mq_wr);

        if (sem_rd != SEM_FAILED) sem_close(sem_rd);
        if (sem_wr != SEM_FAILED) sem_close(sem_wr);

        if (m_create) {
            mq_unlink(MQ_C2S); 
            mq_unlink(MQ_S2C);
            sem_unlink(SEM_C2S); 
            sem_unlink(SEM_S2C);
        }
    }

    bool Handshake() override{
        if (HasFailed()) return false;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

        if (m_create){
            WireMessage ping{};

            while (std::chrono::steady_clock::now() < deadline){
                if (Read(&ping, sizeof(ping))){
                    ping.content[sizeof(ping.content) - 1] = '\0';

                    if (strcmp(ping.content, "ping") == 0){
                        WireMessage ack = ping;
                        ack.type = WireMessage::ACK;
                        return Write(&ack, sizeof(ack));
                    }
                }

                if (HasFailed()) return false;
                usleep(100000);
            }

            fprintf(stderr, "MQ handshake timeout\n");
            m_failed.store(true);
            return false;
        }

        pid_t host = std::stoi(m_id);

        if (kill(host, SIGUSR1) == -1){
            perror("kill");
            return false;
        }

        WireMessage ping{};
        ping.type = WireMessage::BROADCAST;

        strncpy(ping.sender, "client", sizeof(ping.sender) - 1);
        strcpy(ping.content, "ping");

        if (!Write(&ping, sizeof(ping))){
            return false;
        }

        WireMessage ack{};
        while (std::chrono::steady_clock::now() < deadline){
            if (Read(&ack, sizeof(ack)) && ack.type == WireMessage::ACK){
                return true;
            }

            if (HasFailed()) return false;
            usleep(100000);
        }

        fprintf(stderr, "MQ ACK timeout\n");
        m_failed.store(true);
        return false;
    }

    bool Write(const void *buf, size_t count) override {
        if (HasFailed()) return false;
        struct timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;

        if (sem_timedwait(sem_wr, &ts) == -1){
            perror("MQ sem_timedwait write");
            m_failed.store(true);
            return false;
        }

        int r = mq_send(mq_wr, static_cast<const char *>(buf), count, 0);
        int writeError = errno;

        // Освобождаем семафор записи, разрешая другому процессу обратиться к очереди сообщений
        if (sem_post(sem_wr) == -1) {
            perror("MQ sem_post write");
            m_failed.store(true);
            return false;
        }

        if (r == -1) {
            errno = writeError;
            perror("mq_send");
            m_failed.store(true);
            return false;
        }

        return true;
    }

    bool Read(void *buf, size_t count) override {
        if (HasFailed()) return false;
        struct timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;

        if (sem_timedwait(sem_rd, &ts) == -1){
            perror("MQ sem_timedwait read");
            m_failed.store(true);
            return false;
        }

        ssize_t n = mq_receive(mq_rd, static_cast<char *>(buf), count, nullptr);
        int readError = errno;

        if (sem_post(sem_rd) == -1) {
            perror("MQ sem_post read");
            m_failed.store(true);
            return false;
        }

        // EAGAIN означает, что очередь пока пуста. Нормальная ситуация, а не ошибка соединения
        if (n == -1 && readError == EAGAIN) return false;

        if (n != static_cast<ssize_t>(count)) {
            if (n == -1)
            {
                errno = readError;
                perror("mq_receive");
            } else fprintf(stderr, "Incorrect MQ message size\n");

            m_failed.store(true);
            return false;
        }

        return true;
    }

private:
    mqd_t mq_rd, mq_wr;
    sem_t *sem_rd, *sem_wr;
};

Conn* createConn(const std::string& id, bool create) { return new ConnMQ(id, create); }