#include "conn.h"
#include "sem.h"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mqueue.h>
#include <string>

namespace {

constexpr long kQueueBytes = 4096;
constexpr long kQueueLength = 10;

struct timespec deadlineAfter(int seconds) {
    struct timespec value {};
    clock_gettime(CLOCK_REALTIME, &value);
    value.tv_sec += seconds;
    return value;
}

mqd_t openQueue(const std::string& name, bool create, std::string& error) {
    mqd_t queue = static_cast<mqd_t>(-1);
    if (create) {
        mq_attr attributes {};
        attributes.mq_maxmsg = kQueueLength;
        attributes.mq_msgsize = kQueueBytes;
        queue = mq_open(name.c_str(), O_RDWR | O_CREAT, 0600, &attributes);
    } else {
        queue = mq_open(name.c_str(), O_RDWR);
    }
    if (queue == static_cast<mqd_t>(-1)) {
        error = std::string("mq_open ") + name + ": " + std::strerror(errno);
    }
    return queue;
}

}

struct Conn::Impl {
    std::string inName;
    std::string outName;
    std::string semName;
    bool create;
    std::atomic<bool> stopped;
    mqd_t inQueue;
    mqd_t outQueue;
    Semaphore sem;
    std::string error;

    Impl(const std::string& id, bool owner)
        : inName("/chat_" + id + "_c2s"), outName("/chat_" + id + "_s2c"),
          semName("/chat_" + id + "_sem"), create(owner), stopped(false),
          inQueue(static_cast<mqd_t>(-1)), outQueue(static_cast<mqd_t>(-1)) {
        if (!create) {
            inName = "/chat_" + id + "_s2c";
            outName = "/chat_" + id + "_c2s";
        }
        if (create) {
            mq_unlink(inName.c_str());
            mq_unlink(outName.c_str());
        }

        inQueue = openQueue(inName, create, error);
        if (inQueue == static_cast<mqd_t>(-1)) {
            return;
        }
        outQueue = openQueue(outName, create, error);
        if (outQueue == static_cast<mqd_t>(-1)) {
            return;
        }

        bool ready = create ? sem.create(semName) : sem.open(semName);
        if (!ready) {
            error = sem.error();
        }
    }

    ~Impl() {
        stop();
    }

    bool accept() {
        error.clear();
        if (stopped) {
            error = "соединение остановлено";
            return false;
        }
        if (inQueue == static_cast<mqd_t>(-1) || outQueue == static_cast<mqd_t>(-1)) {
            error = "очереди сообщений не открыты";
            return false;
        }
        return true;
    }

    bool connect() {
        return accept();
    }

    bool read(void* buffer, std::size_t count) {
        error.clear();
        if (inQueue == static_cast<mqd_t>(-1)) {
            error = "очередь сообщений не открыта";
            return false;
        }
        if (count > static_cast<std::size_t>(kQueueBytes)) {
            error = "слишком большой буфер чтения";
            return false;
        }

        char incoming[kQueueBytes];
        while (!stopped) {
            struct timespec timeout = deadlineAfter(1);
            ssize_t received =
                mq_timedreceive(inQueue, incoming, sizeof incoming, nullptr, &timeout);
            if (received >= 0) {
                if (static_cast<std::size_t>(received) != count) {
                    error = "неверный размер сообщения";
                    return false;
                }
                std::memcpy(buffer, incoming, count);
                return true;
            }
            if (errno == EINTR || errno == ETIMEDOUT) {
                continue;
            }
            error = std::string("mq_timedreceive: ") + std::strerror(errno);
            return false;
        }

        error = "соединение остановлено";
        return false;
    }

    bool write(const void* buffer, std::size_t count) {
        error.clear();
        if (outQueue == static_cast<mqd_t>(-1)) {
            error = "очередь сообщений не открыта";
            return false;
        }
        if (!sem.wait(5)) {
            error = sem.error();
            return false;
        }

        struct timespec timeout = deadlineAfter(5);
        int result =
            mq_timedsend(outQueue, static_cast<const char*>(buffer), count, 0, &timeout);
        bool released = sem.post();
        if (result != 0) {
            error = std::string("mq_timedsend: ") + std::strerror(errno);
            return false;
        }
        if (!released) {
            error = sem.error();
            return false;
        }
        return true;
    }

    void stop() {
        if (stopped.exchange(true)) {
            return;
        }
        if (inQueue != static_cast<mqd_t>(-1)) {
            mq_close(inQueue);
            inQueue = static_cast<mqd_t>(-1);
            if (create) {
                mq_unlink(inName.c_str());
            }
        }
        if (outQueue != static_cast<mqd_t>(-1)) {
            mq_close(outQueue);
            outQueue = static_cast<mqd_t>(-1);
            if (create) {
                mq_unlink(outName.c_str());
            }
        }
        sem.close();
    }
};

Conn::Conn(const std::string& id, bool create) : impl_(new Impl(id, create)) {
}

Conn::~Conn() {
    delete impl_;
}

bool Conn::accept() {
    return impl_->accept();
}

bool Conn::connect() {
    return impl_->connect();
}

bool Conn::read(void* buffer, std::size_t count) {
    return impl_->read(buffer, count);
}

bool Conn::write(const void* buffer, std::size_t count) {
    return impl_->write(buffer, count);
}

void Conn::stop() {
    impl_->stop();
}

const std::string& Conn::error() const {
    return impl_->error;
}
