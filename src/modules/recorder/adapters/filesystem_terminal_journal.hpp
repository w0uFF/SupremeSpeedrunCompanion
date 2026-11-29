#pragma once
#include "src/modules/recorder/public/terminal_journal.hpp"
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <utility>
#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace supreme::recorder::handoff::terminal_journal {
// A private, serialized, quiescent owner is mandatory. Not a sandbox against
// concurrent hostile same-user mutation. This candidate supports POSIX only.
#ifndef _WIN32
class FilesystemStore final : public Store {
    struct Handle {
        int fd;
        explicit Handle(int f):fd(f){if(fd<0)throw std::runtime_error("terminal open");}
        ~Handle(){if(fd>=0)(void)::close(fd);}
        Handle(const Handle&)=delete;
        Handle& operator=(const Handle&)=delete;
        void close_checked(){const int f=std::exchange(fd,-1);if(::close(f))throw std::runtime_error("terminal close");}
    };
    struct Read { File file; dev_t device; ino_t inode; };
    const Validator& validator_;
    Handle root_;
    static constexpr std::size_t limit=128u*1024u;
    static void require(bool b,const char* message){if(!b)throw std::runtime_error(message);}
    static int open_root(const std::filesystem::path& p){
        require(p.is_absolute() && p!=p.root_path() && !p.filename().empty() && p.native().find('\0')==std::string::npos,"explicit root required");
        Handle current(::open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));
        for(const auto& component:p.relative_path()){
            require(component!="." && component!=".." && !component.empty(),"invalid root component");
            Handle next(::openat(current.fd,component.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
            current.close_checked();current.fd=std::exchange(next.fd,-1);
        }
        struct stat st{};require(::fstat(current.fd,&st)==0 && S_ISDIR(st.st_mode) && st.st_uid==::geteuid() && !(st.st_mode&0077),"private root required");
        return std::exchange(current.fd,-1);
    }
    static std::string name(std::string_view token,bool partial){
        require(valid_token(token),"invalid terminal token");return std::string(token)+".terminal-v1"+(partial?".partial":"");
    }
    static struct stat metadata(int fd){struct stat st{};require(::fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_uid==::geteuid() && !(st.st_mode&0077),"invalid terminal file");return st;}
    static bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev && a.st_ino==b.st_ino;}
    std::optional<Read> read(std::string_view token,bool partial) const {
        const auto n=name(token,partial);struct stat path{};
        if(::fstatat(root_.fd,n.c_str(),&path,AT_SYMLINK_NOFOLLOW)){if(errno==ENOENT)return {};throw std::runtime_error("terminal status");}
        require(S_ISREG(path.st_mode),"nonregular terminal file");
        Handle h(::openat(root_.fd,n.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
        const auto st=metadata(h.fd);require(same(st,path),"terminal identity changed");
        std::string bytes;bool bounded=st.st_size>0 && static_cast<std::uintmax_t>(st.st_size)<=limit;
        if(bounded){char buf[4096];while(bytes.size()<=limit){const auto remaining=limit+1-bytes.size();const auto amount=::read(h.fd,buf,std::min(sizeof(buf),remaining));if(amount<0 && errno==EINTR)continue;require(amount>=0,"terminal read");if(!amount)break;bytes.append(buf,static_cast<std::size_t>(amount));}bounded=bytes.size()<=limit && bytes.size()==static_cast<std::uintmax_t>(st.st_size);}
        struct stat after{};require(::fstatat(root_.fd,n.c_str(),&after,AT_SYMLINK_NOFOLLOW)==0 && same(st,after) && st.st_nlink==after.st_nlink && st.st_size==after.st_size,"terminal changed during read");
        h.close_checked();
        const bool valid=bounded && validator_.canonical_for_token(token,bytes);
        return Read{File{std::move(bytes),static_cast<std::uint64_t>(st.st_nlink),valid},st.st_dev,st.st_ino};
    }
    void sync_root(){require(::fsync(root_.fd)==0,"terminal directory flush");}
public:
    FilesystemStore(const std::filesystem::path& root,const Validator& validator):validator_(validator),root_(open_root(root)){}
    Observation inspect(std::string_view token) override {
        auto p=read(token,true),f=read(token,false);Observation o;
        if(p && f)o.same_file=p->device==f->device && p->inode==f->inode;
        if(p)o.partial=std::move(p->file);
        if(f)o.final=std::move(f->file);
        return o;
    }
    void create_partial(std::string_view token,std::string_view bytes) override {
        require(!bytes.empty() && bytes.size()<=limit && validator_.canonical_for_token(token,bytes),"invalid desired record");
        require(classify(inspect(token))==State::missing,"terminal already exists");
        Handle h(::openat(root_.fd,name(token,true).c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
        while(!bytes.empty()){const auto n=::write(h.fd,bytes.data(),bytes.size());if(n<0 && errno==EINTR)continue;require(n>0,"terminal write");bytes.remove_prefix(static_cast<std::size_t>(n));}
        require(::fsync(h.fd)==0,"terminal file flush");h.close_checked();sync_root();
    }
    void flush_partial(std::string_view token) override {
        require(classify(inspect(token))==State::pending,"terminal not pending");
        const auto n=name(token,true);Handle h(::openat(root_.fd,n.c_str(),O_RDWR|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));
        const auto st=metadata(h.fd);struct stat path{};require(st.st_nlink==1 && ::fstatat(root_.fd,n.c_str(),&path,AT_SYMLINK_NOFOLLOW)==0 && same(st,path),"terminal flush identity");
        require(::fsync(h.fd)==0,"terminal flush");h.close_checked();sync_root();
    }
    void publish_no_replace(std::string_view token) override {
        require(classify(inspect(token))==State::pending,"terminal not pending");
        require(::linkat(root_.fd,name(token,true).c_str(),root_.fd,name(token,false).c_str(),0)==0,"terminal no-replace publish");sync_root();
    }
    void confirm_committed(std::string_view token,std::string_view bytes) override {
        const auto before=read(token,false);
        require(!read(token,true) && before && before->file.links==1 && before->file.canonical_for_token && before->file.bytes==bytes,"terminal committed mismatch");
        const auto n=name(token,false);
        Handle h(::openat(root_.fd,n.c_str(),O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
        const auto st=metadata(h.fd);
        require(st.st_dev==before->device && st.st_ino==before->inode && st.st_nlink==1 && st.st_size>=0 && static_cast<std::uintmax_t>(st.st_size)==bytes.size(),"terminal committed identity");
        require(::fsync(h.fd)==0,"terminal committed flush");
        sync_root();
        const auto after=read(token,false);
        require(!read(token,true) && after && after->device==st.st_dev && after->inode==st.st_ino && after->file.links==1 && after->file.canonical_for_token && after->file.bytes==bytes,"terminal committed readback");
        h.close_checked();
    }
    void remove_verified_alias(std::string_view token,std::string_view bytes) override {
        const auto p=read(token,true),f=read(token,false);
        require(p && f && p->device==f->device && p->inode==f->inode && p->file.links==2 && f->file.links==2 && p->file.canonical_for_token && f->file.canonical_for_token && p->file.bytes==bytes && f->file.bytes==bytes,"terminal alias mismatch");
        // Publication must be persisted before deleting the partial name.
        sync_root();require(::unlinkat(root_.fd,name(token,true).c_str(),0)==0,"terminal alias removal");sync_root();
        const auto result=read(token,false);require(result && result->device==f->device && result->inode==f->inode && result->file.links==1 && result->file.bytes==bytes && result->file.canonical_for_token,"terminal final identity mismatch");
    }
};
#endif
}
