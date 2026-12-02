#include "src/modules/recorder/public/terminal_journal.hpp"
#include <iostream>
#include <stdexcept>
namespace journal_suite_0 {
using namespace supreme::recorder::handoff::terminal_journal;
static void check(bool b){if(!b)throw std::runtime_error("assertion failed");}
struct V final:Validator {bool canonical_for_token(std::string_view,std::string_view b) const override{return b=="fixture"||b=="other";}};
struct S final:Store {
    Observation o; int fail=0; int operations=0;
    int before_fail=0, inspect_fail=0, inspect_unavailable=0, inspect_wrong_bytes=0, inspections=0;
    void before(){if(operations+1==before_fail)throw std::runtime_error("injected pre-effect failure");}
    void tick(){if(++operations==fail)throw std::runtime_error("injected lost acknowledgement");}
    Observation inspect(std::string_view) override {
        ++inspections;
        if(inspections==inspect_fail)throw std::runtime_error("injected inspection failure");
        auto copy=o;
        if(inspections==inspect_unavailable)copy.available=false;
        if(inspections==inspect_wrong_bytes && copy.final)copy.final->bytes="other";
        return copy;
    }
    void create_partial(std::string_view,std::string_view b) override {before();check(!o.partial&&!o.final);o.partial=File{std::string(b),1,true};tick();}
    void flush_partial(std::string_view) override {before();check(o.partial.has_value());tick();}
    void publish_no_replace(std::string_view) override {before();check(o.partial&&!o.final);o.partial->links=2;o.final=o.partial;o.same_file=true;tick();}
    void confirm_committed(std::string_view,std::string_view b) override {before();check(classify(o)==State::committed&&o.final->bytes==b);tick();}
    void remove_verified_alias(std::string_view,std::string_view b) override {before();check(classify(o)==State::alias&&o.final->bytes==b);o.partial.reset();o.final->links=1;o.same_file=false;tick();}
};
int run(){try{
    const std::string token(32,'a');V v;
    S s;check(append(s,v,token,"fixture")==Outcome::retained);check(classify(s.o)==State::committed);check(append(s,v,token,"fixture")==Outcome::unchanged);check(append(s,v,token,"other")==Outcome::conflict);check(s.operations==5);
    std::cout<<"PASS new/exact retry/conflict\n";
    for(int i=1;i<=4;++i){S f;f.fail=i;check(append(f,v,token,"fixture")==Outcome::uncertain);f.fail=0;auto r=append(f,v,token,"fixture");check(r==Outcome::retained||r==Outcome::unchanged);check(classify(f.o)==State::committed&&f.o.final->bytes=="fixture");}
    S committed;committed.o.final=File{"fixture",1,true};committed.fail=1;
    check(append(committed,v,token,"fixture")==Outcome::uncertain);
    check(committed.o.final->bytes=="fixture"&&committed.operations==1);
    committed.fail=0;check(append(committed,v,token,"fixture")==Outcome::unchanged&&committed.operations==2);
    std::cout<<"PASS committed confirmation failure and retry\n";
    std::cout<<"PASS four injected lost acknowledgements and explicit retries\n";
    S c;c.o.partial=File{"fixture",1,true};c.o.final=c.o.partial;check(append(c,v,token,"fixture")==Outcome::conflict&&c.operations==0);
    c.o.final.reset();c.o.partial->canonical_for_token=false;check(append(c,v,token,"fixture")==Outcome::review&&c.operations==0);
    c.o.partial->canonical_for_token=true;c.o.partial->links=3;check(append(c,v,token,"fixture")==Outcome::conflict&&c.operations==0);
    std::cout<<"PASS separate equal files/torn/external links preserved\n";
    S n;check(append(n,v,"../bad","fixture")==Outcome::review);check(append(n,v,token,"bad")==Outcome::review);check(append(n,v,token,std::string(131073,'a'))==Outcome::review);n.o.available=false;check(append(n,v,token,"fixture")==Outcome::unavailable&&n.operations==0);
    std::cout<<"PASS invalid input/unavailable/bounds\n";
    // Fail before each possible mutation. Even pre-effect errors from a port are
    // uncertain once a mutation was attempted; only explicit retries may proceed.
    const State expected[]={State::missing,State::pending,State::pending,State::alias};
    for(int i=1;i<=4;++i){
        S f;f.before_fail=i;
        check(append(f,v,token,"fixture")==Outcome::uncertain);
        check(f.operations==i-1 && classify(f.o)==expected[i-1]);
        if(f.o.partial)check(f.o.partial->bytes=="fixture");
        if(f.o.final)check(f.o.final->bytes=="fixture");
        f.before_fail=0;check(append(f,v,token,"fixture")==Outcome::retained);
        check(classify(f.o)==State::committed && f.o.final->bytes=="fixture");
    }
    S pre_confirm;pre_confirm.o.final=File{"fixture",1,true};pre_confirm.before_fail=1;
    check(append(pre_confirm,v,token,"fixture")==Outcome::uncertain && pre_confirm.operations==0);
    check(pre_confirm.o.final->bytes=="fixture");pre_confirm.before_fail=0;
    check(append(pre_confirm,v,token,"fixture")==Outcome::unchanged);
    std::cout<<"PASS five injected pre-effect failures and explicit retries\n";
    // Inspect is called initially and after each of the four mutation stages.
    // Exercise both thrown I/O failure and returned unavailable observation.
    for(int kind=0;kind<2;++kind){
        for(int i=1;i<=5;++i){
            S f;if(kind==0)f.inspect_fail=i;else f.inspect_unavailable=i;
            check(append(f,v,token,"fixture")== (i==1?Outcome::unavailable:Outcome::uncertain));
            check(f.inspections==i && f.operations==i-1);
            if(f.o.partial)check(f.o.partial->bytes=="fixture");
            if(f.o.final)check(f.o.final->bytes=="fixture");
            f.inspect_fail=0;f.inspect_unavailable=0;
            check(append(f,v,token,"fixture")== (i==5?Outcome::unchanged:Outcome::retained));
            check(classify(f.o)==State::committed && f.o.final->bytes=="fixture");
        }
    }
    std::cout<<"PASS ten initial/post-effect inspection failures and explicit recovery\n";
    S wrong_final;wrong_final.inspect_wrong_bytes=5;
    check(append(wrong_final,v,token,"fixture")==Outcome::uncertain && wrong_final.operations==4);
    check(classify(wrong_final.o)==State::committed && wrong_final.o.final->bytes=="fixture");
    wrong_final.inspect_wrong_bytes=0;check(append(wrong_final,v,token,"fixture")==Outcome::unchanged);
    S wrong_confirm;wrong_confirm.o.final=File{"fixture",1,true};wrong_confirm.inspect_wrong_bytes=2;
    check(append(wrong_confirm,v,token,"fixture")==Outcome::uncertain && wrong_confirm.operations==1);
    check(wrong_confirm.o.final->bytes=="fixture");wrong_confirm.inspect_wrong_bytes=0;
    check(append(wrong_confirm,v,token,"fixture")==Outcome::unchanged);
    S fail_confirm;fail_confirm.o.final=File{"fixture",1,true};fail_confirm.inspect_fail=2;
    check(append(fail_confirm,v,token,"fixture")==Outcome::uncertain && fail_confirm.operations==1);
    check(fail_confirm.o.final->bytes=="fixture");fail_confirm.inspect_fail=0;
    check(append(fail_confirm,v,token,"fixture")==Outcome::unchanged);
    std::cout<<"PASS final/confirmed readback mismatch and inspection failure\n";
return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
}

#ifndef _WIN32
#include "src/modules/recorder/adapters/filesystem_terminal_journal.hpp"
#include <iostream>
#include <fstream>
#include <sys/wait.h>
#ifdef SSC_TERMINAL_TEST_POSIX_SYSCALLS
// GNU linker --wrap hooks in this test executable only. These are controlled
// fault injections, not natural hardware failures or production hooks.
namespace journal_fault {
enum class Phase { none, file_flush, identity, readback, directory_before, directory_after,
                   before_write, partial_write, close_after, publish_before, publish_after,
                   cleanup_before, cleanup_after, final_readback };
static Phase phase=Phase::none;
static bool armed=false, file_flushed=false, fired=false, short_write=false, cleanup_done=false;
static unsigned file_flushes=0, directory_flushes=0;
static void start(Phase p){phase=p;armed=true;file_flushed=fired=short_write=cleanup_done=false;file_flushes=directory_flushes=0;}
static void stop(){armed=false;}
}
extern "C" int __real_fsync(int);
extern "C" int __real_fstat(int,struct stat*);
extern "C" ssize_t __real_read(int,void*,size_t);
extern "C" ssize_t __real_write(int,const void*,size_t);
extern "C" int __real_close(int);
extern "C" int __real_linkat(int,const char*,int,const char*,int);
extern "C" int __real_unlinkat(int,const char*,int);
extern "C" int __wrap_fsync(int fd){
    using namespace journal_fault;
    if(armed){
        struct stat st{};
        if(__real_fstat(fd,&st)==0){
            if(S_ISREG(st.st_mode)){
                ++file_flushes;
                if(phase==Phase::file_flush&&!fired){fired=true;errno=EIO;return -1;}
                const auto result=__real_fsync(fd);file_flushed=result==0;return result;
            }
            if(S_ISDIR(st.st_mode)){
                ++directory_flushes;
                if(!fired&&((phase==Phase::directory_before&&directory_flushes==1)||
                            (phase==Phase::directory_after&&directory_flushes==2))){fired=true;errno=EIO;return -1;}
            }
        }
    }
    return __real_fsync(fd);
}
extern "C" int __wrap_fstat(int fd,struct stat* st){
    const auto result=__real_fstat(fd,st);
    using namespace journal_fault;
    if(armed&&!fired&&phase==Phase::identity&&result==0&&S_ISREG(st->st_mode)&&
       (::fcntl(fd,F_GETFL)&O_ACCMODE)==O_RDWR){fired=true;++st->st_ino;}
    return result;
}
extern "C" ssize_t __wrap_read(int fd,void* buffer,size_t count){
    using namespace journal_fault;
    if(armed&&!fired&&((phase==Phase::readback&&file_flushed)||(phase==Phase::final_readback&&cleanup_done))){
        fired=true;errno=EIO;return -1;
    }
    return __real_read(fd,buffer,count);
}
extern "C" ssize_t __wrap_write(int fd,const void* buffer,size_t count){
    using namespace journal_fault;
    if(armed&&!fired){
        if(phase==Phase::partial_write&&!short_write){
            short_write=true;return __real_write(fd,buffer,std::min<std::size_t>(count,5));
        }
        if(phase==Phase::before_write||phase==Phase::partial_write){fired=true;errno=EIO;return -1;}
    }
    return __real_write(fd,buffer,count);
}
extern "C" int __wrap_close(int fd){
    using namespace journal_fault;
    const bool inject=armed&&!fired&&phase==Phase::close_after&&file_flushed&&
                      (::fcntl(fd,F_GETFL)&O_ACCMODE)!=O_RDONLY;
    const auto result=__real_close(fd);
    if(inject&&result==0){fired=true;errno=EIO;return -1;}
    return result;
}
extern "C" int __wrap_linkat(int oldfd,const char* oldname,int newfd,const char* newname,int flags){
    using namespace journal_fault;
    if(armed&&!fired&&phase==Phase::publish_before){fired=true;errno=EEXIST;return -1;}
    const auto result=__real_linkat(oldfd,oldname,newfd,newname,flags);
    if(armed&&!fired&&phase==Phase::publish_after&&result==0){fired=true;errno=EIO;return -1;}
    return result;
}
extern "C" int __wrap_unlinkat(int fd,const char* name,int flags){
    using namespace journal_fault;
    if(armed&&!fired&&phase==Phase::cleanup_before){fired=true;errno=EIO;return -1;}
    const auto result=__real_unlinkat(fd,name,flags);
    if(armed&&result==0){cleanup_done=true;if(!fired&&phase==Phase::cleanup_after){fired=true;errno=EIO;return -1;}}
    return result;
}
#endif
namespace journal_suite_1 {
using namespace supreme::recorder::handoff::terminal_journal;
namespace fs=std::filesystem;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
struct V final:Validator {
    bool canonical_for_token(std::string_view token,std::string_view bytes) const override {
        return bytes==std::string(token)+"\nfixture\n" || bytes==std::string(token)+"\nother\n";
    }
};
struct ThrowV final:Validator {bool canonical_for_token(std::string_view,std::string_view) const override {throw std::runtime_error("validator unavailable");}};
struct Root {
    fs::path path;
    Root(){char temp[]="/tmp/ssc-terminal-test-XXXXXX";const auto p=::mkdtemp(temp);check(p!=nullptr,"mkdtemp");path=p;}
    ~Root(){std::error_code ec;fs::remove_all(path,ec);}
};
static std::string bytes(const std::string& token){return token+"\nfixture\n";}
static fs::path file(const Root& r,const std::string& t,bool partial){return r.path/(t+".terminal-v1"+(partial?".partial":""));}
static void raw(const fs::path& p,const std::string& b){const int fd=::open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);check(fd>=0,"raw create");std::size_t off=0;while(off<b.size()){const auto n=::write(fd,b.data()+off,b.size()-off);check(n>0,"raw write");off+=static_cast<std::size_t>(n);}check(::close(fd)==0,"raw close");}
static std::string load(const fs::path& p){std::ifstream f(p,std::ios::binary);check(static_cast<bool>(f),"load");return {std::istreambuf_iterator<char>(f),{}};}
template<class Fn> static void refuse(Fn f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,"expected refusal");}
static void interruption(int step,const V& v){Root r;const std::string t(32,'c');const auto b=bytes(t);const auto pid=::fork();check(pid>=0,"fork");if(pid==0){try{FilesystemStore s(r.path,v);if(step==0){raw(file(r,t,true),b.substr(0,5));}else{s.create_partial(t,b);if(step>=2)s.flush_partial(t);if(step>=3)s.publish_no_replace(t);if(step>=4)s.remove_verified_alias(t,b);}::_exit(77);}catch(...){::_exit(78);}}
    int status=0;check(::waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==77,"child checkpoint");FilesystemStore s(r.path,v);const auto expected=step==0?State::malformed:step<=2?State::pending:step==3?State::alias:State::committed;check(classify(s.inspect(t))==expected,"fresh recovery classification");const auto result=append(s,v,t,b);if(step==0){check(result==Outcome::review&&load(file(r,t,true))==b.substr(0,5)&&!fs::exists(file(r,t,false)),"torn preserved");}else{check(result==(step==4?Outcome::unchanged:Outcome::retained),"explicit retry");check(classify(s.inspect(t))==State::committed&&load(file(r,t,false))==b&&!fs::exists(file(r,t,true)),"exact recovered final");}}
int run(){try{
    V v;const std::string t(32,'a');const auto b=bytes(t);Root r;FilesystemStore s(r.path,v);
    check(classify(s.inspect(t))==State::missing,"missing");check(append(s,v,t,b)==Outcome::retained,"new append");check(load(file(r,t,false))==b,"exact final");check(append(s,v,t,b)==Outcome::unchanged,"idempotent");check(append(s,v,t,t+"\nother\n")==Outcome::conflict,"different desired");refuse([&]{s.create_partial(t,b);});check(load(file(r,t,false))==b,"collision unchanged");std::cout<<"PASS actual exclusive create, publication, exact retry and conflict\n";
    {Root a;FilesystemStore x(a.path,v);x.create_partial(t,b);refuse([&]{x.create_partial(t,b);});check(load(file(a,t,true))==b,"exclusive partial");x.flush_partial(t);x.publish_no_replace(t);check(classify(x.inspect(t))==State::alias,"physical alias");refuse([&]{x.publish_no_replace(t);});refuse([&]{x.remove_verified_alias(t,t+"\nother\n");});check(fs::equivalent(file(a,t,true),file(a,t,false)),"alias preserved");x.remove_verified_alias(t,b);check(classify(x.inspect(t))==State::committed,"alias cleanup");}std::cout<<"PASS physical identity, no-replace and exact alias cleanup\n";
    {Root a;FilesystemStore x(a.path,v);raw(file(a,t,true),b);raw(file(a,t,false),b);check(classify(x.inspect(t))==State::conflict,"separate equal conflict");check(append(x,v,t,b)==Outcome::conflict,"separate retry refused");check(load(file(a,t,true))==b&&load(file(a,t,false))==b,"both preserved");}
    {Root a;FilesystemStore x(a.path,v);raw(file(a,t,true),b);fs::create_hard_link(file(a,t,true),a.path/"external");check(append(x,v,t,b)==Outcome::conflict,"unexpected link refused");check(fs::hard_link_count(file(a,t,true))==2,"extra link preserved");}std::cout<<"PASS separate equal files and unexpected hardlinks preserved\n";
    {Root a;FilesystemStore x(a.path,v);raw(file(a,t,true),std::string(131073,'x'));check(classify(x.inspect(t))==State::malformed,"oversize malformed");check(append(x,v,t,b)==Outcome::review&&fs::file_size(file(a,t,true))==131073,"oversize preserved");}
    {Root a;FilesystemStore x(a.path,v);raw(file(a,t,true),bytes(std::string(32,'b')));check(append(x,v,t,b)==Outcome::review,"wrong token");}
    {Root a;FilesystemStore x(a.path,v);raw(a.path/"target",b);fs::create_symlink(a.path/"target",file(a,t,true));check(append(x,v,t,b)==Outcome::unavailable,"symlink refused");check(load(a.path/"target")==b&&fs::is_symlink(file(a,t,true)),"target unchanged");}
    {Root a;FilesystemStore x(a.path,v);check(::mkfifo(file(a,t,true).c_str(),0600)==0,"fifo create");check(append(x,v,t,b)==Outcome::unavailable,"FIFO refused");}
    {Root a;check(::chmod(a.path.c_str(),0755)==0,"chmod");refuse([&]{FilesystemStore x(a.path,v);});check(::chmod(a.path.c_str(),0700)==0,"restore permissions");fs::create_directory(a.path/"real");fs::create_directory_symlink(a.path/"real",a.path/"link");refuse([&]{FilesystemStore x(a.path/"link",v);});}
    {Root a;FilesystemStore x(a.path,v);ThrowV tv;check(append(x,tv,t,b)==Outcome::unavailable,"validator exception");check(classify(x.inspect(t))==State::missing,"no validator mutation");}std::cout<<"PASS bounded reads, token, nonregular paths, private root and validator exceptions\n";
    {Root a;FilesystemStore x(a.path,v);raw(file(a,t,false),b);
    x.confirm_committed(t,b);check(append(x,v,t,b)==Outcome::unchanged,"committed confirmation");
    refuse([&]{x.confirm_committed(t,t+"\nother\n");});
    fs::create_hard_link(file(a,t,false),a.path/"external");
    refuse([&]{x.confirm_committed(t,b);});
    check(load(file(a,t,false))==b&&fs::hard_link_count(file(a,t,false))==2,"confirmation preserves conflict");}
    std::cout<<"PASS actual committed confirmation and refusal\n";
    // A pre-existing physical alias has no acknowledged earlier file flush.
    {Root a;FilesystemStore x(a.path,v);raw(file(a,t,true),b);fs::create_hard_link(file(a,t,true),file(a,t,false));
    check(classify(x.inspect(t))==State::alias,"fresh physical alias");
#ifdef SSC_TERMINAL_TEST_POSIX_SYSCALLS
    journal_fault::start(journal_fault::Phase::none);
#endif
    const auto result=append(x,v,t,b);
#ifdef SSC_TERMINAL_TEST_POSIX_SYSCALLS
    journal_fault::stop();
    check(journal_fault::file_flushes==1&&journal_fault::file_flushed&&journal_fault::directory_flushes==2,"verified file flush before directory confirmations");
#endif
    check(result==Outcome::retained&&load(file(a,t,false))==b&&!fs::exists(file(a,t,true)),"fresh alias exact recovery");}
    std::cout<<"PASS pre-existing physical alias recovery\n";
#ifdef SSC_TERMINAL_TEST_POSIX_SYSCALLS
    for(const auto phase:{journal_fault::Phase::file_flush,journal_fault::Phase::identity,journal_fault::Phase::readback,
                          journal_fault::Phase::directory_before,journal_fault::Phase::directory_after,journal_fault::Phase::close_after}){
        Root a;FilesystemStore x(a.path,v);raw(file(a,t,true),b);fs::create_hard_link(file(a,t,true),file(a,t,false));
        journal_fault::start(phase);const auto result=append(x,v,t,b);journal_fault::stop();
        check(journal_fault::fired&&result==Outcome::uncertain,"injected alias failure uncertain");
        const bool after=phase==journal_fault::Phase::directory_after;
        check(load(file(a,t,false))==b,"alias fault final bytes preserved");
        if(after)check(!fs::exists(file(a,t,true)),"post-effect partial absent");
        else check(fs::equivalent(file(a,t,true),file(a,t,false))&&load(file(a,t,true))==b,"pre-effect both names preserved");
        check(append(x,v,t,b)==(after?Outcome::unchanged:Outcome::retained),"explicit alias fault retry");
        check(classify(x.inspect(t))==State::committed&&load(file(a,t,false))==b&&!fs::exists(file(a,t,true)),"alias fault recovery exact");
    }
    std::cout<<"PASS six injected POSIX alias syscall failures and explicit retry\n";
    using Phase=journal_fault::Phase;
    const std::pair<Phase,State> scenarios[]={
        {Phase::before_write,State::malformed},{Phase::partial_write,State::malformed},
        {Phase::file_flush,State::pending},{Phase::close_after,State::pending},
        {Phase::directory_before,State::pending},{Phase::publish_before,State::pending},
        {Phase::publish_after,State::alias},{Phase::cleanup_before,State::alias},
        {Phase::cleanup_after,State::committed},{Phase::final_readback,State::committed}};
    for(const auto& [phase,state]:scenarios){
        Root a;FilesystemStore x(a.path,v);
        journal_fault::start(phase);const auto result=append(x,v,t,b);journal_fault::stop();
        check(journal_fault::fired&&result==Outcome::uncertain&&classify(x.inspect(t))==state,"append syscall failure state");
        if(state==State::malformed){
            const auto damaged=phase==Phase::before_write?std::string{}:b.substr(0,5);
            check(load(file(a,t,true))==damaged&&!fs::exists(file(a,t,false)),"torn bytes preserved");
            check(append(x,v,t,b)==Outcome::review&&load(file(a,t,true))==damaged,"torn retry refused");
        }else{
            if(state!=State::committed)check(load(file(a,t,true))==b,"pending/alias preserved");
            if(state!=State::pending)check(load(file(a,t,false))==b,"final preserved");
            check(append(x,v,t,b)==(state==State::committed?Outcome::unchanged:Outcome::retained),"explicit append fault retry");
            check(classify(x.inspect(t))==State::committed&&load(file(a,t,false))==b&&!fs::exists(file(a,t,true)),"append fault exact recovery");
        }
    }
    std::cout<<"PASS ten injected POSIX append syscall failures and explicit retry/refusal\n";
#endif
    for(int i=0;i<=4;++i){interruption(i,v);}
    std::cout<<"PASS five actual child-process exit checkpoints and fresh recovery\n";
return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
}
#endif

#ifdef _WIN32
#include <exception>
#include <fstream>
#include "src/modules/recorder/adapters/filesystem_terminal_journal.hpp"
namespace journal_suite_win {
using namespace supreme::recorder::handoff::terminal_journal;
namespace projection = supreme::recorder::handoff::projection;
namespace fs = std::filesystem;
static void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
struct V final : Validator {
    bool canonical_for_token(std::string_view token, std::string_view bytes) const override {
        return bytes == std::string(token) + "\nfixture\n" || bytes == std::string(token) + "\nother\n";
    }
};
static fs::path parent_path() {
    wchar_t buffer[MAX_PATH]{};
    const auto n = ::GetEnvironmentVariableW(L"SSC_TERMINAL_TEST_ROOT", buffer, MAX_PATH);
    check(n != 0 && n < MAX_PATH, "Set SSC_TERMINAL_TEST_ROOT to an existing private NTFS scratch directory");
    return fs::path(std::wstring(buffer, n));
}
// R8: ordinary fixtures explicitly request the effective user as owner.
class FixturePrivateSecurity final {
    struct TokenHandle {
        HANDLE value = nullptr;
        ~TokenHandle() { if (value) (void)::CloseHandle(value); }
        TokenHandle() = default;
        TokenHandle(const TokenHandle&) = delete;
        TokenHandle& operator=(const TokenHandle&) = delete;
    };
    static std::vector<unsigned char> information(HANDLE token, TOKEN_INFORMATION_CLASS kind,
                                                  std::size_t minimum) {
        DWORD size = 0;
        const auto ok = ::GetTokenInformation(token, kind, nullptr, 0, &size);
        check(!ok && ::GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
              size >= minimum && size <= 65536, "fixture token information size");
        std::vector<unsigned char> bytes(size);
        check(::GetTokenInformation(token, kind, bytes.data(), size, &size) != FALSE,
              "fixture token information");
        return bytes;
    }
    std::vector<unsigned char> user_data_;
    SECURITY_DESCRIPTOR sd_{};
    alignas(ACL) unsigned char acl_bytes_[sizeof(ACL)+sizeof(ACCESS_ALLOWED_ACE)+SECURITY_MAX_SID_SIZE]{};
    SECURITY_ATTRIBUTES attributes_{};
public:
    FixturePrivateSecurity() {
        TokenHandle thread;
        if (::OpenThreadToken(::GetCurrentThread(), TOKEN_QUERY, TRUE, &thread.value))
            throw std::runtime_error("fixture impersonation unsupported");
        check(::GetLastError() == ERROR_NO_TOKEN, "fixture thread token unavailable");
        TokenHandle token;
        check(::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token.value) != FALSE,
              "fixture process token");
        user_data_ = information(token.value, TokenUser, sizeof(TOKEN_USER));
        const auto owner_data = information(token.value, TokenOwner, sizeof(TOKEN_OWNER));
        const auto owner = reinterpret_cast<const TOKEN_OWNER*>(owner_data.data())->Owner;
        check(::IsValidSid(user()) && ::IsValidSid(owner), "fixture token SID");
        std::cout << "OBSERVE R8 TokenOwnerEqualsTokenUser " << (::EqualSid(owner,user()) != FALSE) << '\n';
        auto* acl = reinterpret_cast<PACL>(acl_bytes_);
        check(::InitializeAcl(acl, static_cast<DWORD>(sizeof acl_bytes_), ACL_REVISION) != FALSE,
              "fixture initialize ACL");
        check(::AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, user()) != FALSE,
              "fixture owner ACE");
        check(::InitializeSecurityDescriptor(&sd_, SECURITY_DESCRIPTOR_REVISION) != FALSE &&
              ::SetSecurityDescriptorOwner(&sd_, user(), FALSE) != FALSE &&
              ::SetSecurityDescriptorDacl(&sd_, TRUE, acl, FALSE) != FALSE &&
              ::SetSecurityDescriptorControl(&sd_, SE_DACL_PROTECTED, SE_DACL_PROTECTED) != FALSE,
              "fixture protected descriptor");
        attributes_.nLength = static_cast<DWORD>(sizeof attributes_);
        attributes_.lpSecurityDescriptor = &sd_;
        attributes_.bInheritHandle = FALSE;
    }
    FixturePrivateSecurity(const FixturePrivateSecurity&) = delete;
    FixturePrivateSecurity& operator=(const FixturePrivateSecurity&) = delete;
    PSID user() const { return reinterpret_cast<const TOKEN_USER*>(user_data_.data())->User.Sid; }
    SECURITY_ATTRIBUTES* attributes() { return &attributes_; }
    void inspect(HANDLE handle, const char* kind) const {
        PSID owner = nullptr;
        PACL acl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;
        const auto error = ::GetSecurityInfo(handle, SE_FILE_OBJECT,
            OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &acl, nullptr, &sd);
        struct Guard { PSECURITY_DESCRIPTOR p; ~Guard(){ if(p) (void)::LocalFree(p); } } guard{sd};
        check(error == ERROR_SUCCESS, "fixture security query");
        const bool owner_valid = owner && ::IsValidSid(owner);
        const bool owner_matches = owner_valid && ::EqualSid(owner,user());
        const bool acl_valid = acl && ::IsValidAcl(acl);
        BOOL present = FALSE, defaulted = FALSE;
        PACL actual = nullptr;
        SECURITY_DESCRIPTOR_CONTROL control{};
        DWORD revision = 0;
        const bool valid = sd && ::IsValidSecurityDescriptor(sd);
        const bool dacl_query = valid && ::GetSecurityDescriptorDacl(sd,&present,&actual,&defaulted);
        const bool protected_dacl = valid && ::GetSecurityDescriptorControl(sd,&control,&revision) &&
                                    (control & SE_DACL_PROTECTED) != 0;
        const DWORD count = acl_valid ? acl->AceCount : 0;
        std::cout << "OBSERVE R8 " << kind << " DescriptorValid=" << valid
                  << " OwnerValid=" << owner_valid << " OwnerMatchesTokenUser=" << owner_matches
                  << " DaclPresent=" << (present != FALSE) << " DaclValid=" << acl_valid
                  << " DaclProtected=" << protected_dacl << " AceCount=" << count << '\n';
        check(valid && owner_matches && acl_valid && dacl_query && present && actual == acl &&
              protected_dacl && count == 1, "fixture explicit private security required");
        void* raw = nullptr;
        check(::GetAce(acl,0,&raw) != FALSE, "fixture ACE query");
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        check(header && header->AceType == ACCESS_ALLOWED_ACE_TYPE &&
              header->AceSize >= sizeof(ACCESS_ALLOWED_ACE), "fixture ACE type");
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        auto sid = const_cast<DWORD*>(&ace->SidStart);
        const bool owner_ace = ::IsValidSid(sid) && ::EqualSid(sid,user());
        const bool effective = !(header->AceFlags & INHERIT_ONLY_ACE);
        const bool full = (ace->Mask & FILE_ALL_ACCESS) == FILE_ALL_ACCESS;
        std::cout << "OBSERVE R8 " << kind << " OwnerAce=" << owner_ace
                  << " EffectiveAce=" << effective << " FullAccess=" << full << '\n';
        check(owner_ace && effective && full, "fixture owner-only ACE required");
    }
};
struct Root {
    fs::path path;
    std::string name;
    explicit Root(const Validator& v) {
        const auto parent = parent_path();
        // Validate the explicit scratch parent before creating any child.
        FilesystemStore parent_store(parent, v);
        FixturePrivateSecurity security;
        const auto prefix = std::string("ssc-terminal-r6-") + std::to_string(::GetCurrentProcessId()) +
                            "-" + std::to_string(::GetTickCount64()) + "-";
        for (unsigned i = 0; i < 64; ++i) {
            const auto candidate = prefix + std::to_string(i);
            const auto child = parent / candidate;
            if (::CreateDirectoryW(child.c_str(), security.attributes())) {
                path = child;
                name = candidate;
                try {
                    const auto handle = ::CreateFileW(child.c_str(), READ_CONTROL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                    check(handle != INVALID_HANDLE_VALUE, "fixture directory security open");
                    struct Guard { HANDLE h; ~Guard(){ if(h != INVALID_HANDLE_VALUE) (void)::CloseHandle(h); } } guard{handle};
                    security.inspect(handle,"directory");
                } catch (...) {
                    std::wcerr << L"Preserved failed Windows fixture: " << path.native() << L'\n';
                    throw;
                }
                return;
            }
            check(::GetLastError() == ERROR_ALREADY_EXISTS, "scratch directory creation");
        }
        throw std::runtime_error("scratch directory collision limit");
    }
    Root(const Root&) = delete;
    Root& operator=(const Root&) = delete;
    ~Root() {
        if (std::uncaught_exceptions()) {
            std::wcerr << L"Preserved failed Windows fixture: " << path.native() << L'\n';
        } else {
            std::error_code ec;
            fs::remove_all(path, ec);
            if (ec) std::wcerr << L"Scratch cleanup failed: " << path.native() << L'\n';
        }
    }
};
static std::string record(const std::string& token) { return token + "\nfixture\n"; }
static fs::path slot(const fs::path& root, const std::string& token, bool partial) {
    return root / (token + ".terminal-v1" + (partial ? ".partial" : ""));
}
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE handle) : h(handle) { check(h && h != INVALID_HANDLE_VALUE, "fixture handle"); }
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) (void)::CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    void close() { const auto old = std::exchange(h, INVALID_HANDLE_VALUE); check(::CloseHandle(old) != FALSE, "fixture close"); }
};
static void raw(const fs::path& p, std::string_view bytes) {
    FixturePrivateSecurity security;
    Handle h(::CreateFileW(p.c_str(), GENERIC_WRITE | READ_CONTROL, 0, security.attributes(),
                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    security.inspect(h.h,"raw-file");
    while (!bytes.empty()) {
        const auto requested = static_cast<DWORD>(bytes.size());
        DWORD n = 0;
        check(::WriteFile(h.h, bytes.data(), requested, &n, nullptr) != FALSE && n > 0 && n <= requested,
              "fixture write");
        bytes.remove_prefix(static_cast<std::size_t>(n));
    }
    check(::FlushFileBuffers(h.h) != FALSE, "fixture flush");
    h.close();
}
static std::string load(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    check(static_cast<bool>(f), "fixture read");
    return {std::istreambuf_iterator<char>(f), {}};
}
template<class Fn> static void refuse(Fn fn) {
    bool failed = false;
    try { fn(); } catch (const std::exception&) { failed = true; }
    check(failed, "expected Windows refusal");
}
static bool child_name(std::string_view name) {
    constexpr std::string_view prefix = "ssc-terminal-r6-";
    if (name.substr(0, prefix.size()) != prefix || name.size() > 64) return false;
    name.remove_prefix(prefix.size());
    unsigned fields = 0;
    bool digit = false;
    for (const char c : name) {
        if (c >= '0' && c <= '9') digit = true;
        else if (c == '-' && digit) { ++fields; digit = false; }
        else return false;
    }
    return digit && fields == 2;
}
int child(int argc, char** argv) {
    try {
        check(argc == 4 && std::string_view(argv[2]).size() == 1 && argv[2][0] >= '0' && argv[2][0] <= '4' &&
              child_name(argv[3]), "invalid interruption child arguments");
        const int step = argv[2][0] - '0';
        V v;
        const auto parent = parent_path();
        FilesystemStore parent_store(parent, v);
        const auto root = parent / argv[3];
        FilesystemStore store(root, v);
        const std::string t(32, 'c');
        const auto bytes = record(t);
        check(classify(store.inspect(t)) == State::missing, "child root already used");
        if (step == 0) raw(slot(root, t, true), bytes.substr(0, 5));
        else {
            store.create_partial(t, bytes);
            if (step >= 2) store.flush_partial(t);
            if (step >= 3) {
                refuse([&] { store.publish_no_replace(t); });
                check(classify(store.inspect(t)) == State::alias, "child publication visible but unconfirmed");
            }
            if (step >= 4) {
                refuse([&] { store.remove_verified_alias(t, bytes); });
                check(classify(store.inspect(t)) == State::alias, "child cleanup refused; both names preserved");
            }
        }
        // No store destructor or orderly application finalization at the checkpoint.
        ::ExitProcess(77);
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 78; }
}
static void interruption(int step, const V& v) {
    Root r(v);
    wchar_t exe[MAX_PATH]{};
    const auto n = ::GetModuleFileNameW(nullptr, exe, MAX_PATH);
    check(n && n < MAX_PATH, "interruption executable path");
    std::wstring cmd = L"\"" + std::wstring(exe, n) + L"\" --terminal-child " + std::to_wstring(step) + L" ";
    for (const auto c : r.name) cmd.push_back(static_cast<wchar_t>(c));
    STARTUPINFOW si{};
    si.cb = static_cast<DWORD>(sizeof si);
    PROCESS_INFORMATION pi{};
    check(::CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != FALSE,
          "interruption child creation");
    Handle process(pi.hProcess), thread(pi.hThread);
    thread.close();
    const auto wait = ::WaitForSingleObject(process.h, 30000);
    if (wait != WAIT_OBJECT_0) {
        (void)::TerminateProcess(process.h, 79);
        (void)::WaitForSingleObject(process.h, 5000);
        throw std::runtime_error("interruption child timeout or wait error");
    }
    DWORD exit_code = 0;
    check(::GetExitCodeProcess(process.h, &exit_code) != FALSE && exit_code == 77, "interruption child exit");
    process.close();
    FilesystemStore store(r.path, v);
    const std::string t(32, 'c');
    const auto bytes = record(t);
    const auto expected = step == 0 ? State::malformed : step <= 2 ? State::pending : State::alias;
    check(classify(store.inspect(t)) == expected, "fresh Windows recovery classification");
    const auto result = append(store, v, t, bytes);
    if (!step) {
        check(result == Outcome::review && load(slot(r.path, t, true)) == bytes.substr(0, 5) &&
              !fs::exists(slot(r.path, t, false)), "torn Windows record preserved");
    } else {
        check(result == Outcome::uncertain, "Windows namespace confirmation unavailable on explicit retry");
        check(classify(store.inspect(t)) == State::alias && load(slot(r.path, t, false)) == bytes &&
              load(slot(r.path, t, true)) == bytes && fs::equivalent(slot(r.path,t,true),slot(r.path,t,false)),
              "exact Windows alias retained");
    }
}
// Capability observation only: a successful directory flush is not proof of
// hardlink namespace persistence. Never route this probe into the Store.
static void directory_flush_probe(const V& v) {
    Root r(v);
    FilesystemStore store(r.path,v);
    const std::string token(32,'d');
    const auto bytes=record(token);
    check(append(store,v,token,bytes)==Outcome::uncertain,"probe staging must remain uncertain");
    const auto verify_alias=[&]{
        check(classify(store.inspect(token))==State::alias &&
              fs::equivalent(slot(r.path,token,true),slot(r.path,token,false)) &&
              load(slot(r.path,token,true))==bytes && load(slot(r.path,token,false))==bytes,
              "probe exact alias preserved");
    };
    verify_alias();
    const DWORD flags=FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_WRITE_THROUGH;
    const DWORD share=FILE_SHARE_READ|FILE_SHARE_WRITE;
    Handle reference(::CreateFileW(r.path.c_str(),FILE_READ_ATTRIBUTES,share,nullptr,OPEN_EXISTING,flags,nullptr));
    BY_HANDLE_FILE_INFORMATION before{};
    check(::GetFileInformationByHandle(reference.h,&before)!=FALSE &&
          (before.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0 &&
          (before.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)==0,"probe reference identity");
    const auto same_root=[&](HANDLE h){
        BY_HANDLE_FILE_INFORMATION info{};
        return ::GetFileInformationByHandle(h,&info)!=FALSE &&
               (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0 &&
               (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)==0 &&
               info.dwVolumeSerialNumber==before.dwVolumeSerialNumber &&
               info.nFileIndexHigh==before.nFileIndexHigh && info.nFileIndexLow==before.nFileIndexLow;
    };
    const auto raw_handle=::CreateFileW(r.path.c_str(),GENERIC_WRITE|FILE_READ_ATTRIBUTES,share,nullptr,OPEN_EXISTING,flags,nullptr);
    if(raw_handle==INVALID_HANDLE_VALUE){
        const auto error=::GetLastError();
        std::cout<<"OBSERVE directory flush open unavailable Win32="<<error<<'\n';
    }else{
        Handle probe(raw_handle);
        check(same_root(probe.h),"probe opened different root");
        const BOOL flushed=::FlushFileBuffers(probe.h);
        const DWORD error=flushed ? ERROR_SUCCESS : ::GetLastError();
        check(same_root(probe.h),"probe root changed during flush");
        probe.close();
        std::cout<<"OBSERVE directory flush returned="<<(flushed?1:0)<<" Win32="<<error<<'\n';
    }
    check(same_root(reference.h),"probe reference changed");
    reference.close();
    verify_alias();
    check(append(store,v,token,bytes)==Outcome::uncertain,"probe cannot authorize retention");
    verify_alias();
    std::cout<<"PASS directory capability probe preserved uncertain alias; durability NOT ESTABLISHED\n";
}
int run() {
    try {
        V v;
        const std::string t(32, 'a'), other(32, 'b');
        const auto b = record(t);
        {
            Root r(v); FilesystemStore s(r.path, v);
            check(classify(s.inspect(t)) == State::missing, "missing");
            check(append(s, v, t, b) == Outcome::uncertain, "new Windows append unconfirmed");
            check(load(slot(r.path, t, false)) == b && load(slot(r.path,t,true)) == b &&
                  fs::equivalent(slot(r.path,t,true),slot(r.path,t,false)), "exact alias");
            check(append(s, v, t, b) == Outcome::uncertain, "Windows retry unconfirmed");
            check(append(s, v, t, t + "\nother\n") == Outcome::conflict, "different desired");
            refuse([&] { s.create_partial(t, b); });
            check(load(slot(r.path, t, false)) == b, "collision preserved");
        }
        std::cout << "PASS Windows exclusive staging, visible alias and conservative retry\n";
        {
            Root r(v); FilesystemStore s(r.path, v);
            s.create_partial(t, b); refuse([&] { s.create_partial(t, b); }); s.flush_partial(t);
            refuse([&] { s.publish_no_replace(t); });
            check(classify(s.inspect(t)) == State::alias && fs::equivalent(slot(r.path, t, true), slot(r.path, t, false)),
                  "physical alias");
            refuse([&] { s.publish_no_replace(t); });
            refuse([&] { s.remove_verified_alias(t, t + "\nother\n"); });
            check(classify(s.inspect(t)) == State::alias, "alias unchanged after refusal");
            check(append(s, v, t, b) == Outcome::uncertain, "namespace confirmation refusal");
            check(classify(s.inspect(t)) == State::alias && fs::hard_link_count(slot(r.path, t, false)) == 2 &&
                  load(slot(r.path,t,true)) == b && load(slot(r.path,t,false)) == b, "both names retained");
        }
        std::cout << "PASS Windows physical identity and fail-closed alias cleanup\n";
        {
            Root r(v); FilesystemStore s(r.path, v);
            raw(slot(r.path, t, true), b); raw(slot(r.path, t, false), b);
            check(append(s, v, t, b) == Outcome::conflict, "separate equal files");
            check(load(slot(r.path, t, true)) == b && load(slot(r.path, t, false)) == b, "both files preserved");
        }
        {
            Root r(v); FilesystemStore s(r.path, v);
            s.create_partial(t, b); s.flush_partial(t); refuse([&] { s.publish_no_replace(t); });
            fs::create_hard_link(slot(r.path, t, false), r.path / "external");
            check(append(s, v, t, b) == Outcome::conflict && fs::hard_link_count(slot(r.path, t, false)) == 3,
                  "three links preserved");
        }
        std::cout << "PASS Windows equal-but-separate and unexpected links\n";
        {
            Root r(v); FilesystemStore s(r.path, v);
            raw(slot(r.path, t, true), std::string(projection::max_bytes + 1, 'x'));
            check(classify(s.inspect(t)) == State::malformed && append(s, v, t, b) == Outcome::review &&
                  fs::file_size(slot(r.path, t, true)) == projection::max_bytes + 1, "oversize retained");
            raw(slot(r.path, other, true), b);
            check(append(s, v, other, record(other)) == Outcome::review && load(slot(r.path, other, true)) == b,
                  "wrong token retained");
        }
        {
            Root r(v); FilesystemStore s(r.path, v);
            fs::create_directory(slot(r.path, t, true));
            check(append(s, v, t, b) == Outcome::unavailable && fs::is_directory(slot(r.path, t, true)),
                  "nonregular name refused");
        }
        std::cout << "PASS Windows bounded malformed and nonregular inputs\n";
        {
            Root r(v); FilesystemStore s(r.path, v);
            s.create_partial(t, b);
            Handle locked(::CreateFileW(slot(r.path, t, true).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
            check(append(s, v, t, b) == Outcome::unavailable, "sharing denial not absence");
            locked.close();
            check(classify(s.inspect(t)) == State::pending && load(slot(r.path, t, true)) == b, "pending retained");
            check(append(s, v, t, b) == Outcome::uncertain, "explicit retry after sharing denial");
            check(classify(s.inspect(t)) == State::alias, "alias remains unconfirmed");
            // Separate historical final-only fixture; not an adapter cleanup success.
            const std::string committed_token(32,'e');
            const auto committed_bytes=record(committed_token);
            const auto final = slot(r.path, committed_token, false);
            raw(final,committed_bytes);
            check(::SetFileAttributesW(final.c_str(), FILE_ATTRIBUTE_READONLY) != FALSE, "read-only fixture");
            const auto denied = append(s, v, committed_token, committed_bytes);
            const auto unchanged = load(final) == committed_bytes && !fs::exists(slot(r.path, committed_token, true));
            check(::SetFileAttributesW(final.c_str(), FILE_ATTRIBUTE_NORMAL) != FALSE, "restore fixture attributes");
            check(denied == Outcome::uncertain && unchanged, "failed committed flush-open preserves bytes");
            check(append(s, v, committed_token, committed_bytes) == Outcome::uncertain && load(final)==committed_bytes,
                  "namespace unconfirmed even after write access restored");
        }
        std::cout << "PASS Windows sharing denial and committed confirmation refusal\n";
        refuse([&] { FilesystemStore s(fs::path(L"relative"), v); });
        refuse([&] { FilesystemStore s(fs::path(L"\\\\example.invalid\\share\\journal"), v); });
        refuse([&] { FilesystemStore s(parent_path().root_path(), v); });
        refuse([&] { FilesystemStore s(parent_path() / L"bad:stream", v); });
        refuse([&] { FilesystemStore s(parent_path() / L"bad.", v); });
        refuse([&] { FilesystemStore s(parent_path() / L"NUL.txt", v); });
        std::cout << "PASS Windows root lexical refusals\n";
        {
            Root r(v); FilesystemStore s(r.path, v);
            raw(r.path / "target", b);
            std::error_code ec;
            fs::create_symlink(r.path / "target", slot(r.path, t, true), ec);
            if (ec) std::cout << "SKIP Windows file reparse fixture: " << ec.value() << '\n';
            else {
                check(append(s, v, t, b) == Outcome::unavailable && load(r.path / "target") == b &&
                      fs::is_symlink(slot(r.path, t, true)), "reparse target untouched");
                std::cout << "PASS Windows file reparse refusal\n";
            }
            fs::create_directory(r.path / "directory"); ec.clear();
            fs::create_directory_symlink(r.path / "directory", r.path / "junction-test", ec);
            if (ec) std::cout << "SKIP Windows directory reparse fixture: " << ec.value() << '\n';
            else {
                refuse([&] { FilesystemStore x(r.path / "junction-test", v); });
                std::cout << "PASS Windows directory reparse refusal\n";
            }
        }
        // Synthetic null-DACL fixtures are intentionally insecure, but contain
        // no private evidence and are created inside the private scratch root.
        {
            Root r(v); FilesystemStore s(r.path,v);
            SECURITY_DESCRIPTOR sd{};
            check(::InitializeSecurityDescriptor(&sd,SECURITY_DESCRIPTOR_REVISION)!=FALSE &&
                  ::SetSecurityDescriptorDacl(&sd,TRUE,nullptr,FALSE)!=FALSE &&
                  ::SetSecurityDescriptorControl(&sd,SE_DACL_PROTECTED,SE_DACL_PROTECTED)!=FALSE,
                  "null DACL fixture descriptor");
            SECURITY_ATTRIBUTES sa{static_cast<DWORD>(sizeof(SECURITY_ATTRIBUTES)),&sd,FALSE};
            const auto target=slot(r.path,t,true);
            Handle h(::CreateFileW(target.c_str(),GENERIC_WRITE,0,&sa,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
            DWORD count=0;check(::WriteFile(h.h,b.data(),static_cast<DWORD>(b.size()),&count,nullptr)!=FALSE &&
                                count==static_cast<DWORD>(b.size()),"null DACL fixture write");
            h.close();
            check(append(s,v,t,b)==Outcome::unavailable && load(target)==b && !fs::exists(slot(r.path,t,false)),
                  "null DACL file refused without mutation");
            const auto directory=r.path/L"null-dacl-root";
            check(::CreateDirectoryW(directory.c_str(),&sa)!=FALSE,"null DACL root fixture");
            refuse([&]{FilesystemStore denied(directory,v);});
        }
        std::cout << "PASS Windows null DACL file and root refusal\n";
        directory_flush_probe(v);
        for (int i = 0; i <= 4; ++i) interruption(i, v);
        std::cout << "PASS five Windows child-process exit checkpoints (cleanup refusal, not successful cleanup)\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
}
#endif

#include "src/modules/recorder/public/terminal_journal.hpp"
#include "src/modules/recorder/adapters/filesystem_terminal_journal.hpp"
#include <iostream>
#include <stdexcept>
namespace journal_suite_2 {
namespace j = supreme::recorder::handoff::terminal_journal;
static void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
// Independent literal golden record from accepted TP-01 (B-0020).
static std::string golden() {
    return "SSC-TERMINAL-1\nbinding 10 2 automatic 7 1 0\noutput 10 "+std::string(32,'c')+" 64\nkeys 1\nkey 7 1 "+std::string(32,'a')+" "+std::string(32,'b')+
      "\nrequest 10 2 automatic 7 1 0\nreport 1 6 1 0 1 finalized\nstats 3 3 0 0 0\nvideo 2 20000 0 30000 2 0 0 0 0\naudio 1 20 5 25 1 0 0 0 0\nattempts 1\nattempt 7 1 2 3 finished 1 0 5 6\nledger 10 finalized 0\nmarkers 1\nmarker 7 1 2 5 finished\ncompletion 1\ndone 10 stopped finalized finalized 2 1\ndone_stats 3 3 0 0 0\ndone_video 2 20000 0 30000 2 0 0 0 0\ndone_audio 1 20 5 25 1 0 0 0 0\naccepted 1\nresult 7 1 "+std::string(32,'a')+" "+std::string(32,'b')+" 1 2 alpine_easy finished 5 0 1 0\nmedia finalized_claim 16 1\nclaim 10 "+std::string(32,'c')+" 64\ndisposition reconciled\n";
}
int run() {
    try {
        j::ProjectionValidator v;
        const std::string token(32,'c'), other(32,'d');
        const auto bytes=golden();
        check(v.canonical_for_token(token,bytes),"golden canonical");
        check(!v.canonical_for_token(other,bytes),"token association");
        check(!v.canonical_for_token(token,bytes+"\n"),"extra line");
        check(!v.canonical_for_token(token,bytes.substr(0,bytes.size()-1)),"torn record");
#ifndef _WIN32
        char tmp[]="/tmp/ssc-codec-r2-XXXXXX";
        const auto path=::mkdtemp(tmp);check(path!=nullptr,"private root");
        struct Cleanup { std::filesystem::path p; ~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);} } cleanup{path};
        j::FilesystemStore store(cleanup.p,v);
        check(j::append(store,v,other,bytes)==j::Outcome::review,"wrong token append");
        check(j::classify(store.inspect(other))==j::State::missing,"wrong token no effect");
        check(j::append(store,v,token,bytes)==j::Outcome::retained,"canonical append");
        check(j::append(store,v,token,bytes)==j::Outcome::unchanged,"canonical retry");
        const auto observed=store.inspect(token);
        check(j::classify(observed)==j::State::committed && observed.final->bytes==bytes,"exact readback");
        // Distinct caller allocations and run keys with reused numeric capture ID.
        auto second=bytes;
        for(const auto& pair:{std::pair<char,char>{'a','e'}, {'b','f'}, {'c','d'}}){
            const std::string from(32,pair.first),to(32,pair.second);
            for(std::size_t at=0;(at=second.find(from,at))!=std::string::npos;at+=to.size())second.replace(at,from.size(),to);
        }
        const auto first_value=supreme::recorder::handoff::projection::decode(bytes);
        const auto second_value=supreme::recorder::handoff::projection::decode(second);
        check(first_value.value && second_value.value && first_value.value->binding.output.capture==second_value.value->binding.output.capture &&
              first_value.value->binding.attempts[0].run_id!=second_value.value->binding.attempts[0].run_id && v.canonical_for_token(other,second),"distinct allocation same capture");
        journal_suite_1::raw(cleanup.p/"media-sentinel","synthetic-media");
        journal_suite_1::raw(cleanup.p/"index-sentinel","synthetic-index");
        check(j::append(store,v,other,second)==j::Outcome::retained&&j::append(store,v,token,second)==j::Outcome::review,"separate tokens and wrong association");
        check(store.inspect(token).final->bytes==bytes&&store.inspect(other).final->bytes==second,"separate exact records");
        check(journal_suite_1::load(cleanup.p/"media-sentinel")=="synthetic-media"&&journal_suite_1::load(cleanup.p/"index-sentinel")=="synthetic-index","media/index untouched");
        std::cout<<"PASS distinct canonical allocations with reused capture ID and unchanged media/index sentinels\n";
#else
        journal_suite_win::Root root(v);
        j::FilesystemStore store(root.path,v);
        check(j::append(store,v,other,bytes)==j::Outcome::review,"wrong token append");
        check(j::classify(store.inspect(other))==j::State::missing,"wrong token no effect");
        check(j::append(store,v,token,bytes)==j::Outcome::uncertain,"canonical staging unconfirmed");
        check(j::append(store,v,token,bytes)==j::Outcome::uncertain,"canonical retry unconfirmed");
        const auto observed=store.inspect(token);
        check(j::classify(observed)==j::State::alias && observed.final->bytes==bytes &&
              observed.partial->bytes==bytes,"exact alias readback");
#endif
        std::cout << "PASS canonical golden, association, malformed input and supported filesystem\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
}

// TJ-05: test-only composition of existing public ports with a live source
// fixture. This is not a production owner, admission path or reconstructed Ledger.
namespace journal_suite_3 {
namespace h=supreme::recorder::handoff;
namespace p=supreme::recorder::handoff::projection;
namespace j=supreme::recorder::handoff::terminal_journal;
namespace a=supreme::recorder::application;
namespace r=supreme::recorder;
namespace st=supreme::recorder::staging;
namespace ss=supreme::session;
static void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Backend final:a::Backend {
    bool start(const a::Request&) noexcept override{return true;}
    void stop(a::Id,a::Id) noexcept override{}
    void cancel(a::Id) noexcept override{}
};
struct Media final:st::Store {
    r::OutputIdentity id;
    std::optional<std::string> raw,final,partial;
    std::optional<std::uint64_t> bytes=16;
    bool present=true;
    mutable unsigned reads=0;
    unsigned writes=0;
    explicit Media(r::OutputIdentity v):id(std::move(v)),raw(st::intent(id)),final(st::intent(id)+"finalized\n16\n"){}
    void reserve_slot(const r::OutputIdentity&)override{++writes;throw std::logic_error("unexpected reserve");}
    bool exists(const std::string& token)const override{++reads;check(token==id.token,"media token");return present;}
    std::optional<std::string> read(const std::string&,st::Marker m)const override{++reads;return m==st::Marker::intent?raw:m==st::Marker::finalized?final:partial;}
    std::optional<std::uint64_t> media_size(const std::string&)const override{++reads;return bytes;}
    void append(const std::string&,st::Marker,const std::string&)override{++writes;throw std::logic_error("unexpected media append");}
    st::fs::path destination(const std::string&)const override{throw std::logic_error("unexpected destination");}
    void flush_media(const std::string&)override{++writes;throw std::logic_error("unexpected media flush");}
};
struct Fixture {
    h::AttemptKey key{{7,1},std::string(32,'a'),std::string(32,'b')};
    h::Binding binding{{10,2,a::Mode::automatic,key.identity,0},{10,std::string(32,'c'),64},{key}};
    Backend backend;
    a::Orchestrator recorder{backend};
    ss::Session session{7,*supreme::categories::find("wk6y97ed"),{}};
    Media media{binding.output};
    bool event(const ss::Event& e){return session.consume(e)==ss::Outcome::accepted&&recorder.event(10,e);}
    h::Snapshot snapshot(bool cancelled){
        check(recorder.prepare(10,2,key.identity,0)==a::Decision::accepted&&recorder.acquired(10,1)&&
              event({7,1,1,2,ss::EventKind::start,ss::Track::alpine_easy,{}})&&
              event({7,2,1,3,ss::EventKind::reset_to_track,{},{}})&&
              event({7,3,1,5,ss::EventKind::finish,ss::Track::alpine_easy,0})&&
              recorder.result_visible(10,key.identity,6),"live source fixture");
        if(cancelled)check(recorder.cancel(10,7),"cancel fixture");
        a::Completion c{};c.capture=10;c.reason=cancelled?a::BackendEnd::cancelled:a::BackendEnd::stopped;
        c.state=r::State::finalized;c.worker_state=r::State::finalized;c.stop_boundary_reached=!cancelled;
        c.stats.accepted=2;c.stats.written=2;c.quality[0].accepted=2;c.high_water=1;
        check(c.quality[0].written.observe(0,10000)&&c.quality[0].written.observe(10000,10000),"quality fixture");
        check(recorder.completed(10,c.state,c.stats,c.quality,c.stop_boundary_reached),"completion fixture");
        const auto report=recorder.take(10);check(report.has_value(),"terminal report fixture");
        const auto assembled=h::assemble(binding,*report,c,{{key,session.attempts().back(),0}},st::inspect(media,binding.output.token));
        check(assembled.snapshot.has_value(),"assemble fixture");return *assembled.snapshot;
    }
};
// The explicit optional/quiescent gate here belongs only to this test harness.
static j::Outcome retain_fixture(const h::Snapshot& snapshot,j::Store* port,bool quiescent){
    if(!quiescent||!port)return j::Outcome::unavailable;
    const auto projected=p::project(snapshot);if(!projected.value)return j::Outcome::review;
    const auto encoded=p::encode(*projected.value);if(!encoded.value)return j::Outcome::review;
    j::ProjectionValidator validator;
    return j::append(*port,validator,snapshot.binding.output.token,*encoded.value);
}
int run(){try{
    Fixture f;const auto snap=f.snapshot(false);journal_suite_0::S port;
    check(snap.disposition==h::Disposition::reconciled&&snap.media.status==st::Status::finalized_claim,"completed fixture");
    const auto reads=f.media.reads;
    check(h::recover(snap,&f.media,false)==h::Recovery::not_quiescent&&f.media.reads==reads&&
          h::recover(snap,nullptr,true)==h::Recovery::unavailable,"media quiescence/absence");
    check(retain_fixture(snap,&port,false)==j::Outcome::unavailable&&retain_fixture(snap,nullptr,true)==j::Outcome::unavailable&&
          port.operations==0&&port.inspections==0,"journal optional/quiescent gate");
    check(h::recover(snap,&f.media,true)==h::Recovery::matching_claim&&j::classify(port.o)==j::State::missing,
          "finalized media does not create terminal evidence");
    check(retain_fixture(snap,&port,true)==j::Outcome::retained&&port.o.final.has_value(),"explicit journal retention");
    const auto retained=port.o.final->bytes;
    const auto decoded=p::decode(retained);check(decoded.value&&decoded.value->disposition==h::Disposition::reconciled,"historical record");
    check(retain_fixture(snap,&port,true)==j::Outcome::unchanged,"explicit matching retry");
    f.media.bytes=17;check(h::recover(snap,&f.media,true)==h::Recovery::changed_or_review,"changed media size");
    f.media.bytes=16;f.media.final.reset();check(h::recover(snap,&f.media,true)==h::Recovery::changed_or_review,"changed media status");
    f.media.final=st::intent(f.media.id)+"finalized\n16\n";f.media.present=false;
    check(h::recover(snap,&f.media,true)==h::Recovery::changed_or_review,"missing media");
    f.media.present=true;f.media.raw=st::intent({11,f.media.id.token,64});
    check(h::recover(snap,&f.media,true)==h::Recovery::changed_or_review,"foreign media identity");
    check(f.media.writes==0&&port.o.final->bytes==retained,"historical record and media untouched");
    std::cout<<"PASS fake composition quiescence, optional ports, media mismatch and immutable terminal evidence\n";
    Fixture cancelled;const auto incomplete=cancelled.snapshot(true);journal_suite_0::S other;
    check(incomplete.disposition==h::Disposition::incomplete&&incomplete.media.status==st::Status::finalized_claim&&
          h::recover(incomplete,&cancelled.media,true)==h::Recovery::incomplete,"cancelled finalized media remains incomplete");
    check(retain_fixture(incomplete,&other,true)==j::Outcome::retained&&other.o.final.has_value(),"retain incomplete diagnostic");
    const auto historical=p::decode(other.o.final->bytes);
    check(historical.value&&historical.value->disposition==h::Disposition::incomplete&&cancelled.media.writes==0,"no admission or media mutation");
    std::cout<<"PASS fake composition cancelled finalized media remains incomplete historical evidence\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
}

int main(int argc,char** argv){
#ifdef _WIN32
    if(argc>1 && std::string_view(argv[1])=="--terminal-child")return journal_suite_win::child(argc,argv);
#else
    (void)argc;(void)argv;
#endif
    if(journal_suite_0::run()) return 1;
#ifndef _WIN32
    if(journal_suite_1::run()) return 1;
#else
    if(journal_suite_win::run()) return 1;
#endif
    if(journal_suite_2::run())return 1;
    return journal_suite_3::run();
}
