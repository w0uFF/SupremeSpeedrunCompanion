#include "src/modules/playback/public/presentation.hpp"
#include <iostream>
using namespace supreme::playback;
using namespace supreme::playback::presentation;
namespace rl=supreme::run_library;
#define CHECK(x) do { if(!(x)){std::cerr<<__func__<<":"<<__LINE__<<": "<<#x<<'\n';return false;} }while(false)
Selection sample(){
    return {{{std::string(32,'a'),"unclassified",exchange::unclassified_profile,
        "events",std::string(64,'b'),Origin::imported,rl::Status::finished,0,123},
        std::string(64,'c'),4096},{Kind::video,"video.mp4",std::string(64,'d'),1024}};
}
constexpr auto yes=Availability::conditional;
constexpr auto no=Availability::unavailable;
constexpr auto review=Availability::review;
Evidence proof(const Selection& s,Intent intent,std::optional<std::uint64_t> duration=100000000){
    Evidence e;
    e.intent=intent;
    e.result.emplace();
    e.result->state=State::planned;
    e.result->plan.emplace(Plan{s,intent,duration});
    return e;
}
Snapshot snapshot(){
    Snapshot s;
    s.selected.emplace(sample());
    s.selection_evidence.emplace();
    s.selection_evidence->state=State::selected;
    s.selection_evidence->selection.emplace(*s.selected);
    s.controls[0].emplace(proof(*s.selected,{}));
    s.controls[1].emplace(proof(*s.selected,{Action::pause,{},{}}));
    s.controls[2].emplace(proof(*s.selected,{Action::resume,{},{}}));
    s.controls[3].emplace(proof(*s.selected,{Action::seek,0,{}}));
    s.controls[4].emplace(proof(*s.selected,{Action::rate,{},1000u}));
    return s;
}
void bind(Snapshot& s,SessionPhase phase){
    s.phase=phase;
    s.active.emplace(SessionIdentity{1,std::string(32,'e'),*s.selected});
    s.target.emplace(*s.active);
}
bool all_off(const View& v){for(auto a:v.controls)if(a!=no)return false;return true;}
bool media_states(){
    auto s=snapshot();
    CHECK(project(s).media==Status::verified_selection);
    CHECK(display(project(s).media)=="Selection verified");
    CHECK(display(Status::ready)!=display(Status::verified_selection));
    const std::array<State,9> states{State::invalid_request,State::unsupported_local,State::missing,
        State::stale_selection,State::unavailable,State::unsupported,State::review_required,
        State::planned,static_cast<State>(99)};
    const std::array<Status,9> expected{Status::invalid,Status::unsupported,Status::missing,
        Status::stale,Status::unavailable,Status::unsupported,Status::review,Status::unknown,Status::unknown};
    for(std::size_t i=0;i<states.size();++i){
        s.selection_evidence->state=states[i];
        s.selection_evidence->selection.reset();
        CHECK(project(s).media==expected[i] && all_off(project(s)));
    }
    s.selection_evidence.reset();
    CHECK(project(s).media==Status::unknown && all_off(project(s)));
    s=snapshot();s.selection_evidence->selection.reset();
    CHECK(project(s).media==Status::invalid);
    s=snapshot();s.selection_evidence->selection->member.bytes++;
    CHECK(project(s).media==Status::stale);
    s=snapshot();s.selection_evidence->state=State::missing;
    CHECK(project(s).media==Status::invalid);
    s=snapshot();s.selected.reset();
    CHECK(project(s).media==Status::invalid);
    s.selection_evidence.reset();
    CHECK(project(s).media==Status::missing);
    s=snapshot();s.selected->member.kind=Kind::native_replay;
    CHECK(all_off(project(s)));
    return true;
}
bool phases(){
    auto s=snapshot();
    CHECK((project(s).controls==std::array<Availability,6>{yes,no,no,no,no,no}));
    CHECK(project(s).session==Status::no_session);
    bind(s,SessionPhase::ready);
    CHECK((project(s).controls==std::array<Availability,6>{no,yes,no,yes,yes,yes}));
    s.phase=SessionPhase::paused;
    CHECK((project(s).controls==std::array<Availability,6>{no,no,yes,yes,yes,yes}));
    s.phase=SessionPhase::quarantined;
    CHECK((project(s).controls==std::array<Availability,6>{no,no,no,no,no,yes}));
    s.phase=SessionPhase::closed;
    CHECK((project(s).controls==std::array<Availability,6>{yes,no,no,no,no,no}));
    s.phase=SessionPhase::unresolved;s.active.reset();s.target.reset();
    CHECK(project(s).session==Status::unresolved && all_off(project(s)));
    s.phase=static_cast<SessionPhase>(99);
    CHECK(project(s).session==Status::unknown && all_off(project(s)));
    for(auto phase:{SessionPhase::ready,SessionPhase::paused,SessionPhase::closed,SessionPhase::quarantined}){
        s.phase=phase;CHECK(project(s).session==Status::invalid && all_off(project(s)));
    }
    bind(s,SessionPhase::absent);
    CHECK(project(s).session==Status::invalid && all_off(project(s)));
    s.phase=SessionPhase::unresolved;
    CHECK(project(s).session==Status::invalid && all_off(project(s)));
    return true;
}
bool independent_controls(){
    auto s=snapshot();bind(s,SessionPhase::ready);
    for(std::size_t i=1;i<5;++i)s.controls[i].reset();
    CHECK((project(s).controls==std::array<Availability,6>{no,no,no,no,no,yes}));
    s.controls[3].emplace(proof(*s.selected,{Action::seek,0,{}}));
    CHECK((project(s).controls==std::array<Availability,6>{no,no,no,yes,no,yes}));
    const std::array<State,10> states{State::selected,State::invalid_request,State::unsupported_local,
        State::missing,State::stale_selection,State::unavailable,State::unsupported,
        State::review_required,State::planned,static_cast<State>(99)};
    const std::array<Availability,10> expected{review,no,no,no,no,no,no,review,review,review};
    for(std::size_t i=0;i<states.size();++i){
        s.controls[1].emplace(proof(*s.selected,{Action::pause,{},{}}));
        auto& r=*s.controls[1]->result;r.state=states[i];r.plan.reset();
        CHECK(project(s).controls[1]==expected[i] && project(s).controls[3]==yes);
    }
    s.controls[1].emplace(proof(*s.selected,{Action::pause,{},{}}));
    s.controls[1]->result->state=State::missing;
    CHECK(project(s).controls[1]==review);
    s.controls[1]->result.reset();
    CHECK(project(s).controls[1]==no);
    return true;
}
bool payloads(){
    auto s=snapshot();bind(s,SessionPhase::ready);
    for(auto value:{0ull,100000000ull}){
        s.controls[3].emplace(proof(*s.selected,{Action::seek,value,{}}));
        CHECK(project(s).controls[3]==yes);
    }
    s.controls[3].emplace(proof(*s.selected,{Action::seek,100000001ull,{}}));
    CHECK(project(s).controls[3]==review);
    s.controls[3].emplace(proof(*s.selected,{Action::seek,0,{}},{}));
    CHECK(project(s).controls[3]==review);
    for(auto rate:{500u,1000u,1500u,2000u}){
        s.controls[4].emplace(proof(*s.selected,{Action::rate,{},rate}));
        CHECK(project(s).controls[4]==yes);
    }
    s.controls[4].emplace(proof(*s.selected,{Action::rate,{},499u}));
    CHECK(project(s).controls[4]==review);
    s.controls[4].emplace(proof(*s.selected,{Action::rate,{},1000u}));
    s.controls[4]->result->plan->intent.rate_permille=1500u;
    CHECK(project(s).controls[4]==review);
    s.controls[4]->intent.action=static_cast<Action>(99);
    CHECK(project(s).controls[4]==review);
    s.controls[1].emplace(proof(*s.selected,{Action::resume,{},{}}));
    CHECK(project(s).controls[1]==review);
    s.controls[1].emplace(proof(*s.selected,{Action::pause,0,{}}));
    CHECK(project(s).controls[1]==review);
    s.controls[1].emplace(proof(*s.selected,{Action::pause,{},{}},0));
    CHECK(project(s).controls[1]==review);
    s.controls[1].emplace(proof(*s.selected,{Action::pause,{},{}},(6ull*60*60+1)*10000000+1));
    CHECK(project(s).controls[1]==review);
    return true;
}
bool identity_and_close(){
    auto s=snapshot();bind(s,SessionPhase::ready);
    s.target->generation++;
    CHECK(all_off(project(s)));
    s.target=s.active;s.target->token=std::string(32,'f');
    CHECK(all_off(project(s)));
    s.target=s.active;s.target->selection.member.bytes++;
    CHECK(all_off(project(s)));
    s.target=s.active;s.active->generation=257;
    CHECK(all_off(project(s)));
    s=snapshot();bind(s,SessionPhase::ready);
    s.selected->member.bytes++;s.selection_evidence->selection=s.selected;
    CHECK((project(s).controls==std::array<Availability,6>{no,no,no,no,no,yes}));
    s.selected.reset();s.selection_evidence.reset();
    CHECK(project(s).controls[5]==yes);
    s.phase=SessionPhase::quarantined;
    CHECK(project(s).controls[5]==yes);
    s.target.reset();CHECK(all_off(project(s)));
    s=snapshot();bind(s,SessionPhase::ready);
    s.controls[1]->result->plan->selection.member.bytes++;
    CHECK(project(s).controls[1]==review && project(s).controls[3]==yes);
    return true;
}
bool consistency(){
    auto s=snapshot();bind(s,SessionPhase::ready);
    s.controls[3].emplace(proof(*s.selected,{Action::seek,0,{}},200000000));
    CHECK((project(s).controls==std::array<Availability,6>{no,review,no,review,review,yes}));
    s.controls[3].emplace(proof(*s.selected,{Action::seek,0,{}}));
    auto a=project(s);auto b=project(s);
    CHECK(a.media==b.media && a.session==b.session && a.controls==b.controls);
    CHECK(display(static_cast<Status>(99))=="Unknown");
    CHECK(display(static_cast<Availability>(99))=="Unavailable");
    return true;
}
int main(){
    for(auto test:{media_states,phases,independent_controls,payloads,identity_and_close,consistency})
        if(!test())return 1;
    std::cout<<"B-PLAY-04: six synthetic presentation scenario groups PASS\n";
    return 0;
}
