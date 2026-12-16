#include "conn.hpp"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <time.h>
#include <unistd.h>
namespace {
pid_t host_pid=0;
bool transfer(int fd,void* data,std::size_t n,bool wr){auto*p=static_cast<char*>(data);while(n){pollfd d{fd,static_cast<short>(wr?POLLOUT:POLLIN),0};if(::poll(&d,1,5000)<=0)return false;ssize_t r=wr?::write(fd,p,n) : ::read(fd,p,n);if(r<0&&errno==EINTR)continue;if(r<=0)return false;p+=r;n-=static_cast<std::size_t>(r);}return true;}
int envfd(const char* prefix,int id){const std::string k=std::string(prefix)+std::to_string(id);const char*v=std::getenv(k.c_str());if(!v)throw std::runtime_error(std::string("Не задан дескриптор ")+k);return std::stoi(v);}
void lock_sem(sem_t* sem){if(!sem)throw std::runtime_error("Семафор не открыт");timespec t{};::clock_gettime(CLOCK_REALTIME,&t);t.tv_sec+=5;if(::sem_timedwait(sem,&t)!=0)throw std::runtime_error("Тайм-аут семафора");}
}
void Conn::SetHostPid(int pid){host_pid=static_cast<pid_t>(pid);}
Conn::Conn(int id,bool create){read_fd_=envfd(create?"WOLF_HOST_READ_":"WOLF_CLIENT_READ_",id);write_fd_=envfd(create?"WOLF_HOST_WRITE_":"WOLF_CLIENT_WRITE_",id);const std::string prefix="/wolf_sem_"+std::to_string(host_pid)+"_"+std::to_string(id);read_sem_name_=prefix+(create?"_r":"_w");write_sem_name_=prefix+(create?"_w":"_r");read_sem_=::sem_open(read_sem_name_.c_str(),O_CREAT,0600,1);write_sem_=::sem_open(write_sem_name_.c_str(),O_CREAT,0600,1);if(read_sem_==SEM_FAILED||write_sem_==SEM_FAILED)throw std::runtime_error("sem_open failed");owner_=create;}
Conn::~Conn(){if(read_fd_>=0)::close(read_fd_);if(write_fd_>=0&&write_fd_!=read_fd_)::close(write_fd_);if(read_sem_&&read_sem_!=SEM_FAILED)::sem_close(read_sem_);if(write_sem_&&write_sem_!=SEM_FAILED)::sem_close(write_sem_);if(owner_){if(!read_sem_name_.empty())(void)::sem_unlink(read_sem_name_.c_str());if(!write_sem_name_.empty())(void)::sem_unlink(write_sem_name_.c_str());}}
bool Conn::Read(void*b,std::size_t n){try{pollfd d{read_fd_,POLLIN,0};if(::poll(&d,1,5000)<=0)return false;lock_sem(read_sem_);bool ok=transfer(read_fd_,b,n,false);(void)::sem_post(read_sem_);return ok;}catch(...){return false;}}
bool Conn::Write(const void*b,std::size_t n){try{lock_sem(write_sem_);bool ok=transfer(write_fd_,const_cast<void*>(b),n,true);(void)::sem_post(write_sem_);return ok;}catch(...){return false;}}
