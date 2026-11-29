#pragma once
#include "src/modules/recorder/public/terminal_projection.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <cstdint>

namespace supreme::recorder::handoff::terminal_journal {
// Pure recovery policy. The adapter must establish physical identity and
// bounded canonical bytes before supplying observations. No authority implied.
enum class State { missing, pending, committed, alias, malformed, conflict, unavailable };
enum class Outcome { retained, unchanged, conflict, review, unavailable, uncertain };
struct File {
    std::string bytes;
    std::uint64_t links;
    bool canonical_for_token;
};
struct Observation {
    std::optional<File> partial;
    std::optional<File> final;
    bool same_file=false;
    bool available=true;
};
inline State classify(const Observation& o) {
    if (!o.available) return State::unavailable;
    if (!o.partial && !o.final) return State::missing;
    if (o.partial && o.final) {
        if (!o.same_file || o.partial->links!=2 || o.final->links!=2 ||
            o.partial->bytes!=o.final->bytes) return State::conflict;
        if (!o.partial->canonical_for_token || !o.final->canonical_for_token) return State::malformed;
        return State::alias;
    }
    const auto& f=o.partial?*o.partial:*o.final;
    if (o.same_file || f.links!=1) return State::conflict;
    if (!f.canonical_for_token) return State::malformed;
    return o.partial?State::pending:State::committed;
}
// All calls require a serialized quiescent trusted owner. Implementations must
// refuse replacement and verify identity when removing a partial alias.
class Store {
public:
    virtual ~Store()=default;
    virtual Observation inspect(std::string_view token)=0;
    virtual void create_partial(std::string_view token,std::string_view bytes)=0;
    virtual void flush_partial(std::string_view token)=0;
    virtual void publish_no_replace(std::string_view token)=0;
    virtual void confirm_committed(std::string_view token,std::string_view bytes)=0;
    virtual void remove_verified_alias(std::string_view token,std::string_view bytes)=0;
};
inline bool valid_token(std::string_view token) {
    if(token.size()!=32) return false;
    for(char c:token) if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return false;
    return true;
}
// Validator must bind the accepted canonical codec to the explicit token.
// A successful predicate is structural validation only, never allocation.
class Validator {
public:
    virtual ~Validator()=default;
    virtual bool canonical_for_token(std::string_view token,std::string_view bytes) const=0;
};
inline Outcome append(Store& store,const Validator& validator,std::string_view token,std::string_view bytes) {
    if(!valid_token(token) || bytes.empty() || bytes.size()>128u*1024u) return Outcome::review;
    bool effect=false;
    try {
        if(!validator.canonical_for_token(token,bytes)) return Outcome::review;
        auto o=store.inspect(token); auto state=classify(o);
        if(state==State::unavailable) return Outcome::unavailable;
        if(state==State::conflict) return Outcome::conflict;
        if(state==State::malformed) return Outcome::review;
        if((o.partial && o.partial->bytes!=bytes)||(o.final && o.final->bytes!=bytes)) return Outcome::conflict;
        if(state==State::committed) {
            effect=true;store.confirm_committed(token,bytes);
            o=store.inspect(token);
            if(classify(o)!=State::committed || o.final->bytes!=bytes) return Outcome::uncertain;
            return Outcome::unchanged;
        }
        if(state==State::missing) {
            effect=true;store.create_partial(token,bytes);
            o=store.inspect(token);
            if(classify(o)!=State::pending || o.partial->bytes!=bytes) return Outcome::uncertain;
            state=State::pending;
        }
        if(state==State::pending) {
            effect=true;store.flush_partial(token);
            o=store.inspect(token);
            if(classify(o)!=State::pending || o.partial->bytes!=bytes) return Outcome::uncertain;
            store.publish_no_replace(token);
            o=store.inspect(token);
        }
        if(classify(o)!=State::alias || o.final->bytes!=bytes) return Outcome::uncertain;
        effect=true;store.remove_verified_alias(token,bytes);
        o=store.inspect(token);
        if(classify(o)!=State::committed || o.final->bytes!=bytes) return Outcome::uncertain;
        return Outcome::retained;
    } catch(...) {return effect?Outcome::uncertain:Outcome::unavailable;}
}
}

namespace supreme::recorder::handoff::terminal_journal {
// Canonical historical data only: neither a reservation nor admission evidence.
class ProjectionValidator final : public Validator {
public:
    bool canonical_for_token(std::string_view token, std::string_view bytes) const override {
        if (!valid_token(token) || bytes.empty() || bytes.size() > projection::max_bytes) return false;
        const auto result = projection::decode(bytes);
        return result.error == projection::Error::none && result.value &&
               result.value->binding.output.token == token;
    }
};
} // namespace supreme::recorder::handoff::terminal_journal
