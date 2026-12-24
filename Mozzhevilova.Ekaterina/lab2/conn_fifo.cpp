#include "conn.h"
#include <cerrno>
#include <climits>
#include <system_error>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static_assert(sizeof(Message) <= PIPE_BUF);

Conn::Conn() {
    char dir[] = "/tmp/chat-XXXXXX";
    if (!mkdtemp(dir)) throw std::system_error(errno, std::generic_category(), "mkdtemp");
    name[0] = std::string(dir) + "/host";
    name[1] = std::string(dir) + "/client";
}

void Conn::open(bool host) {
    side = host ? 0 : 1;
    for (int i = 0; i < 2; ++i) {
        if (host && mkfifo(name[i].c_str(), 0600) < 0)
            throw std::system_error(errno, std::generic_category(), "mkfifo");
        // В Linux O_RDWR позволяет открыть FIFO до подключения второго процесса.
        fd[i] = ::open(name[i].c_str(), O_RDWR | O_NONBLOCK);
        if (fd[i] < 0) throw std::system_error(errno, std::generic_category(), "open");
    }
}

void Conn::write(const Message& message) {
    if (::write(fd[1 - side], &message, sizeof(message)) != sizeof(message))
        throw std::system_error(errno, std::generic_category(), "write");
}

Message Conn::read() {
    Message message{};
    if (::read(fd[side], &message, sizeof(message)) != sizeof(message))
        throw std::runtime_error("Не удалось прочитать сообщение из FIFO");
    return message;
}

Conn::~Conn() {
    for (int i = 0; i < 2; ++i) {
        if (fd[i] >= 0) close(fd[i]);
        if (side == 0) unlink(name[i].c_str());
    }
    if (side == 0) rmdir(name[0].substr(0, name[0].rfind('/')).c_str());
}
