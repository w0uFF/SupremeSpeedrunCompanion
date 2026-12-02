#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <cstddef>

namespace supreme::engine::actions {
// Value-only research contract. No native reader, pointer, offset or capability activation.
enum class Device { unknown, keyboard, mouse, joystick };
enum class Ownership { unknown, unique_human, ambiguous, nonhuman };
enum class Status { unavailable, stale, ambiguous, unsupported, malformed, synthetic };
enum class Action : std::size_t { jump, cant, trick, lateral, longitudinal, count };
struct Scope {
    std::uint64_t session=0, attempt=0, owner=0, sequence=0;
};
constexpr bool valid(const Scope& s) noexcept {
    return s.session && s.attempt && s.owner && s.sequence;
}
constexpr bool same(const Scope& a,const Scope& b) noexcept {
    return a.session==b.session && a.attempt==b.attempt && a.owner==b.owner && a.sequence==b.sequence;
}
using Values=std::array<std::optional<std::int16_t>,static_cast<std::size_t>(Action::count)>;
struct Sample {
    Scope scope{};
    Device device=Device::unknown;
    Ownership ownership=Ownership::unknown;
    Values values{}; // digital 0/1, processed signed permille axes; not raw key states
};
struct Snapshot {
    Status status=Status::unavailable;
    Scope scope{};
    Values values{};
};
// Synthetic-only projection: the owner evidence is a fixture assertion, not a
// demonstrated game ownership observation. Every rejection clears all values.
inline Snapshot project(const Scope& expected,const Sample& input) noexcept {
    if(!valid(expected) || !valid(input.scope))return {Status::malformed,{},{}};
    if(!same(expected,input.scope))return {Status::stale,{},{}};
    switch(input.ownership){
    case Ownership::unknown:case Ownership::nonhuman:return {};
    case Ownership::ambiguous:return {Status::ambiguous,{},{}};
    case Ownership::unique_human:break;
    default:return {Status::malformed,{},{}};
    }
    switch(input.device){
    case Device::unknown:return {};
    case Device::mouse:case Device::joystick:return {Status::unsupported,{},{}};
    case Device::keyboard:break;
    default:return {Status::malformed,{},{}};
    }
    for(std::size_t i=0;i<input.values.size();++i){
        if(!input.values[i])continue;
        const auto v=*input.values[i];
        if(i<static_cast<std::size_t>(Action::lateral)?(v!=0 && v!=1):(v< -1000 || v>1000))
            return {Status::malformed,{},{}};
    }
    return {Status::synthetic,expected,input.values};
}
}
