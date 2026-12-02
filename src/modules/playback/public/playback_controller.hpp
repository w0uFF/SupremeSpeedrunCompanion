#pragma once
#include "src/modules/playback/public/planner.hpp"

namespace supreme::playback {
// Explicit one-shot video open request. No live playback state is inferred.
enum class LaunchAck { accepted, refused, uncertain };
class VideoLaunchPort {
public:
    virtual ~VideoLaunchPort() = default;
    // Trusted synchronous port; must bind verification to the exact selection.
    // Acknowledgement is not proof of playback or continuing media identity.
    virtual LaunchAck launch(const Plan&) = 0;
};
enum class OpenState {
    invalid_request, unsupported, unavailable, missing, stale_selection,
    review_required, refused, uncertain, acknowledged
};
struct OpenRequest {
    Selection selection;
    bool explicit_user_request = false;
};
class PlaybackController final {
    const Controller& planner_;
    VideoLaunchPort* launch_;
    static OpenState rejected(State s) noexcept {
        switch(s) {
        case State::invalid_request: return OpenState::invalid_request;
        case State::unsupported_local:
        case State::unsupported: return OpenState::unsupported;
        case State::missing: return OpenState::missing;
        case State::stale_selection: return OpenState::stale_selection;
        case State::unavailable: return OpenState::unavailable;
        default: return OpenState::review_required;
        }
    }
public:
    explicit PlaybackController(const Controller& planner, VideoLaunchPort* launch = nullptr)
        : planner_(planner), launch_(launch) {}
    OpenState open(const OpenRequest& request) const {
        if (!request.explicit_user_request) return OpenState::invalid_request;
        // Copy before consulting external ports; never substitute a new selection.
        const Selection expected = request.selection;
        if (!valid_kind(expected.member.kind)) return OpenState::invalid_request;
        if (expected.member.kind != Kind::video) return OpenState::unsupported;
        if (!launch_) return OpenState::unavailable;
        const auto result = planner_.plan(expected, Intent{});
        if (result.state != State::planned) return rejected(result.state);
        if (!result.plan || !same(result.plan->selection, expected) ||
            result.plan->intent.action != Action::open || !valid_intent(result.plan->intent))
            return OpenState::review_required;
        // Fresh independent archive/member recheck after capability assessment.
        const auto fresh = planner_.select(expected.archive, expected.member.name, Kind::video);
        if (fresh.state != State::selected) return rejected(fresh.state);
        if (!fresh.selection || !same(*fresh.selection, expected)) return OpenState::stale_selection;
        try {
            switch (launch_->launch(*result.plan)) {
            case LaunchAck::accepted: return OpenState::acknowledged;
            case LaunchAck::refused: return OpenState::refused;
            case LaunchAck::uncertain: return OpenState::uncertain;
            }
        } catch (...) {
            // A side effect may already have happened. Never retry automatically.
            return OpenState::uncertain;
        }
        return OpenState::uncertain;
    }
};
}
