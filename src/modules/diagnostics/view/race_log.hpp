#pragma once
#include "src/modules/diagnostics/public/race_observer.hpp"
#include <charconv>
#include <ostream>

namespace supreme::diagnostics {

constexpr const char* label(Kind value) noexcept {
    switch (value) {
    case Kind::prepared: return "prepared";
    case Kind::go: return "go";
    case Kind::reset_to_track: return "reset_to_track";
    case Kind::retry: return "retry";
    case Kind::finish: return "finish";
    case Kind::result_display: return "result_display";
    case Kind::departure: return "departure";
    }
    return "unknown";
}

constexpr const char* label(Role value) noexcept {
    switch (value) {
    case Role::selected_human_time_attack: return "selected_human_time_attack";
    case Role::ai: return "ai";
    case Role::replay: return "replay";
    case Role::menu: return "menu";
    case Role::unknown: return "unknown";
    }
    return "unknown";
}

constexpr const char* label(Decision value) noexcept {
    switch (value) {
    case Decision::accepted: return "accepted";
    case Decision::ignored_non_player: return "ignored_non_player";
    case Decision::unsupported: return "unsupported";
    case Decision::dropped_stale: return "dropped_stale";
    case Decision::invalidated: return "invalidated";
    }
    return "unknown";
}

inline void write_igt(std::ostream& out, DisplayIgt igt) {
    char buffer[10];
    const auto minutes = std::to_chars(buffer, buffer + sizeof(buffer), igt.minutes);
    out.write(buffer, minutes.ptr - buffer);
    out << ':' << static_cast<char>('0' + igt.seconds / 10)
        << static_cast<char>('0' + igt.seconds % 10);
    if (!igt.fractional_digits) return;
    out << '.';
    unsigned divisor = igt.fractional_digits == 3 ? 100 : igt.fractional_digits == 2 ? 10 : 1;
    for (; divisor; divisor /= 10) out << static_cast<char>('0' + igt.fraction / divisor % 10);
}

// This renderer is for a trusted offline caller, never for a game callback.
inline void write_race_record(std::ostream& out, const RaceRecord& record) {
    const auto& event = record.event;
    out << "fixture seq=" << event.sequence << " generation=" << event.generation
        << " event=" << label(event.kind) << " role=" << label(event.role)
        << " ticks=" << event.clock.ticks << " hz=" << event.clock.frequency_hz
        << " decision=" << label(record.decision);
    if (record.completed) {
        const auto& result = *record.completed;
        out << " rta_begin_ticks=" << result.rta.begin.ticks
            << " rta_end_ticks=" << result.rta.end.ticks << " rta_ns=" << result.rta.nanoseconds
            << " igt=";
        write_igt(out, result.igt);
    }
    out << '\n';
}
}
