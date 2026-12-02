#pragma once
#include "src/modules/playback/public/session_controller.hpp"
#include <array>

namespace supreme::playback::presentation {
enum class Status { unknown, invalid, missing, stale, unavailable, unsupported, review,
    verified_selection, no_session, closed, ready, paused, quarantined, unresolved };
enum class Availability { unavailable, review, conditional };
enum class Control { open, pause, resume, seek, rate, close };
struct Evidence {
    Intent intent;
    std::optional<Result> result;
};
struct Snapshot {
    std::optional<Selection> selected;
    std::optional<SelectionResult> selection_evidence;
    SessionPhase phase=SessionPhase::absent;
    std::optional<SessionIdentity> active;
    std::optional<SessionIdentity> target;
    std::array<std::optional<Evidence>,5> controls{};
};
struct View {
    Status media=Status::unknown;
    Status session=Status::unknown;
    std::array<Availability,6> controls{};
};
inline constexpr std::string_view display(Status s) noexcept {
    switch(s){
    case Status::unknown:return "Unknown";
    case Status::invalid:return "Invalid evidence";
    case Status::missing:return "Media missing";
    case Status::stale:return "Selection changed";
    case Status::unavailable:return "Unavailable";
    case Status::unsupported:return "Unsupported";
    case Status::review:return "Review required";
    case Status::verified_selection:return "Selection verified";
    case Status::no_session:return "No session";
    case Status::closed:return "Session closed";
    case Status::ready:return "Session established (command state)";
    case Status::paused:return "Pause acknowledged (command state)";
    case Status::quarantined:return "Session outcome uncertain";
    case Status::unresolved:return "Establishment unresolved";
    }
    return "Unknown";
}
inline constexpr std::string_view display(Availability a) noexcept {
    switch(a){
    case Availability::unavailable:return "Unavailable";
    case Availability::review:return "Review required";
    case Availability::conditional:return "Request possible; final validation required";
    }
    return "Unavailable";
}
inline bool valid_selection(const Selection& s) noexcept {
    return exchange::valid(s.archive) && valid_member(s.member,s.archive) &&
        s.archive.projection.origin==Origin::imported && s.member.kind==Kind::video;
}
inline bool valid_identity(const SessionIdentity& id) noexcept {
    return id.generation>=1 && id.generation<=256 && run_library::hex_id(id.token,32) &&
        valid_selection(id.selection);
}
inline Status failure(State s) noexcept {
    switch(s){
    case State::invalid_request:return Status::invalid;
    case State::unsupported_local:case State::unsupported:return Status::unsupported;
    case State::missing:return Status::missing;
    case State::stale_selection:return Status::stale;
    case State::unavailable:return Status::unavailable;
    case State::review_required:return Status::review;
    default:return Status::unknown;
    }
}
inline bool same_intent(const Intent& a,const Intent& b) noexcept {
    return a.action==b.action && a.position_100ns==b.position_100ns && a.rate_permille==b.rate_permille;
}
inline bool valid_duration(const std::optional<std::uint64_t>& d) noexcept {
    return !d || (*d>0 && *d<=(6ull*60*60+1)*10000000);
}
inline Status media_status(const Snapshot& s) noexcept {
    if(!s.selected)return s.selection_evidence?Status::invalid:Status::missing;
    if(!valid_selection(*s.selected))return Status::invalid;
    if(!s.selection_evidence)return Status::unknown;
    const auto& e=*s.selection_evidence;
    if(e.state==State::selected){
        if(!e.selection || !valid_selection(*e.selection))return Status::invalid;
        return same(*e.selection,*s.selected)?Status::verified_selection:Status::stale;
    }
    if(e.selection)return Status::invalid;
    return failure(e.state);
}
inline Status session_status(const Snapshot& s) noexcept {
    const bool valid=s.active && valid_identity(*s.active);
    switch(s.phase){
    case SessionPhase::absent:return s.active?Status::invalid:Status::no_session;
    case SessionPhase::unresolved:return s.active?Status::invalid:Status::unresolved;
    case SessionPhase::closed:return valid?Status::closed:Status::invalid;
    case SessionPhase::ready:return valid?Status::ready:Status::invalid;
    case SessionPhase::paused:return valid?Status::paused:Status::invalid;
    case SessionPhase::quarantined:return valid?Status::quarantined:Status::invalid;
    }
    return Status::unknown;
}
inline Availability evaluate(const std::optional<Evidence>& e,Action action,const Selection& selected) noexcept {
    if(!e || !e->result)return Availability::unavailable;
    if(e->intent.action!=action || !valid_intent(e->intent))return Availability::review;
    const auto& r=*e->result;
    if(r.state!=State::planned){
        if(r.plan || failure(r.state)==Status::unknown || r.state==State::review_required)
            return Availability::review;
        return Availability::unavailable;
    }
    if(!r.plan || !same(r.plan->selection,selected) || !valid_selection(r.plan->selection) ||
       !same_intent(r.plan->intent,e->intent) || !valid_duration(r.plan->video_duration_100ns))
        return Availability::review;
    if(action==Action::seek && (!r.plan->video_duration_100ns ||
       *e->intent.position_100ns>*r.plan->video_duration_100ns))return Availability::review;
    return Availability::conditional;
}
inline View project(const Snapshot& s) noexcept {
    View v;
    v.media=media_status(s);v.session=session_status(s);
    const bool target=s.active && s.target && valid_identity(*s.target) &&
        same_session(*s.active,*s.target);
    if(target && (v.session==Status::ready || v.session==Status::paused || v.session==Status::quarantined))
        v.controls[5]=Availability::conditional;
    if(v.media!=Status::verified_selection)return v;
    if(v.session==Status::no_session || v.session==Status::closed){
        v.controls[0]=evaluate(s.controls[0],Action::open,*s.selected);
        return v;
    }
    if(!target || !same(s.active->selection,*s.selected) ||
       (v.session!=Status::ready && v.session!=Status::paused))return v;
    constexpr std::array<Action,5> actions{Action::open,Action::pause,Action::resume,Action::seek,Action::rate};
    std::optional<std::uint64_t> duration;
    bool seen=false, conflict=false;
    for(std::size_t i=1;i<5;++i){
        if((i==1 && v.session!=Status::ready)||(i==2 && v.session!=Status::paused))continue;
        v.controls[i]=evaluate(s.controls[i],actions[i],*s.selected);
        if(v.controls[i]==Availability::conditional){
            const auto d=s.controls[i]->result->plan->video_duration_100ns;
            if(seen && duration!=d)conflict=true;
            duration=d;seen=true;
        }
    }
    if(conflict)for(std::size_t i=1;i<5;++i)
        if(v.controls[i]==Availability::conditional)v.controls[i]=Availability::review;
    return v;
}
}
