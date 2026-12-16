#include "conn.hpp"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <thread>
#include <chrono>

namespace {
pid_t host_pid = 0;
std::string path(int id, const char* side) { return "/tmp/wolf_" + std::to_string(host_pid) + "_" + std::to_string(id) + "_" + side; }
bool transfer(int fd, void* data, std::size_t n, bool write_mode) {
    auto* p = static_cast<char*>(data);
    while (n) {
        pollfd descriptor{fd, static_cast<short>(write_mode ? POLLOUT : POLLIN), 0};
        const int ready = ::poll(&descriptor, 1, 5000);
        if (ready <= 0) return false;
        const ssize_t r = write_mode ? ::write(fd, p, n) : ::read(fd, p, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        p += r; n -= static_cast<std::size_t>(r);
    }
    return true;
}
bool open_retry(const std::string& p, int flags, int& fd) {
    for (int i = 0; i < 50; ++i) { fd = ::open(p.c_str(), flags | O_CLOEXEC); if (fd >= 0) return true; if (errno != ENOENT && errno != EINTR) return false; std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
    return false;
}
void lock_sem(sem_t* sem) { if (!sem) throw std::runtime_error("Семафор не открыт"); timespec t{}; ::clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 5; if (::sem_timedwait(sem, &t) != 0) throw std::runtime_error("Тайм-аут семафора"); }
}
void Conn::SetHostPid(int pid) { host_pid = static_cast<pid_t>(pid); }
Conn::Conn(int id, bool create) {
    if (create) { (void)::mkfifo(path(id,"in").c_str(),0600); (void)::mkfifo(path(id,"out").c_str(),0600); owner_=true; }
    const std::string read_path = path(id, create ? "in" : "out");
    const std::string write_path = path(id, create ? "out" : "in");
    if (!open_retry(read_path, O_RDWR, read_fd_) || !open_retry(write_path, O_RDWR, write_fd_)) throw std::runtime_error("Не удалось открыть FIFO");
    const std::string prefix = "/wolf_sem_" + std::to_string(host_pid) + "_" + std::to_string(id);
    read_sem_name_ = prefix + (create ? "_r" : "_w"); write_sem_name_ = prefix + (create ? "_w" : "_r");
    read_sem_ = ::sem_open(read_sem_name_.c_str(), O_CREAT, 0600, 1); write_sem_ = ::sem_open(write_sem_name_.c_str(), O_CREAT, 0600, 1);
    if (read_sem_ == SEM_FAILED || write_sem_ == SEM_FAILED) throw std::runtime_error("Не удалось открыть глобальные семафоры");
}
Conn::~Conn() {
    if (read_fd_ >= 0) ::close(read_fd_);
    if (write_fd_ >= 0) ::close(write_fd_);
    if (read_sem_ && read_sem_ != SEM_FAILED) ::sem_close(read_sem_);
    if (write_sem_ && write_sem_ != SEM_FAILED) ::sem_close(write_sem_);
    if(owner_) { if(!read_sem_name_.empty()) (void)::sem_unlink(read_sem_name_.c_str()); if(!write_sem_name_.empty()) (void)::sem_unlink(write_sem_name_.c_str()); }
}
bool Conn::Read(void* b,std::size_t n){try{pollfd d{read_fd_,POLLIN,0};if(::poll(&d,1,5000)<=0)return false;lock_sem(read_sem_);const bool ok=transfer(read_fd_,b,n,false);(void)::sem_post(read_sem_);return ok;}catch(...){return false;}}
bool Conn::Write(const void* b,std::size_t n){try{lock_sem(write_sem_);const bool ok=transfer(write_fd_,const_cast<void*>(b),n,true);(void)::sem_post(write_sem_);return ok;}catch(...){return false;}}
