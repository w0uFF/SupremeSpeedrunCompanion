#include "src/modules/playback/public/playback_controller.hpp"
#include <iostream>
using namespace supreme::playback;
namespace run_library = supreme::run_library;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; return 1; } } while(false)
struct Repo final : Repository {
    std::optional<Record> row;
    run_library::Insert insert(const Record&) override { throw std::logic_error("write"); }
    std::optional<Record> find(std::string_view) const override { return row; }
    std::vector<Record> recent(std::size_t) const override { throw std::logic_error("scan"); }
    void annotate(std::string_view,const run_library::Annotation&) override { throw std::logic_error("write"); }
};
struct Input final : Source {
    Observation value;
    mutable unsigned reads=0;
    bool change_on_second=false;
    Observation observe(const Record&,std::string_view,Kind) const override {
        auto copy=value;
        ++reads;
        if(change_on_second && reads==2 && copy.member) ++copy.member->bytes;
        return copy;
    }
};
struct Caps final : CapabilitySource {
    std::optional<Capabilities> value;
    std::optional<Capabilities> inspect(const Selection&) const override { return value; }
};
struct Launch final : VideoLaunchPort {
    unsigned calls=0;
    bool fail=false;
    LaunchAck ack=LaunchAck::accepted;
    std::optional<Plan> observed;
    LaunchAck launch(const Plan& p) override {
        ++calls;
        observed=p;
        if(fail) throw std::runtime_error("after call");
        return ack;
    }
};
int main() {
    const Selection s={{{std::string(32,'a'),"unclassified",exchange::unclassified_profile,
        "events",std::string(64,'b'),Origin::imported,run_library::Status::finished,0,123},
        std::string(64,'c'),4096},{Kind::video,"video.mp4",std::string(64,'d'),1024}};
    Repo repo; repo.row=s.archive.projection;
    Input input;
    input.value.slot.state = exchange::SlotState::finalized;
    input.value.slot.archive.emplace(s.archive);
    input.value.member.emplace(s.member);
    Caps caps; caps.value=Capabilities{s,Gate::established,Gate::established,Gate::established,
        true,true,true,true,100000000};
    Controller planner(repo,&input,&caps);
    Launch port;
    PlaybackController controller(planner,&port);
    const OpenRequest request{s,true};
    CHECK(controller.open({s,false})==OpenState::invalid_request);
    CHECK(port.calls==0 && input.reads==0);
    auto native=s; native.member.kind=Kind::native_replay;
    CHECK(controller.open({native,true})==OpenState::unsupported);
    PlaybackController disabled(planner);
    CHECK(disabled.open(request)==OpenState::unavailable);
    CHECK(controller.open(request)==OpenState::acknowledged);
    CHECK(port.calls==1 && input.reads==2 && port.observed && same(port.observed->selection,s));
    input.reads=0; input.change_on_second=true;
    CHECK(controller.open(request)==OpenState::stale_selection && port.calls==1);
    input.change_on_second=false;
    repo.row.reset();
    CHECK(controller.open(request)==OpenState::missing && port.calls==1);
    repo.row=s.archive.projection;
    caps.value->format=Gate::unsupported;
    CHECK(controller.open(request)==OpenState::unsupported && port.calls==1);
    caps.value->format=Gate::unavailable;
    CHECK(controller.open(request)==OpenState::unavailable && port.calls==1);
    caps.value->format=Gate::review;
    CHECK(controller.open(request)==OpenState::review_required && port.calls==1);
    caps.value->format=Gate::established;
    port.ack=LaunchAck::refused;
    CHECK(controller.open(request)==OpenState::refused && port.calls==2);
    port.ack=LaunchAck::uncertain;
    CHECK(controller.open(request)==OpenState::uncertain && port.calls==3);
    port.ack=static_cast<LaunchAck>(99);
    CHECK(controller.open(request)==OpenState::uncertain && port.calls==4);
    port.fail=true;
    CHECK(controller.open(request)==OpenState::uncertain && port.calls==5);
    std::cout << "B-PLAY-02 explicit video open scenarios PASS\n";
}
