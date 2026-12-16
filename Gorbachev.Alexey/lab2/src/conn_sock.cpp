#include "conn.hpp"
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <string>
namespace {
pid_t host_pid=0;
std::string path(int id){return "/tmp/wolf_"+std::to_string(host_pid)+"_"+std::to_string(id)+".sock";}
bool transfer(int fd,void* data,std::size_t n,bool wr){auto*p=static_cast<char*>(data);while(n){pollfd d{fd,static_cast<short>(wr?POLLOUT:POLLIN),0};if(::poll(&d,1,5000)<=0)return false;ssize_t r=wr?::send(fd,p,n,MSG_NOSIGNAL) : ::recv(fd,p,n,0);if(r<0&&errno==EINTR)continue;if(r<=0)return false;p+=r;n-=static_cast<std::size_t>(r);}return true;}
void lock_sem(sem_t* sem){if(!sem)throw std::runtime_error("Семафор не открыт");timespec t{};::clock_gettime(CLOCK_REALTIME,&t);t.tv_sec+=5;if(::sem_timedwait(sem,&t)!=0)throw std::runtime_error("Тайм-аут семафора");}
}
void Conn::SetHostPid(int pid){host_pid=static_cast<pid_t>(pid);}
Conn::Conn(int id,bool create){
    int s=::socket(AF_UNIX,SOCK_STREAM,0);if(s<0)throw std::runtime_error("socket failed");
    sockaddr_un a{};a.sun_family=AF_UNIX;const auto p=path(id);if(p.size()>=sizeof(a.sun_path)){::close(s);throw std::runtime_error("socket path too long");}
    std::copy(p.begin(),p.end(),a.sun_path);
    if(create){
        (void)::unlink(p.c_str());
        if(::bind(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))<0||::listen(s,1)<0){::close(s);throw std::runtime_error("bind/listen failed");}
        int c=::accept4(s,nullptr,nullptr,0);::close(s);(void)::unlink(p.c_str());if(c<0)throw std::runtime_error("accept failed");read_fd_=write_fd_=c;owner_=true;
    }else{
        bool connected=false;
        for(int i=0;i<50&&!connected;++i){if(::connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0)connected=true;else ::usleep(100000);}
        if(!connected){::close(s);throw std::runtime_error("connect timeout");}read_fd_=write_fd_=s;
    }
    const std::string prefix="/wolf_sem_"+std::to_string(host_pid)+"_"+std::to_string(id);
    read_sem_name_=prefix+(create?"_r":"_w");write_sem_name_=prefix+(create?"_w":"_r");
    read_sem_=::sem_open(read_sem_name_.c_str(),O_CREAT,0600,1);write_sem_=::sem_open(write_sem_name_.c_str(),O_CREAT,0600,1);
    if(read_sem_==SEM_FAILED||write_sem_==SEM_FAILED)throw std::runtime_error("sem_open failed");
}
Conn::~Conn(){
    if(read_fd_>=0)::close(read_fd_);
    if(read_sem_&&read_sem_!=SEM_FAILED)::sem_close(read_sem_);
    if(write_sem_&&write_sem_!=SEM_FAILED)::sem_close(write_sem_);
    if(owner_){if(!read_sem_name_.empty())(void)::sem_unlink(read_sem_name_.c_str());if(!write_sem_name_.empty())(void)::sem_unlink(write_sem_name_.c_str());}
}
bool Conn::Read(void*b,std::size_t n){try{pollfd d{read_fd_,POLLIN,0};if(::poll(&d,1,5000)<=0)return false;lock_sem(read_sem_);bool ok=transfer(read_fd_,b,n,false);(void)::sem_post(read_sem_);return ok;}catch(...){return false;}}
bool Conn::Write(const void*b,std::size_t n){try{lock_sem(write_sem_);bool ok=transfer(write_fd_,const_cast<void*>(b),n,true);(void)::sem_post(write_sem_);return ok;}catch(...){return false;}}
