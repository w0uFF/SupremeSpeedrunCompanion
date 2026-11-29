#include "src/modules/recorder/public/terminal_journal.hpp"
#include <iostream>
#include <stdexcept>
namespace journal_suite_0 {
using namespace supreme::recorder::handoff::terminal_journal;
static void check(bool b){if(!b)throw std::runtime_error("assertion failed");}
struct V final:Validator {bool canonical_for_token(std::string_view,std::string_view b) const override{return b=="fixture"||b=="other";}};
struct S final:Store {
    Observation o; int fail=0; int operations=0;
    void tick(){if(++operations==fail)throw std::runtime_error("injected lost acknowledgement");}
    Observation inspect(std::string_view) override{return o;}
    void create_partial(std::string_view,std::string_view b) override {check(!o.partial&&!o.final);o.partial=File{std::string(b),1,true};tick();}
    void flush_partial(std::string_view) override {check(o.partial.has_value());tick();}
    void publish_no_replace(std::string_view) override {check(o.partial&&!o.final);o.partial->links=2;o.final=o.partial;o.same_file=true;tick();}
    void confirm_committed(std::string_view,std::string_view b) override {check(classify(o)==State::committed&&o.final->bytes==b);tick();}
    void remove_verified_alias(std::string_view,std::string_view b) override {check(classify(o)==State::alias&&o.final->bytes==b);o.partial.reset();o.final->links=1;o.same_file=false;tick();}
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
return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
}

#ifndef _WIN32
#include "src/modules/recorder/adapters/filesystem_terminal_journal.hpp"
#include <iostream>
#include <fstream>
#include <sys/wait.h>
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
    for(int i=0;i<=4;++i){interruption(i,v);}
    std::cout<<"PASS five actual child-process exit checkpoints and fresh recovery\n";
return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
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
#else
        std::cout << "SKIP filesystem: Windows unsupported\n";
#endif
        std::cout << "PASS canonical golden, association, malformed input and supported filesystem\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
}

int main(){
    if(journal_suite_0::run()) return 1;
#ifndef _WIN32
    if(journal_suite_1::run()) return 1;
#else
    std::cout << "SKIP POSIX filesystem suite: Windows unsupported\n";
#endif
    return journal_suite_2::run();
}
