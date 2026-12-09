#pragma once
#include "src/modules/diagnostics/view/race_log.hpp"
#include <array>
#include <istream>
#include <string_view>
#include <vector>

namespace supreme::diagnostics {
namespace fixture_detail {
inline constexpr std::size_t max_rows = 256;
inline constexpr std::size_t max_line = 160;
enum class Line { value, end, invalid };

inline Line read_line(std::istream& in, std::array<char, max_line + 1>& bytes, std::string_view& line) {
    std::size_t length = 0;
    for (;;) {
        const auto next = in.get();
        if (next == '\n') break;
        if (next == std::char_traits<char>::eof()) {
            if (in.bad() || !in.eof()) return Line::invalid;
            if (!length) return Line::end;
            break;
        }
        if (length == bytes.size()) return Line::invalid;
        bytes[length++] = static_cast<char>(next);
    }
    if (length && bytes[length - 1] == '\r') --length;
    if (length > max_line) return Line::invalid;
    line = {bytes.data(), length};
    return Line::value;
}

template <typename Number>
bool number(std::string_view token, Number& value) {
    if (token.empty()) return false;
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size();
}

inline bool parse(std::string_view line, RaceEvent& event) {
    std::array<std::string_view, 10> fields{};
    std::size_t count = 0;
    for (;;) {
        if (line.empty() || count == fields.size()) return false;
        const auto separator = line.find(' ');
        const auto token = line.substr(0, separator);
        if (token.empty()) return false;
        fields[count++] = token;
        if (separator == std::string_view::npos) break;
        line.remove_prefix(separator + 1);
    }
    if (count != 6 && count != 10) return false;
    if (!number(fields[0], event.sequence) || !event.sequence ||
        !number(fields[1], event.generation) ||
        !number(fields[4], event.clock.ticks) || !number(fields[5], event.clock.frequency_hz)) return false;

    bool recognized_kind = false;
    for (const auto kind : {Kind::prepared, Kind::go, Kind::reset_to_track, Kind::retry,
                            Kind::finish, Kind::result_display, Kind::departure}) {
        if (fields[2] == label(kind)) {
            event.kind = kind;
            recognized_kind = true;
            break;
        }
    }
    bool recognized_role = false;
    for (const auto role : {Role::selected_human_time_attack, Role::ai, Role::replay, Role::menu}) {
        if (fields[3] == label(role)) {
            event.role = role;
            recognized_role = true;
            break;
        }
    }
    if (!recognized_kind || !recognized_role) return false;
    if (count == 6) return event.kind != Kind::result_display;
    DisplayIgt igt{};
    unsigned seconds = 0, digits = 0;
    if (event.kind != Kind::result_display || !number(fields[6], igt.minutes) ||
        !number(fields[7], seconds) || seconds >= 60 || !number(fields[8], digits) || digits > 3 ||
        !number(fields[9], igt.fraction)) return false;
    igt.seconds = static_cast<std::uint8_t>(seconds);
    igt.fractional_digits = static_cast<std::uint8_t>(digits);
    if (!igt.valid()) return false;
    event.display_igt = igt;
    return true;
}
}

// The CLI never opens a game file and returns no ledger from a partially accepted trace.
inline int replay_race_fixture(std::istream& in, std::ostream& out, std::ostream& err) {
    using namespace fixture_detail;
    std::array<char, max_line + 1> bytes{};
    std::string_view line;
    unsigned schema = 0;
    constexpr std::string_view prefix = "SSC_RACE_FIXTURE ";
    if (read_line(in, bytes, line) != Line::value || line.substr(0, prefix.size()) != prefix ||
        !number(line.substr(prefix.size()), schema) || schema != race_fixture_schema) {
        err << "Unsupported race fixture header\n";
        return 2;
    }
    RaceObserver observer(Origin::synthetic, schema);
    std::vector<RaceRecord> ledger;
    ledger.reserve(max_rows);
    for (;;) {
        const auto status = read_line(in, bytes, line);
        if (status == Line::end) break;
        RaceEvent event{};
        if (status != Line::value || ledger.size() == max_rows || !parse(line, event)) {
            err << "Malformed or oversized race fixture at row " << ledger.size() + 1 << '\n';
            return 2;
        }
        const auto record = observer.consume(event);
        if (record.decision == Decision::invalidated || record.decision == Decision::unsupported) {
            err << "Rejected race fixture transition at row " << ledger.size() + 1 << '\n';
            return 2;
        }
        ledger.push_back(record);
    }
    if (ledger.empty()) {
        err << "Race fixture has no events\n";
        return 2;
    }
    for (const auto& record : ledger) write_race_record(out, record);
    return out.flush() ? 0 : 1;
}
}
