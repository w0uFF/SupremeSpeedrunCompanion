#include "src/modules/playback/public/session_controller.hpp"
#include <iostream>
#include <stdexcept>
using namespace supreme::playback;
namespace run_library = supreme::run_library;
#define CHECK(x) do { if (!(x)) { std::cerr << __func__ << ":" << __LINE__ << ": " << #x << '\n'; return false; } } while(false)
struct Repo final:Repository {
    std::optional<Record> row;
    unsigned writes=0;
    run_library::Insert insert(const Record&) override {++writes;throw std::logic_error("write");}
    std::optional<Record> find(std::string_view) const override {return row;}
    std::vector<Record> recent(std::size_t) const override {throw std::logic_error("scan");}
    void annotate(std::string_view,const run_library::Annotation&) override {++writes;throw std::logic_error("write");}
};
struct Input final:Source {
    Observation value;
    Observation observe(const Record&,std::string_view,Kind) const override {return value;}
};
struct Caps final:CapabilitySource {
    std::optional<Capabilities> value;
    std::optional<Capabilities> inspect(const Selection&) const override {return value;}
};
struct Backend final:SessionBackend {
    Capabilities caps;
    unsigned opens=0,commands=0,closes=0;
    LaunchAck open_ack=LaunchAck::accepted,command_ack=LaunchAck::accepted,close_ack=LaunchAck::accepted;
    bool mismatch=false,omit=false,throw_open=false,throw_command=false,throw_close=false,reuse=false;
    std::optional<SessionIdentity> last;
    explicit Backend(const Capabilities& c):caps(c){}
    EstablishReply establish(const Plan& p,std::uint64_t generation) override {
        ++opens;
        if(throw_open)throw std::runtime_error("open");
        if(omit || open_ack==LaunchAck::refused)return {open_ack,{}};
        auto id=SessionIdentity{generation,std::string(32,reuse?'a':static_cast<char>('a'+(opens-1)%16)),p.selection};
        if(mismatch)++id.selection.member.bytes;
        last=id;
        return {open_ack,SessionOffer{id,caps}};
    }
    LaunchAck transport(const SessionIdentity& id,const Intent&) override {
        ++commands;
        if(!last || !same_session(*last,id))throw std::logic_error("wrong session");
        if(throw_command)throw std::runtime_error("command");
        return command_ack;
    }
    LaunchAck close(const SessionIdentity& id) override {
        ++closes;
        if(!last || !same_session(*last,id))throw std::logic_error("wrong session");
        if(throw_close)throw std::runtime_error("close");
        return close_ack;
    }
};
Selection sample(){
    return {{{std::string(32,'a'),"unclassified",exchange::unclassified_profile,
        "events",std::string(64,'b'),Origin::imported,run_library::Status::finished,0,123},
        std::string(64,'c'),4096},{Kind::video,"video.mp4",std::string(64,'d'),1024}};
}
struct Fixture {
    Selection s=sample();
    Repo repo;
    Input source;
    Caps caps;
    Capabilities offer{s,Gate::established,Gate::established,Gate::established,true,true,true,true,100000000};
    Controller planner;
    Backend backend;
    SessionController controller;
    Fixture():planner(repo,&source,&caps),backend(offer),controller(planner,&backend){
        repo.row=s.archive.projection;
        source.value.slot.state=exchange::SlotState::finalized;
        source.value.slot.archive.emplace(s.archive);
        source.value.member.emplace(s.member);
        caps.value=offer;
    }
    SessionResult open(){return controller.establish({s,true});}
};
bool lifecycle(){
    Fixture f;
    CHECK(f.controller.phase()==SessionPhase::absent && !f.controller.identity());
    CHECK(f.controller.establish({f.s,false})==SessionResult::invalid_request && f.backend.opens==0);
    CHECK(f.open()==SessionResult::acknowledged && f.backend.opens==1);
    const auto id=*f.controller.identity();
    CHECK(same(id.selection,f.s) && id.generation==1);
    CHECK(f.open()==SessionResult::illegal_transition);
    CHECK(f.controller.transport(id,{Action::resume,{},{}})==SessionResult::illegal_transition);
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::acknowledged);
    CHECK(f.controller.phase()==SessionPhase::paused);
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::illegal_transition);
    CHECK(f.controller.transport(id,{Action::seek,0,{}})==SessionResult::acknowledged);
    CHECK(f.controller.transport(id,{Action::seek,100000000,{}})==SessionResult::acknowledged);
    CHECK(f.controller.transport(id,{Action::seek,100000001,{}})==SessionResult::invalid_request);
    for(unsigned rate:{500u,1000u,1500u,2000u})
        CHECK(f.controller.transport(id,{Action::rate,{},rate})==SessionResult::acknowledged);
    CHECK(f.controller.transport(id,{Action::rate,{},499u})==SessionResult::invalid_request);
    CHECK(f.controller.transport(id,{Action::open,{},{}})==SessionResult::invalid_request);
    CHECK(f.controller.transport(id,{Action::resume,{},{}})==SessionResult::acknowledged);
    CHECK(f.backend.commands==8 && f.controller.phase()==SessionPhase::ready);
    CHECK(f.controller.close(id)==SessionResult::acknowledged);
    CHECK(f.controller.close(id)==SessionResult::already_closed && f.backend.closes==1);
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::illegal_transition);
    CHECK(f.open()==SessionResult::acknowledged);
    const auto next=*f.controller.identity();
    CHECK(next.generation==2 && next.token!=id.token);
    CHECK(f.controller.close(id)==SessionResult::stale);
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::stale);
    CHECK(f.backend.closes==1 && f.backend.commands==8);
    CHECK(f.controller.close(next)==SessionResult::acknowledged && f.repo.writes==0);
    return true;
}
bool establish_failures(){
    Fixture f;
    f.backend.open_ack=LaunchAck::refused;
    CHECK(f.open()==SessionResult::refused && f.controller.phase()==SessionPhase::absent);
    f.backend.open_ack=LaunchAck::accepted;f.backend.mismatch=true;
    CHECK(f.open()==SessionResult::uncertain && f.controller.phase()==SessionPhase::unresolved);
    CHECK(!f.controller.identity() && f.open()==SessionResult::illegal_transition && f.backend.opens==2);
    Fixture g;g.backend.throw_open=true;
    CHECK(g.open()==SessionResult::uncertain && g.controller.phase()==SessionPhase::unresolved && g.backend.opens==1);
    Fixture h;h.backend.omit=true;
    CHECK(h.open()==SessionResult::uncertain && !h.controller.identity());
    Fixture i;i.backend.open_ack=static_cast<LaunchAck>(99);
    CHECK(i.open()==SessionResult::uncertain && i.controller.phase()==SessionPhase::quarantined);
    const auto id=*i.controller.identity();
    CHECK(i.controller.close(id)==SessionResult::acknowledged && i.backend.closes==1);
    return true;
}
bool verification(){
    Fixture f;
    f.backend.caps.seek=false;
    CHECK(f.open()==SessionResult::acknowledged);
    const auto id=*f.controller.identity();
    CHECK(f.controller.transport(id,{Action::seek,0,{}})==SessionResult::unsupported);
    auto wrong=id;wrong.token=std::string(32,'f');
    CHECK(f.controller.transport(wrong,{Action::pause,{},{}})==SessionResult::stale);
    wrong=id;++wrong.selection.member.bytes;
    CHECK(f.controller.close(wrong)==SessionResult::stale);
    f.source.value.member->bytes++;
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::stale);
    f.source.value.member=f.s.member;
    f.caps.value->pause_resume=false;
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::unsupported);
    f.caps.value->pause_resume=true;
    f.caps.value->video_duration_100ns=200000000;
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::stale);
    f.repo.row.reset();
    CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::missing);
    CHECK(f.backend.commands==0 && f.backend.closes==0 && f.repo.writes==0);
    CHECK(f.controller.close(id)==SessionResult::acknowledged);
    return true;
}
bool uncertain_transport(){
    for(int mode=0;mode<3;++mode){
        Fixture f;CHECK(f.open()==SessionResult::acknowledged);
        const auto id=*f.controller.identity();
        f.backend.command_ack=LaunchAck::refused;
        CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::refused);
        CHECK(f.controller.phase()==SessionPhase::ready);
        f.backend.command_ack=mode==0?LaunchAck::uncertain:static_cast<LaunchAck>(99);
        f.backend.throw_command=mode==2;
        CHECK(f.controller.transport(id,{Action::pause,{},{}})==SessionResult::uncertain);
        CHECK(f.controller.phase()==SessionPhase::quarantined);
        CHECK(f.controller.transport(id,{Action::seek,0,{}})==SessionResult::illegal_transition && f.backend.commands==2);
        CHECK(f.controller.close(id)==SessionResult::acknowledged && f.backend.closes==1);
    }
    return true;
}
bool historical_reuse(){
    Fixture f;
    CHECK(f.open()==SessionResult::acknowledged);
    const auto first=*f.controller.identity();
    CHECK(f.controller.close(first)==SessionResult::acknowledged);
    CHECK(f.open()==SessionResult::acknowledged);
    const auto second=*f.controller.identity();
    CHECK(second.token!=first.token);
    CHECK(f.controller.close(second)==SessionResult::acknowledged);
    f.backend.reuse=true;
    CHECK(f.open()==SessionResult::uncertain);
    CHECK(f.controller.phase()==SessionPhase::unresolved && !f.controller.identity());
    CHECK(f.controller.close(first)==SessionResult::stale && f.backend.closes==2);
    CHECK(f.open()==SessionResult::illegal_transition && f.backend.opens==3);
    return true;
}
bool attempt_limit(){
    Fixture f;
    f.backend.open_ack=LaunchAck::refused;
    for(unsigned i=0;i<256;++i)CHECK(f.open()==SessionResult::refused);
    CHECK(f.open()==SessionResult::unavailable && f.backend.opens==256);
    return true;
}
bool close_outcomes(){
    Fixture f;CHECK(f.open()==SessionResult::acknowledged);
    const auto id=*f.controller.identity();
    f.backend.close_ack=LaunchAck::refused;
    CHECK(f.controller.close(id)==SessionResult::refused && f.controller.phase()==SessionPhase::ready);
    f.backend.close_ack=LaunchAck::uncertain;
    CHECK(f.controller.close(id)==SessionResult::uncertain && f.controller.phase()==SessionPhase::quarantined);
    CHECK(f.backend.closes==2);
    f.backend.close_ack=LaunchAck::refused;
    CHECK(f.controller.close(id)==SessionResult::refused && f.controller.phase()==SessionPhase::quarantined);
    f.backend.throw_close=true;
    CHECK(f.controller.close(id)==SessionResult::uncertain && f.backend.closes==4);
    f.backend.throw_close=false;f.backend.close_ack=LaunchAck::accepted;
    CHECK(f.controller.close(id)==SessionResult::acknowledged);
    CHECK(f.controller.close(id)==SessionResult::already_closed && f.backend.closes==5);
    f.backend.reuse=true;
    CHECK(f.open()==SessionResult::uncertain && f.controller.phase()==SessionPhase::unresolved);
    return true;
}
int main(){
    for(auto t:{lifecycle,establish_failures,verification,uncertain_transport,close_outcomes,historical_reuse,attempt_limit})
        if(!t())return 1;
    std::cout<<"B-PLAY-03: seven synthetic session lifecycle scenario groups PASS\n";
    return 0;
}
