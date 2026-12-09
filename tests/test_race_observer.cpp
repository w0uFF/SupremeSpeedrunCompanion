#include "src/modules/diagnostics/view/race_log.hpp"
#include <iostream>
#include <sstream>

using namespace supreme;
using namespace supreme::diagnostics;

#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << '\n'; return 1; } } while (false)

int main() {
    constexpr auto human = Role::selected_human_time_attack;
    RaceObserver observer(Origin::synthetic, race_fixture_schema);
    CHECK(observer.consume({1, 1, Kind::prepared, human, {10, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({2, 1, Kind::go, human, {20, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({3, 1, Kind::finish, Role::ai, {30, 1000}}).decision == Decision::ignored_non_player);
    CHECK(observer.consume({4, 1, Kind::reset_to_track, human, {40, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({5, 1, Kind::finish, human, {70, 1000}}).phase == Phase::finish_seen);
    CHECK(observer.consume({5, 1, Kind::finish, human, {80, 1000}}).decision == Decision::dropped_stale);
    const auto completed = observer.consume({6, 1, Kind::result_display, human, {100, 1000},
                                             DisplayIgt{0, 0, 2, 4}});
    CHECK(completed.phase == Phase::complete && completed.completed);
    CHECK(completed.completed->rta.nanoseconds == 50000000);
    CHECK(completed.completed->rta.begin.ticks == 20 && completed.completed->rta.end.ticks == 70);
    std::ostringstream log;
    write_race_record(log, completed);
    CHECK(log.str().find("rta_begin_ticks=20 rta_end_ticks=70 rta_ns=50000000 igt=0:00.04") != std::string::npos);

    CHECK(observer.consume({7, 2, Kind::retry, human, {110, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({8, 2, Kind::go, human, {120, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({9, 1, Kind::result_display, human, {121, 1000},
                            DisplayIgt{0, 0, 3, 70}}).decision == Decision::dropped_stale);
    CHECK(observer.consume({10, 2, Kind::finish, human, {130, 1000}}).phase == Phase::finish_seen);
    const auto retried = observer.consume({11, 2, Kind::result_display, human, {135, 1000},
                                           DisplayIgt{0, 0, 3, 70}});
    CHECK(retried.completed && retried.completed->rta.nanoseconds == 10000000);
    log.str("");
    write_race_record(log, retried);
    CHECK(log.str().find("igt=0:00.070\n") != std::string::npos);

    CHECK(observer.consume({12, 3, Kind::retry, human, {140, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({13, 3, Kind::go, human, {145, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({14, 0, Kind::departure, Role::replay, {150, 1000}}).phase == Phase::idle);
    CHECK(observer.consume({15, 3, Kind::finish, Role::replay, {160, 1000}}).decision == Decision::ignored_non_player);
    CHECK(observer.consume({16, 3, Kind::result_display, human, {170, 1000},
                            DisplayIgt{0, 0, 2, 1}}).phase == Phase::invalid);
    CHECK(observer.consume({17, 0, Kind::go, Role::menu, {180, 1000}}).decision == Decision::ignored_non_player);
    CHECK(observer.consume({18, 3, Kind::go, human, {190, 1000}}).phase == Phase::invalid);
    CHECK(observer.consume({19, 4, Kind::prepared, human, {200, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({20, 5, Kind::retry, human, {201, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({21, 5, Kind::go, human, {210, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({23, 5, Kind::finish, human, {220, 1000}}).phase == Phase::invalid);
    CHECK(observer.consume({24, 6, Kind::prepared, human, {230, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({25, 6, Kind::go, human, {240, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({26, 6, Kind::finish, human, {239, 1000}}).phase == Phase::invalid);
    CHECK(observer.consume({27, 7, Kind::prepared, human, {250, 1000}}).phase == Phase::prepared);
    CHECK(observer.consume({28, 7, Kind::go, human, {260, 1000}}).phase == Phase::racing);
    CHECK(observer.consume({29, 7, Kind::finish, human, {270, 1000}}).phase == Phase::finish_seen);
    CHECK(observer.consume({30, 7, Kind::result_display, human, {280, 1000},
                            DisplayIgt{0, 60, 2, 1}}).phase == Phase::invalid);
    CHECK(observer.consume({31, 8, Kind::prepared, human, {290, 2000}}).phase == Phase::invalid);
    CHECK(observer.consume({32, 8, Kind::prepared, Role::unknown, {290, 1000}}).phase == Phase::invalid);
    for (auto unsupported : {RaceObserver(Origin::synthetic, race_fixture_schema + 1),
                             RaceObserver(Origin::native, race_fixture_schema),
                             RaceObserver(Origin::unavailable, race_fixture_schema)}) {
        CHECK(unsupported.consume({1, 1, Kind::prepared, human, {10, 1000}}).decision == Decision::unsupported);
    }
}
