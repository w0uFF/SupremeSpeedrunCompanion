#pragma once
#include "src/modules/timing/public/interval.hpp"

namespace supreme::diagnostics {

inline constexpr unsigned race_fixture_schema = 1;
enum class Kind { prepared, go, reset_to_track, retry, finish, result_display, departure };
enum class Role { selected_human_time_attack, ai, replay, menu, unknown };
enum class Decision { accepted, ignored_non_player, unsupported, dropped_stale, invalidated };
enum class Phase { idle, prepared, racing, finish_seen, complete, invalid };

// Copied display value. Trailing zeroes are significant; this is never an RTA
// conversion or a timer-accumulator estimate.
struct DisplayIgt {
    std::uint32_t minutes;
    std::uint8_t seconds;
    std::uint8_t fractional_digits;
    std::uint16_t fraction;

    bool valid() const noexcept {
        constexpr unsigned limit[]{1, 10, 100, 1000};
        return seconds < 60 && fractional_digits < 4 && fraction < limit[fractional_digits];
    }
};

struct RaceEvent {
    std::uint64_t sequence;
    std::uint64_t generation;
    Kind kind;
    Role role;
    ClockSample clock;
    std::optional<DisplayIgt> display_igt{};
};

struct RaceResult {
    timing::Result rta;
    DisplayIgt igt;
};

// Each consume returns one bounded log record; no I/O or native pointers.
struct RaceRecord {
    RaceEvent event;
    Decision decision;
    Phase phase;
    std::optional<RaceResult> completed{};
};

class RaceObserver {
    const bool enabled_;
    std::uint64_t sequence_ = 0;
    std::uint64_t generation_ = 0;
    ClockSample begin_{};
    std::optional<ClockSample> last_;
    std::optional<timing::Result> pending_rta_;
    Phase phase_ = Phase::idle;

public:
    // Only the versioned offline fixture may submit observations. A known engine
    // fingerprint does not establish a supported producer or human identity.
    RaceObserver(Origin source, unsigned schema) noexcept
        : enabled_(source == Origin::synthetic && schema == race_fixture_schema) {}

    RaceRecord consume(RaceEvent event) noexcept {
        const auto record = [&](Decision decision, std::optional<RaceResult> completed = {}) {
            return RaceRecord{event, decision, phase_, completed};
        };
        const auto invalidate = [&]() {
            phase_ = Phase::invalid;
            pending_rta_.reset();
            return record(Decision::invalidated);
        };
        if (!enabled_) return record(Decision::unsupported);
        if (event.sequence <= sequence_) return record(Decision::dropped_stale);

        const bool gap = event.sequence - sequence_ != 1;
        sequence_ = event.sequence;
        if (!timing::elapsed_ns(event.clock, event.clock) ||
            (last_ && (event.clock.frequency_hz != last_->frequency_hz ||
                       event.clock.ticks < last_->ticks))) {
            return invalidate();
        }
        last_ = event.clock;

        if (event.display_igt && event.kind != Kind::result_display) return invalidate();
        if (event.role != Role::selected_human_time_attack) {
            if (gap) return invalidate();
            if (event.role == Role::menu || event.role == Role::replay) {
                phase_ = Phase::idle;
                pending_rta_.reset();
            }
            if (event.role == Role::ai || event.role == Role::menu || event.role == Role::replay) {
                return record(Decision::ignored_non_player);
            }
            return invalidate();
        }
        // Only a new generation may start/restart. Zero is reserved for unbound events.
        const bool begins_generation = event.kind == Kind::prepared || event.kind == Kind::retry;
        if ((begins_generation && event.generation <= generation_) ||
            (!begins_generation && event.generation < generation_)) {
            return gap ? invalidate() : record(Decision::dropped_stale);
        }
        if (begins_generation) {
            pending_rta_.reset();
            generation_ = event.generation;
            if (gap) return invalidate();
            phase_ = Phase::prepared;
            return record(Decision::accepted);
        }
        if (gap || !generation_ || event.generation != generation_) return invalidate();
        switch (event.kind) {
        case Kind::go:
            if (phase_ != Phase::prepared) return invalidate();
            begin_ = event.clock;
            phase_ = Phase::racing;
            break;
        case Kind::reset_to_track:
            if (phase_ != Phase::racing) return invalidate();
            break;
        case Kind::finish: {
            if (phase_ != Phase::racing) return invalidate();
            const auto time = timing::elapsed_ns(begin_, event.clock);
            if (!time || !*time) return invalidate();
            pending_rta_ = timing::Result{begin_, event.clock, *time};
            phase_ = Phase::finish_seen;
            break;
        }
        case Kind::result_display:
            if (phase_ != Phase::finish_seen || !event.display_igt || !event.display_igt->valid()) {
                return invalidate();
            }
            phase_ = Phase::complete;
            return record(Decision::accepted, RaceResult{*pending_rta_, *event.display_igt});
        case Kind::departure:
            phase_ = Phase::idle;
            pending_rta_.reset();
            break;
        case Kind::prepared:
        case Kind::retry:
        default:
            return invalidate();
        }
        return record(Decision::accepted);
    }
};
}
