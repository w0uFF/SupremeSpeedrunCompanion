#pragma once
#include "src/modules/playback/public/playback_controller.hpp"
#include <limits>
#include <array>

namespace supreme::playback {
// Single serialized owner; no reentrant backend calls. Identity is local to
// this noncopyable controller and its dedicated backend lifetime.
struct SessionIdentity {
    std::uint64_t generation;
    std::string token;
    Selection selection;
};
inline bool same_session(const SessionIdentity& a, const SessionIdentity& b) noexcept {
    return a.generation==b.generation && a.token==b.token && same(a.selection,b.selection);
}
struct SessionOffer {
    SessionIdentity identity;
    Capabilities capabilities;
};
struct EstablishReply {
    LaunchAck ack;
    std::optional<SessionOffer> offer;
};
class SessionBackend {
public:
    virtual ~SessionBackend()=default;
    // Generation is consumed even on refusal. Backend must not reuse tokens
    // within its lifetime. A refused reply promises no effect.
    virtual EstablishReply establish(const Plan&,std::uint64_t generation)=0;
    virtual LaunchAck transport(const SessionIdentity&,const Intent&)=0;
    // Exact identity only; repeated explicit closure must be safe even if
    // a prior uncertain close already took effect. Accepted confirms closure.
    virtual LaunchAck close(const SessionIdentity&)=0;
};
enum class SessionPhase { absent, ready, paused, quarantined, closed, unresolved };
enum class SessionResult { acknowledged, refused, uncertain, invalid_request,
    unsupported, unavailable, missing, stale, review_required, illegal_transition, already_closed };
class SessionController final {
    const Controller& planner_;
    SessionBackend* backend_;
    std::uint64_t generation_=0;
    SessionPhase phase_=SessionPhase::absent;
    std::optional<SessionOffer> active_;
    static constexpr std::size_t max_attempts_=256;
    std::array<std::array<char,32>,max_attempts_> seen_tokens_{};
    std::size_t seen_count_=0;
    bool remember_token(const std::string& token) noexcept {
        if(token.size()!=32 || seen_count_==seen_tokens_.size())return false;
        for(std::size_t i=0;i<seen_count_;++i){
            bool equal=true;
            for(std::size_t j=0;j<32;++j)if(seen_tokens_[i][j]!=token[j])equal=false;
            if(equal)return false;
        }
        for(std::size_t j=0;j<32;++j)seen_tokens_[seen_count_][j]=token[j];
        ++seen_count_;
        return true;
    }
    static SessionResult rejection(State state) noexcept {
        switch(state) {
        case State::invalid_request:return SessionResult::invalid_request;
        case State::unsupported_local:case State::unsupported:return SessionResult::unsupported;
        case State::unavailable:return SessionResult::unavailable;
        case State::missing:return SessionResult::missing;
        case State::stale_selection:return SessionResult::stale;
        default:return SessionResult::review_required;
        }
    }
    static bool valid_offer(const SessionOffer& o,const Plan& p,std::uint64_t generation) noexcept {
        const auto& c=o.capabilities;
        return o.identity.generation==generation && run_library::hex_id(o.identity.token,32) &&
            same(o.identity.selection,p.selection) && same(c.bound,p.selection) &&
            c.member_policy==Gate::established && c.reader_isolation==Gate::established &&
            c.format==Gate::established && c.open &&
            c.video_duration_100ns==p.video_duration_100ns &&
            (!c.seek || c.video_duration_100ns.has_value());
    }
    bool matches(const SessionIdentity& id) const noexcept {
        return active_ && same_session(active_->identity,id);
    }
public:
    explicit SessionController(const Controller& planner,SessionBackend* backend=nullptr)
        :planner_(planner),backend_(backend){}
    SessionController(const SessionController&)=delete;
    SessionController& operator=(const SessionController&)=delete;
    SessionPhase phase() const noexcept {return phase_;}
    std::optional<SessionIdentity> identity() const {
        if(!active_)return std::nullopt;
        return active_->identity;
    }
    SessionResult establish(const OpenRequest& request) {
        if(phase_!=SessionPhase::absent && phase_!=SessionPhase::closed)
            return SessionResult::illegal_transition;
        if(!request.explicit_user_request || !valid_kind(request.selection.member.kind))
            return SessionResult::invalid_request;
        if(request.selection.member.kind!=Kind::video)return SessionResult::unsupported;
        if(!backend_)return SessionResult::unavailable;
        if(generation_>=max_attempts_)return SessionResult::unavailable;
        const Selection expected=request.selection;
        const auto result=planner_.plan(expected,Intent{});
        if(result.state!=State::planned)return rejection(result.state);
        if(!result.plan || !same(result.plan->selection,expected))return SessionResult::review_required;
        const auto fresh=planner_.select(expected.archive,expected.member.name,Kind::video);
        if(fresh.state!=State::selected)return rejection(fresh.state);
        if(!fresh.selection || !same(*fresh.selection,expected))return SessionResult::stale;
        const auto next=++generation_;
        // If establishment might have created an unidentifiable session, block
        // this controller permanently rather than inventing a safe close token.
        phase_=SessionPhase::unresolved;
        active_.reset();
        try {
            auto reply=backend_->establish(*result.plan,next);
            if(reply.ack==LaunchAck::refused && !reply.offer){
                phase_=SessionPhase::absent;
                return SessionResult::refused;
            }
            if(!reply.offer || !valid_offer(*reply.offer,*result.plan,next) ||
               !remember_token(reply.offer->identity.token))return SessionResult::uncertain;
            active_.emplace(std::move(*reply.offer));
            if(reply.ack==LaunchAck::accepted){
                phase_=SessionPhase::ready;
                return SessionResult::acknowledged;
            }
            phase_=SessionPhase::quarantined;
            return SessionResult::uncertain;
        }catch(...){active_.reset();phase_=SessionPhase::unresolved;return SessionResult::uncertain;}
    }
    SessionResult transport(const SessionIdentity& id,const Intent& intent) {
        if(!matches(id))return SessionResult::stale;
        if(phase_!=SessionPhase::ready && phase_!=SessionPhase::paused)
            return SessionResult::illegal_transition;
        if(!valid_intent(intent) || intent.action==Action::open)return SessionResult::invalid_request;
        const auto& c=active_->capabilities;
        switch(intent.action){
        case Action::pause:
            if(!c.pause_resume)return SessionResult::unsupported;
            if(phase_!=SessionPhase::ready)return SessionResult::illegal_transition;
            break;
        case Action::resume:
            if(!c.pause_resume)return SessionResult::unsupported;
            if(phase_!=SessionPhase::paused)return SessionResult::illegal_transition;
            break;
        case Action::seek:
            if(!c.seek)return SessionResult::unsupported;
            if(*intent.position_100ns>*c.video_duration_100ns)return SessionResult::invalid_request;
            break;
        case Action::rate:if(!c.rate)return SessionResult::unsupported;break;
        case Action::open:return SessionResult::invalid_request;
        }
        const auto plan=planner_.plan(active_->identity.selection,intent);
        if(plan.state!=State::planned)return rejection(plan.state);
        if(!plan.plan || !same(plan.plan->selection,active_->identity.selection) ||
           plan.plan->video_duration_100ns!=c.video_duration_100ns)return SessionResult::stale;
        const auto fresh=planner_.select(active_->identity.selection.archive,
            active_->identity.selection.member.name,Kind::video);
        if(fresh.state!=State::selected)return rejection(fresh.state);
        if(!fresh.selection || !same(*fresh.selection,active_->identity.selection))return SessionResult::stale;
        try {
            switch(backend_->transport(active_->identity,intent)){
            case LaunchAck::accepted:
                if(intent.action==Action::pause)phase_=SessionPhase::paused;
                if(intent.action==Action::resume)phase_=SessionPhase::ready;
                return SessionResult::acknowledged;
            case LaunchAck::refused:return SessionResult::refused;
            case LaunchAck::uncertain:break;
            }
        }catch(...){}
        phase_=SessionPhase::quarantined;
        return SessionResult::uncertain;
    }
    SessionResult close(const SessionIdentity& id) {
        if(!matches(id))return SessionResult::stale;
        if(phase_==SessionPhase::closed)return SessionResult::already_closed;
        if(phase_!=SessionPhase::ready && phase_!=SessionPhase::paused &&
           phase_!=SessionPhase::quarantined)return SessionResult::illegal_transition;
        // An explicit close on a quarantined identity is permitted only because
        // the backend contract requires identity-scoped, idempotent closure.
        // Refusal cannot prove that an earlier uncertain close had no effect.
        // No archive recheck: closure of the exact backend identity remains
        // available even if the underlying archive is gone.
        try {
            switch(backend_->close(active_->identity)){
            case LaunchAck::accepted:phase_=SessionPhase::closed;return SessionResult::acknowledged;
            case LaunchAck::refused:return SessionResult::refused;
            case LaunchAck::uncertain:break;
            }
        }catch(...){}
        phase_=SessionPhase::quarantined;
        return SessionResult::uncertain;
    }
};
}
